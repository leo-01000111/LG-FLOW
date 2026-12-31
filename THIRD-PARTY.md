# Third-party software

LG-Flow is licensed under GPL-3.0-or-later (see `LICENSE`). The Windows installer
and zip and the packages for Linux and the Mac also contain or link the following.

| Software | Used by | Licence | Source |
|---|---|---|---|
| Qt 6.8.3, unmodified (qtbase; on Linux also qtsvg and qtwayland) | `lgflow_app` | LGPL-3.0 (`Qt-LGPL-3.0.txt`) or GPL-3.0; the code inside it in `Qt-third-party.txt` | https://download.qt.io/archive/qt/6.8/6.8.3/ |
| ICU 73 (Linux package) | `lgflow_app` | Unicode License (`ICU.txt`) | https://github.com/unicode-org/icu |
| Atkinson Hyperlegible Next and Mono | `lgflow_app` | SIL Open Font License 1.1 (`OFL-*.txt`) | https://github.com/googlefonts/atkinson-hyperlegible-next, https://github.com/googlefonts/atkinson-hyperlegible-next-mono |
| SFML 3 with FreeType, HarfBuzz, SheenBidi, Brotli, bzip2, libpng and zlib (Windows zip) | `lgflow_ui` | zlib; the others in the file of the same name | https://www.sfml-dev.org |
| Gmsh 4.15.1, with changes to its build files | `lgflow`, `lgflow_app` | GPL-2.0-or-later (`gmsh.txt`) | https://gmsh.info/src/gmsh-4.15.1-source.tgz |
| VTK and the libraries inside it | `lgflow_app` | BSD-3-Clause; the others are in the `VTK` folder of the licences | https://vtk.org/download/ |
| libxcb, libxkbcommon and Wayland (Linux package) | `lgflow_app` | MIT (`libx*.txt`, `libwayland*.txt`) | https://xcb.freedesktop.org, https://xkbcommon.org, https://wayland.freedesktop.org |
| Eigen | all programs | MPL-2.0 | https://eigen.tuxfamily.org |

The licence files are in the `licenses` folder of each package, on the Mac inside
LG-Flow.app under `Contents/Resources`.

The Qt libraries are separate files that the programs load when they start, so they can
be replaced by another build of Qt 6.

Gmsh is built from the source above with the patches and options in
`packaging/vcpkg/gmsh` of the LG-Flow source at the same version.

The fonts are static Regular and Bold instances of the original variable fonts.
