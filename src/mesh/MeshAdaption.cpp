#include "mesh/MeshAdaption.hpp"

#include "utils/Logger.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string>

namespace
{
constexpr double SETTLED = 0.01;  ///< The mesh stays when fewer of its cells change.

std::size_t at(int i) { return static_cast<std::size_t>(i); }

std::string lower(std::string s)
{
    std::ranges::transform(s, s.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("MeshAdaption: " + message);
}
}  // namespace

template <int Dim>
bool MeshAdaptionIn<Dim>::isEnabled(const Config& config)
{
    const std::string value = lower(config.get<std::string>("mesh.adapt", std::string("false")));
    require(value == "true" || value == "false", "mesh.adapt must be true or false");
    return value == "true";
}

template <int Dim>
MeshAdaptionIn<Dim>::MeshAdaptionIn(const Config& config, Quantity usual)
{
    const std::string by = lower(config.get<std::string>("mesh.adapt_by", std::string("auto")));
    require(by == "auto" || by == "pressure" || by == "velocity" || by == "temperature",
            "mesh.adapt_by must be auto, pressure, velocity or temperature");
    m_quantity = by == "velocity"      ? Quantity::VELOCITY
                 : by == "temperature" ? Quantity::TEMPERATURE
                 : by == "pressure"    ? Quantity::PRESSURE
                                       : usual;
    m_every    = config.get<int>("mesh.adapt_every", m_every);
    m_levels   = config.get<int>("mesh.adapt_levels", m_levels);
    m_refine   = config.get<double>("mesh.adapt_refine", m_refine);
    m_coarsen  = config.get<double>("mesh.adapt_coarsen", m_coarsen);
    require(m_every > 0, "mesh.adapt_every must be > 0");
    require(m_levels > 0, "mesh.adapt_levels must be > 0");
    require(m_coarsen >= 0.0 && m_refine > m_coarsen,
            "mesh.adapt_refine must be above mesh.adapt_coarsen, which must be >= 0");
}

template <int Dim>
void MeshAdaptionIn<Dim>::start(const Mesh& mesh)
{
    m_refinement = std::make_unique<Refinement>(mesh, m_levels);
    m_mesh       = m_refinement->mesh();
    m_count = m_last = 0;
}

template <int Dim>
bool MeshAdaptionIn<Dim>::isTime(int step, bool settled) const
{
    return isActive() && step > m_last && (settled || step - m_last >= m_every);
}

template <int Dim>
auto MeshAdaptionIn<Dim>::change(int step, std::span<const double> gradient) -> std::optional<std::vector<Source>>
{
    const std::size_t old = at(m_mesh.numCells());
    require(isActive() && gradient.size() == old, "one gradient per cell of an active mesh is needed");
    std::vector<double> change(old);
    double              mean = 0.0, area = 0.0;
    for (std::size_t c = 0; c < old; ++c)
    {
        const double size = m_mesh.cell(CellId{static_cast<int>(c)}).volume;
        change[c]         = (Dim == 2 ? std::sqrt(size) : std::cbrt(size)) * gradient[c];
        // Over the area or volume: thin cells at walls are many and would pull the mean down.
        mean += size * change[c];
        area += size;
    }
    mean /= area;
    std::vector<CellChange> wanted(old, CellChange::KEEP);
    for (std::size_t c = 0; c < old; ++c)
        if (change[c] > m_refine * mean)
            wanted[c] = CellChange::REFINE;
        else if (change[c] < m_coarsen * mean)
            wanted[c] = CellChange::COARSEN;

    const std::vector<std::vector<CellId>> origin = m_refinement->change(wanted);
    m_mesh                                        = m_refinement->mesh();
    std::vector<int> parts(old, 0);
    for (const std::vector<CellId>& from : origin)
        for (const CellId cell : from)
            ++parts[at(toInt(cell))];
    std::vector<Source> sources;
    sources.reserve(origin.size());
    std::size_t changed = 0;
    for (std::size_t c = 0; c < origin.size(); ++c)
    {
        const bool split = origin[c].size() == 1 && parts[at(toInt(origin[c].front()))] > 1;
        changed += split || origin[c].size() > 1 ? 1 : 0;
        sources.push_back({origin[c], split, m_mesh.cell(CellId{static_cast<int>(c)}).centre});
    }
    ++m_count;
    m_last = step;
    if (m_count >= MOST
        || static_cast<double>(changed) < SETTLED * static_cast<double>(origin.size()))
        m_refinement.reset();
    if (changed == 0)
        return std::nullopt;
    Logger::get().info("The mesh now has " + std::to_string(origin.size()) + " cells (step "
                       + std::to_string(step) + ")");
    return sources;
}

template class MeshAdaptionIn<2>;
template class MeshAdaptionIn<3>;
