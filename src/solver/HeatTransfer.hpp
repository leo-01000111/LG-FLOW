#pragma once

#include "core/BoundaryCondition.hpp"
#include "io/Checkpoint.hpp"
#include "mesh/MeshTraits.hpp"
#include "solver/FaceGeometry.hpp"
#include "solver/FaceSystem.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

/** @brief Heat that enters the fluid through one wall. */
struct WallHeat
{
    std::string wall;        ///< Patch name.
    double      heat{0.0};   ///< Positive into the fluid: [W] in 3D, [W/m] of depth in 2D.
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
 * temperature), `heat.gravity_x`, `heat.gravity_y` and in 3D `heat.gravity_z` [m/s²], `solver.alpha_t`, and per patch
 * `bc.<patch>.temperature` [K] or, on a wall, `bc.<patch>.heat_flux` [W/m²] into the fluid. A
 * wall with neither is insulated, and an inlet brings fluid at T₀ by default. Optionally
 * `bc.<patch>.thermal` (insulated, temperature, heat_flux or solid) names the condition of a
 * wall.
 *
 * With `bc.shape.thermal = solid` the shape is a body that conducts heat, on a mesh of its own
 * whose boundary faces match those of the fluid. Both sides share the temperature of these
 * faces, which follows from equal heat flux, and are solved in one matrix. Its keys are
 * `solid.conductivity` [W/(m K)], `solid.density` [kg/m³], `solid.specific_heat` [J/(kg K)]
 * and `solid.heat_source` [W/m³]. The solver has such a body in 2D only.
 *
 * Reference: Ferziger, Perić & Street (2020) sec. 1.7.5 and 10.
 */
template <int Dim>
class HeatTransferIn
{
public:
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Face   = typename MeshTraits<Dim>::Face;
    using Vector = typename MeshTraits<Dim>::Vector;
    template <typename T>
    using CellField = typename MeshTraits<Dim>::template Field<T>;

    /** @brief True if the case has `heat.enabled = true`. */
    [[nodiscard]] static bool isEnabled(const Config& config);

    /**
     * @brief Reads the settings.
     * @param linearUpwind Second-order convection instead of plain upwind.
     * @throws std::invalid_argument on invalid values.
     */
    HeatTransferIn(const Config& config, bool linearUpwind);

    /**
     * @brief Reads the conditions of the patches and sets T₀ everywhere.
     * @param mesh      Mesh; must outlive this object, as must @p geometry.
     * @param geometry  One entry per face.
     * @param faceTypes Flow condition of every boundary face.
     * @param steady    A steady run needs a given temperature somewhere.
     * @param solid     Mesh of the solid body; needed if a patch is `solid`. Copied.
     * @throws std::invalid_argument on contradicting or missing conditions.
     */
    void initialize(const Mesh& mesh, std::span<const FaceGeometryIn<Dim>> geometry,
                    std::span<const BoundaryType> faceTypes, bool steady,
                    const Mesh* solid = nullptr);

    /** @brief True if `bc.shape.thermal = solid`, so that the shape needs a mesh inside. */
    [[nodiscard]] static bool hasSolid(const Config& config);

    /** @brief Sets the temperature, for example as the initial state of a transient run. */
    void setTemperature(const CellField<double>& temperature);

    /**
     * @brief Solves the equation once with the given flow.
     * @param flux     Volume flux of every face, conserving mass [m²/s].
     * @param timeStep Step of a time-accurate run [s]; none in a steady run.
     */
    void solve(std::span<const double> flux, std::optional<double> timeStep);

    /** @brief Keeps the temperature as the last completed time step. */
    void storeOldState();

    /** @brief Adds the temperatures to the state of a run. */
    void save(Checkpoint& checkpoint) const;
    /** @brief Takes them back. @param withOld Also those of the time steps before.
     *  @throws std::runtime_error if they do not suit the mesh. */
    void resume(const Checkpoint& checkpoint, bool withOld);

    /** @brief Buoyant acceleration in a cell [m/s²]. */
    [[nodiscard]] Vector buoyancy(CellId cell) const;

    /** @brief Change of the last solve() relative to T − T₀. */
    [[nodiscard]] double residual() const;

    /** @brief Temperature [K]. */
    [[nodiscard]] const CellField<double>& temperature() const;

    /** @brief Temperature at a point of a cell, from the cell value and its gradient. */
    [[nodiscard]] double temperatureAt(CellId cell, const Vector& point) const;

    /** @brief Gradient of the temperature in a cell [K/m]. */
    [[nodiscard]] const Vector& gradient(CellId cell) const;

    /** @brief Mesh of the solid body; null without one. */
    [[nodiscard]] const Mesh* solidMesh() const;

    /** @brief Temperature of the solid body [K]. @throws std::logic_error without one. */
    [[nodiscard]] const CellField<double>& solidTemperature() const;

    /** @brief Temperature at a point of a cell of the solid body. */
    [[nodiscard]] double solidTemperatureAt(CellId cell, const Vector& point) const;

    /** @brief Heat through every WALL patch of the fluid. */
    [[nodiscard]] std::vector<WallHeat> wallHeat() const;

private:
    /// Thermal condition of a boundary face. A shared face touches the other region.
    enum class Condition { FLUX, TEMPERATURE, SHARED };

    /// The fluid, or the solid body.
    struct Region
    {
        const Mesh*       mesh{nullptr};
        std::span<const FaceGeometryIn<Dim>> geometry;
        double conductivity{0.0};  ///< [W/(m K)].
        double capacity{0.0};      ///< ρ c_p [J/(m³ K)].
        double source{0.0};        ///< [W/m³].
        int    offset{0};          ///< Row of its first cell in the matrix.

        std::vector<Condition> condition;
        std::vector<double>    faceTemperature;  ///< Where it is given or shared [K].
        std::vector<double>    faceFlux;         ///< Inwards [W/m²].
        std::optional<LeastSquaresGradientIn<Dim>>               gradientOf;
        std::optional<CellField<double>>          temperature;
        std::optional<CellField<Vector>> gradient;
        std::vector<CellField<double>>            old;  ///< Newest first, at most two.
    };

    /// Reads the patches of one region. Returns whether a temperature is given somewhere.
    bool readPatches(Region& region, std::span<const BoundaryType> faceTypes);
    void pairFaces();
    /// Gives the shared faces the temperature at which both sides conduct the same heat.
    void updateSharedFaces();
    /// k ∇T·S through a face [W/m], positive into the owner.
    [[nodiscard]] static double diffusiveFlux(const Region& region, int face);

    Config          m_config;
    bool            m_linearUpwind;
    double          m_rho{1.0};
    double          m_expansion{0.0034};
    double          m_reference{293.15};
    double          m_alpha{1.0};
    Vector          m_gravity{Vector::Zero()};
    double          m_residual{1.0};

    Region                           m_fluid;
    Region                           m_solidSettings;  ///< Only the material.
    std::optional<Region>            m_solid;
    std::optional<Mesh>  m_solidMesh;
    std::vector<FaceGeometryIn<Dim>>        m_solidGeometry;
    std::vector<std::pair<int, int>> m_shared;  ///< Fluid face and solid face.
    std::vector<BoundaryType>        m_faceType;
    FaceSystem                       m_system;  ///< Fluid, solid and what links them.
};

using HeatTransfer = HeatTransferIn<2>;

/**
 * @brief Writes the wall heat as CSV: wall and heat_w_per_m, or heat_w in 3D.
 * @param dimensions 2 or 3; only changes the heading.
 * @throws std::runtime_error if the file cannot be written.
 */
void writeWallHeat(const std::filesystem::path& path, std::span<const WallHeat> heat,
                   int dimensions = 2);
