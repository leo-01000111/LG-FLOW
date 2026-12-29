#pragma once

#include "sketch/Sketch.hpp"

#include <Eigen/Dense>
#include <map>
#include <vector>

/**
 * @brief Moves the points of a sketch until its rules hold.
 *
 * The rules are equations in the coordinates of the points and the radii of circles. Newton steps
 * solve them. With more unknowns than equations each step is the shortest one that does, so what
 * need not move stays (minimum-norm Gauss-Newton; Nocedal & Wright, Numerical Optimization, 2nd
 * ed., section 11.1). Unknowns without influence on the equations are what is still free.
 * Lengths are relative to the size of the sketch.
 */
class SketchSolver
{
public:
    /** @brief Refers to the sketch, which has to outlive the solver. */
    explicit SketchSolver(Sketch& sketch);

    /** @brief Makes all rules hold. Returns false and moves nothing if they cannot. */
    [[nodiscard]] bool solve();

    /** @brief The same, with these unknowns as unwilling to move as possible. */
    [[nodiscard]] bool solveHolding(PointId point);
    [[nodiscard]] bool solveHolding(CurveId circle);
    /** @brief The same, with all but the ends and the centre of an arc unwilling to move. */
    [[nodiscard]] bool solveMoving(CurveId arc);

    /** @brief True if the rules hold as the sketch is. */
    [[nodiscard]] bool holds() const;

    /** @brief Number of independent equations. */
    [[nodiscard]] int rank() const;

    /** @brief Number of unknowns that no equation fixes. */
    [[nodiscard]] int freedom() const;

    /** @brief For every unknown, whether it can still change. */
    [[nodiscard]] std::vector<bool> free() const;

    /** @brief Index of the x coordinate of a point, -1 for the origin; y is the next one. */
    [[nodiscard]] int indexOf(PointId point) const;
    /** @brief Index of the radius of a circle. */
    [[nodiscard]] int indexOf(CurveId circle) const;

private:
    struct Equations;  ///< The goals of one solve: sizes and on which side things lie.

    [[nodiscard]] Equations       equations() const;
    [[nodiscard]] Eigen::VectorXd unknowns() const;
    void                          apply(const Eigen::VectorXd& x);
    [[nodiscard]] Eigen::VectorXd residual(const Eigen::VectorXd& x, const Equations& goal) const;
    [[nodiscard]] Eigen::MatrixXd slopes(const Eigen::VectorXd& x, const Equations& goal) const;
    [[nodiscard]] bool            newton(Eigen::VectorXd& x, const Equations& goal,
                                         const Eigen::VectorXd& ease) const;
    [[nodiscard]] bool            solve(const Eigen::VectorXd& ease);

    Sketch&                m_sketch;
    std::map<PointId, int> m_point;
    std::map<CurveId, int> m_circle;
    int                    m_size{0};
    double                 m_scale{1.0};  ///< Size of the sketch [m].
};
