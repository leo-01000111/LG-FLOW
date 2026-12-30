#pragma once

#include "solver/TurbulenceModel.hpp"

/**
 * @brief The standard k-ε model on an unstructured mesh, for steady flow.
 *
 *   ∇·(u k) = P − ε + ∇·((ν + ν_t/σ_k) ∇k)
 *   ∇·(u ε) = (C1 P − C2 ε) ε/k + ∇·((ν + ν_t/σ_ε) ∇ε)
 *   ν_t     = Cμ k²/ε,   P = min(ν_t S², 10 ε)
 *
 * The model does not hold next to walls. `turbulence.wall_treatment` chooses what does:
 * - `wall_functions`: the first cell lies in the logarithmic layer, y+ from 30 to 300. The
 *   stress on the wall, P and ε in that cell follow from the law of the wall (Launder and
 *   Spalding).
 * - `two_layer`: the cells reach down to y+ of about 1. Where y √k/ν < 200, ε and ν_t come from
 *   k and the distance to the wall (Wolfshtein's lengths), and ν_t changes over smoothly.
 *
 * Finite volumes with central diffusion and upwind convection. At inlets k = 1.5 (I U)² with
 * I = `turbulence.intensity`. ε follows from `turbulence.hydraulic_diameter` D as
 * Cμ^(3/4) k^(3/2) / (0.07 D), or without it from the eddy viscosity `turbulence.inlet_ratio` ν.
 *
 * References: Launder and Spalding (1974), Comput. Methods Appl. Mech. Eng. 3, 269-289;
 * Wolfshtein (1969), Int. J. Heat Mass Transfer 12, 301-318; Chen and Patel (1988), AIAA J. 26,
 * 641-648 (constants of the layer at the wall); Jongen (1992), PhD thesis, EPFL (the change-over).
 */
template <int Dim>
class KEpsilonIn : public TurbulenceModelIn<Dim>
{
public:
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Tensor = typename MeshTraits<Dim>::Tensor;
    template <typename T>
    using CellField = typename MeshTraits<Dim>::template Field<T>;

    /** @throws std::invalid_argument for a bad `turbulence.*` value. */
    explicit KEpsilonIn(const Config& config);

    void setInlet(std::vector<double> k, std::vector<double> epsilon) override;
    void initialize(const Mesh& mesh, std::span<const FaceGeometryIn<Dim>> geometry,
                    std::span<const BoundaryType> faceTypes, double speed) override;
    void solve(std::span<const double> flux, const CellField<Tensor>& gradient) override;
    [[nodiscard]] double inCell(CellId cell) const override;
    [[nodiscard]] std::vector<std::vector<double>> unknowns() const override;
    /** @throws std::invalid_argument if a value per cell is missing. */
    void setUnknowns(const std::vector<std::vector<double>>& values) override;
    [[nodiscard]] bool hasWallFunctions() const override { return m_wallFunctions; }
    [[nodiscard]] const CellField<double>* energy() const override { return m_k ? &*m_k : nullptr; }

    /**
     * @brief Speed of a cell along a wall over the friction speed Cμ^(1/4) √k, for a distance
     *        y* = Cμ^(1/4) √k y/ν from it: the law of the wall.
     */
    [[nodiscard]] static double wallSpeed(double distance);

private:
    using TurbulenceModelIn<Dim>::m_nu;
    using TurbulenceModelIn<Dim>::m_inletEddy;
    using TurbulenceModelIn<Dim>::m_residual;
    using TurbulenceModelIn<Dim>::m_mesh;
    using TurbulenceModelIn<Dim>::m_geometry;
    using TurbulenceModelIn<Dim>::m_faceType;
    using TurbulenceModelIn<Dim>::m_distance;
    using TurbulenceModelIn<Dim>::m_gradientOf;
    using TurbulenceModelIn<Dim>::m_faceEddy;
    using TurbulenceModelIn<Dim>::m_wallStress;

    /** @brief The eddy viscosity in cells and on walls, from k and ε as they are now. */
    void updateEddy();

    bool   m_wallFunctions{true};
    double m_ratio{3.0};        ///< Eddy viscosity over ν at inlets.
    double m_intensity{0.01};   ///< Turbulence intensity at inlets.
    double m_diameter{0.0};     ///< Hydraulic diameter of the inlet [m]; 0 if not given.
    double m_smallestK{0.0}, m_smallestEpsilon{0.0};

    std::vector<double>              m_inletK, m_inletEpsilon;  ///< Per face or NaN; may be empty.
    std::vector<double>              m_faceK, m_faceEpsilon;  ///< On walls and at inlets.
    std::optional<CellField<double>> m_k, m_epsilon;
    std::vector<double>              m_eddy;
    std::vector<char>                m_inLayer;  ///< Cells whose ε follows from the wall distance.
};

using KEpsilon = KEpsilonIn<2>;
