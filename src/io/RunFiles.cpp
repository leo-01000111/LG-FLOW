#include "io/RunFiles.hpp"

#include "io/Checkpoint.hpp"
#include "utils/Logger.hpp"

#include <exception>
#include <stdexcept>
#include <vector>

int lastStep(int done, int limit) { return done < limit ? limit : done + limit; }

std::ofstream openTable(const std::filesystem::path& file, const std::string& header, std::optional<double> upTo)
{
    std::vector<std::string> kept;
    if (upTo)
    {
        std::ifstream old(file);
        std::string   line;
        // A table with other columns cannot be continued.
        if (std::getline(old, line) && line == header)
            while (std::getline(old, line))
            {
                try
                {
                    if (std::stod(line) > *upTo)
                        break;
                }
                catch (const std::exception&)
                {
                    break;  // a line that a kill cut off
                }
                kept.push_back(line);
            }
    }
    std::ofstream out(file);
    if (!out)
        throw std::runtime_error("cannot write to '" + file.string() + "'");
    out << header << '\n';
    for (const std::string& line : kept)
        out << line << '\n';
    return out;
}

Autosave::Autosave(const Config& config)
    : m_file(std::filesystem::path(config.get<std::string>("output.dir", "output")) / RESTART_FILE),
      m_minutes(config.get<double>("output.restart_minutes", 10.0))
{
    if (!(m_minutes >= 0.0))
        throw std::invalid_argument("output.restart_minutes must be >= 0");
}

void Autosave::clear() const
{
    std::error_code ignored;
    std::filesystem::remove(m_file, ignored);
}

void Autosave::write(const Checkpoint& checkpoint) const
{
    try
    {
        checkpoint.write(m_file);
    }
    catch (const std::exception& e)
    {
        Logger::get().warn(std::string("The state of the run was not saved: ") + e.what());
    }
}
