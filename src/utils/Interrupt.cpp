#include "utils/Interrupt.hpp"

#include <csignal>

namespace
{
volatile std::sig_atomic_t g_requested = 0;  // the only kind of variable a signal handler may set

extern "C" void onInterrupt(int)
{
    g_requested = 1;
    std::signal(SIGINT, SIG_DFL);
}
}  // namespace

void Interrupt::listen()
{
    g_requested = 0;
    std::signal(SIGINT, onInterrupt);
}

bool Interrupt::requested() { return g_requested != 0; }

void Interrupt::set(bool requested) { g_requested = requested ? 1 : 0; }
