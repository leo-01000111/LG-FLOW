#include "io/VTKWriter.hpp"
#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "solver/NavierStokesSolver.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// ── Helpers ───────────────────────────────────────────────────────────────────

namespace
{

/// Reads the entire contents of a file into a string.
std::string readFile(const std::string& path)
{
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

/// Returns a unique temp-file path for a given test name.
std::string tmpVtu(const std::string& name)
{
    namespace fs = std::filesystem;
    return (fs::temp_directory_path() / ("lgflow_vtktest_" + name + ".vtu"))
        .string();
}

}  // namespace

// ── File creation ──────────────────────────────────────────────────────────────

TEST(VTKWriter, Write_CreatesFile)
{
    Mesh mesh;
    mesh.load(4, 4, 1.0, 1.0);
    Field<double>          p(mesh, 0.0);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d::Zero());

    const std::string path = tmpVtu("creates_file");

    VTKWriter writer;
    writer.write(path, mesh, p, v);

    EXPECT_TRUE(std::filesystem::exists(path));
    std::filesystem::remove(path);
}

// ── XML header present ────────────────────────────────────────────────────────

TEST(VTKWriter, Write_ContainsXmlDeclaration)
{
    Mesh mesh;
    mesh.load(3, 3, 1.0, 1.0);
    Field<double>          p(mesh, 1.5);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d(1.0, 2.0));

    const std::string path = tmpVtu("xml_decl");
    VTKWriter().write(path, mesh, p, v);

    const std::string content = readFile(path);
    std::filesystem::remove(path);

    EXPECT_NE(content.find("<?xml"), std::string::npos);
    EXPECT_NE(content.find("VTKFile"), std::string::npos);
}

// ── UnstructuredGrid element ──────────────────────────────────────────────────

TEST(VTKWriter, Write_ContainsUnstructuredGrid)
{
    Mesh mesh;
    mesh.load(2, 2, 1.0, 1.0);
    Field<double>          p(mesh, 0.0);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d::Zero());

    const std::string path = tmpVtu("unstruc");
    VTKWriter().write(path, mesh, p, v);

    const std::string content = readFile(path);
    std::filesystem::remove(path);

    EXPECT_NE(content.find("UnstructuredGrid"), std::string::npos);
}

// ── Correct NumberOfPoints and NumberOfCells ──────────────────────────────────

TEST(VTKWriter, Write_NumberOfPointsAndCellsCorrect)
{
    const int Nx = 5, Ny = 3;
    const int Nc = Nx * Ny;  // 15

    Mesh mesh;
    mesh.load(Nx, Ny, 1.0, 1.0);
    Field<double>          p(mesh, 0.0);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d::Zero());

    const std::string path = tmpVtu("npts_ncells");
    VTKWriter().write(path, mesh, p, v);

    const std::string content = readFile(path);
    std::filesystem::remove(path);

    const std::string expectPts   = "NumberOfPoints=\"" + std::to_string(Nc) + "\"";
    const std::string expectCells = "NumberOfCells=\""  + std::to_string(Nc) + "\"";
    EXPECT_NE(content.find(expectPts),   std::string::npos) << "Missing: " << expectPts;
    EXPECT_NE(content.find(expectCells), std::string::npos) << "Missing: " << expectCells;
}

// ── Pressure array name ───────────────────────────────────────────────────────

TEST(VTKWriter, Write_PressureArrayNamePresent)
{
    Mesh mesh;
    mesh.load(2, 2, 1.0, 1.0);
    Field<double>          p(mesh, 3.14);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d::Zero());

    const std::string path = tmpVtu("pres_name");
    VTKWriter().write(path, mesh, p, v);

    const std::string content = readFile(path);
    std::filesystem::remove(path);

    EXPECT_NE(content.find("Name=\"pressure\""), std::string::npos);
}

// ── Velocity array name ───────────────────────────────────────────────────────

TEST(VTKWriter, Write_VelocityArrayNamePresent)
{
    Mesh mesh;
    mesh.load(2, 2, 1.0, 1.0);
    Field<double>          p(mesh, 0.0);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d(1.0, 0.5));

    const std::string path = tmpVtu("vel_name");
    VTKWriter().write(path, mesh, p, v);

    const std::string content = readFile(path);
    std::filesystem::remove(path);

    EXPECT_NE(content.find("Name=\"velocity\""), std::string::npos);
}

// ── Size mismatch validation ──────────────────────────────────────────────────

TEST(VTKWriter, Write_PressureSizeMismatch_Throws)
{
    Mesh mesh1, mesh2;
    mesh1.load(4, 4, 1.0, 1.0);  // 16 cells
    mesh2.load(6, 6, 1.0, 1.0);  // 36 cells

    Field<double>          pBig(mesh2, 0.0);             // size 36 — mismatch
    Field<Eigen::Vector2d> v(mesh1, Eigen::Vector2d::Zero());

    const std::string path = tmpVtu("pres_mismatch");
    VTKWriter writer;
    EXPECT_THROW(writer.write(path, mesh1, pBig, v), std::invalid_argument);
    std::filesystem::remove(path);  // cleanup if file was somehow created
}

TEST(VTKWriter, Write_VelocitySizeMismatch_Throws)
{
    Mesh mesh1, mesh2;
    mesh1.load(4, 4, 1.0, 1.0);  // 16 cells
    mesh2.load(6, 6, 1.0, 1.0);  // 36 cells

    Field<double>          p(mesh1, 0.0);
    Field<Eigen::Vector2d> vBig(mesh2, Eigen::Vector2d::Zero());  // size 36 — mismatch

    const std::string path = tmpVtu("vel_mismatch");
    VTKWriter writer;
    EXPECT_THROW(writer.write(path, mesh1, p, vBig), std::invalid_argument);
    std::filesystem::remove(path);
}

// ── Non-existent output directory ────────────────────────────────────────────

TEST(VTKWriter, Write_NonExistentDirectory_Throws)
{
    Mesh mesh;
    mesh.load(2, 2, 1.0, 1.0);
    Field<double>          p(mesh, 0.0);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d::Zero());

    // Path whose parent directory does not exist — ofstream will fail to open.
    namespace fs = std::filesystem;
    const std::string badPath =
        (fs::temp_directory_path() / "lgflow_no_such_subdir_xyz" / "test.vtu")
        .string();

    VTKWriter writer;
    EXPECT_THROW(writer.write(badPath, mesh, p, v), std::runtime_error);
}

// ── Binary (inline base64) format ────────────────────────────────────────────

namespace
{

/// Decodes one padded base64 stream; fails the test on a malformed one.
std::vector<unsigned char> decodeBase64(const std::string& text)
{
    const std::string alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    EXPECT_EQ(text.size() % 4, 0u);

    std::vector<unsigned char> bytes;
    std::uint32_t              bits  = 0;
    int                        nBits = 0;
    std::size_t                k     = 0;
    for (; k < text.size() && text[k] != '='; ++k)
    {
        const auto digit = alphabet.find(text[k]);
        EXPECT_NE(digit, std::string::npos);
        bits = (bits << 6) | static_cast<std::uint32_t>(digit);
        nBits += 6;
        if (nBits >= 8)
        {
            nBits -= 8;
            bytes.push_back(static_cast<unsigned char>((bits >> nBits) & 0xFF));
        }
    }
    EXPECT_LE(text.size() - k, 2u);  // at most "=="
    EXPECT_EQ(text.find_first_not_of('=', k), std::string::npos);
    return bytes;
}

/// Returns the values of the DataArray whose opening tag contains `marker`,
/// checking the UInt64 byte-count header.
template <typename T>
std::vector<T> readArray(const std::string& file, const std::string& marker)
{
    const auto tag = file.find(marker);
    EXPECT_NE(tag, std::string::npos) << marker;
    const auto open  = file.find('>', tag + marker.size()) + 1;
    const auto begin = file.find_first_not_of(" \r\n", open);
    const auto end   = file.find_first_of(" \r\n<", begin);
    const auto bytes = decodeBase64(file.substr(begin, end - begin));

    std::uint64_t byteCount = 0;
    EXPECT_GE(bytes.size(), sizeof(byteCount));
    std::memcpy(&byteCount, bytes.data(), sizeof(byteCount));
    EXPECT_EQ(bytes.size(), sizeof(byteCount) + byteCount);

    std::vector<T> values(static_cast<std::size_t>(byteCount) / sizeof(T));
    std::memcpy(values.data(), bytes.data() + sizeof(byteCount), values.size() * sizeof(T));
    return values;
}

/// Writes an Nx x Ny mesh with awkward values in binary and checks every array
/// bit for bit.
void expectBinaryRoundTrip(int Nx, int Ny)
{
    Mesh mesh;
    mesh.load(Nx, Ny, 1.0, 0.7);
    Field<double>          p(mesh, 0.0);
    Field<Eigen::Vector2d> v(mesh, Eigen::Vector2d::Zero());
    for (int k = 0; k < mesh.numCells(); ++k)
    {
        p[k] = (k + 1) / 3.0;
        v[k] = Eigen::Vector2d(-1e-300 * (k + 1), 1e300 / (k + 7));
    }

    const std::string path = tmpVtu("binary_" + std::to_string(Nx) + "x" + std::to_string(Ny));
    VTKWriter(VtkFormat::BINARY).write(path, mesh, p, v);
    const std::string file = readFile(path);
    std::filesystem::remove(path);

    EXPECT_NE(file.find("version=\"1.0\""), std::string::npos);
    EXPECT_NE(file.find("header_type=\"UInt64\""), std::string::npos);
    EXPECT_NE(file.find(std::endian::native == std::endian::little
                            ? "byte_order=\"LittleEndian\""
                            : "byte_order=\"BigEndian\""),
              std::string::npos);
    EXPECT_EQ(file.find("format=\"ascii\""), std::string::npos);

    const auto points       = readArray<double>(file, "<Points>\n        <DataArray");
    const auto connectivity = readArray<std::int32_t>(file, "Name=\"connectivity\"");
    const auto offsets      = readArray<std::int32_t>(file, "Name=\"offsets\"");
    const auto types        = readArray<std::uint8_t>(file, "Name=\"types\"");
    const auto pressure     = readArray<double>(file, "Name=\"pressure\"");
    const auto velocity     = readArray<double>(file, "Name=\"velocity\"");

    const auto n = static_cast<std::size_t>(mesh.numCells());
    ASSERT_EQ(points.size(), 3 * n);
    ASSERT_EQ(connectivity.size(), n);
    ASSERT_EQ(offsets.size(), n);
    ASSERT_EQ(types.size(), n);
    ASSERT_EQ(pressure.size(), n);
    ASSERT_EQ(velocity.size(), 3 * n);

    const auto bits = [](double d) { return std::bit_cast<std::uint64_t>(d); };
    for (int k = 0; k < mesh.numCells(); ++k)
    {
        const auto            c      = static_cast<std::size_t>(k);
        const Eigen::Vector2d centre = mesh.getCellCenter(k / Ny, k % Ny);
        EXPECT_EQ(bits(points[3 * c]), bits(centre.x()));
        EXPECT_EQ(bits(points[3 * c + 1]), bits(centre.y()));
        EXPECT_EQ(bits(points[3 * c + 2]), bits(0.0));
        EXPECT_EQ(connectivity[c], k);
        EXPECT_EQ(offsets[c], k + 1);
        EXPECT_EQ(types[c], 1);
        EXPECT_EQ(bits(pressure[c]), bits(p[k]));
        EXPECT_EQ(bits(velocity[3 * c]), bits(v[k].x()));
        EXPECT_EQ(bits(velocity[3 * c + 1]), bits(v[k].y()));
        EXPECT_EQ(bits(velocity[3 * c + 2]), bits(0.0));
    }
}

}  // namespace

// The UInt8 "types" array has 8 + N bytes, so N = 1, 2, 3 cells give every
// base64 remainder (no padding for N = 1, "==" for N = 2, "=" for N = 3).
TEST(VTKWriter, WriteBinary_NoPaddingCase_RoundTripsBitExactly)
{
    expectBinaryRoundTrip(1, 1);
}

TEST(VTKWriter, WriteBinary_TwoPaddingCharacters_RoundTripsBitExactly)
{
    expectBinaryRoundTrip(2, 1);
}

TEST(VTKWriter, WriteBinary_OnePaddingCharacter_RoundTripsBitExactly)
{
    expectBinaryRoundTrip(3, 1);
}

TEST(VTKWriter, WriteBinary_LargerMesh_RoundTripsBitExactly)
{
    expectBinaryRoundTrip(7, 5);
}

TEST(VTKWriter, ParseFormat_KnownNames_AreCaseInsensitive)
{
    EXPECT_EQ(VTKWriter::parseFormat("ascii"), VtkFormat::ASCII);
    EXPECT_EQ(VTKWriter::parseFormat("Binary"), VtkFormat::BINARY);
}

TEST(VTKWriter, ParseFormat_UnknownName_Throws)
{
    EXPECT_THROW(static_cast<void>(VTKWriter::parseFormat("base64")), std::invalid_argument);

    Config config;
    config.set("output.vtk_format", "xml");
    EXPECT_THROW(NavierStokesSolver{config}, std::invalid_argument);
}
