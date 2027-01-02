#pragma once

/** @brief What a cell of a mesh is to become. */
enum class CellChange
{
    KEEP,
    REFINE,
    COARSEN
};
