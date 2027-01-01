#pragma once

#include "core/BoundaryCondition.hpp"
#include "io/Checkpoint.hpp"
#include "mesh/MeshTraits.hpp"
#include "solver/FaceGeometry.hpp"
#include "solver/FaceSystem.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

/**
 * @brief A turbulence model that gives an eddy viscosity, for flow on an unstructured mesh, steady
 *        unless the model has beginStep(). This class has what the models share: the wall distance and the solve of one
 *        transport equation. In 2 or 3 dimensions.
 */
template <int Dim>
class TurbulenceModelIn
{
public:
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Face   = typename MeshTraits<Dim>::Face;
    using Vector = typename MeshTraits<Dim>::Vector;
    using Tensor = typename MeshTraits<Dim>::Tensor;
    template <typename T>
    using CellField = typename MeshTraits<Dim>::template Field<T>;

    virtual ~TurbulenceModelIn() = default;

    /**
     * @brief The model `solver.turbulence` asks for; null when it is laminar.
     * @throws std::invalid_argument for an unknown model or a bad `turbulence.*` value.
     */
    [[nodiscard]] static std::unique_ptr<TurbulenceModelIn> create(const Config& config,
                                                                   bool linearUpwind);

    /**
     * @brief Gives k [m²/s²] and ε [m²/s³] per face where a profile has them, else NaN. Before
     *        initialize(). Only the k-ε model takes them.
     */
    virtual void setInlet(std::vector<double> k, std::vector<double> epsilon);

    /**
     * @brief Starts from the inlet values everywhere.
     * @param mesh      Must outlive this object, like @p geometry.
     * @param faceTypes Boundary type per face.
     * @param speed     Largest speed at the boundaries [m/s].
     * @throws std::invalid_argument if the mesh has no wall.
     */
    virtual void initialize(const Mesh& mesh, std::span<const FaceGeometryIn<Dim>> geometry,
                            std::span<const BoundaryType> faceTypes, double speed);

    /**
     * @brief One relaxed solve of the model equations.
     * @param flux     Volume flux of every face [m²/s], in 3D [m³/s].
     * @param gradient Velocity gradient per cell, G(i, j) = ∂u_i/∂x_j.
     * @throws std::runtime_error if the result is not finite.
     */
    virtual void solve(std::span<const double> flux, const CellField<Tensor>& gradient) = 0;

    /**
     * @brief Gives the strain rate around an axis, v/r per cell [1/s], for the next solve(). The
     *        velocity gradient does not have it. Empty for plane and 3D flow.
     */
    void setHoopRate(std::vector<double> rate) { m_hoop = std::move(rate); }

    /**
     * @brief Gives the density of the gas per cell over a reference, for the next solve(). The fluxes
     *        are then those of the mass over that reference, and `solver.nu` holds at it. Empty for
     *        a fluid of one density. Only the k-ω SST model takes it.
     */
    void setDensity(std::vector<double> relative) { m_density = std::move(relative); }

    /**
     * @brief Begins a step of a time-accurate run: the present values become those of the step before.
     *        Second-order backward differences, the first step implicit Euler.
     * @param length Of the step [s], the same every time.
     * @throws std::logic_error for a model that only works in steady flow.
     */
    virtual void beginStep(double length);

    /** @brief Eddy viscosity of a cell [m²/s]. */
    [[nodiscard]] virtual double inCell(CellId cell) const = 0;
    /** @brief True if solve() needs the stress on the walls. */
    [[nodiscard]] virtual bool hasWallFunctions() const { return false; }
    /** @brief Gives the friction on every face of a wall over the density [m²/s²]. */
    void setWallStress(std::vector<double> stress) { m_wallStress = std::move(stress); }

    /** @brief Energy k of the turbulence per cell [m²/s²]; null for a model without it. */
    [[nodiscard]] virtual const CellField<double>* energy() const { return nullptr; }
    /** @brief What the model solves for, and the eddy viscosity, per cell each. Empty for a model that
     *         cannot go on from them. */
    [[nodiscard]] virtual std::vector<std::vector<double>> unknowns() const { return {}; }
    /** @brief Goes on from unknowns(), on the mesh that initialize() got. */
    virtual void setUnknowns(const std::vector<std::vector<double>>&) {}
    /** @brief unknowns() at the begin of the last time step; empty in a steady run. */
    [[nodiscard]] virtual std::vector<std::vector<double>> earlierUnknowns() const { return {}; }
    /** @brief Takes earlierUnknowns() back, so that the next beginStep() is of second order. */
    virtual void setEarlierUnknowns(std::vector<std::vector<double>>) {}
    /** @brief Eddy viscosity at a face [m²/s]. 0 on walls, apart from wall functions. */
    [[nodiscard]] double atFace(int face) const;
    /** @brief Molecular viscosity of the fluid [m²/s]. */
    [[nodiscard]] double molecular() const { return m_nu; }
    /** @brief Distance from the cell centre to the nearest wall [m]. */
    [[nodiscard]] double wallDistance(CellId cell) const;
    /** @brief Relative change of the model variables in the last solve. */
    [[nodiscard]] double residual() const { return m_residual; }

protected:
    explicit TurbulenceModelIn(const Config& config);

    /// ∇·(u q) = ∇·(Γ ∇q) + source, for a quantity q that cannot fall below `lowest`.
    struct Transport
    {
        CellField<double>&       q;
        const CellField<Vector>& gradient;
        std::span<const double>  faceValue;  ///< q on walls and at inlets.
        std::span<const double>  diffusivity;  ///< Γ per cell [m²/s].
        double                   atWall;   ///< Γ on walls.
        double                   atInlet;  ///< Γ at inlets.
        std::span<const double>  source;   ///< Per volume, with the present q.
        std::span<const double>  damping;  ///< −∂source/∂q where positive [1/s].
        bool                     linearUpwind;
        double                   lowest{0.0};
        /// q in cells where it does not follow from the equation, else NaN. q must have it already.
        std::span<const double>  given{};
        /// In a time-accurate run ∂q/∂t = inertia q − earlier, with `earlier` per cell.
        double                   inertia{0.0};
        std::span<const double>  earlier{};
    };

    /** @brief 2 S:S of a cell [1/s²], with the strain around the axis if there is one. */
    [[nodiscard]] double strainSquared(int cell, const Tensor& gradient) const
    {
        const double hoop = m_hoop.empty() ? 0.0 : m_hoop[static_cast<std::size_t>(cell)];
        const double all  = 0.5 * (gradient + gradient.transpose()).squaredNorm() + 2.0 * hoop * hoop;
        if (m_density.empty())
            return all;
        // A gas that only expands or is compressed evenly makes no turbulence.
        const double divergence = gradient.trace() + hoop;
        return std::max(all - 2.0 / 3.0 * divergence * divergence, 0.0);
    }
    /** @brief Density of a cell over the reference; 1 without setDensity(). */
    [[nodiscard]] double density(int cell) const
    {
        return m_density.empty() ? 1.0 : m_density[static_cast<std::size_t>(cell)];
    }
    /** @brief Molecular viscosity in a cell [m²/s]. */
    [[nodiscard]] double molecularIn(int cell) const { return m_nu / density(cell); }

    /** @brief One relaxed solve, central diffusion. @return Relative change of q. */
    [[nodiscard]] double advance(const Transport& equation, std::span<const double> flux);

    double m_nu{0.01};
    double m_alpha{0.7};
    double m_inletEddy{0.0};  ///< Eddy viscosity at inlets [m²/s].
    double m_residual{1.0};
    /// Eddy viscosity on walls and at inlets, where it is not 0 and m_inletEddy.
    std::vector<double> m_faceEddy;

    const Mesh*                                m_mesh{nullptr};
    std::span<const FaceGeometryIn<Dim>>       m_geometry;
    std::vector<BoundaryType>                  m_faceType;
    std::vector<double>                        m_distance;
    std::vector<double>                        m_hoop;  ///< v/r per cell, or empty.
    std::vector<double>                        m_density;  ///< Per cell, relative, or empty.
    std::vector<double>                        m_wallStress;  ///< Per face, for wall functions.
    FaceSystem                                 m_system;
    std::vector<FaceSystem::Share<1>> m_shares;  ///< Used by advance(), kept to not allocate it each time.
    std::optional<LeastSquaresGradientIn<Dim>> m_gradientOf;  ///< Known at walls and inlets.
    /// From the cell on each side to the face, no further than its gradient can be trusted. Filled at
    /// the first use of linear upwind.
    std::vector<std::array<Vector, 2>> m_reach;
};

using TurbulenceModel = TurbulenceModelIn<2>;

/** @brief Adds what a model solves for to the state of a run. @param model May be null. */
template <int Dim>
void saveTurbulence(Checkpoint& checkpoint, const Config& config, const TurbulenceModelIn<Dim>* model);

/**
 * @brief Takes it back. The values of another model do not suit, so this one then starts anew, with a warning.
 * @param withOld Also those of the time step before.
 */
template <int Dim>
void resumeTurbulence(const Checkpoint& checkpoint, const Config& config, TurbulenceModelIn<Dim>* model, bool withOld);
