#pragma once

#include <filesystem>
#include <string>
#include <vector>

/**
 * @brief One runnable case found by CaseCatalog::scan().
 */
struct CaseEntry
{
    std::string path;          ///< Config path, usable from the working directory.
    std::string title;         ///< Display title (`case.title` or "<folder> / <stem>").
    int         Nx      = 0;   ///< Cells in x (`mesh.Nx`).
    int         Ny      = 0;   ///< Cells in y (`mesh.Ny`).
    double      Re      = 0.0; ///< Reynolds number, `mesh.Ly / solver.nu` (U_ref = 1).
    int         maxIter = 0;   ///< Iteration limit (`solver.max_iter`, default 3000).
};

/**
 * @brief Discovers the structured-mesh case configs that the GUI can run.
 */
class CaseCatalog
{
public:
    /**
     * @brief Whether the name ends like that of a case: `.cfg`, or `.lgflow`, which the installer
     *        links to the app. The contents are the same.
     */
    [[nodiscard]] static bool isCaseFile(const std::filesystem::path& file);

    /**
     * @brief Recursively scans a directory for runnable case files.
     *
     * A config is runnable when it defines `mesh.Nx` and `mesh.Ny` and has no
     * `mesh.file` (unstructured cases).
     * Skipped files are logged once at info
     * level with the reason; files that fail to parse are logged as warnings.
     * Never throws for bad files or a missing root.
     *
     * @param casesRoot Directory to scan (for example "cases").
     * @param withShapes Whether to list cases with a `shape.type`, which need the
     *                   unstructured solver.
     * @return Entries sorted by path; empty if the root is missing or empty.
     */
    [[nodiscard]] static std::vector<CaseEntry> scan(const std::filesystem::path& casesRoot,
                                                     bool withShapes = false);
};
