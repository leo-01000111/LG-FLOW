#pragma once

#include "core/FlowGrid.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <QLineF>
#include <vector>

/**
 * @brief Puts results of the unstructured solver on a uniform grid for the flow view.
 *
 * Each grid point takes the linear profile of the mesh cell it lies in. Points inside the
 * shape get zero velocity and the pressure of the nearest fluid point, so that the colour
 * range only shows the fluid.
 */
class ShapeRaster
{
public:
    /** @brief Finds the cell of every grid point. @param solver Initialised solver. */
    ShapeRaster(const UnstructuredNavierStokesSolver& solver, double lx, double ly);

    /** @brief Fills the size and the fields of a snapshot. */
    void fill(const UnstructuredNavierStokesSolver& solver, FlowSnapshot& snapshot) const;

    /** @brief The edges of the mesh in physical coordinates. */
    [[nodiscard]] static std::vector<QLineF> edges(const UnstructuredMesh& mesh);

private:
    int              m_nx;
    int              m_ny;
    double           m_lx;
    double           m_ly;
    std::vector<int> m_cell;     ///< Mesh cell of each grid point, or -1 in the shape.
    std::vector<int> m_nearest;  ///< Grid point to take the pressure from.
};
