#!/bin/bash
# Build a Debian/Ubuntu .deb of KStars inside the distro container the CI job
# provides (debian:trixie or ubuntu:24.04). Runs in the container, not in docker.
#
# Environment:
#   DISTRO    trixie | noble (informational; package availability is probed)
#   VERSION   upstream version, e.g. 3.8.7
#   REVISION  package revision, e.g. 2
#   SRC_DIR   KStars source directory (defaults to the checkout)
#   OUT_DIR   output directory for the .deb (defaults to ./out)
set -ex
export DEBIAN_FRONTEND=noninteractive

DISTRO=${DISTRO:-trixie}
VERSION=${VERSION:-3.8.7}
REVISION=${REVISION:-1}
OUT_DIR=${OUT_DIR:-$PWD/out}
SRC_DIR=${SRC_DIR:-$PWD}

apt-get update -qq
install_pkgs()
{
    for pkg in "$@"; do
        apt-get install -y --no-install-recommends "$pkg" ||
            echo "WARNING: $pkg not available on $DISTRO, skipping"
    done
}

# Qt6 + KF6 REQUIRED components plus the optional libs the package should carry.
# qt6-base-dev-tools provides qtpaths6, which ECM's KDEInstallDirs6 needs.
install_pkgs build-essential cmake ninja-build extra-cmake-modules ca-certificates git \
    qt6-base-dev qt6-base-dev-tools qt6-declarative-dev qt6-svg-dev qt6-websockets-dev \
    qt6-graphs-dev qt6-quick3d-dev \
    libkf6config-dev libkf6configwidgets-dev libkf6crash-dev libkf6widgetsaddons-dev \
    libkf6newstuff-dev libkf6i18n-dev libkf6kio-dev libkf6xmlgui-dev \
    libkf6plotting-dev libkf6notifications-dev libkf6notifyconfig-dev libkf6dbusaddons-dev \
    libcfitsio-dev wcslib-dev libraw-dev libnova-dev libopencv-dev \
    libgsl-dev libeigen3-dev zlib1g-dev libusb-1.0-0-dev libfftw3-dev libcurl4-openssl-dev

# ---- StellarSolver ----
# The distros only package 2.6; KStars master needs the 2.8 API. Build it from
# source, the same version the Arch package ships.
rm -rf /tmp/stellarsolver
git clone --depth 1 --branch v2.8 https://github.com/rlancaste/stellarsolver.git /tmp/stellarsolver \
    || git clone --depth 1 --branch 2.8 https://github.com/rlancaste/stellarsolver.git /tmp/stellarsolver \
    || git clone --depth 1 https://github.com/rlancaste/stellarsolver.git /tmp/stellarsolver
cmake -B /tmp/stellarsolver/build -S /tmp/stellarsolver -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=OFF -DBUILD_SHARED_LIBS=OFF
cmake --build /tmp/stellarsolver/build -j"$(nproc)"
cmake --install /tmp/stellarsolver/build

# ---- INDI ----
# Build the same version the Arch package ships (2.2.5) from source, statically:
# the package then carries no INDI runtime dependency and cannot clash with the
# distro's INDI stack.
rm -rf /tmp/indi
git clone --depth 1 --branch v2.2.5 https://github.com/indilib/indi.git /tmp/indi \
    || git clone --depth 1 --branch 2.2.5 https://github.com/indilib/indi.git /tmp/indi
cmake -B /tmp/indi/build -S /tmp/indi -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DINDI_BUILD_DRIVERS=OFF -DINDI_BUILD_SERVER=OFF \
    -DINDI_BUILD_EXAMPLES=OFF -DINDI_BUILD_XISF=OFF
cmake --build /tmp/indi/build -j"$(nproc)"
cmake --install /tmp/indi/build
INDI_INC=$(find /usr/include /usr/local/include -name indiversion.h -printf '%h\n' 2>/dev/null | head -1)
INDI_LIB=$(find /usr/lib /usr/local/lib -name 'libindiclient.a' 2>/dev/null | head -1)
echo "INDI include: $INDI_INC  library: $INDI_LIB"

# ---- KStars ----
rm -rf /tmp/kstars-build
cmake -B /tmp/kstars-build -S "$SRC_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF -DBUILD_WITH_QT6=ON \
    -DINDI_INCLUDE_DIR=${INDI_INC} \
    -DINDI_CLIENT_LIBRARIES=${INDI_LIB}
cmake --build /tmp/kstars-build -j"$(nproc)"

rm -rf /tmp/stage
mkdir -p /tmp/stage
DESTDIR=/tmp/stage cmake --install /tmp/kstars-build --prefix /usr
strip /tmp/stage/usr/bin/kstars
find /tmp/stage -name '*.debug' -delete

# StellarSolver's cmake ignored BUILD_SHARED_LIBS and installed a shared library
# whose soname (libstellarsolver6.so.2) no distro package provides; ship it inside
# the .deb so the package stays self-contained and ldd() resolves it too.
mkdir -p /tmp/stage/usr/lib/x86_64-linux-gnu
cp -a /usr/local/lib/libstellarsolver6.so* /usr/lib/x86_64-linux-gnu/libstellarsolver6.so* \
    /tmp/stage/usr/lib/x86_64-linux-gnu/ 2>/dev/null || true

# ---- dependencies: ldd() of the built binary, mapped to distro packages ----
LD_LIBRARY_PATH=/tmp/stage/usr/lib/x86_64-linux-gnu ldd /tmp/stage/usr/bin/kstars |
    awk '$3 ~ /^\//{print $3}' | sort -u > /tmp/dep-paths
# Debian/Ubuntu are merged-usr: ldd reports /lib/... while the dpkg database
# stores /usr/lib/...
{ cat /tmp/dep-paths; sed 's|^/lib/|/usr/lib/|' /tmp/dep-paths; } | sort -u > /tmp/dep-paths2
dpkg -S $(tr '\n' ' ' < /tmp/dep-paths2) 2>/dev/null | grep -v "^diversion" | cut -d: -f1 |
    sort -u > /tmp/dep-ldd
{ cat /tmp/dep-ldd; echo hicolor-icon-theme; } | sort -u | while read -r pkg; do
    [ -n "$pkg" ] || continue
    if apt-cache show "$pkg" >/dev/null 2>&1; then
        echo "$pkg"
    fi
done > /tmp/dep-final
# NOTE: use a single -s. Recent coreutils (uutils, e.g. Ubuntu 26.04) reject a
# repeated '--serial' flag; the old -sd, -s form only worked by luck on Debian.
DEPS=$(paste -sd, < /tmp/dep-final | sed 's/,/, /g')
echo "Depends: $DEPS"

# ---- assemble the .deb ----
rm -rf /tmp/deb "$OUT_DIR"
mkdir -p /tmp/deb/DEBIAN "$OUT_DIR"
cp -a /tmp/stage/. /tmp/deb/
cat > /tmp/deb/DEBIAN/control <<EOF
Package: kstars-tizbac
Version: 5:${VERSION}-${REVISION}
Section: science
Priority: optional
Architecture: amd64
Depends: $DEPS
Recommends: libindi-plugins, indi-bin
Provides: kstars
Replaces: kstars, kstars-data
Maintainer: Tiziano Bacocco <tizbac2@gmail.com>
Description: Desktop planetarium with Ekos astrophotography suite (KStars master)
 KStars master branch build: manual dome hold in the Mount Model Tool, per-train
 pointing offset with reference-train measurement, Auto Center, tabbed main
 window, Bahtinov collimator, Live Stacker capture-button and webcast zoom,
 artificial flat-field tool with 3D preview (Qt Graphs), optional automatic
 non-sidereal mount tracking rate, and an experimental OpenGL core-profile
 skymap backend with GPU-projected tiled star/DSO rendering.
EOF
dpkg-deb --build --root-owner-group /tmp/deb "$OUT_DIR/kstars-tizbac_${VERSION}-${REVISION}_amd64.deb"
dpkg-deb --info "$OUT_DIR/kstars-tizbac_${VERSION}-${REVISION}_amd64.deb" | head -12
ls -la "$OUT_DIR"