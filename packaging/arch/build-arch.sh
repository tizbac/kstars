#!/bin/bash
# Build the Arch package inside an archlinux container (CI job container).
# makepkg refuses to run as root, so dependencies are installed as root and the
# build itself runs as an unprivileged user.
#
# Environment:
#   TAG  git tag to build, e.g. v3.8.7-2 (used to resolve SRC_COMMIT)
set -ex

TAG=${TAG:?TAG must be set}
REPO_URL=${REPO_URL:-https://github.com/tizbac/kstars.git}

# Dependencies of packaging/arch/PKGBUILD (makepkg --syncdeps needs root).
# ca-certificates/curl are needed by makepkg to fetch the source tarball;
# zstd by makepkg's default package compression.
pacman -Sy --needed --noconfirm \
    base-devel git cmake ninja extra-cmake-modules eigen \
    ca-certificates curl zstd \
    breeze-icons cfitsio gsl kconfig kconfigwidgets kcoreaddons kdbusaddons ki18n \
    kio knewstuff knotifyconfig kplotting kwidgetsaddons kxmlgui \
    libindi libraw libxisf opencv qt6-base qt6-declarative qt6-graphs qt6-svg \
    qt6-websockets qtkeychain-qt6 stellarsolver wcslib zlib

# Resolve the tag to a commit so the PKGBUILD can fetch the exact tarball.
SRC_COMMIT=$(git ls-remote "$REPO_URL" "refs/tags/${TAG}" | awk '{print $1}')
if [ -z "$SRC_COMMIT" ]; then
    echo "TAG $TAG not found in $REPO_URL" >&2
    exit 1
fi
PKGVER=${TAG#v}
PKGVER=${PKGVER%-*}
PKGREL=${TAG##*-}

WORK=/tmp/archpkg
rm -rf "$WORK"
mkdir -p "$WORK"
cp packaging/arch/PKGBUILD "$WORK/"
# The PKGBUILD pins the sha256 of the default commit; for another tag compute
# the checksum of that tag's tarball and rewrite it.
TARBALL_SHA=$(curl -sL "https://github.com/tizbac/kstars/archive/${SRC_COMMIT}.tar.gz" | sha256sum | cut -d' ' -f1)
sed -i "s|^sha256sums=.*|sha256sums=('${TARBALL_SHA}')|" "$WORK/PKGBUILD"
useradd -m builder 2>/dev/null || true
chown -R builder "$WORK"

su builder -c "cd $WORK && SRC_COMMIT=$SRC_COMMIT PKGVER=$PKGVER PKGREL=$PKGREL makepkg -f --noconfirm"
ls -la "$WORK"/*.pkg.tar.zst
# GitHub artifacts reject the epoch colon in the package filename
# (kstars-tizbac-1:3.8.7-2-...). pacman does not care about filenames, so
# strip the epoch for the uploaded artifact.
mkdir -p out
for f in "$WORK"/*.pkg.tar.zst; do
    # Recent pacman auto-splits an (empty, since package() strips first) -debug
    # package; it is not part of the release.
    case "$(basename "$f")" in *-debug-*) continue ;; esac
    cp "$f" "out/$(basename "$f" | sed -E 's/-[0-9]+:/-/')"
done
ls -la out/