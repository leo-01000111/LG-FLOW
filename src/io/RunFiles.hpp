#pragma once

#include "utils/Config.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

class Checkpoint;

/** @brief Name of the restart file in `output.dir`. */
inline constexpr const char* RESTART_FILE = "restart.lgf";

/**
 * @brief The step at which a run ends.
 *
 * `solver.max_iter` counts from the start of the run, so a run that was cut off ends where it would have. One that
 * had already done all of them takes as many again.
 * @param done  Steps before this start; 0 for a new run.
 * @param limit `solver.max_iter`.
 */
[[nodiscard]] int lastStep(int done, int limit);

/**
 * @brief Opens a table of a run, such as history.csv.
 * @param header First line.
 * @param upTo   Of a run that goes on: rows whose first number is larger are dropped, as they came after the state it
 *               starts from, and the rest stays. Nothing starts a new table.
 * @throws std::runtime_error if it cannot be written.
 */
[[nodiscard]] std::ofstream openTable(const std::filesystem::path& file, const std::string& header,
                                      std::optional<double> upTo);

/**
 * @brief Saves the state of a run now and then and at the end, in restart.lgf.
 *
 * `output.restart_minutes` (10) is the time between two saves; 0 writes none at all. A save that fails only
 * gives a warning. Any solver with canContinue() and save() will do.
 */
class Autosave
{
public:
    /** @brief Starts the clock. @throws std::invalid_argument for a negative time. */
    explicit Autosave(const Config& config);

    /** @brief Removes the file of an earlier run, which must not pass for this one. */
    void clear() const;

    /**
     * @brief Saves if it is time to. To be called after every step.
     * @param tables Of the run. They are written out first, so that after a kill they reach as far as the state.
     */
    template <typename Solver, typename... Tables>
    void step(const Solver& solver, Tables&... tables)
    {
        if (!(m_minutes > 0.0)
            || std::chrono::steady_clock::now() - m_last < std::chrono::duration<double>(60.0 * m_minutes))
            return;
        (tables.flush(), ...);
        finish(solver);
    }

    /** @brief Saves now. */
    template <typename Solver>
    void finish(const Solver& solver)
    {
        if (m_minutes > 0.0 && solver.canContinue())
            write(solver.save());
        m_last = std::chrono::steady_clock::now();
    }

private:
    void write(const Checkpoint& checkpoint) const;

    std::filesystem::path                 m_file;
    double                                m_minutes{10.0};
    std::chrono::steady_clock::time_point m_last{std::chrono::steady_clock::now()};
};
