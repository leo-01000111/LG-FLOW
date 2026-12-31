#!/usr/bin/env bash
# Packs a Release build into lgflow-<version>-mac-arm64.zip with LG-Flow.app inside.
#
#   packaging/mac/package.sh [version]
#
# The application is signed for this computer only ("ad hoc"), so macOS asks before the first start.
set -euo pipefail
cd "$(dirname "$0")/../.."
build=${BUILD_DIR:-build}
number=$(sed -n 's/^project(LG-Flow VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
version=${1:-$number-$(git rev-parse --short HEAD)}
cached() { sed -n "s/^$1:[^=]*=//p" "$build/CMakeCache.txt"; }

qt=$(cached Qt6_DIR)
qt=${qt%/lib/cmake/Qt6}
vtk=$(cached VTK_DIR)
name=lgflow-$version-mac-arm64
stage=$build/package/$name
app=$stage/LG-Flow.app
rm -rf "${stage:?}"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources/licenses"

for program in lgflow lgflow_validate_lid lgflow_app; do
    cp "$build/$program" "$app/Contents/MacOS/"
done
sips -s format icns src/app/lgflow.ico --out "$app/Contents/Resources/lgflow.icns" > /dev/null
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>LG-Flow</string>
    <key>CFBundleExecutable</key><string>lgflow_app</string>
    <key>CFBundleIdentifier</key><string>eu.leongorecki.lgflow</string>
    <key>CFBundleIconFile</key><string>lgflow</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$number</string>
    <key>CFBundleVersion</key><string>$number</string>
    <key>LSMinimumSystemVersion</key><string>13.3</string>
    <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST
cp -R cases "$app/Contents/Resources/"
cp src/app/fonts/OFL-*.txt "$app/Contents/Resources/licenses/"
cp packaging/windows/gmsh-licence.txt "$app/Contents/Resources/licenses/gmsh.txt"
cp packaging/licenses/Qt-*.txt "$app/Contents/Resources/licenses/"
if [ -d "$vtk/../licenses/VTK" ]; then
    cp -R "$vtk/../licenses/VTK" "$app/Contents/Resources/licenses/"
else
    cp "$vtk/copyright" "$app/Contents/Resources/licenses/VTK.txt"
fi

"$qt/bin/macdeployqt" "$app" -verbose=1 "-libpath=$vtk/../../lib" \
    "-executable=$app/Contents/MacOS/lgflow" "-executable=$app/Contents/MacOS/lgflow_validate_lid"
# Only the libraries in the application may be found, not those of the build.
for program in "$app"/Contents/MacOS/*; do
    otool -l "$program" | awk '/LC_RPATH/ { getline; getline; print $2 }' |
        while read -r path; do install_name_tool -delete_rpath "$path" "$program"; done
    install_name_tool -add_rpath @executable_path/../Frameworks "$program"
done
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"

cp LICENSE README.md CHANGELOG.md THIRD-PARTY.md "$stage/"
(cd "$build/package" && ditto -c -k --keepParent "$name" "$name.zip")
ls -lh "$build/package/$name.zip"
