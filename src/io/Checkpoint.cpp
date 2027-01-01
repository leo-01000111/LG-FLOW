#include "io/Checkpoint.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <unordered_map>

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

const std::vector<double>& Checkpoint::list(const std::string& name) const
{
    const auto found = m_lists.find(name);
    if (found == m_lists.end())
        throw std::runtime_error("the restart file has no '" + name + "'");
    return found->second;
}

const std::vector<double>& Checkpoint::list(const std::string& name, std::size_t length) const
{
    const std::vector<double>& values = list(name);
    if (values.size() != length)
        throw std::runtime_error("the restart file does not suit the case: '" + name + "' has another length");
    return values;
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

namespace
{
/// Number that changes with the settings of the mesh and with what is in the files they name.
double fingerprint(const Config& config)
{
    std::vector<std::string> keys = config.keys();
    std::ranges::sort(keys);
    std::uint64_t hash = 14695981039346656037ull;  // FNV-1a
    const auto    add  = [&](const std::string& text) {
        for (const char c : text + '\n')
            hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    };
    for (const std::string& key : keys)
    {
        if (!key.starts_with("mesh.") && !key.starts_with("shape.") && !key.starts_with("sheet.")
            && !key.starts_with("rotor."))
            continue;
        add(key);
        const std::string value = config.get<std::string>(key, std::string());
        std::ifstream     file;
        if (key.ends_with("file"))
            file.open(value, std::ios::binary);
        // The folder of the case may have moved.
        add(file.is_open() ? std::string(std::istreambuf_iterator<char>(file), {}) : value);
    }
    return static_cast<double>(hash >> 11);  // as many bits as a double keeps
}

/// The mesh in a state, whatever the case says.
template <int Dim>
typename MeshTraits<Dim>::Mesh meshIn(const Checkpoint& checkpoint, const std::string& name)
{
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Vector = typename MeshTraits<Dim>::Vector;
    const auto require = [&](bool fine) {
        if (!fine)
            throw std::runtime_error("the mesh in the restart file is damaged");
    };
    Mesh                       mesh;
    const std::vector<double>& points = checkpoint.list(name + ".nodes");
    const int                  nodes  = static_cast<int>(points.size()) / Dim;
    for (int n = 0; n < nodes; ++n)
        if constexpr (Dim == 2)
            (void)mesh.addNode(MeshNode{unflattened<Vector>(points, n)});
        else
            (void)mesh.addNode(unflattened<Vector>(points, n));

    // Groups of nodes, each after their number.
    const auto group = [&](const std::vector<double>& list, std::size_t& at) {
        require(at < list.size() && list[at] >= 2.0 && list[at] <= static_cast<double>(list.size() - at - 1));
        std::vector<NodeId> ids(static_cast<std::size_t>(list[at++]));
        for (NodeId& id : ids)
        {
            require(list[at] >= 0.0 && list[at] < nodes);
            id = NodeId{static_cast<int>(list[at++])};
        }
        return ids;
    };
    const std::vector<double>& cells = checkpoint.list(name + ".cells");
    for (std::size_t at = 0; at < cells.size();)
        (void)mesh.addCell(group(cells, at));

    std::map<int, Vector> passages;
    const int             patches = checkpoint.count(name + ".patches");
    for (int p = 0; p < patches; ++p)
    {
        const std::string patch = name + ".patch." + std::to_string(p);
        std::string       title;
        for (const double c : checkpoint.list(patch))
            title += static_cast<char>(static_cast<unsigned char>(c));
        require(mesh.addPatch(title) == p);
        if (checkpoint.has(patch + ".passage"))
            passages[p] = unflattened<Vector>(checkpoint.list(patch + ".passage", Dim), 0);
    }
    const std::vector<double>& sides = checkpoint.list(name + ".sides");
    const auto                 patchAfter = [&](std::size_t& at) {
        require(at < sides.size() && sides[at] >= 0.0 && sides[at] < patches);
        return static_cast<int>(sides[at++]);
    };
    if constexpr (Dim == 2)
    {
        std::unordered_map<std::pair<int, int>, int, PairHash> patchOf;
        for (std::size_t at = 0; at < sides.size();)
        {
            const std::vector<NodeId> ends = group(sides, at);
            const int                 a = toInt(ends[0]), b = toInt(ends[1]);
            const std::pair<int, int> key(std::min(a, b), std::max(a, b));
            patchOf[key] = patchAfter(at);
        }
        mesh.buildConnectivity(patchOf, {}, passages);
    }
    else
    {
        std::map<VolumeMesh::FaceKey, int> patchOf;
        for (std::size_t at = 0; at < sides.size();)
        {
            const VolumeMesh::FaceKey key = VolumeMesh::keyOf(group(sides, at));
            patchOf[key]                  = patchAfter(at);
        }
        mesh.buildConnectivity(patchOf, {}, passages);
    }
    require(mesh.numFaces() == checkpoint.count(name + ".faces"));
    return mesh;
}
}  // namespace

template <int Dim>
void saveMesh(Checkpoint& checkpoint, const typename MeshTraits<Dim>::Mesh& mesh, const Config& config,
              const std::string& name)
{
    const auto append = [](std::vector<double>& list, const auto& nodes) {
        list.push_back(static_cast<double>(nodes.size()));
        for (const NodeId n : nodes)
            list.push_back(toInt(n));
    };
    std::vector<double> cells, sides;
    for (int c = 0; c < mesh.numCells(); ++c)
        append(cells, mesh.cell(CellId{c}).nodes);
    for (int f = 0; f < mesh.numFaces(); ++f)
        if (const auto& face = mesh.face(FaceId{f}); face.patchId >= 0)
        {
            append(sides, face.nodes);
            sides.push_back(face.patchId);
        }
    checkpoint.set(name + ".settings", fingerprint(config));
    checkpoint.set(name + ".nodes", flattened<Dim>(mesh.numNodes(), [&](int n) { return mesh.position(NodeId{n}); }));
    checkpoint.set(name + ".cells", std::move(cells));
    checkpoint.set(name + ".sides", std::move(sides));
    checkpoint.set(name + ".faces", mesh.numFaces());
    checkpoint.set(name + ".patches", mesh.numPatches());
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        const std::string   patch = name + ".patch." + std::to_string(p);
        std::vector<double> title;
        for (const char c : mesh.patchName(p))
            title.push_back(static_cast<unsigned char>(c));
        checkpoint.set(patch, std::move(title));
        if (const auto across = mesh.passage(p))
            checkpoint.set(patch + ".passage", std::vector<double>(across->begin(), across->end()));
    }
}

template <int Dim>
std::optional<typename MeshTraits<Dim>::Mesh> savedMesh(const Checkpoint& checkpoint, const Config& config,
                                                        const std::string& name)
{
    if (!checkpoint.has(name + ".settings")
        || std::abs(checkpoint.number(name + ".settings") - fingerprint(config)) > 0.5)
        return std::nullopt;
    return meshIn<Dim>(checkpoint, name);
}

template <int Dim>
void requireSameMesh(const Checkpoint& checkpoint, const typename MeshTraits<Dim>::Mesh& mesh, const std::string& name)
{
    using Vector = typename MeshTraits<Dim>::Vector;
    const auto require = [](bool same) {
        if (!same)
            throw std::runtime_error("the mesh of the case is not the one of the stopped run, so it cannot go on. "
                                     "Start it again");
    };
    require(checkpoint.has(name + ".faces") && checkpoint.count(name + ".faces") == mesh.numFaces());
    const typename MeshTraits<Dim>::Mesh before = meshIn<Dim>(checkpoint, name);
    require(before.numCells() == mesh.numCells());
    Vector low = Vector::Constant(1e300), high = -low;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        low  = low.cwiseMin(mesh.cell(CellId{c}).centre);
        high = high.cwiseMax(mesh.cell(CellId{c}).centre);
    }
    const double most = SAME_PLACE * (high - low).norm();
    for (int c = 0; c < mesh.numCells(); ++c)
        require((before.cell(CellId{c}).centre - mesh.cell(CellId{c}).centre).norm() <= most);
    for (int f = 0; f < mesh.numFaces(); ++f)
        require((before.face(FaceId{f}).centre - mesh.face(FaceId{f}).centre).norm() <= most);
}

template void saveMesh<2>(Checkpoint&, const UnstructuredMesh&, const Config&, const std::string&);
template void saveMesh<3>(Checkpoint&, const VolumeMesh&, const Config&, const std::string&);
template std::optional<UnstructuredMesh> savedMesh<2>(const Checkpoint&, const Config&, const std::string&);
template std::optional<VolumeMesh>       savedMesh<3>(const Checkpoint&, const Config&, const std::string&);
template void requireSameMesh<2>(const Checkpoint&, const UnstructuredMesh&, const std::string&);
template void requireSameMesh<3>(const Checkpoint&, const VolumeMesh&, const std::string&);
