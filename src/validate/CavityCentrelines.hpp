#pragma once

#include "core/Field.hpp"

#include <Eigen/Dense>
#include <iosfwd>
#include <string>
#include <vector>

/** @brief One value on a centreline; coord is normalised by the cavity side. */
struct CentrelinePoint
{
    double coord{0.0};
    double value{0.0};
};

/**
 * @brief Velocity profiles through the middle of a lid-driven cavity.
 *
 * Both run from wall to wall in ascending coord, with the wall values as the
 * first and last points.
 */
struct CavityCentrelines
{
    std::vector<CentrelinePoint> u;  ///< u(x = L/2, y) [m/s]
    std::vector<CentrelinePoint> v;  ///< v(x, y = L/2) [m/s]
};

/** @brief One row of a Ghia et al. (1982) table. */
struct CavityReferencePoint
{
    std::string axis;        ///< "u" or "v"
    double      coord{0.0};  ///< Normalised coordinate in [0, 1]
    double      value{0.0};  ///< Reference velocity [m/s]
};

/** @brief Difference between a profile and the reference points of one axis. */
struct CentrelineError
{
    double l2{0.0};    ///< Root mean square
    double linf{0.0};  ///< Largest absolute value
    int    n{0};       ///< Number of reference points compared
};

/**
 * @brief Samples both centrelines of a cavity with a moving top wall.
 *
 * With an even number of cells the centreline lies on a face, so the two
 * nearest columns (or rows) are interpolated linearly.
 *
 * @param velocity Cell-centred velocity.
 * @param lidSpeed x-velocity of the top wall [m/s]; the other walls are at rest.
 * @return The two profiles.
 */
[[nodiscard]] CavityCentrelines sampleCavityCentrelines(const Field<Eigen::Vector2d>& velocity,
                                                        double lidSpeed);

/**
 * @brief Reads "axis,coord,value" rows; comments and the header are skipped.
 * @param in CSV text.
 * @return The rows in file order, empty if there are none.
 */
[[nodiscard]] std::vector<CavityReferencePoint> readCavityReference(std::istream& in);

/**
 * @brief Compares a profile with the reference points of one axis.
 *
 * The profile is interpolated linearly to each reference coordinate. Taking the
 * nearest cell instead adds an error of up to half a cell times the velocity
 * gradient, which exceeds the solver error in the layer under the lid.
 *
 * @param profile   Points in ascending coord, at least two.
 * @param reference Reference table.
 * @param axis      "u" or "v".
 * @return Error norms; n is 0 if the table has no point for the axis.
 */
[[nodiscard]] CentrelineError centrelineError(const std::vector<CentrelinePoint>&      profile,
                                              const std::vector<CavityReferencePoint>& reference,
                                              const std::string&                       axis);
