# Third-party software

LG-Flow is licensed under GPL-3.0-or-later (see `LICENSE`). The Windows installer
and zip and the packages for Linux and the Mac also contain or link the following.

| Software | Used by | Licence | Source |
|---|---|---|---|
| Qt 6 (qtbase; on Linux also qtsvg, qtwayland and ICU) | `lgflow_app` | LGPL-3.0 or GPL-3.0 | https://download.qt.io/official_releases/qt/ |
| Atkinson Hyperlegible Next and Mono | `lgflow_app` | SIL Open Font License 1.1 (`OFL-*.txt`) | https://github.com/googlefonts/atkinson-hyperlegible-next, https://github.com/googlefonts/atkinson-hyperlegible-next-mono |
| SFML 3 and FreeType | `lgflow_ui` | zlib; FreeType License | https://www.sfml-dev.org, https://freetype.org |
| Gmsh | `lgflow`, `lgflow_app` | GPL-2.0-or-later (`gmsh.txt`) | https://gmsh.info/src/ |
| VTK and the libraries inside it | `lgflow_app` | BSD-3-Clause; the others are in the `VTK` folder of the licences | https://vtk.org/download/ |
| libxcb, libxkbcommon and Wayland (Linux package) | `lgflow_app` | MIT | https://xcb.freedesktop.org, https://xkbcommon.org, https://wayland.freedesktop.org |
| Eigen | all programs | MPL-2.0 | https://eigen.tuxfamily.org |

The fonts are static Regular and Bold instances of the original variable fonts.
