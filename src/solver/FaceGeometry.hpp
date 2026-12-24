#pragma once

#include "mesh/UnstructuredMesh.hpp"

#include <Eigen/Dense>
#include <vector>

/**
 * @brief Fixed geometry of one mesh face, shared by the equations of the unstructured solver.
 *
 * d runs from the owner to the neighbour, or to the face centre on a boundary. The diffusive
 * flux splits into a part along d and a rest from gradients (over-relaxed approach, Jasak
 * 1996, PhD thesis, sec. 3.3.1.3).
 */
struct FaceGeometry
{
    Eigen::Vector2d area{Eigen::Vector2d::Zero()};     ///< S = n A.
    Eigen::Vector2d d{Eigen::Vector2d::Zero()};
    double          diffusion{0.0};                    ///< |S|²/(S·d).
    Eigen::Vector2d oblique{Eigen::Vector2d::Zero()};  ///< S − diffusion d.
    double          weight{1.0};                       ///< Of the neighbour value.
    Eigen::Vector2d skew{Eigen::Vector2d::Zero()};     ///< Interpolation point → centre.
};

/**
 * @brief Geometry of every face of a mesh.
 * @throws std::invalid_argument if a cell is inverted or badly skewed.
 */
[[nodiscard]] std::vector<FaceGeometry> faceGeometry(const UnstructuredMesh& mesh);
