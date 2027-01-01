#include "core/FrameStore.hpp"

#include <algorithm>
#include <limits>

namespace
{
constexpr int LOOKED_AT = 24;  ///< Frames that decide the colour range.

/// Calls a function with every field of the cells, always in the same order.
template <typename Snapshot, typename Volume, typename Function>
void eachField(Snapshot& snapshot, Volume* volume, const Function& function)
{
    for (auto* field : {&snapshot.u, &snapshot.v, &snapshot.p, &snapshot.t, &snapshot.eddy, &snapshot.energy,
                        &snapshot.mach, &snapshot.density})
        function(*field);
    if (volume)
        for (auto* field : {&volume->velocity[0], &volume->velocity[1], &volume->velocity[2], &volume->pressure,
                            &volume->temperature, &volume->mach, &volume->density, &volume->eddy})
            function(*field);
}
}  // namespace

FrameStore::FrameStore(std::size_t budget) : m_budget(budget) {}

void FrameStore::add(const FlowSnapshot& snapshot)
{
    if (!snapshot.time || snapshot.step <= 0 || (!m_frames.empty() && snapshot.step <= m_frames.back()->rest->step))
        return;
    auto frame = std::make_shared<Frame>();
    auto rest  = std::make_shared<FlowSnapshot>(snapshot);
    rest->newResiduals.clear();
    rest->warnings.clear();
    rest->grid.reset();
    rest->streamlines.clear();
    std::shared_ptr<VolumeResult> volume;
    if (snapshot.volume)
        volume = std::make_shared<VolumeResult>(*snapshot.volume);
    frame->bytes = sizeof(Frame) + sizeof(FlowSnapshot) + rest->walls.size() * sizeof(WallPiece);
    eachField(*rest, volume.get(), [&](std::vector<double>& field) {
        std::vector<float>& values = frame->values.emplace_back();
        values.reserve(field.size());
        for (const double value : field)
            values.push_back(static_cast<float>(value));
        frame->bytes += values.size() * sizeof(float);
        std::vector<double>().swap(field);
    });
    for (const QLineF& line : snapshot.streamlines)
        frame->streamlines.push_back({static_cast<float>(line.x1()), static_cast<float>(line.y1()),
                                      static_cast<float>(line.x2()), static_cast<float>(line.y2())});
    frame->bytes += frame->streamlines.size() * sizeof(frame->streamlines[0]);
    rest->volume = std::move(volume);
    frame->rest  = std::move(rest);

    // The last frame was only there to have the newest one.
    if (!m_frames.empty() && m_frames.back()->rest->step % m_every != 0)
        dropLast();
    m_bytes += frame->bytes;
    m_frames.push_back(std::move(frame));

    const auto thin = [this] {
        const auto last = m_frames.back();
        std::erase_if(m_frames, [&](const auto& f) { return f != last && f->rest->step % m_every != 0; });
        m_bytes = 0;
        for (const auto& f : m_frames)
            m_bytes += f->bytes;
    };
    if (snapshot.frameSteps > m_every)
    {
        m_every = snapshot.frameSteps;
        thin();
    }
    while (m_bytes > m_budget && m_frames.size() > 2 && m_every < std::numeric_limits<int>::max() / 2)
    {
        m_every *= 2;
        thin();
    }
}

void FrameStore::dropLast()
{
    m_bytes -= m_frames.back()->bytes;
    m_frames.pop_back();
}

int FrameStore::size() const { return static_cast<int>(m_frames.size()); }

std::size_t FrameStore::bytes() const { return m_bytes; }

double FrameStore::time(int index) const { return *m_frames.at(static_cast<std::size_t>(index))->rest->time; }

int FrameStore::step(int index) const { return m_frames.at(static_cast<std::size_t>(index))->rest->step; }

SnapshotPtr FrameStore::at(int index) const
{
    const Frame& frame    = *m_frames.at(static_cast<std::size_t>(index));
    auto         snapshot = std::make_shared<FlowSnapshot>(*frame.rest);
    std::shared_ptr<VolumeResult> volume;
    if (snapshot->volume)
        volume = std::make_shared<VolumeResult>(*snapshot->volume);
    std::size_t k = 0;
    eachField(*snapshot, volume.get(), [&](std::vector<double>& field) {
        field.assign(frame.values[k].begin(), frame.values[k].end());
        ++k;
    });
    for (const auto& [x1, y1, x2, y2] : frame.streamlines)
        snapshot->streamlines.emplace_back(x1, y1, x2, y2);
    snapshot->volume = std::move(volume);
    if (!snapshot->volume)
        snapshot->grid = std::make_shared<const FlowGrid>(*snapshot);
    return snapshot;
}

std::pair<double, double> FrameStore::colourRange(FieldKind field) const
{
    const int first = size() < 2 ? 0 : std::max(1, size() / 10);
    const int count = std::min(LOOKED_AT, size() - first);
    std::pair<double, double> all{std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest()};
    for (int k = 0; k < count; ++k)
    {
        // Evenly, with the last one among them.
        const int index = size() - 1 - static_cast<int>(static_cast<long long>(k) * (size() - first) / count);
        const auto [low, high] = ::colourRange(*at(index), field);
        all = {std::min(all.first, low), std::max(all.second, high)};
    }
    return count > 0 ? all : std::pair{0.0, 1.0};
}
