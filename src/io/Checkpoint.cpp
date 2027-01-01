#include "io/Checkpoint.hpp"

#include <cmath>
#include <cstdint>
#include <fstream>
#include <stdexcept>

namespace
{
const std::string MAGIC = "LG-Flow restart 1\n";
const std::string END   = "end\n";
constexpr double  SAME_PLACE = 1e-9;  ///< Of the size of the domain, for the centres of cells.

void put(std::ostream& out, std::uint64_t number)
{
    out.write(reinterpret_cast<const char*>(&number), sizeof number);
}

void put(std::ostream& out, const std::string& text)
{
    put(out, text.size());
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

/// Reads a file that may be cut off anywhere, so every length is checked against what is left.
class Source
{
public:
    explicit Source(const std::filesystem::path& file) : m_file(file), m_in(file, std::ios::binary)
    {
        if (!m_in)
            throw std::runtime_error("there is no restart file '" + file.string() + "'");
        m_left = std::filesystem::file_size(file);
    }

    std::string text(std::uint64_t length)
    {
        take(length);
        std::string t(static_cast<std::size_t>(length), ' ');
        m_in.read(t.data(), static_cast<std::streamsize>(length));
        return t;
    }

    std::uint64_t number()
    {
        take(sizeof(std::uint64_t));
        std::uint64_t n = 0;
        m_in.read(reinterpret_cast<char*>(&n), sizeof n);
        return n;
    }

    std::vector<double> list(std::uint64_t count)
    {
        if (count > m_left / sizeof(double))
            fail();
        take(count * sizeof(double));
        std::vector<double> values(static_cast<std::size_t>(count));
        m_in.read(reinterpret_cast<char*>(values.data()), static_cast<std::streamsize>(count * sizeof(double)));
        return values;
    }

    [[noreturn]] void fail() const
    {
        throw std::runtime_error("'" + m_file.string() + "' is not a whole restart file of this version");
    }

private:
    void take(std::uint64_t bytes)
    {
        if (bytes > m_left)
            fail();
        m_left -= bytes;
    }

    std::filesystem::path m_file;
    std::ifstream         m_in;
    std::uint64_t         m_left{0};
};
}  // namespace

void Checkpoint::set(const std::string& name, std::vector<double> values) { m_lists[name] = std::move(values); }

void Checkpoint::set(const std::string& name, double value) { m_lists[name] = {value}; }

bool Checkpoint::has(const std::string& name) const { return m_lists.contains(name); }

const std::vector<double>& Checkpoint::list(const std::string& name, std::size_t length) const
{
    const auto found = m_lists.find(name);
    if (found == m_lists.end())
        throw std::runtime_error("the restart file has no '" + name + "'");
    if (found->second.size() != length)
        throw std::runtime_error("the restart file does not suit the case: '" + name + "' has another length");
    return found->second;
}

double Checkpoint::number(const std::string& name) const { return list(name, 1).front(); }

int Checkpoint::count(const std::string& name) const { return static_cast<int>(std::lround(number(name))); }

void Checkpoint::write(const std::filesystem::path& file) const
{
    std::filesystem::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out.write(MAGIC.data(), static_cast<std::streamsize>(MAGIC.size()));
        put(out, m_kind);
        put(out, m_lists.size());
        for (const auto& [name, values] : m_lists)
        {
            put(out, name);
            put(out, values.size());
            out.write(reinterpret_cast<const char*>(values.data()),
                      static_cast<std::streamsize>(values.size() * sizeof(double)));
        }
        out.write(END.data(), static_cast<std::streamsize>(END.size()));
        out.close();
        if (!out)
            throw std::runtime_error("cannot write '" + part.string() + "'");
    }
    std::filesystem::rename(part, file);
}

Checkpoint Checkpoint::read(const std::filesystem::path& file)
{
    Source in(file);
    if (in.text(MAGIC.size()) != MAGIC)
        in.fail();
    Checkpoint          checkpoint(in.text(in.number()));
    const std::uint64_t lists = in.number();
    for (std::uint64_t k = 0; k < lists; ++k)
    {
        const std::string name = in.text(in.number());
        checkpoint.set(name, in.list(in.number()));
    }
    if (in.text(END.size()) != END)
        in.fail();
    return checkpoint;
}

template <int Dim>
void saveMesh(Checkpoint& checkpoint, const typename MeshTraits<Dim>::Mesh& mesh)
{
    checkpoint.set("mesh.faces", mesh.numFaces());
    checkpoint.set("mesh.centres", flattened<Dim>(mesh.numCells(), [&](int c) { return mesh.cell(CellId{c}).centre; }));
}

template <int Dim>
void requireSameMesh(const Checkpoint& checkpoint, const typename MeshTraits<Dim>::Mesh& mesh)
{
    const std::string other = "the mesh of the case is not the one of the stopped run, so it cannot go on. Start it "
                              "again";
    const auto        cells = static_cast<std::size_t>(mesh.numCells());
    if (!checkpoint.has("mesh.centres") || checkpoint.count("mesh.faces") != mesh.numFaces())
        throw std::runtime_error(other);
    using Vector = typename MeshTraits<Dim>::Vector;
    std::vector<double> centres;
    try
    {
        centres = checkpoint.list("mesh.centres", cells * Dim);
    }
    catch (const std::runtime_error&)
    {
        throw std::runtime_error(other);
    }
    Vector low = Vector::Constant(1e300), high = -low;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        low  = low.cwiseMin(mesh.cell(CellId{c}).centre);
        high = high.cwiseMax(mesh.cell(CellId{c}).centre);
    }
    const double most = SAME_PLACE * (high - low).norm();
    for (int c = 0; c < mesh.numCells(); ++c)
        if (!((unflattened<Vector>(centres, c) - mesh.cell(CellId{c}).centre).norm() <= most))
            throw std::runtime_error(other);
}

template void saveMesh<2>(Checkpoint&, const UnstructuredMesh&);
template void saveMesh<3>(Checkpoint&, const VolumeMesh&);
template void requireSameMesh<2>(const Checkpoint&, const UnstructuredMesh&);
template void requireSameMesh<3>(const Checkpoint&, const VolumeMesh&);
