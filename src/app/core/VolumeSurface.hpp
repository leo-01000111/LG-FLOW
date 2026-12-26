#pragma once

#include "mesh/VolumeMesh.hpp"

#include <Eigen/Dense>

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief The outside of a 3D domain in triangles, by side, for drawing and for picking.
 */
class VolumeSurface
{
public:
    /** @brief How a side lies to the fluid. */
    enum class Kind
    {
        FLAT,   ///< In the sides of the box around the domain.
        SHELL,  ///< Curved around the fluid, such as the wall of a pipe.
        BODY    ///< The fluid flows around it.
    };

    /** @brief One side: a patch of the mesh. */
    struct Side
    {
        std::string                     name;
        Kind                            kind{Kind::FLAT};
        std::vector<std::array<int, 3>> triangles;  ///< Indices into points().
    };

    /** @brief A box from the origin, with the sides left, right, bottom, top, back and front. */
    [[nodiscard]] static VolumeSurface box(const Eigen::Vector3d& size);

    /** @brief The boundary of a mesh; points() are its nodes, in the same order. */
    explicit VolumeSurface(const VolumeMesh& mesh);

    /** @brief Adds a body inside the domain, with triangles that count within its own points. */
    void addBody(const std::string& name, const std::vector<Eigen::Vector3d>& points,
                 const std::vector<std::array<int, 3>>& triangles);

    [[nodiscard]] const std::vector<Eigen::Vector3d>& points() const;
    [[nodiscard]] const std::vector<Side>& sides() const;
    /** @brief The side with a name, or nullptr. */
    [[nodiscard]] const Side* find(const std::string& name) const;

    /** @brief Lower corner of the box around the domain [m]. */
    [[nodiscard]] const Eigen::Vector3d& low() const;
    /** @brief Lengths of the box around the domain [m]. */
    [[nodiscard]] Eigen::Vector3d size() const;
    /** @brief Lower and upper corner of the box around the bodies [m]; none without one. */
    [[nodiscard]] std::optional<std::pair<Eigen::Vector3d, Eigen::Vector3d>> bodyBox() const;
    /** @brief Longest side of the box around the bodies, or the height in y of the domain without
     *  one [m]. A mesh often has only half of a body, so its height would not do. */
    [[nodiscard]] double characteristicSize() const;

    /**
     * @brief Names of the sides a line of sight meets, each once.
     *
     * Bodies come first, because the sides of the domain are transparent on screen. Otherwise
     * the nearest is first.
     * @param from      Where the line starts [m].
     * @param direction Of any length above 0.
     */
    [[nodiscard]] std::vector<std::string> hits(const Eigen::Vector3d& from,
                                                const Eigen::Vector3d& direction) const;

private:
    VolumeSurface() = default;
    void measure();

    std::vector<Eigen::Vector3d> m_points;
    std::vector<Side>            m_sides;
    Eigen::Vector3d              m_low{Eigen::Vector3d::Zero()};
    Eigen::Vector3d              m_high{Eigen::Vector3d::Zero()};
};
