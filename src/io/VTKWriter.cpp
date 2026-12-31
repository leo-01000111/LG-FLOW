#include "io/VTKWriter.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Reference: VTK XML File Formats, version 0.1
//   https://vtk.org/wp-content/uploads/2015/04/file-formats.pdf
//   Section 3 (XML Formats), UnstructuredGrid element type.
//
// Layout: one VTK_VERTEX (type=1) per mesh cell centre (z=0).
// Cell data: "pressure" scalar, "velocity" 3-component vector (Vx, Vy, 0).
//
// Binary variant: format="binary", i.e. inline base64 (RFC 4648 §4), in a file
// of version 1.0 with header_type="UInt64". Each uncompressed array is ONE
// base64 stream of the UInt64 byte count of the values followed by the values
// themselves; header and data are not encoded separately (that is only done for
// compressed data). Reference: vtkXMLWriter::WriteBinaryData, VTK source
// IO/XML/vtkXMLWriter.cxx. Values are stored in native byte order, which
// byte_order declares.

namespace
{

/// Base64 encoding with '=' padding (RFC 4648 §4).
std::string toBase64(std::span<const std::byte> bytes)
{
    static constexpr char ALPHABET[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);

    for (std::size_t k = 0; k < bytes.size(); k += 3)
    {
        const std::size_t count = std::min<std::size_t>(3, bytes.size() - k);

        // Three bytes (zero-filled at the end) make four 6-bit digits.
        std::uint32_t group = 0;
        for (std::size_t b = 0; b < 3; ++b)
        {
            group <<= 8;
            if (b < count)
                group |= std::to_integer<std::uint32_t>(bytes[k + b]);
        }

        // count bytes need count + 1 digits; the rest is padding.
        for (std::size_t d = 0; d < 4; ++d)
            text += d <= count ? ALPHABET[(group >> (18 - 6 * d)) & 0x3F] : '=';
    }
    return text;
}

/// Writes one binary DataArray body: base64 of [UInt64 byte count][values].
template <typename T>
void writeBinaryBody(std::ostream& out, const std::vector<T>& values)
{
    const std::uint64_t byteCount = values.size() * sizeof(T);

    std::vector<std::byte> buffer(sizeof(byteCount) + static_cast<std::size_t>(byteCount));
    std::memcpy(buffer.data(), &byteCount, sizeof(byteCount));
    if (byteCount > 0)
        std::memcpy(buffer.data() + sizeof(byteCount), values.data(),
                    static_cast<std::size_t>(byteCount));

    out << "          " << toBase64(buffer) << "\n";
}

}  // namespace

VtkFormat VTKWriter::parseFormat(std::string_view name)
{
    std::string upper(name);
    std::ranges::transform(upper, upper.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    if (upper == "ASCII")
        return VtkFormat::ASCII;
    if (upper == "BINARY")
        return VtkFormat::BINARY;
    throw std::invalid_argument(
        "VTKWriter: output.vtk_format must be 'ascii' or 'binary' (got '"
        + std::string(name) + "')");
}

void VTKWriter::write(const std::string&            filename,
                      const Mesh&                   mesh,
                      const Field<double>&          pressureField,
                      const Field<Eigen::Vector2d>& velocityField,
                      const Field<double>*          temperatureField,
                      const std::map<std::string, Field<double>>& more)
{
    // Validate mesh/field size compatibility before touching the filesystem.
    if (pressureField.size() != mesh.numCells())
        throw std::invalid_argument(
            "VTKWriter::write: pressure field size ("
            + std::to_string(pressureField.size())
            + ") does not match mesh cell count ("
            + std::to_string(mesh.numCells()) + ")");

    if (velocityField.size() != mesh.numCells())
        throw std::invalid_argument(
            "VTKWriter::write: velocity field size ("
            + std::to_string(velocityField.size())
            + ") does not match mesh cell count ("
            + std::to_string(mesh.numCells()) + ")");

    std::ofstream out(filename);
    if (!out.is_open())
        throw std::runtime_error(
            "VTKWriter::write: cannot create file: " + filename);

    const int Nc = mesh.numCells();
    const int Nx = mesh.Nx();
    const int Ny = mesh.Ny();

    out << std::scientific << std::setprecision(8);

    const bool  binary = m_format == VtkFormat::BINARY;
    const char* format = binary ? "binary" : "ascii";

    // ── XML header and opening tags ──────────────────────────────────────────
    out << "<?xml version=\"1.0\"?>\n";
    if (binary)
        out << "<VTKFile type=\"UnstructuredGrid\" version=\"1.0\" byte_order=\""
            << (std::endian::native == std::endian::little ? "LittleEndian" : "BigEndian")
            << "\" header_type=\"UInt64\">\n";
    else
        out << "<VTKFile type=\"UnstructuredGrid\" version=\"0.1\""
               " byte_order=\"LittleEndian\">\n";
    out << "  <UnstructuredGrid>\n";
    out << "    <Piece NumberOfPoints=\"" << Nc
        << "\" NumberOfCells=\"" << Nc << "\">\n";

    // ── Points: one point per cell centre at z=0 ─────────────────────────────
    // Row-major traversal matches the cell indexing: cell(i,j) → i*Ny+j.
    out << "      <Points>\n";
    out << "        <DataArray type=\"Float64\" NumberOfComponents=\"3\""
           " format=\"" << format << "\">\n";
    if (binary)
    {
        std::vector<double> xyz;
        xyz.reserve(3 * static_cast<std::size_t>(Nc));
        for (int i = 0; i < Nx; ++i)
            for (int j = 0; j < Ny; ++j)
            {
                const Eigen::Vector2d c = mesh.getCellCenter(i, j);
                xyz.insert(xyz.end(), {c.x(), c.y(), 0.0});
            }
        writeBinaryBody(out, xyz);
    }
    else
    {
        for (int i = 0; i < Nx; ++i)
            for (int j = 0; j < Ny; ++j)
            {
                const Eigen::Vector2d c = mesh.getCellCenter(i, j);
                out << "          " << c.x() << " " << c.y() << " 0.0\n";
            }
    }
    out << "        </DataArray>\n";
    out << "      </Points>\n";

    // ── Cells: each cell is a VTK_VERTEX (type=1) referencing its own point ──
    out << "      <Cells>\n";

    // connectivity: point k belongs to cell k (identity mapping)
    out << "        <DataArray type=\"Int32\" Name=\"connectivity\""
           " format=\"" << format << "\">\n";
    // ASCII integer arrays are one indented line of space-separated values.
    const auto writeIntegers = [&](const auto& values) {
        if (binary)
        {
            writeBinaryBody(out, values);
            return;
        }
        out << "          ";
        for (const auto value : values)
            out << " " << static_cast<int>(value);
        out << "\n";
    };

    std::vector<std::int32_t> integers(static_cast<std::size_t>(Nc));
    std::iota(integers.begin(), integers.end(), 0);
    writeIntegers(integers);
    out << "        </DataArray>\n";

    // offsets: cell k ends at point index k+1
    out << "        <DataArray type=\"Int32\" Name=\"offsets\""
           " format=\"" << format << "\">\n";
    std::iota(integers.begin(), integers.end(), 1);
    writeIntegers(integers);
    out << "        </DataArray>\n";

    // types: VTK_VERTEX = 1
    out << "        <DataArray type=\"UInt8\" Name=\"types\""
           " format=\"" << format << "\">\n";
    writeIntegers(std::vector<std::uint8_t>(static_cast<std::size_t>(Nc), 1));
    out << "        </DataArray>\n";

    out << "      </Cells>\n";

    // ── Cell data arrays ──────────────────────────────────────────────────────
    out << "      <CellData>\n";

    // Scalars: pressure [Pa] and temperature [K]
    const auto writeScalar = [&](const std::string& name, const Field<double>& field) {
        out << "        <DataArray type=\"Float64\" Name=\"" << name
            << "\" NumberOfComponents=\"1\" format=\"" << format << "\">\n";
        if (binary)
        {
            std::vector<double> values;
            values.reserve(static_cast<std::size_t>(Nc));
            for (int i = 0; i < Nx; ++i)
                for (int j = 0; j < Ny; ++j)
                    values.push_back(field(i, j));
            writeBinaryBody(out, values);
        }
        else
        {
            for (int i = 0; i < Nx; ++i)
                for (int j = 0; j < Ny; ++j)
                    out << "          " << field(i, j) << "\n";
        }
        out << "        </DataArray>\n";
    };
    writeScalar("pressure", pressureField);
    if (temperatureField)
        writeScalar("temperature", *temperatureField);
    for (const auto& [name, field] : more)
        writeScalar(name, field);

    // Velocity (3-component vector: Vx, Vy, 0 [m/s])
    out << "        <DataArray type=\"Float64\" Name=\"velocity\""
           " NumberOfComponents=\"3\" format=\"" << format << "\">\n";
    if (binary)
    {
        std::vector<double> uvw;
        uvw.reserve(3 * static_cast<std::size_t>(Nc));
        for (int i = 0; i < Nx; ++i)
            for (int j = 0; j < Ny; ++j)
            {
                const Eigen::Vector2d& v = velocityField(i, j);
                uvw.insert(uvw.end(), {v.x(), v.y(), 0.0});
            }
        writeBinaryBody(out, uvw);
    }
    else
    {
        for (int i = 0; i < Nx; ++i)
            for (int j = 0; j < Ny; ++j)
            {
                const Eigen::Vector2d& v = velocityField(i, j);
                out << "          " << v.x() << " " << v.y() << " 0.0\n";
            }
    }
    out << "        </DataArray>\n";

    out << "      </CellData>\n";
    out << "    </Piece>\n";
    out << "  </UnstructuredGrid>\n";
    out << "</VTKFile>\n";
}

// ── Unstructured mesh overload ────────────────────────────────────────────────
// ASCII legacy VTK DATASET UNSTRUCTURED_GRID.
// Cell types: 5 = VTK_TRIANGLE, 9 = VTK_QUAD.
// Reference: VTK File Formats, Section 2 (Legacy Formats).

void VTKWriter::write(const std::string&                        filename,
                      const UnstructuredMesh&                   mesh,
                      const UnstructuredField<double>&          pressureField,
                      const UnstructuredField<Eigen::Vector2d>& velocityField,
                      const UnstructuredField<double>*          temperatureField,
                      const UnstructuredField<double>*          energyField,
                      const std::map<std::string, UnstructuredField<double>>& more)
{
    static constexpr int VTK_TRIANGLE = 5;
    static constexpr int VTK_QUAD     = 9;

    const int Nn = mesh.numNodes();
    const int Nc = mesh.numCells();

    if (pressureField.size() != Nc)
        throw std::invalid_argument(
            "VTKWriter::write(unstructured): pressure field size ("
            + std::to_string(pressureField.size())
            + ") does not match mesh cell count ("
            + std::to_string(Nc) + ")");

    if (velocityField.size() != Nc)
        throw std::invalid_argument(
            "VTKWriter::write(unstructured): velocity field size ("
            + std::to_string(velocityField.size())
            + ") does not match mesh cell count ("
            + std::to_string(Nc) + ")");

    std::ofstream out(filename);
    if (!out.is_open())
        throw std::runtime_error(
            "VTKWriter::write(unstructured): cannot create file: " + filename);

    out << std::scientific << std::setprecision(8);

    // Header
    out << "# vtk DataFile Version 3.0\n";
    out << "LG-Flow Unstructured\n";
    out << "ASCII\n";
    out << "DATASET UNSTRUCTURED_GRID\n";

    // Nodes
    out << "POINTS " << Nn << " float\n";
    for (int ni = 0; ni < Nn; ++ni)
    {
        const Eigen::Vector2d& pos = mesh.node(NodeId{ni}).position;
        out << pos.x() << " " << pos.y() << " 0.0\n";
    }

    // Count total integers in connectivity list (1 count + nodeIds per cell).
    int totalInts = 0;
    for (int ci = 0; ci < Nc; ++ci)
        totalInts += 1 + static_cast<int>(mesh.cell(CellId{ci}).nodes.size());

    out << "CELLS " << Nc << " " << totalInts << "\n";
    for (int ci = 0; ci < Nc; ++ci)
    {
        const MeshCell& c = mesh.cell(CellId{ci});
        out << static_cast<int>(c.nodes.size());
        for (NodeId nid : c.nodes)
            out << " " << toInt(nid);
        out << "\n";
    }

    out << "CELL_TYPES " << Nc << "\n";
    for (int ci = 0; ci < Nc; ++ci)
    {
        const MeshCell& c = mesh.cell(CellId{ci});
        const int nNodes = static_cast<int>(c.nodes.size());
        if (nNodes == 3)
            out << VTK_TRIANGLE << "\n";
        else
            out << VTK_QUAD << "\n";
    }

    out << "CELL_DATA " << Nc << "\n";

    // Pressure scalar field
    out << "SCALARS pressure float 1\n";
    out << "LOOKUP_TABLE default\n";
    for (int ci = 0; ci < Nc; ++ci)
        out << pressureField[CellId{ci}] << "\n";

    if (temperatureField)
    {
        out << "SCALARS temperature float 1\nLOOKUP_TABLE default\n";
        for (int ci = 0; ci < Nc; ++ci)
            out << (*temperatureField)[CellId{ci}] << "\n";
    }
    if (energyField)
    {
        out << "SCALARS k float 1\nLOOKUP_TABLE default\n";
        for (int ci = 0; ci < Nc; ++ci)
            out << (*energyField)[CellId{ci}] << "\n";
    }
    for (const auto& [name, field] : more)
    {
        if (field.size() != Nc)
            throw std::invalid_argument("VTKWriter::write: the field " + name
                                        + " does not fit the mesh");
        out << "SCALARS " << name << " float 1\nLOOKUP_TABLE default\n";
        for (int ci = 0; ci < Nc; ++ci)
            out << field[CellId{ci}] << "\n";
    }

    // Velocity vector field (3-component with z=0)
    out << "VECTORS velocity float\n";
    for (int ci = 0; ci < Nc; ++ci)
    {
        const Eigen::Vector2d& v = velocityField[CellId{ci}];
        out << v.x() << " " << v.y() << " 0.0\n";
    }
}

void VTKWriter::write(const std::string& filename, const VolumeMesh& mesh,
                      const UnstructuredField<double, VolumeMesh>&          pressureField,
                      const UnstructuredField<Eigen::Vector3d, VolumeMesh>& velocityField,
                      const UnstructuredField<double, VolumeMesh>* temperatureField,
                      const UnstructuredField<double, VolumeMesh>* energyField,
                      const std::map<std::string, UnstructuredField<double, VolumeMesh>>& more)
{
    const int cells = mesh.numCells();
    if (pressureField.size() != cells || velocityField.size() != cells
        || (temperatureField && temperatureField->size() != cells))
        throw std::invalid_argument("VTKWriter::write(3D): field and mesh sizes differ");
    std::ofstream out(filename);
    if (!out)
        throw std::runtime_error("VTKWriter::write(3D): cannot create file: " + filename);

    out << std::scientific << std::setprecision(8)
        << "# vtk DataFile Version 3.0\nLG-Flow 3D\nASCII\nDATASET UNSTRUCTURED_GRID\nPOINTS "
        << mesh.numNodes() << " double\n";
    for (int n = 0; n < mesh.numNodes(); ++n)
    {
        const Eigen::Vector3d& x = mesh.position(NodeId{n});
        out << x.x() << ' ' << x.y() << ' ' << x.z() << '\n';
    }
    std::size_t entries = 0;
    for (int c = 0; c < cells; ++c)
        entries += 1 + mesh.cell(CellId{c}).nodes.size();
    out << "CELLS " << cells << ' ' << entries << '\n';
    for (int c = 0; c < cells; ++c)
    {
        // Gmsh and VTK number the corners of these shapes alike, but for the direction
        // around the prism, which only matters for its orientation.
        const std::vector<NodeId>& nodes = mesh.cell(CellId{c}).nodes;
        out << nodes.size();
        for (NodeId n : nodes)
            out << ' ' << toInt(n);
        out << '\n';
    }
    out << "CELL_TYPES " << cells << '\n';
    for (int c = 0; c < cells; ++c)
        switch (mesh.cell(CellId{c}).nodes.size())
        {
            case 4:  out << "10\n"; break;  // VTK_TETRA
            case 5:  out << "14\n"; break;  // VTK_PYRAMID
            case 6:  out << "13\n"; break;  // VTK_WEDGE
            default: out << "12\n"; break;  // VTK_HEXAHEDRON
        }
    out << "CELL_DATA " << cells << "\nSCALARS pressure double 1\nLOOKUP_TABLE default\n";
    for (int c = 0; c < cells; ++c)
        out << pressureField[CellId{c}] << '\n';
    out << "VECTORS velocity double\n";
    for (int c = 0; c < cells; ++c)
    {
        const Eigen::Vector3d& u = velocityField[CellId{c}];
        out << u.x() << ' ' << u.y() << ' ' << u.z() << '\n';
    }
    if (temperatureField)
    {
        out << "SCALARS temperature double 1\nLOOKUP_TABLE default\n";
        for (int c = 0; c < cells; ++c)
            out << (*temperatureField)[CellId{c}] << '\n';
    }
    if (energyField)
    {
        out << "SCALARS k double 1\nLOOKUP_TABLE default\n";
        for (int c = 0; c < cells; ++c)
            out << (*energyField)[CellId{c}] << '\n';
    }
    for (const auto& [name, field] : more)
    {
        out << "SCALARS " << name << " double 1\nLOOKUP_TABLE default\n";
        for (int c = 0; c < cells; ++c)
            out << field[CellId{c}] << '\n';
    }
    out.close();
    if (!out)
        throw std::runtime_error("VTKWriter::write(3D): cannot write file: " + filename);
}
