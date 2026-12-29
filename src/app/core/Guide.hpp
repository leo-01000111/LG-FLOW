#pragma once

#include <QRectF>

/** @brief A circle or box that the picture shows while its settings are open. */
struct Guide
{
    QRectF box{};         ///< Around it [m].
    bool   round{false};  ///< A circle.

    [[nodiscard]] bool operator==(const Guide&) const = default;
};
