#pragma once

#include "core/BoundaryCondition.hpp"
#include "mesh/UnstructuredField.hpp"
#include "mesh/UnstructuredMesh.hpp"
#include "solver/FaceGeometry.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

/** @brief Heat that enters the fluid through one wall. */
struct WallHeat
{
    std::string wall;        ///< Patch name.
    double      heat{0.0};   ///< Per metre of depth [W/m], positive into the fluid.
};

/**
 * @brief Temperature of the fluid and the buoyancy it causes.
 *
 * Solves ∂T/∂t + ∇·(u T) = a ∇²T with a = k/(ρ c_p), by finite volumes with the same schemes
 * as the momentum equation: upwind or linear upwind convection, over-relaxed non-orthogonal
 * diffusion, deferred correction. Viscous heating is neglected.
 *
 * Buoyancy follows the Boussinesq approximation: density differences matter only in the
 * weight of the fluid, which gives the acceleration −β (T − T₀) g. The pressure is then
 * relative to the hydrostatic pressure at T₀.
 *
 * Config keys: `heat.enabled`, `heat.conductivity` [W/(m K)], `heat.specific_heat`
 * [J/(kg K)], `heat.expansion` β [1/K], `heat.reference_temperature` T₀ [K] (also the initial
 * temperature), `heat.gravity_x` and `heat.gravity_y` [m/s²], `solver.alpha_t`, and per patch
 * `bc.<patch>.temperature` [K] or, on a wall, `bc.<patch>.heat_flux` [W/m²] into the fluid. A
 * wall with neither is insulated, and an inlet brings fluid at T₀ by default. Optionally
 * `bc.<patch>.thermal` (insulated, temperature or heat_flux) names the condition of a wall.
 *
 * Reference: Ferziger, Perić & Street (2020) sec. 1.7.5 and 10.
 */
class HeatTransfer
{
public:
    /** @brief True if the case has `heat.enabled = true`. */
    [[nodiscard]] static bool isEnabled(const Config& config);

    /**
     * @brief Reads the settings.
     * @param linearUpwind Second-order convection instead of plain upwind.
     * @throws std::invalid_argument on invalid values.
     */
    HeatTransfer(const Config& config, bool linearUpwind);

    /**
     * @brief Reads the conditions of the patches and sets T₀ everywhere.
     * @param mesh      Mesh; must outlive this object, as must @p geometry.
     * @param geometry  One entry per face.
     * @param faceTypes Flow condition of every boundary face.
     * @param steady    A steady run needs a given temperature somewhere.
     * @throws std::invalid_argument on contradicting or missing conditions.
     */
    void initialize(const UnstructuredMesh& mesh, std::span<const FaceGeometry> geometry,
                    std::span<const BoundaryType> faceTypes, bool steady);

    /** @brief Sets the temperature, for example as the initial state of a transient run. */
    void setTemperature(const UnstructuredField<double>& temperature);

    /**
     * @brief Solves the equation once with the given flow.
     * @param flux     Volume flux of every face, conserving mass [m²/s].
     * @param timeStep Step of a time-accurate run [s]; none in a steady run.
     */
    void solve(std::span<const double> flux, std::optional<double> timeStep);

    /** @brief Keeps the temperature as the last completed time step. */
    void storeOldState();

    /** @brief Buoyant acceleration in a cell [m/s²]. */
    [[nodiscard]] Eigen::Vector2d buoyancy(CellId cell) const;

    /** @brief Change of the last solve() relative to T − T₀. */
    [[nodiscard]] double residual() const;

    /** @brief Temperature [K]. */
    [[nodiscard]] const UnstructuredField<double>& temperature() const;

    /** @brief Temperature at a point of a cell, from the cell value and its gradient. */
    [[nodiscard]] double temperatureAt(CellId cell, const Eigen::Vector2d& point) const;

    /** @brief Heat through every WALL patch. */
    [[nodiscard]] std::vector<WallHeat> wallHeat() const;

private:
    /// Thermal condition of a boundary face.
    enum class Condition { FLUX, TEMPERATURE };

    /// a ∇T·S through a face, out of the owner's side.
    [[nodiscard]] double diffusiveFlux(int face) const;

    Config          m_config;
    bool            m_linearUpwind;
    double          m_rho{1.0};
    double          m_conductivity{0.01};
    double          m_diffusivity{0.01};  ///< a = k/(ρ c_p) [m²/s].
    double          m_expansion{0.0034};
    double          m_reference{293.15};
    double          m_alpha{1.0};
    Eigen::Vector2d m_gravity{0.0, -9.81};
    double          m_residual{1.0};

    const UnstructuredMesh*             m_mesh{nullptr};
    std::span<const FaceGeometry>       m_geometry;
    std::vector<BoundaryType>           m_faceType;
    std::vector<Condition>              m_condition;
    std::vector<double>                 m_faceTemperature;  ///< Where it is given.
    std::vector<double>                 m_faceFlux;         ///< Inwards, q/(ρ c_p) [K m/s].
    std::optional<LeastSquaresGradient> m_gradientOf;

    std::optional<UnstructuredField<double>>          m_temperature;
    std::optional<UnstructuredField<Eigen::Vector2d>> m_gradient;
    std::vector<UnstructuredField<double>>            m_old;  ///< Newest first, at most two.
};

/**
 * @brief Writes the wall heat as CSV: wall, heat_w_per_m.
 * @throws std::runtime_error if the file cannot be written.
 */
void writeWallHeat(const std::filesystem::path& path, std::span<const WallHeat> heat);
