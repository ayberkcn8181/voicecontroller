#!/usr/bin/env bash
# Runs inside a distribution container (see build-packages.sh).
# Input: /work/source.tar.gz  Output: /work/out-$TARGET/<package>
set -euo pipefail

: "${TARGET:?}"
out="/work/out-$TARGET"
mkdir -p "$out" /build
tar -xzf /work/source.tar.gz -C /build
src=/build/voicecontroller

cmake_package() { # <generator> <dist tag> <extra runtime deps>
    cmake -S "$src" -B /build/b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
        -DVOICECONTROLLER_PACKAGE_DIST="$2" -DVOICECONTROLLER_PACKAGE_DEPENDS="$3"
    cmake --build /build/b
    (cd /build/b && cpack -G "$1")
    cp /build/b/*."${1,,}" "$out/"
}

case "$TARGET" in
debian-* | ubuntu-*)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    apt-get install -y --no-install-recommends build-essential cmake ninja-build pkg-config dpkg-dev file \
        qt6-base-dev qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools libgl-dev \
        libpulse-dev libpipewire-0.3-dev
    case "$TARGET" in
        debian-12) dist=debian12; svg=libqt6svg6 ;;
        ubuntu-24.04) dist=ubuntu24.04; svg=libqt6svg6 ;;
        debian-13) dist=debian13; svg=qt6-svg-plugins ;;
        ubuntu-26.04) dist=ubuntu26.04; svg=qt6-svg-plugins ;;
    esac
    cmake_package DEB "$dist" "$svg, qt6-qpa-plugins"
    ;;
fedora-*)
    dnf install -y cmake ninja-build gcc-c++ rpm-build qt6-qtbase-devel qt6-qttools-devel qt6-linguist \
        pulseaudio-libs-devel pipewire-devel
    cmake_package RPM "fc${TARGET#fedora-}" "qt6-qtsvg"
    ;;
opensuse-*)
    zypper -n install --no-recommends cmake ninja gcc-c++ rpm-build qt6-base-devel qt6-linguist-devel \
        qt6-tools-linguist libpulse-devel pipewire-devel
    cmake_package RPM "suse.tw" "libQt6Svg6"
    ;;
arch)
    pacman -Syu --noconfirm --needed base-devel cmake ninja qt6-base qt6-tools qt6-svg libpulse pipewire hicolor-icon-theme
    useradd -m builder
    install -d -o builder /build/pkg
    ver="$(sed -n 's/^pkgver=//p' "$src/packaging/arch/PKGBUILD")"
    # Build the repository's PKGBUILD from the local source instead of downloading
    # the GitHub tarball: makepkg uses a source file that is already present.
    sed 's/^sha256sums=.*/sha256sums=(SKIP)/' "$src/packaging/arch/PKGBUILD" > /build/pkg/PKGBUILD
    mv "$src" "/build/voicecontroller-$ver"
    tar -czf "/build/pkg/voicecontroller-$ver.tar.gz" -C /build "voicecontroller-$ver"
    chown -R builder /build/pkg
    su builder -c "cd /build/pkg && makepkg --noconfirm"
    cp /build/pkg/*.pkg.tar.zst "$out/"
    ;;
*)
    echo "unknown target $TARGET" >&2
    exit 1
    ;;
esac
ls -l "$out"
