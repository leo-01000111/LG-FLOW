#include "io/CaseCatalog.hpp"

#include "solver/UnstructuredNavierStokesSolver.hpp"
#include "solver/Turbulence.hpp"
#include "utils/Config.hpp"
#include "utils/Logger.hpp"

#include <algorithm>
#include <exception>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
/// Default iteration limit, same as NavierStokesSolver and the GUI.
constexpr int DEFAULT_MAX_ITER = 3000;
}  // namespace

bool CaseCatalog::isCaseFile(const fs::path& file)
{
    // Not string(), which fails on names outside the local code page.
    std::u8string ending = file.extension().u8string();
    for (char8_t& c : ending)
        if (c >= u8'A' && c <= u8'Z')
            c = static_cast<char8_t>(c - u8'A' + u8'a');
    return ending == u8".cfg" || ending == u8".lgflow";
}

std::vector<CaseEntry> CaseCatalog::scan(const fs::path& casesRoot, bool withShapes)
{
    std::vector<CaseEntry> entries;

    std::error_code ec;
    if (!fs::is_directory(casesRoot, ec))
        return entries;

    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(casesRoot, ec), end; !ec && it != end;
         it.increment(ec))
    {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc) && isCaseFile(it->path()))
            files.push_back(it->path());
    }
    if (ec)
        Logger::get().warn("CaseCatalog: error while scanning '" + casesRoot.string() +
                           "': " + ec.message());

    // Sort on the generic (forward-slash) string so the order is the same everywhere.
    std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) {
        return a.generic_string() < b.generic_string();
    });

    for (const fs::path& file : files)
    {
        const std::string path = file.generic_string();
        Config cfg;
        try
        {
            cfg.load(path);

            if (!withShapes && VolumeNavierStokesSolver::isNeeded(cfg))
            {
                Logger::get().info("CaseCatalog: skipping '" + path + "' (3D)");
                continue;
            }
            const bool volumeFile =
                cfg.has("mesh.file") && VolumeNavierStokesSolver::isNeeded(cfg);
            if (cfg.has("mesh.file") && !volumeFile)
            {
                Logger::get().info("CaseCatalog: skipping '" + path +
                                   "' (2D mesh file)");
                continue;
            }
            if (!withShapes && UnstructuredNavierStokesSolver::isNeeded(cfg))
            {
                Logger::get().info("CaseCatalog: skipping '" + path +
                                   "' (a shape in the domain, heat or turbulence)");
                continue;
            }
            if (!volumeFile && (!cfg.has("mesh.Nx") || !cfg.has("mesh.Ny")))
            {
                Logger::get().info("CaseCatalog: skipping '" + path +
                                   "' (mesh.Nx or mesh.Ny missing)");
                continue;
            }

            const double nu = cfg.get<double>("solver.nu", 0.01);
            if (!(nu > 0.0))
            {
                Logger::get().info("CaseCatalog: skipping '" + path +
                                   "' (solver.nu must be positive to derive Re)");
                continue;
            }

            CaseEntry entry;
            entry.path    = path;
            entry.Nx      = cfg.get<int>("mesh.Nx", 0);
            entry.Ny      = cfg.get<int>("mesh.Ny", 0);
            entry.maxIter = cfg.get<int>("solver.max_iter", DEFAULT_MAX_ITER);
            // Same convention as the GUI override: nu = Ly / Re, U_ref = 1.
            entry.Re      = cfg.get<double>("mesh.Ly", 1.0) / nu;

            entry.title = cfg.get<std::string>("case.title", std::string());
            if (entry.title.empty())
            {
                entry.title = file.parent_path().filename().string() + " / " +
                              file.stem().string();
            }
            entries.push_back(std::move(entry));
        }
        catch (const std::exception& ex)
        {
            Logger::get().warn("CaseCatalog: skipping '" + path + "': " + ex.what());
        }
    }

    return entries;
}
