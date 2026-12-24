#pragma once

#include <string>
#include <vector>

/**
 * @brief Collects the warnings and errors the solver logs on one thread.
 *
 * Logger writes to std::cout and has no hook, so a forwarding stream buffer is
 * put in front of it once. Output still reaches the console unchanged.
 */
class LogTap
{
public:
    /** @brief Starts collecting on the calling thread. */
    LogTap();
    /** @brief Stops collecting. */
    ~LogTap();
    LogTap(const LogTap&) = delete;
    LogTap& operator=(const LogTap&) = delete;

    /** @brief Installs the buffer; call before other threads start logging. */
    static void install();

    /** @brief Warnings since the last call, at most a few dozen per tap. */
    [[nodiscard]] std::vector<std::string> take();
};
