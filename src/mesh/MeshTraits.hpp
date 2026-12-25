#pragma once

#include "mesh/UnstructuredField.hpp"
#include "mesh/UnstructuredMesh.hpp"
#include "mesh/VolumeMesh.hpp"

#include <Eigen/Dense>
#include <type_traits>

/** @brief Types that go with the number of space dimensions, 2 or 3. */
template <int Dim>
struct MeshTraits
{
    static_assert(Dim == 2 || Dim == 3);
    using Mesh   = std::conditional_t<Dim == 2, UnstructuredMesh, VolumeMesh>;
    using Face   = std::conditional_t<Dim == 2, MeshFace, VolumeFace>;
    using Cell   = std::conditional_t<Dim == 2, MeshCell, VolumeCell>;
    using Vector = Eigen::Matrix<double, Dim, 1>;
    using Tensor = Eigen::Matrix<double, Dim, Dim>;
    template <typename T>
    using Field = UnstructuredField<T, Mesh>;
};
