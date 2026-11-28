#include "solver/PressureSolver.hpp"
#include "solver/Discretization.hpp"

#include <Eigen/Sparse>
#include <Eigen/SparseLU>

#include <cmath>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

PressureSolver::PressureSolver(const Mesh& mesh)
    : m_mesh(&mesh)
{
}

void PressureSolver::setBoundaryFaces(std::vector<PressureBoundaryFace> pressureFaces,
                                      std::vector<VelocityBoundaryFace> velocityFaces)
{
    if (pressureFaces.size() != velocityFaces.size())
        throw std::invalid_argument(
            "PressureSolver::setBoundaryFaces: pressure and velocity face lists differ in size");

    m_pressureFaces = std::move(pressureFaces);
    m_velocityFaces = std::move(velocityFaces);

    // The correction p' vanishes on fixed-pressure faces regardless of the
    // prescribed p there, so the correction gradient uses p'_b = 0.
    m_factorization.reset();  // the matrix depends on the closure
    m_matrix.resize(0, 0);

    m_correctionFaces = m_pressureFaces;
    m_hasFixedFace    = false;
    for (PressureBoundaryFace& bf : m_correctionFaces)
    {
        if (bf.kind == PressureBCKind::FIXED)
        {
            bf.value       = 0.0;
            m_hasFixedFace = true;
        }
    }
}

double PressureSolver::solve(Field<Eigen::Vector2d>& velocityField,
                             Field<double>&          pressureField,
                             double                  dt,
                             double                  rho,
                             double                  alphaP)
{
    // --- Input validation ---
    if (dt <= 0.0)
        throw std::invalid_argument("PressureSolver::solve: dt must be > 0");
    if (rho <= 0.0)
        throw std::invalid_argument("PressureSolver::solve: rho must be > 0");
    if (alphaP <= 0.0 || alphaP > 1.0)
        throw std::invalid_argument("PressureSolver::solve: alphaP must be in (0, 1]");
    if (&velocityField.mesh() != m_mesh)
        throw std::invalid_argument("PressureSolver::solve: velocityField mesh mismatch");
    if (&pressureField.mesh() != m_mesh)
        throw std::invalid_argument("PressureSolver::solve: pressureField mesh mismatch");

    const int N  = m_mesh->numCells();
    const int Nx = m_mesh->Nx();
    const int Ny = m_mesh->Ny();

    // --- Step 1: Build RHS source term ---
    // b_i = (rho/dt) * div(u*)_i * V_i
    //
    // Face velocities use Rhie-Chow interpolation to prevent checkerboard
    // pressure oscillations on the collocated grid.  The RC correction adds
    // sensitivity to the compact face pressure gradient, damping decoupled modes.
    // Reference: Patankar (1980) eq. 6.28; Rhie & Chow (1983) AIAA J. 21:1525.
    const bool hasBoundaryFaces = !m_pressureFaces.empty();
    Field<double> divU = hasBoundaryFaces
        ? Discretization::divergenceRhieChow(velocityField, pressureField, *m_mesh, dt, rho,
                                             m_velocityFaces, m_pressureFaces)
        : Discretization::divergenceRhieChow(velocityField, pressureField, *m_mesh, dt, rho);

    Eigen::VectorXd b(N);
    for (int cellId = 0; cellId < N; ++cellId)
    {
        const double V = m_mesh->getCellVolume(cellId);
        // A is positive-definite (a_f > 0 diagonal dominant), so
        // (A p')[o] = -Laplacian(p')[o] * V_o.  To get ∇²p' = (ρ/dt)·div(u*),
        // the RHS must carry a negative sign.
        b[cellId] = -(rho / dt) * divU[cellId] * V;
    }

    // Reference-cell row (all-wall domains): identity equation p'[0] = 0,
    // see factorizeMatrix().
    if (!m_hasFixedFace)
        b[0] = 0.0;

    // --- Steps 2-4: Solve A * x = b with the cached factorisation ---
    // A depends only on the mesh and the boundary closure, not on dt, rho or
    // the fields, so it is assembled and LU-factorised once and reused by
    // every SIMPLE iteration (setBoundaryFaces() drops the cache).
    if (!m_factorization)
        factorizeMatrix();

    const Eigen::VectorXd x = m_factorization->solve(b);

    if (m_factorization->info() != Eigen::Success)
        throw std::runtime_error(
            "PressureSolver::solve: SparseLU solve step failed");

    // --- Step 5: Verify finite solution ---
    for (int i = 0; i < N; ++i)
    {
        if (!std::isfinite(x[i]))
            throw std::runtime_error(
                "PressureSolver::solve: non-finite pressure correction at cell " +
                std::to_string(i));
    }

    // --- Step 6: Build p' field from solution vector ---
    Field<double> pPrime(*m_mesh, 0.0);
    for (int cellId = 0; cellId < N; ++cellId)
        pPrime[cellId] = x[cellId];

    // --- Step 7: Correct pressure ---
    // p ← p + αp * p'   (Patankar 1980, eq. 6.30)
    for (int cellId = 0; cellId < N; ++cellId)
        pressureField[cellId] += alphaP * pPrime[cellId];

    // --- Step 8: Correct velocity (stencil-consistent structured-grid gradient) ---
    // u ← u* − (dt/ρ) ∇p'
    //
    // Replaces the generic Discretization::gradient (which iterates over the
    // face list) with an equivalent inline computation on the structured grid.
    // This avoids repeated face-list traversal and makes the stencil explicit:
    //
    //   Interior cells (both neighbours exist): central difference
    //     ∂p'/∂x ≈ (p'[i+1,j] − p'[i-1,j]) / (2·dx)
    //   Boundary cells (one neighbour missing): zero-gradient closure
    //     face value = cell value → same half-difference as Gauss theorem gives
    //     ∂p'/∂x|_{i=0}   ≈ (p'[1,j]   − p'[0,j]) / (2·dx)
    //     ∂p'/∂x|_{i=Nx-1}≈ (p'[Nx-1,j]− p'[Nx-2,j]) / (2·dx)
    //
    // This is algebraically identical to Discretization::gradient but avoids the
    // general face-iteration overhead and keeps the stencil readable.
    // Reference: Patankar (1980) eq. 6.31; Ferziger & Peric (2020) eq. 4.22.
    //
    // With boundary faces set, the Gauss gradient uses p'_b = 0 on fixed-pressure
    // faces so the correction is consistent with the outlet face condition.
    if (hasBoundaryFaces)
    {
        const double coeff = dt / rho;
        const Field<Eigen::Vector2d> gradPPrime =
            Discretization::gradient(pPrime, *m_mesh, m_correctionFaces);
        for (int cellId = 0; cellId < N; ++cellId)
            velocityField[cellId] -= coeff * gradPPrime[cellId];
    }
    else
    {
        const double coeff = dt / rho;
        // Derive uniform cell spacing from the first cell centre.
        // For a uniform grid spanning [0, Lx]: centre(0,0) = (dx/2, dy/2).
        const double dx = 2.0 * m_mesh->getCellCenter(0, 0).x();
        const double dy = 2.0 * m_mesh->getCellCenter(0, 0).y();

        for (int cellId = 0; cellId < N; ++cellId)
        {
            const int i = cellId / Ny;
            const int j = cellId % Ny;

            // x-gradient: central for interior cells, zero-gradient closure
            // at boundaries (boundary face value = cell centre value).
            double gradX = 0.0;
            if (Nx > 1)
            {
                // Boundary: face value p'_boundary = p'_cell → half-diff
                const double pL = (i > 0)      ? pPrime[(i - 1) * Ny + j] : pPrime[cellId];
                const double pR = (i < Nx - 1) ? pPrime[(i + 1) * Ny + j] : pPrime[cellId];
                gradX = (pR - pL) / (2.0 * dx);
            }

            // y-gradient: same pattern, y-direction.
            double gradY = 0.0;
            if (Ny > 1)
            {
                const double pB = (j > 0)      ? pPrime[i * Ny + j - 1] : pPrime[cellId];
                const double pT = (j < Ny - 1) ? pPrime[i * Ny + j + 1] : pPrime[cellId];
                gradY = (pT - pB) / (2.0 * dy);
            }

            velocityField[cellId].x() -= coeff * gradX;
            velocityField[cellId].y() -= coeff * gradY;
        }
    }

    // --- Step 9: Residual ||A x − b||_2 ---
    const Eigen::VectorXd residualVec = m_matrix * x - b;
    const double residual = residualVec.norm();

    if (!std::isfinite(residual))
        throw std::runtime_error(
            "PressureSolver::solve: non-finite residual norm");

    return residual;
}

void PressureSolver::factorizeMatrix()
{
    const int N  = m_mesh->numCells();
    const int Ny = m_mesh->Ny();

    // --- Step 2: Assemble sparse Poisson-like pressure-correction matrix ---
    // 5-point stencil, cell-centred, face-normal diffusion form.
    // For each interior face f with owner o and neighbour n:
    //   a_f = faceArea / distance(centre_o, centre_n)
    //   A[o,o] += a_f;  A[n,n] += a_f
    //   A[o,n] -= a_f;  A[n,o] -= a_f
    // Boundary faces (n == -1): zero-normal-gradient → no off-diagonal coupling.
    // Reference: Ferziger, Peric & Street, 4th ed., eq. 7.23
    using Triplet = Eigen::Triplet<double>;
    std::vector<Triplet> triplets;
    triplets.reserve(static_cast<std::size_t>(5 * N));

    std::vector<double> diag(static_cast<std::size_t>(N), 0.0);

    // Build reference-cell lookup: isRef[c] = true → row c uses identity equation.
    // Fixed-pressure faces anchor p'; without any (closed domain, or no
    // boundary faces set) cell 0 is pinned.
    std::vector<bool> isRef(static_cast<std::size_t>(N), false);
    if (!m_hasFixedFace)
        isRef[0] = true;

    const int nFaces = m_mesh->numFaces();
    for (int f = 0; f < nFaces; ++f)
    {
        const auto [o, n] = m_mesh->getNeighbors(f);
        if (n < 0)
            continue;  // boundary face: zero-gradient, no coupling

        const int io  = o / Ny;
        const int jo  = o % Ny;
        const int in_ = n / Ny;
        const int jn  = n % Ny;

        const Eigen::Vector2d xo = m_mesh->getCellCenter(io, jo);
        const Eigen::Vector2d xn = m_mesh->getCellCenter(in_, jn);

        const double area = m_mesh->getFaceArea(f);
        const double dist = (xn - xo).norm();
        const double aF   = area / dist;

        diag[static_cast<std::size_t>(o)] += aF;
        diag[static_cast<std::size_t>(n)] += aF;

        // Reference-cell rows use identity equations (added below); skip their
        // off-diagonal entries.  Column entries to reference cells in other rows
        // are harmless: the identity row forces p'[ref] = 0 so those terms
        // contribute zero to the equation of the non-reference neighbour.
        if (!isRef[static_cast<std::size_t>(o)])
            triplets.emplace_back(o, n, -aF);
        if (!isRef[static_cast<std::size_t>(n)])
            triplets.emplace_back(n, o, -aF);
    }

    // Fixed-pressure boundary faces: p'_b = 0 at half-cell distance d_b,
    // so a_b = A_f / d_b goes on the owner's diagonal with no RHS term.
    for (const PressureBoundaryFace& bf : m_pressureFaces)
        if (bf.kind == PressureBCKind::FIXED)
            diag[static_cast<std::size_t>(bf.owner)] += bf.area / bf.distance;

    // --- Step 3: Fix pure-Neumann singularity ---
    // A reference cell r gets an identity row (p'[r] = 0), which pins the
    // pressure correction at that cell and removes the rank deficiency of the
    // purely Neumann system. Only needed when no fixed-pressure face exists
    // (all-wall domains); outlet faces already anchor p' through a_b.
    for (int cellId = 0; cellId < N; ++cellId)
    {
        if (isRef[static_cast<std::size_t>(cellId)])
        {
            triplets.emplace_back(cellId, cellId, 1.0);
        }
        else
        {
            triplets.emplace_back(cellId, cellId, diag[static_cast<std::size_t>(cellId)]);
        }
    }

    Eigen::SparseMatrix<double> A(N, N);
    A.setFromTriplets(triplets.begin(), triplets.end());
    A.makeCompressed();

    // --- Step 4: LU factorisation (SparseLU direct solver) ---
    // SparseLU is used instead of BiCGSTAB because the row-0 identity fix
    // creates an asymmetric matrix that is difficult for iterative solvers
    // at large mesh sizes (64x64 and above). SparseLU gives exact results
    // for the sparse 5-point Laplacian stencil without iteration count risk.
    // Reference: Eigen documentation — SparseLU.
    auto factorization = std::make_unique<Eigen::SparseLU<Eigen::SparseMatrix<double>>>();
    factorization->analyzePattern(A);
    factorization->factorize(A);

    if (factorization->info() != Eigen::Success)
        throw std::runtime_error(
            "PressureSolver::solve: SparseLU factorization failed (singular matrix?)");

    m_matrix        = std::move(A);
    m_factorization = std::move(factorization);
}
