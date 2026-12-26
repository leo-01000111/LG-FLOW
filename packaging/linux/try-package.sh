#!/usr/bin/env bash
# Runs a package on a system that has none of the build tools. For CI, as root in a container:
#   docker run --rm -v "$PWD:/work" ubuntu:24.04 /work/packaging/linux/try-package.sh /work/<tar.gz>
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
# What desktops have, or the README asks for.
apt-get install -y -qq libopengl0 libgssapi-krb5-2 libgl1 libegl1 libfontconfig1 libdbus-1-3 libxkbcommon0 libx11-xcb1 \
    libglib2.0-0t64 libgl1-mesa-dri xvfb xauth > /dev/null
tar -xzf "$1" -C /opt
cd /opt/lgflow-*
missing=$(find . -type f \( -name '*.so*' -o -perm -u+x \) ! -name 'libqgtk3.so' ! -name '*wayland*' \
    -exec ldd {} + 2>/dev/null | grep 'not found' | sort -u || true)
if [ -n "$missing" ]; then
    echo "the package lacks libraries:"
    echo "$missing"
    exit 1
fi
./lgflow --check
sed 's/^solver.max_iter.*/solver.max_iter = 5/' cases/doughnut/case.cfg > cases/doughnut/short.cfg
./lgflow cases/doughnut/short.cfg
# On a screen, through X11, with a 3D case.
xvfb-run -a -s '-screen 0 1600x1000x24' ./lgflow_app --screenshot /tmp/app.png \
    --case cases/heated_cube/case_ra1e5.cfg --run 5
cp /tmp/app.png "$(dirname "$1")/linux-app.png"
