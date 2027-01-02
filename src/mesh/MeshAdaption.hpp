#pragma once

#include "mesh/MeshRefinement.hpp"
#include "mesh/MeshTraits.hpp"
#include "mesh/VolumeRefinement.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

/**
 * @brief Decides when and where the mesh of a steady run changes, from the flow so far.
 *
 * With `mesh.adapt` = true, every `mesh.adapt_every` (100) steps the cells in which a quantity changes
 * much are split, up to `mesh.adapt_levels` (2) times, and those in which it changes little are joined
 * again. The measure is the gradient times the size of the cell, over its mean over the area or volume: above
 * `mesh.adapt_refine` (2) a cell is split, below `mesh.adapt_coarsen` (0.5) joined. The quantity is
 * `mesh.adapt_by`: pressure, velocity, temperature, or auto (default) for the one that suits
 * the solver. It ends when next to nothing changes, or after MOST changes.
 */
template <int Dim>
class MeshAdaptionIn
{
public:
    using Mesh       = typename MeshTraits<Dim>::Mesh;
    using Vector     = typename MeshTraits<Dim>::Vector;
    using Refinement = std::conditional_t<Dim == 2, MeshRefinement, VolumeRefinement>;

    enum class Quantity
    {
        PRESSURE,
        VELOCITY,
        TEMPERATURE
    };
    /// The mesh stays as it is after this many changes.
    static constexpr int MOST = 10;

    /** @brief The values of a cell of the new mesh, from those of the old one. */
    struct Source
    {
        std::vector<CellId> cells;         ///< Of the old mesh.
        bool                split{false};  ///< It is a part of the only one of them.
        Vector              centre;        ///< Of the new cell, not turned around an axis.
    };

    /** @brief True for `mesh.adapt` = true. @throws std::invalid_argument if it is neither true nor false. */
    [[nodiscard]] static bool isEnabled(const Config& config);

    /** @brief Reads the settings. @param usual For `mesh.adapt_by` = auto. @throws std::invalid_argument for bad ones. */
    MeshAdaptionIn(const Config& config, Quantity usual);

    /** @brief Starts on a mesh, with a run that is at step 0. */
    void start(const Mesh& mesh);

    [[nodiscard]] Quantity quantity() const { return m_quantity; }
    /** @brief The mesh may still change, so the run cannot be over. */
    [[nodiscard]] bool isActive() const { return m_refinement != nullptr; }
    /** @brief True if the mesh should change now. @param settled The flow does not change any more. */
    [[nodiscard]] bool isTime(int step, bool settled) const;
    /** @brief How often the mesh was looked at. */
    [[nodiscard]] int count() const { return m_count; }
    /** @brief The mesh as it is now, not turned around an axis. Only while active, or right after change(). */
    [[nodiscard]] const Mesh& mesh() const { return m_mesh; }

    /**
     * @brief Changes the mesh.
     * @param step     Of the run.
     * @param gradient Size of the gradient of the quantity per cell, in any unit.
     * @return Where the values of the new cells come from; nothing if the mesh stayed the same.
     */
    [[nodiscard]] std::optional<std::vector<Source>> change(int step, std::span<const double> gradient);

private:
    std::unique_ptr<Refinement> m_refinement;  ///< Null when the mesh is to stay.
    Mesh                        m_mesh;
    Quantity                    m_quantity{Quantity::PRESSURE};
    int                         m_every{100};
    int                         m_levels{2};
    double                      m_refine{2.0};
    double                      m_coarsen{0.5};
    int                         m_count{0};
    int                         m_last{0};  ///< Step of the last change.
};

extern template class MeshAdaptionIn<2>;
extern template class MeshAdaptionIn<3>;

using MeshAdaption = MeshAdaptionIn<2>;

/** @brief Mean of a value over the cells that a new cell comes from. @param volume Per old cell. */
template <typename T, typename Source, typename Value>
[[nodiscard]] T meanOf(const Source& source, std::span<const double> volume, T zero,
                       const Value& value)
{
    double total = 0.0;
    for (const CellId cell : source.cells)
    {
        const double part = volume[static_cast<std::size_t>(toInt(cell))];
        zero += part * value(cell);
        total += part;
    }
    return zero / total;
}
