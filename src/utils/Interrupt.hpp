#pragma once

/**
 * @brief Ctrl+C as a request to finish instead of an end at once.
 *
 * The solvers look at requested() between their steps, so the results up to then can be written.
 * A second Ctrl+C ends the program as usual.
 */
namespace Interrupt
{
/** @brief From now on Ctrl+C only sets the request. */
void listen();

/** @brief Whether Ctrl+C was pressed since listen(). */
[[nodiscard]] bool requested();

/** @brief Sets or withdraws the request, for tests. */
void set(bool requested);
}  // namespace Interrupt
