#include "utils/Parallel.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
constexpr int MOST_BY_DEFAULT = 8;
constexpr int MOST            = 256;
/// Below this, waking the threads takes longer than the work.
constexpr int SMALLEST_RANGE = 2000;
/// Pieces per thread, so that a thread that was held up does not delay the others much.
constexpr int PIECES = 4;

thread_local bool insideTask = false;

class Pool
{
public:
    explicit Pool(int others)
    {
        for (int k = 0; k < others; ++k)
            m_threads.emplace_back([this] { wait(); });
    }

    ~Pool()
    {
        {
            const std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        m_wake.notify_all();
        for (std::thread& thread : m_threads)
            thread.join();
    }

    Pool(const Pool&)            = delete;
    Pool& operator=(const Pool&) = delete;

    [[nodiscard]] int size() const { return static_cast<int>(m_threads.size()) + 1; }

    void run(int count, const std::function<void(int)>& task)
    {
        {
            const std::lock_guard lock(m_mutex);
            m_task  = &task;
            m_count = count;
            m_next  = 0;
            m_error = nullptr;
            m_busy  = static_cast<int>(m_threads.size());
            ++m_round;
        }
        m_wake.notify_all();
        work();
        std::unique_lock lock(m_mutex);
        m_done.wait(lock, [this] { return m_busy == 0; });
        m_task = nullptr;
        if (m_error)
            std::rethrow_exception(m_error);
    }

private:
    void work()
    {
        insideTask = true;
        for (int k = m_next++; k < m_count; k = m_next++)
        {
            try
            {
                (*m_task)(k);
            }
            catch (...)
            {
                const std::lock_guard lock(m_mutex);
                if (!m_error)
                    m_error = std::current_exception();
            }
        }
        insideTask = false;
    }

    void wait()
    {
        long long seen = 0;
        for (;;)
        {
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [&] { return m_stop || m_round != seen; });
                if (m_stop)
                    return;
                seen = m_round;
            }
            work();
            const std::lock_guard lock(m_mutex);
            if (--m_busy == 0)
                m_done.notify_one();
        }
    }

    std::vector<std::thread>        m_threads;
    std::mutex                      m_mutex;
    std::condition_variable         m_wake, m_done;
    const std::function<void(int)>* m_task{nullptr};
    int                             m_count{0};
    std::atomic<int>                m_next{0};
    int                             m_busy{0};
    long long                       m_round{0};
    bool                            m_stop{false};
    std::exception_ptr              m_error;
};

int defaultThreads()
{
    // Two logical cores usually share one real one, and memory is the limit well before that.
    const int logical = static_cast<int>(std::thread::hardware_concurrency());
    return std::clamp(logical / 2, 1, MOST_BY_DEFAULT);
}

std::mutex            usePool;  ///< Held while the pool works or changes.
std::atomic<int>      wanted{0};
std::unique_ptr<Pool> pool;
}  // namespace

int Parallel::threads() { return wanted > 0 ? wanted.load() : defaultThreads(); }

void Parallel::setThreads(int count)
{
    if (count < 0 || count > MOST)
        throw std::invalid_argument("Parallel: the number of threads must be 0 to 256");
    wanted = count;
}

void Parallel::run(int count, const std::function<void(int)>& task)
{
    std::unique_lock lock(usePool, std::defer_lock);
    const int        size = threads();
    if (count < 2 || size < 2 || insideTask || !lock.try_lock())
    {
        for (int k = 0; k < count; ++k)
            task(k);
        return;
    }
    if (!pool || pool->size() != size)
    {
        pool.reset();
        pool = std::make_unique<Pool>(size - 1);
    }
    pool->run(count, task);
}

void Parallel::forRange(int size, const std::function<void(int, int)>& body)
{
    const int count = threads();
    if (size < SMALLEST_RANGE || count < 2)
    {
        body(0, size);
        return;
    }
    const long long pieces = static_cast<long long>(count) * PIECES;
    run(static_cast<int>(pieces), [&](int k) {
        body(static_cast<int>(size * static_cast<long long>(k) / pieces),
             static_cast<int>(size * (k + 1LL) / pieces));
    });
}
