#include "core/LogTap.hpp"

#include <iostream>
#include <streambuf>

namespace
{
constexpr int LIMIT = 30;  ///< A warning every step would flood the console.

struct Collected
{
    bool                     active{false};
    int                      total{0};
    std::string              line;
    std::vector<std::string> warnings;
};
thread_local Collected t_collected;

void feed(char c)
{
    Collected& collected = t_collected;
    if (!collected.active)
        return;
    if (c != '\n')
    {
        collected.line += c;
        return;
    }
    for (const char* tag : {"[WARN ] ", "[ERROR] "})
    {
        const auto at = collected.line.find(tag);
        if (at == std::string::npos)
            continue;
        if (++collected.total < LIMIT)
            collected.warnings.push_back(collected.line.substr(at + 8));
        else if (collected.total == LIMIT)
            collected.warnings.push_back("Further warnings of this run are not listed.");
    }
    collected.line.clear();
}

class Tee : public std::streambuf
{
public:
    explicit Tee(std::streambuf* target) : m_target(target) {}

protected:
    int_type overflow(int_type c) override
    {
        if (traits_type::eq_int_type(c, traits_type::eof()))
            return traits_type::not_eof(c);
        feed(traits_type::to_char_type(c));
        return m_target->sputc(traits_type::to_char_type(c));
    }

    std::streamsize xsputn(const char* s, std::streamsize n) override
    {
        for (std::streamsize k = 0; k < n; ++k)
            feed(s[k]);
        return m_target->sputn(s, n);
    }

    int sync() override { return m_target->pubsync(); }

private:
    std::streambuf* m_target;
};

/// Restores the original buffer before the streams are destroyed.
struct Installed
{
    std::streambuf* original{std::cout.rdbuf()};
    Tee             tee{original};
    Installed() { std::cout.rdbuf(&tee); }
    ~Installed() { std::cout.rdbuf(original); }
    Installed(const Installed&) = delete;
    Installed& operator=(const Installed&) = delete;
};
}  // namespace

void LogTap::install() { static Installed installed; }

LogTap::LogTap()
{
    install();
    t_collected = {};
    t_collected.active = true;
}

LogTap::~LogTap() { t_collected = {}; }

std::vector<std::string> LogTap::take()
{
    std::vector<std::string> out;
    out.swap(t_collected.warnings);
    return out;
}
