#pragma once

#include "core/FlowGrid.hpp"

#include <QString>

#include <array>
#include <vector>

/**
 * @brief What to make of a steady run that used up its steps, and what to do next, for the user.
 *
 * Judges from the last steps whether the residual still falls, goes up and down or stands still. Also says so if the
 * mass that flows in and out differs by more than 1 %.
 *
 * @param residuals Of every step; the first of each three is looked at.
 * @param result    Fields at the end.
 * @param upwind    The convection scheme is first order.
 * @return Empty for a run in time or one too short to judge.
 */
[[nodiscard]] QString adviceForUnsettled(const std::vector<std::array<double, 3>>& residuals,
                                         const FlowSnapshot& result, bool upwind);
