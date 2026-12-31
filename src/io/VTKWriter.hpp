#pragma once

#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "mesh/UnstructuredField.hpp"
#include "mesh/UnstructuredMesh.hpp"
#include "mesh/VolumeMesh.hpp"

#include <Eigen/Dense>
#include <map>
#include <string>
#include <string_view>

/** @brief Encoding of the data arrays in structured-mesh .vtu files. */
enum class VtkFormat
{
    ASCII,   ///< Text, 9 significant digits
    BINARY   ///< Inline base64 of the raw values, full precision
};

/**
 * @brief Writes simulation fields to VTK UnstructuredGrid (.vtu) format.
 *
 * Structured meshes are written as XML .vtu (ASCII or binary), unstructured
 * meshes as ASCII legacy .vtk. Both open in ParaView without additional libraries. Each call to write() produces one time-step snapshot.
 *
 * Field data is written as CELL_DATA arrays (cell-centred FVM convention).
 *
 * Reference: VTK File Formats — https://vtk.org/wp-content/uploads/2015/04/file-formats.pdf
 */
class VTKWriter
{
public:
    VTKWriter() = default;

    /**
     * @brief Creates a writer with the given structured-mesh encoding.
     * @param format Encoding used by the structured write().
     */
    explicit VTKWriter(VtkFormat format) : m_format(format) {}

    /**
     * @brief Parses the value of the config key output.vtk_format.
     * @param name "ascii" or "binary", in any letter case.
     * @return The matching format.
     * @throws std::invalid_argument for any other value.
     */
    [[nodiscard]] static VtkFormat parseFormat(std::string_view name);

    /**
     * @brief Writes pressure and velocity fields to a .vtu file (structured mesh).
     *
     * Output fields:
     *   - "pressure"  — scalar, one value per cell [Pa]
     *   - "velocity"  — 3-component vector (Vx, Vy, 0) per cell [m/s]
     *
     * @param filename      Path to the output .vtu file (created or overwritten).
     * @param mesh          Mesh defining cell geometry.
     * @param pressureField Scalar pressure field.
     * @param velocityField Vector velocity field.
     * @param temperatureField Optional temperature [K], written as "temperature".
     * @param more          Other fields, by the name to write.
     * @throws std::runtime_error if the file cannot be created.
     */
    void write(const std::string&            filename,
               const Mesh&                   mesh,
               const Field<double>&          pressureField,
               const Field<Eigen::Vector2d>& velocityField,
               const Field<double>*          temperatureField = nullptr,
               const std::map<std::string, Field<double>>& more = {});

    /**
     * @brief Writes pressure and velocity fields to a .vtk file (unstructured mesh).
     *
     * Uses ASCII legacy VTK DATASET UNSTRUCTURED_GRID format.
     * Supports triangular (VTK type 5) and quadrilateral (VTK type 9) cells.
     *
     * Output fields:
     *   - "pressure"  — scalar CELL_DATA [Pa]
     *   - "velocity"  — 3-component vector CELL_DATA [m/s]
     *
     * @param filename      Path to the output .vtk file (created or overwritten).
     * @param mesh          Unstructured mesh defining topology and geometry.
     * @param pressureField Scalar pressure field indexed by CellId.
     * @param velocityField Vector velocity field indexed by CellId.
     * @param temperatureField Optional temperature [K], written as "temperature".
     * @param energyField Optional energy of the turbulence [m²/s²], written as "k".
     * @throws std::runtime_error if the file cannot be created.
     */
    void write(const std::string&                          filename,
               const UnstructuredMesh&                     mesh,
               const UnstructuredField<double>&            pressureField,
               const UnstructuredField<Eigen::Vector2d>&   velocityField,
               const UnstructuredField<double>*            temperatureField = nullptr,
               const UnstructuredField<double>*            energyField = nullptr,
               const std::map<std::string, UnstructuredField<double>>& more = {});

    /** @brief The same for a 3D mesh, for tetrahedra, pyramids, prisms and hexahedra. */
    void write(const std::string& filename, const VolumeMesh& mesh,
               const UnstructuredField<double, VolumeMesh>&          pressureField,
               const UnstructuredField<Eigen::Vector3d, VolumeMesh>& velocityField,
               const UnstructuredField<double, VolumeMesh>* temperatureField = nullptr,
               const UnstructuredField<double, VolumeMesh>* energyField = nullptr,
               const std::map<std::string, UnstructuredField<double, VolumeMesh>>& more = {});

private:
    VtkFormat m_format{VtkFormat::ASCII};  ///< Structured-mesh encoding
};
