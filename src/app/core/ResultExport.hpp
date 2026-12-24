#pragma once

#include "core/FlowGrid.hpp"

#include <QString>

#include <array>
#include <vector>

/**
 * @brief Writes a result as lgflow does: result.vtu, history.csv and forces.csv.
 *
 * history.csv holds one row a step with the columns of lgflow:
 * iter,vel_residual,cont_residual,pressure_residual.
 *
 * @param folder    Destination, created when missing.
 * @param snapshot  Fields to write.
 * @param residuals (velocity, continuity, pressure) of every step, from the first.
 * @param format    output.vtk_format: "ascii" or "binary".
 * @throws std::exception when a file cannot be written or the format is unknown.
 */
void exportResults(const QString& folder, const FlowSnapshot& snapshot,
                   const std::vector<std::array<double, 3>>& residuals, const QString& format);
