#pragma once

#include "core/FlowGrid.hpp"
#include "solver/CompressibleSolver.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <QLineF>
#include <vector>

/**
 * @brief Puts results of the unstructured solver on a uniform grid for the flow view.
 *
 * Each grid point takes the linear profile of the mesh cell it lies in. Points inside the
 * shape get zero velocity and the pressure of the nearest fluid point, so that the colour
 * range only shows the fluid. The grid starts at the lower left corner of the mesh.
 */
class ShapeRaster
{
public:
    /** @brief Finds the cell of every grid point. @param solver Initialised solver. */
    ShapeRaster(const UnstructuredNavierStokesSolver& solver, double lx, double ly);

    /** @brief The same for a compressible flow. */
    ShapeRaster(const CompressibleSolver& solver, double lx, double ly);

    /** @brief Fills the size and the fields of a snapshot. */
    void fill(const UnstructuredNavierStokesSolver& solver, FlowSnapshot& snapshot) const;

    /** @brief The same for a compressible flow. The Mach number is 0 in the shape. */
    void fill(const CompressibleSolver& solver, FlowSnapshot& snapshot) const;

    /** @brief Lower left corner of the mesh. */
    [[nodiscard]] const Eigen::Vector2d& corner() const { return m_corner; }

    /** @brief The edges of the mesh, from its lower left corner. */
    [[nodiscard]] static std::vector<QLineF> edges(const UnstructuredMesh& mesh);

    /** @brief The wall faces of the mesh, from its lower left corner, with their friction. */
    [[nodiscard]] static std::vector<WallPiece>
    walls(const UnstructuredNavierStokesSolver& solver);
    [[nodiscard]] static std::vector<WallPiece> walls(const CompressibleSolver& solver);

private:
    ShapeRaster(const UnstructuredMesh& mesh, const UnstructuredMesh* solid, double lx, double ly);
    /// Centre of a grid point, in the coordinates of the mesh.
    [[nodiscard]] Eigen::Vector2d pointAt(std::size_t k) const;
    /// Cell of a mesh at each grid point, or -1 outside it.
    [[nodiscard]] std::vector<int> locate(const UnstructuredMesh& mesh) const;

    int              m_nx;
    int              m_ny;
    double           m_lx;
    double           m_ly;
    Eigen::Vector2d  m_corner;   ///< Lower left corner of the mesh.
    std::vector<int> m_cell;     ///< Mesh cell of each grid point, or -1 in the shape.
    std::vector<int> m_solidCell;  ///< Cell of the solid body, or -1; empty without one.
    std::vector<int> m_nearest;  ///< Grid point to take the pressure from.
};
