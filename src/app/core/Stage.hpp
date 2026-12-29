#pragma once

#include <QString>

#include <array>

struct SettingObject;

/** @brief The four parts of the work on a case, in order. Each has its own settings and view. */
enum class Stage
{
    GEOMETRY,
    PHYSICS,
    SOLVE,
    RESULTS
};

/** @brief All stages in order. */
inline constexpr std::array<Stage, 4> STAGES{Stage::GEOMETRY, Stage::PHYSICS, Stage::SOLVE,
                                             Stage::RESULTS};

/** @brief Position of a stage, from 0. */
[[nodiscard]] constexpr std::size_t indexOf(Stage stage)
{
    return static_cast<std::size_t>(stage);
}

/** @brief Name of a stage as shown. */
[[nodiscard]] QString stageName(Stage stage);

/** @brief The stage in which an object is set. */
[[nodiscard]] Stage stageOf(const SettingObject& object);
