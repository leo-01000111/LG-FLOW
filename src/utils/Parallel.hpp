#pragma once

#include <functional>

/**
 * @brief Work shared between threads that are kept for the life of the program.
 *
 * Every task must write to memory of its own, so that a result never depends on the number of
 * threads. Calls from inside a task, and calls while another thread is using the pool, simply
 * run on the calling thread.
 */
namespace Parallel
{
/** @brief Threads in use, the calling one included. Starts as half the logical cores, 8 at most. */
[[nodiscard]] int threads();

/**
 * @brief Sets the number of threads.
 * @param count 0 for the default, 1 for no other threads.
 * @throws std::invalid_argument if it is negative or above 256.
 */
void setThreads(int count);

/**
 * @brief Calls task(0) to task(count - 1), in any order, and waits for all of them.
 * @throws Whatever the first task to fail threw, after the others have finished.
 */
void run(int count, const std::function<void(int)>& task);

/**
 * @brief Calls body(first, last) for pieces that together cover 0 to size - 1.
 *
 * Runs in one piece if there is too little work to share.
 */
void forRange(int size, const std::function<void(int, int)>& body);
}  // namespace Parallel
