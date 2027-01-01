#pragma once

#include "mesh/MeshTraits.hpp"
#include "utils/Config.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief The state of a run, to go on from it later as if it had never stopped.
 *
 * Named lists of numbers. What they mean is up to the solver that fills them with its save() and takes
 * them back with its resume(). The mesh is in it too, as Gmsh does not make the same one twice.
 */
class Checkpoint
{
public:
    /** @brief An empty one. @param kind Solver it is for. */
    explicit Checkpoint(std::string kind) : m_kind(std::move(kind)) {}

    [[nodiscard]] const std::string& kind() const { return m_kind; }

    void set(const std::string& name, std::vector<double> values);
    void set(const std::string& name, double value);

    [[nodiscard]] bool has(const std::string& name) const;
    /** @brief A list of any length. @throws std::runtime_error if it is missing. */
    [[nodiscard]] const std::vector<double>& list(const std::string& name) const;
    /** @brief A list. @throws std::runtime_error if it is missing or has another length. */
    [[nodiscard]] const std::vector<double>& list(const std::string& name, std::size_t length) const;
    /** @brief A single number. @throws std::runtime_error if it is missing. */
    [[nodiscard]] double number(const std::string& name) const;
    /** @brief The same as a whole number. */
    [[nodiscard]] int count(const std::string& name) const;

    /**
     * @brief Writes the file. A kill during that leaves the one before.
     * @throws std::runtime_error if it cannot be written.
     */
    void write(const std::filesystem::path& file) const;
    /** @brief Reads a file. @throws std::runtime_error if it is missing, cut off or not a restart file. */
    [[nodiscard]] static Checkpoint read(const std::filesystem::path& file);

private:
    std::string                                m_kind;
    std::map<std::string, std::vector<double>> m_lists;
};

/** @brief The numbers of small vectors one after the other. @param at Gives the vector of an index. */
template <int N, typename At>
[[nodiscard]] std::vector<double> flattened(int count, const At& at)
{
    std::vector<double> values;
    values.reserve(static_cast<std::size_t>(count) * N);
    for (int c = 0; c < count; ++c)
    {
        const auto& v = at(c);
        for (int k = 0; k < N; ++k)
            values.push_back(v[k]);
    }
    return values;
}

/** @brief One of the small vectors that flattened() put in a list, as an Eigen vector. */
template <typename Vector>
[[nodiscard]] Vector unflattened(std::span<const double> values, int index)
{
    Vector    v;
    const int size = static_cast<int>(v.size());
    for (int k = 0; k < size; ++k)
        v[k] = values[static_cast<std::size_t>(index * size + k)];
    return v;
}

/**
 * @brief Adds a mesh to a state.
 * @param config Of the case, for savedMesh() to notice when it asks for another mesh.
 * @param name   Of the mesh in the state.
 */
template <int Dim>
void saveMesh(Checkpoint& checkpoint, const typename MeshTraits<Dim>::Mesh& mesh, const Config& config,
              const std::string& name = "mesh");

/**
 * @brief The mesh of a state, with the same numbers for nodes, faces and cells.
 * @return Nothing if there is none, or if the settings of the mesh or the files it is made from are others by now.
 * @throws std::runtime_error if it is damaged.
 */
template <int Dim>
[[nodiscard]] std::optional<typename MeshTraits<Dim>::Mesh> savedMesh(const Checkpoint& checkpoint,
                                                                      const Config&     config,
                                                                      const std::string& name = "mesh");

/** @brief Compares a mesh with the one of a state. @throws std::runtime_error if it is another one. */
template <int Dim>
void requireSameMesh(const Checkpoint& checkpoint, const typename MeshTraits<Dim>::Mesh& mesh,
                     const std::string& name = "mesh");
