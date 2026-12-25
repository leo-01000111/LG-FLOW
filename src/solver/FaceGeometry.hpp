#pragma once

#include "mesh/MeshTraits.hpp"

#include <Eigen/Dense>
#include <vector>

/**
 * @brief Fixed geometry of one mesh face, shared by the equations of the unstructured solver.
 *
 * d runs from the owner to the neighbour, or to the face centre on a boundary. The diffusive
 * flux splits into a part along d and a rest from gradients (over-relaxed approach, Jasak
 * 1996, PhD thesis, sec. 3.3.1.3).
 */
template <int Dim>
struct FaceGeometryIn
{
    using Vector = typename MeshTraits<Dim>::Vector;
    Vector area{Vector::Zero()};     ///< S = n A.
    Vector d{Vector::Zero()};

using FaceGeometry = FaceGeometryIn<2>;
    double          diffusion{0.0};                    ///< |S|²/(S·d).
    Vector oblique{Vector::Zero()};  ///< S − diffusion d.
    double          weight{1.0};                       ///< Of the neighbour value.
    Vector skew{Vector::Zero()};     ///< Interpolation point → centre.
};

using FaceGeometry = FaceGeometryIn<2>;

/**
 * @brief Geometry of every face of a mesh.
 * @throws std::invalid_argument if a cell is inverted or badly skewed.
 */
[[nodiscard]] std::vector<FaceGeometry> faceGeometry(const UnstructuredMesh& mesh);
/** @brief The same for a 3D mesh. */
[[nodiscard]] std::vector<FaceGeometryIn<3>> faceGeometry(const VolumeMesh& mesh);
