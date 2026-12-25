#pragma once

/**
 * @brief True if the graphics driver offers OpenGL 3.2, which the 3D view needs.
 *
 * Asks Windows directly, because VTK's own check first sets up a full VTK window, which can
 * hang on a driver with OpenGL 1.1 only. Elsewhere this is true and VTK decides.
 */
[[nodiscard]] bool hasModernOpenGL();
