#pragma once

#include "core/FlowGrid.hpp"
#include "core/SolverWorker.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

/**
 * @brief The frames of a run in time, as many as fit in a fixed amount of memory.
 *
 * When they no longer fit, every second one goes, so that the rest still covers the whole run evenly. The newest
 * one always stays. Values are kept in single precision. A copy shares the frames with the original.
 */
class FrameStore
{
public:
    static constexpr std::size_t BUDGET = std::size_t{512} << 20;  ///< [bytes]

    /** @param budget Memory for the frames [bytes]. */
    explicit FrameStore(std::size_t budget);
    FrameStore() = default;

    /** @brief Keeps a frame. Steady ones, the start of a run and steps before the last frame are passed over. */
    void add(const FlowSnapshot& snapshot);

    [[nodiscard]] int size() const;
    /** @brief Memory that the frames take [bytes]. */
    [[nodiscard]] std::size_t bytes() const;
    /** @brief Time of a frame since the start of the run [s]. @param index From 0. */
    [[nodiscard]] double time(int index) const;
    /** @brief Time step of a frame. @param index From 0. */
    [[nodiscard]] int step(int index) const;
    /** @brief A frame as the solver sent it, without residuals and warnings. @param index From 0. */
    [[nodiscard]] SnapshotPtr at(int index) const;

    /**
     * @brief Ends of a colour bar that suits all frames.
     *
     * Looks at some of them only, and not at the first tenth: a flow set going at once has a very high pressure then.
     */
    [[nodiscard]] std::pair<double, double> colourRange(FieldKind field) const;

private:
    struct Frame
    {
        std::shared_ptr<const FlowSnapshot> rest;  ///< Everything but the values of the cells.
        std::vector<std::vector<float>>     values;  ///< In the order of eachField().
        std::vector<std::array<float, 4>>   streamlines;
        std::size_t                         bytes{0};
    };

    void dropLast();

    std::size_t                               m_budget{BUDGET};
    std::size_t                               m_bytes{0};
    int                                       m_every{1};  ///< Steps between frames.
    std::vector<std::shared_ptr<const Frame>> m_frames;
};
