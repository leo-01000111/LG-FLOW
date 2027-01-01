#pragma once

#include "core/FlowGrid.hpp"
#include "core/FrameStore.hpp"

#include <QString>

#include <array>
#include <functional>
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

/** @brief Name of the file that lists the frames of a run: frames.vtu.series, in 3D frames.vtk.series. */
[[nodiscard]] QString seriesFile(const FlowSnapshot& snapshot);

/**
 * @brief Writes every frame of a run as frame_00000.vtu and so on (.vtk in 3D), and seriesFile() with their times.
 *        ParaView opens the list as one animation.
 * @param folder Destination, created when missing.
 * @param frames At least one.
 * @param format output.vtk_format: "ascii" or "binary".
 * @param goOn   Called with the index of each frame before it is written; false ends the export.
 * @return False if it was ended. The list is not written then.
 * @throws std::exception when a file cannot be written or the format is unknown.
 */
[[nodiscard]] bool exportFrames(const QString& folder, const FrameStore& frames, const QString& format,
                                const std::function<bool(int)>& goOn);
