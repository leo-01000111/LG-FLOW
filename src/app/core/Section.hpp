#pragma once

#include "core/FlowGrid.hpp"

#include <QString>

#include <optional>
#include <vector>

/** @brief Direction of the section line. */
enum class SectionAxis
{
    VERTICAL,    ///< Line at constant x, profile over y.
    HORIZONTAL   ///< Line at constant y, profile over x.
};

/** @brief Quantity plotted along the line. */
enum class SectionQuantity
{
    VELOCITY,  ///< Component across the line: u on a vertical one, v on a horizontal one.
    SPEED,
    PRESSURE,
    TEMPERATURE
};

/** @brief Where the section lies and what it shows. View state, never part of a case file. */
struct SectionSpec
{
    SectionAxis     axis{SectionAxis::VERTICAL};
    double          position{0.5};  ///< x of a vertical line, y of a horizontal one [m].
    SectionQuantity quantity{SectionQuantity::VELOCITY};
    bool            reference{true};  ///< Show reference data when it applies.
};

/** @brief One point of a profile: distance along the line and value there. */
struct ProfilePoint
{
    double s{0.0};
    double value{0.0};
};

/** @brief The case facts that decide whether reference data apply. */
struct ReferenceCase
{
    BoundarySet boundaries{};
    double      lx{1.0};
    double      ly{1.0};
    int         ny{1};
    double      nu{0.0};
    bool        shape{false};  ///< Something is in the flow, so no known solution applies.
};

/** @brief Known solution on the current section. */
struct Reference
{
    QString                   name;      ///< "Ghia 1982" or "Poiseuille".
    bool                      markers;   ///< True for measured points, false for a formula.
    std::vector<ProfilePoint> points;    ///< Where the difference is taken.
};

/** @brief Field sampled by a section. @param spec Section. */
[[nodiscard]] FieldKind sectionField(const SectionSpec& spec);

/** @brief Length of the section line. */
[[nodiscard]] double sectionLength(const SectionSpec& spec, double lx, double ly);

/** @brief Value of the plotted quantity at distance s along the line. */
[[nodiscard]] double sectionValue(const FlowGrid& grid, const SectionSpec& spec, double s);

/** @brief Profile at the grid nodes of the line, wall values included. */
[[nodiscard]] std::vector<ProfilePoint> sampleSection(const FlowGrid& grid,
                                                      const SectionSpec& spec);

/**
 * @brief Reference data for this case and section, if any apply.
 *
 * Ghia et al. (1982): square cavity driven by the top wall alone at Re 100 or
 * 1000, section on the centreline. Plane Poiseuille flow: inlet on the left,
 * outlet on the right, walls at rest above and below, vertical section.
 */
[[nodiscard]] std::optional<Reference> referenceFor(const ReferenceCase& facts,
                                                    const SectionSpec& spec);

/** @brief Root-mean-square difference from the reference at its points. */
[[nodiscard]] double rmsDifference(const FlowGrid& grid, const SectionSpec& spec,
                                   const Reference& reference);

/**
 * @brief Difference of a whole run from reference data, for the list of runs.
 *
 * The cavity gives u and v on the centrelines, a channel u at three quarters of
 * its length. Empty when no reference applies.
 */
[[nodiscard]] QString referenceSummary(const FlowGrid& grid, const ReferenceCase& facts);
