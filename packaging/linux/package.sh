#!/usr/bin/env bash
# Packs a Release build into lgflow-<version>-linux-x64.tar.gz, with the libraries that a
# desktop does not have already: Qt, Gmsh, VTK and a few of X11. Needs patchelf.
#
#   packaging/linux/package.sh [version]
#
# Configure with -DLGFLOW_NATIVE=OFF, or the programs only run on processors like this one.
set -euo pipefail
cd "$(dirname "$0")/../.."
build=${BUILD_DIR:-build}
number=$(sed -n 's/^project(LG-Flow VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
version=${1:-$number-$(git rev-parse --short HEAD)}
cached() { sed -n "s/^$1:[^=]*=//p" "$build/CMakeCache.txt"; }

if [ "$(cached LGFLOW_NATIVE)" != OFF ]; then
    echo "configure with -DLGFLOW_NATIVE=OFF first" >&2
    exit 1
fi
qt=$(cached Qt6_DIR)
qt=${qt%/lib/cmake/Qt6}
vtk=$(cached VTK_DIR)
name=lgflow-$version-linux-x64
stage=$build/package/$name
rm -rf "${stage:?}"
mkdir -p "$stage/lib" "$stage/licenses"

for program in lgflow lgflow_validate_lid; do
    cp "$build/$program" "$stage/"
done
cp "$(find "$build" -name lgflow_app -type f -perm -u+x | head -1)" "$stage/"
# These are loaded by name.
for plugin in platforms/libqxcb platforms/libqoffscreen platforms/libqwayland-generic \
    platforms/libqwayland-egl imageformats/libqsvg iconengines/libqsvgicon \
    tls/libqopensslbackend xcbglintegrations/libqxcb-glx-integration \
    xcbglintegrations/libqxcb-egl-integration platformthemes/libqgtk3 \
    platformthemes/libqxdgdesktopportal wayland-shell-integration/libxdg-shell \
    wayland-decoration-client/libbradient \
    wayland-graphics-integration-client/libqt-plugin-wayland-egl; do
    if [ -f "$qt/plugins/$plugin.so" ]; then
        mkdir -p "$stage/plugins/$(dirname "$plugin")"
        cp "$qt/plugins/$plugin.so" "$stage/plugins/$plugin.so"
    fi
done
printf '[Paths]\nPrefix = .\nPlugins = plugins\n' > "$stage/qt.conf"

# From the build machine: what Qt, Gmsh and VTK bring, and the parts of X11 that a system
# only has when some other program needed them.
export LD_LIBRARY_PATH="$qt/lib:$(dirname "$(cached GMSH_LIBRARY)"):$vtk/../../lib"
find "$stage" -type f \( -name '*.so' -o -perm -u+x \) -print0 | xargs -0 -n1 ldd 2>/dev/null |
    awk '$2 == "=>" && $3 ~ /^\// { print $3 }' | sort -u |
    while read -r library; do
        case $(readlink -f "$library") in
            "$(readlink -f "$qt")"/* | */vcpkg/* | */vcpkg_installed/*) ;;
            */libxcb-*.so* | */libxkbcommon-x11.so*) ;;
            */libwayland-cursor.so* | */libwayland-egl.so*) ;;
            *) continue ;;
        esac
        cp -L "$library" "$stage/lib/"
        # The libraries of the system bring their licence along; the others are listed below.
        package=$(dpkg -S "$(readlink -f "$library")" 2>/dev/null | head -n1 | cut -d: -f1) || true
        if [ -n "$package" ]; then
            cp -L "/usr/share/doc/$package/copyright" "$stage/licenses/$package.txt"
        fi
    done
for program in lgflow lgflow_validate_lid lgflow_app; do
    patchelf --set-rpath '$ORIGIN/lib' "$stage/$program"
done
find "$stage/lib" -type f -exec patchelf --set-rpath '$ORIGIN' {} +
find "$stage/plugins" -type f -exec patchelf --set-rpath '$ORIGIN/../../lib' {} +
strip --strip-unneeded "$stage"/lgflow* "$stage"/lib/*
compgen -G "$stage/licenses/libxcb*" > /dev/null || { echo "missing the licence of libxcb" >&2; exit 1; }
for needed in libQt6Widgets libgmsh libvtkRenderingOpenGL2; do
    compgen -G "$stage/lib/$needed*" > /dev/null || { echo "missing $needed" >&2; exit 1; }
done

cp -r cases LICENSE README.md CHANGELOG.md THIRD-PARTY.md "$stage/"
cp src/app/fonts/OFL-*.txt "$stage/licenses/"
cp packaging/windows/gmsh-licence.txt "$stage/licenses/gmsh.txt"
cp packaging/licenses/*.txt "$stage/licenses/"
if [ -d "$vtk/../licenses/VTK" ]; then
    cp -r "$vtk/../licenses/VTK" "$stage/licenses/"
else
    cp "$vtk/copyright" "$stage/licenses/VTK.txt"
fi
tar -C "$build/package" -czf "$build/package/$name.tar.gz" "$name"
ls -lh "$build/package/$name.tar.gz"
