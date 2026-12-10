#!/usr/bin/env bash
# Installs a freshly built package into a clean container with the native
# package manager (so dependencies are resolved like on a user's machine),
# then checks that the program starts.
set -euo pipefail
: "${TARGET:?}" "${PKG:?}"

case "$TARGET" in
debian-* | ubuntu-*)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq "$PKG" >/dev/null
    ;;
fedora-*) dnf install -y -q "$PKG" ;;
opensuse-*) zypper -n --no-gpg-checks install --allow-unsigned-rpm "$PKG" >/dev/null ;;
arch) pacman -Sy --noconfirm --noprogressbar >/dev/null && pacman -U --noconfirm --noprogressbar "$PKG" >/dev/null ;;
esac

if ldd /usr/bin/voicecontroller | grep -q "not found"; then
    ldd /usr/bin/voicecontroller | grep "not found"
    exit 1
fi
test -f /usr/share/applications/voicecontroller.desktop
test -f /usr/share/icons/hicolor/scalable/apps/voicecontroller.svg
QT_QPA_PLATFORM=offscreen voicecontroller --version
echo "install test OK"
