#pragma once

#include "solver/TurbulenceModel.hpp"

/**
 * @brief Menter's k-ω SST model on an unstructured mesh, for steady flow.
 *
 *   ∇·(u k) = P − β* ω k + ∇·((ν + σ_k ν_t) ∇k)
 *   ∇·(u ω) = γ P/ν_t − β ω² + ∇·((ν + σ_ω ν_t) ∇ω) + 2 (1 − F1) σ_ω2/ω ∇k·∇ω
 *   ν_t     = a1 k / max(a1 ω, S F2),   P = min(ν_t S², 10 β* ω k)
 *
 * This is the 2003 version, with 2k/3 left in the pressure ("SST-2003m"). Finite volumes with
 * central diffusion and upwind convection. At inlets k = 1.5 (I U)² with the intensity
 * I = `turbulence.intensity`, and ω = k / (`turbulence.inlet_ratio` ν). On walls k = 0 and
 * ω = 60 ν / (β1 d²), with d the distance to the first cell centre.
 *
 * References: Menter, Kuntz and Langtry (2003), Turbulence, Heat and Mass Transfer 4, 625-632;
 * https://tmbwg.github.io/turbmodels/sst.html
 */
template <int Dim>
class KOmegaSstIn : public TurbulenceModelIn<Dim>
{
public:
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Tensor = typename MeshTraits<Dim>::Tensor;
    template <typename T>
    using CellField = typename MeshTraits<Dim>::template Field<T>;

    /** @throws std::invalid_argument for a bad `turbulence.*` value. */
    explicit KOmegaSstIn(const Config& config);

    void initialize(const Mesh& mesh, std::span<const FaceGeometryIn<Dim>> geometry,
                    std::span<const BoundaryType> faceTypes, double speed) override;
    void solve(std::span<const double> flux, const CellField<Tensor>& gradient) override;
    [[nodiscard]] double inCell(CellId cell) const override;
    [[nodiscard]] const CellField<double>* energy() const override { return m_k ? &*m_k : nullptr; }
    [[nodiscard]] std::vector<std::vector<double>> unknowns() const override;
    /** @throws std::invalid_argument if a value per cell is missing. */
    void setUnknowns(const std::vector<std::vector<double>>& values) override;
    void beginStep(double length) override;
    [[nodiscard]] std::vector<std::vector<double>> earlierUnknowns() const override { return m_before; }
    void setEarlierUnknowns(std::vector<std::vector<double>> values) override { m_before = std::move(values); }

private:
    /// omega on walls, which follows the viscosity next to them.
    void updateWalls();

    using TurbulenceModelIn<Dim>::m_nu;
    using TurbulenceModelIn<Dim>::m_inletEddy;
    using TurbulenceModelIn<Dim>::m_residual;
    using TurbulenceModelIn<Dim>::m_mesh;
    using TurbulenceModelIn<Dim>::m_faceType;
    using TurbulenceModelIn<Dim>::m_distance;
    using TurbulenceModelIn<Dim>::m_gradientOf;

    double m_ratio{3.0};       ///< Eddy viscosity over ν at inlets.
    double m_intensity{0.01};  ///< Turbulence intensity at inlets.
    double m_inletOmega{1.0};

    std::vector<double>                      m_faceK, m_faceOmega;  ///< On walls and at inlets.
    std::optional<CellField<double>> m_k, m_omega;
    std::vector<double>                      m_eddy;
    /// Of a time-accurate run: 1/s, and what the steps before give to the change of k and omega in time.
    double                                   m_inertia{0.0};
    std::vector<double>                      m_earlierK, m_earlierOmega;
    std::vector<std::vector<double>>         m_before;  ///< unknowns() at the begin of the last step.
};

using KOmegaSst = KOmegaSstIn<2>;
