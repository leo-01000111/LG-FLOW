#pragma once

#include "core/BoundaryCondition.hpp"
#include "core/VolumeResult.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/WallForces.hpp"

#include <QLineF>
#include <QPointF>
#include <QRectF>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/** @brief Index of a side in BoundarySet. */
enum class Side
{
    LEFT   = 0,
    RIGHT  = 1,
    BOTTOM = 2,
    TOP    = 3
};

/** @brief Condition on one side; no type means the side has no bc.<side>.type key. */
struct SideCondition
{
    std::optional<BoundaryType> type;
    double                      u{0.0};
    double                      v{0.0};
    std::optional<double>       temperature{};  ///< [K], where it is given.
    double                      pressure{0.0};  ///< Of an outlet [Pa].
};

/** @brief Conditions on the four sides, indexed by Side. */
using BoundarySet = std::array<SideCondition, 4>;

class FlowGrid;

/** @brief A piece of a wall and the friction of the fluid on it. */
struct WallPiece
{
    QLineF  edge;      ///< [m], from the lower left corner of the domain.
    QPointF friction;  ///< Along the wall [Pa].
};

/** @brief Immutable copy of the solver state handed from the worker to the UI. */
struct FlowSnapshot
{
    int                 run{0};   ///< Identifies the run that produced it.
    int                 step{0};  ///< SIMPLE steps taken.
    std::optional<double> time;   ///< Since the start of a run in time [s]; empty for a steady one.
    int                 frameSteps{1};  ///< Snapshots come every so many steps of a run in time, apart from the last.
    double              velocityResidual{1.0};
    double              continuityResidual{1.0};
    int                 nx{0};
    int                 ny{0};
    double              lx{1.0};
    double              ly{1.0};
    BoundarySet         boundaries{};
    std::vector<double> u;  ///< Cell values, index i * ny + j.
    std::vector<double> v;
    std::vector<double> p;
    std::vector<double> t;  ///< Temperature [K]; empty without heat.
    std::vector<double> eddy;        ///< Eddy over molecular viscosity; empty in laminar flow.
    std::vector<double> energy;      ///< k of the turbulence [m²/s²]; empty without it.
    std::vector<double> mach;        ///< Mach number; empty for a constant density.
    std::vector<double> density;     ///< [kg/m³]; empty where it is constant.
    double              yPlus{0.0};  ///< Largest at the walls; 0 in laminar flow.
    /** @brief (velocity, continuity, pressure) residuals since the previous snapshot. */
    std::vector<std::array<double, 3>> newResiduals;
    std::vector<std::string>           warnings;  ///< Logged by the solver since then.
    double nu{0.0};  ///< Kinematic viscosity of the run.
    double speed{0.0};  ///< Of the Reynolds number: the largest on a boundary [m/s].
    double size{1.0};  ///< Length of the Reynolds number [m].
    long long meshCells{0};  ///< The solver's cells; the fields of a 2D run may be on another grid.
    /// Distance of the lower edge from the axis [m], in a flow around one. Forces and flow rates
    /// are then those all the way around.
    std::optional<double> axisDistance;
    std::vector<WallForce> forces;  ///< One entry per wall [N/m], around an axis [N].
    std::vector<WallPiece> walls;   ///< Every wall face of a 2D run.
    /** @brief What flows in through each open side [m²/s], where a pressure drives the flow. */
    std::vector<std::pair<std::string, double>> inflow;
    std::map<std::string, double> fanRise;  ///< Of the fans in `inflow` [Pa].
    bool massFlow{false};  ///< `inflow` is a mass, in kg/s, and per metre of depth without an axis.
    std::optional<double>  torque;  ///< Of the fluid on the rotor per metre of depth [N].
    std::vector<WallHeat>  heat;    ///< One entry per wall [W/m], in 3D [W]; empty without heat.
    bool   solid{false};            ///< The temperature is also known inside the shape.
    double rayleigh{0.0};           ///< Of the run; 0 without heat.
    /** @brief Prepared on the solver thread so that the window does not have to. */
    std::shared_ptr<const FlowGrid> grid;
    std::vector<QLineF>             streamlines;  ///< Physical coordinates.
    /** @brief Edges of a mesh around a shape; null for the structured mesh. */
    std::shared_ptr<const std::vector<QLineF>> meshEdges;
    /** @brief The fields of a 3D run, which leaves the 2D ones empty. */
    std::shared_ptr<const VolumeResult> volume;

    /** @brief Number of cells. */
    [[nodiscard]] long long cells() const
    {
        return volume ? static_cast<long long>(volume->pressure.size())
                      : static_cast<long long>(nx) * ny;
    }
};

/** @brief Quantity shown in the flow view. */
enum class FieldKind
{
    SPEED,
    U,
    V,
    W,  ///< Velocity in z; only in 3D.
    PRESSURE,
    VORTICITY,  ///< dv/dx - du/dy [1/s].
    TEMPERATURE,  ///< [K], 0 everywhere without heat.
    EDDY_VISCOSITY,  ///< Over that of the fluid; 0 everywhere in laminar flow.
    TURBULENT_ENERGY,  ///< k [m²/s²]; only in 2D, 0 everywhere for a model without it.
    MACH,     ///< 0 everywhere for a constant density.
    DENSITY   ///< [kg/m³]; the same.
};

/**
 * @brief Cell-centred data extended to the domain edges, for drawing and probing.
 *
 * Nodes sit at the cell centres plus one row on every edge. Edge values come from
 * the boundary conditions (prescribed velocity, p = 0 at outlets) and otherwise
 * repeat the adjacent cell. Sampling is bilinear between nodes. Vorticity is
 * the central difference of the node velocities, one-sided on the edges.
 */
class FlowGrid
{
public:
    /** @brief Builds the node values. @param snapshot Cell data and boundary conditions. */
    explicit FlowGrid(const FlowSnapshot& snapshot);

    /**
     * @brief The velocity times the distance from an axis along x, whose stream function is that of
     *        Stokes for a flow around the axis.
     * @param start Distance of the lower edge from the axis [m].
     */
    [[nodiscard]] FlowGrid timesRadius(double start) const;

    /** @brief The velocity times the density, for the streamlines of a gas. */
    [[nodiscard]] FlowGrid timesDensity() const;

    /**
     * @brief Value at a physical point, clamped to the domain.
     * @param field Quantity.
     * @param x     [m], 0 at the left edge.
     * @param y     [m], 0 at the bottom edge.
     * @return Interpolated value.
     */
    [[nodiscard]] double sample(FieldKind field, double x, double y) const;

    /**
     * @brief Samples pixel centres of a picture of the whole domain.
     * @param field  Quantity.
     * @param width  Columns. @param height Rows, the first at the top.
     * @return width * height values, row by row.
     */
    [[nodiscard]] std::vector<double> raster(FieldKind field, int width, int height) const;

    /** @brief The same for a part of the domain. @param part Its lower left corner and size [m]. */
    [[nodiscard]] std::vector<double> raster(FieldKind field, int width, int height,
                                             const QRectF& part) const;

    /** @brief Smallest and largest node value. @param field Quantity. */
    [[nodiscard]] std::pair<double, double> range(FieldKind field) const;

    /**
     * @brief u on a vertical face, as the average of the adjacent cells.
     * @param i Face column, 0 to nx. @param j Cell row, 0 to ny-1.
     */
    [[nodiscard]] double faceU(int i, int j) const;

    /**
     * @brief v on a horizontal face, as the average of the adjacent cells.
     * @param i Cell column, 0 to nx-1. @param j Face row, 0 to ny.
     */
    [[nodiscard]] double faceV(int i, int j) const;

    /** @brief The walls and the friction on them. */
    [[nodiscard]] const std::vector<WallPiece>& walls() const;

    /** @brief Domain width [m]. */
    [[nodiscard]] double lx() const;
    /** @brief Domain height [m]. */
    [[nodiscard]] double ly() const;
    /** @brief Cells in x. */
    [[nodiscard]] int nx() const;
    /** @brief Cells in y. */
    [[nodiscard]] int ny() const;

private:
    [[nodiscard]] std::size_t node(int i, int j) const;
    [[nodiscard]] double interpolate(const std::vector<double>& values, double x, double y) const;
    /** @brief Node array of a field other than SPEED. */
    [[nodiscard]] const std::vector<double>& values(FieldKind field) const;
    void differentiate();

    int                 m_nx;
    int                 m_ny;
    double              m_lx;
    double              m_ly;
    std::vector<double> m_xs;
    std::vector<double> m_ys;
    std::vector<double> m_u;
    std::vector<double> m_v;
    std::vector<double> m_p;
    std::vector<double> m_w;  ///< Vorticity.
    std::vector<double> m_t;  ///< Temperature.
    std::vector<double> m_e;  ///< Eddy viscosity ratio.
    std::vector<double> m_k;  ///< Energy of the turbulence.
    std::vector<double> m_mach;
    std::vector<double> m_density;
    std::vector<WallPiece> m_walls;
};

/** @brief Values at the ends of the colour bar for a 2D result, if none are set by hand. */
[[nodiscard]] std::pair<double, double> colourRange(const FlowGrid& grid, FieldKind field);

/** @brief The same for a 2D or 3D result. */
[[nodiscard]] std::pair<double, double> colourRange(const FlowSnapshot& snapshot, FieldKind field);

/**
 * @brief Friction on the sides that are walls, for a run on uniform cells.
 * @param s Its fields and boundary conditions. @param viscosity Dynamic viscosity [Pa s].
 */
[[nodiscard]] std::vector<WallPiece> wallPieces(const FlowSnapshot& s, double viscosity);

/**
 * @brief Stream function of cell-centred velocity, for drawing streamlines.
 *
 * u = d(psi)/dy, v = -d(psi)/dx at the cell corners. The boundary values are the
 * integrated boundary fluxes; inside, psi fits the face velocities in the least
 * squares sense (a Poisson problem). Averaged cell velocities are not exactly
 * divergence-free, so integrating along one direction would leave kinks. The
 * factorisation is kept while the mesh stays the same.
 */
class StreamFunction
{
public:
    StreamFunction();
    ~StreamFunction();
    StreamFunction(const StreamFunction&) = delete;
    StreamFunction& operator=(const StreamFunction&) = delete;

    /**
     * @brief Solves for the current velocity.
     * @param grid Velocity field.
     * @return (nx+1)(ny+1) node values, index i*(ny+1)+j, psi = 0 at the bottom left.
     */
    [[nodiscard]] std::vector<double> solve(const FlowGrid& grid);

private:
    struct Factor;
    std::unique_ptr<Factor> m_factor;
};

/**
 * @brief Contour of a node field on a uniform grid (marching squares).
 * @param nodes (nx+1)(ny+1) values, index i*(ny+1)+j.
 * @param nx    Cells in x.
 * @param ny    Cells in y.
 * @param lx    Domain width [m].
 * @param ly    Domain height [m].
 * @param level Contour value.
 * @return Segments in physical coordinates.
 */
[[nodiscard]] std::vector<QLineF> contourLines(const std::vector<double>& nodes, int nx, int ny,
                                               double lx, double ly, double level);

/**
 * @brief Stream function values to draw.
 * @param psi         Node values of the stream function.
 * @param throughFlow True with inlets or outlets: evenly spaced levels. False for
 *                    closed flows: levels crowd the vortex cores and walls, and
 *                    weak counter-rotating eddies get their own levels.
 */
[[nodiscard]] std::vector<double> streamLevels(const std::vector<double>& psi, bool throughFlow);

/**
 * @brief Streamlines of a velocity field as line segments in physical coordinates.
 * @param stream Solver that keeps its factorisation between calls.
 * @param grid   Velocity field. @param boundaries Decide the spacing of the levels.
 */
[[nodiscard]] std::vector<QLineF> streamlines(StreamFunction& stream, const FlowGrid& grid,
                                              const BoundarySet& boundaries);

/** @brief Maps between physical coordinates (y up) and widget pixels at true aspect ratio. */
class ViewTransform
{
public:
    /**
     * @brief Fits an lx by ly domain, centred, into an area.
     * @param area Available pixels.
     * @param lx   Domain width [m], positive.
     * @param ly   Domain height [m], positive.
     */
    ViewTransform(const QRectF& area, double lx, double ly);

    /** @brief Pixel rectangle covered by the domain. */
    [[nodiscard]] QRectF rect() const;

    /** @brief Pixel of a physical point. */
    [[nodiscard]] QPointF toPixel(const QPointF& physical) const;

    /** @brief Physical point of a pixel. */
    [[nodiscard]] QPointF toPhysical(const QPointF& pixel) const;

private:
    QRectF m_rect;
    double m_scale;  ///< Pixels per metre, the same in x and y.
    double m_ly;
};
