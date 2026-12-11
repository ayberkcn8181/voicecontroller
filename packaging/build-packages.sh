#!/usr/bin/env bash
# Builds VoiceController release packages in clean containers.
#
#   packaging/build-packages.sh [--ref <git ref>] [--no-test] [target ...]
#
# Every package is built from `git archive <ref>` (default: HEAD) inside the
# official image of its distribution, so it links against that distribution's
# own Qt / PipeWire / glibc. Afterwards it is installed into a fresh container
# of the same image with the native package manager as a smoke test.
# Output: dist/
#
# Needs podman (or docker). Targets default to all of: $ALL_TARGETS
set -euo pipefail

ALL_TARGETS="debian-12 debian-13 ubuntu-24.04 ubuntu-26.04 fedora-43 fedora-44 opensuse-tumbleweed arch"

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
engine="${CONTAINER_ENGINE:-$(command -v podman || command -v docker || true)}"
[[ -n "$engine" ]] || { echo "podman or docker is required" >&2; exit 1; }

ref=HEAD
test=1
targets=()
while [[ $# -gt 0 ]]; do
    case "$1" in
        --ref) ref="$2"; shift 2 ;;
        --no-test) test=0; shift ;;
        -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
        *) targets+=("$1"); shift ;;
    esac
done
[[ ${#targets[@]} -gt 0 ]] || read -r -a targets <<< "$ALL_TARGETS"

image_of() {
    case "$1" in
        debian-12) echo docker.io/library/debian:12 ;;
        debian-13) echo docker.io/library/debian:13 ;;
        ubuntu-24.04) echo docker.io/library/ubuntu:24.04 ;;
        ubuntu-26.04) echo docker.io/library/ubuntu:26.04 ;;
        fedora-43) echo registry.fedoraproject.org/fedora:43 ;;
        fedora-44) echo registry.fedoraproject.org/fedora:44 ;;
        opensuse-tumbleweed) echo registry.opensuse.org/opensuse/tumbleweed:latest ;;
        arch) echo docker.io/library/archlinux:latest ;;
        *) echo "unknown target: $1" >&2; return 1 ;;
    esac
}

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$root/dist"
git -C "$root" archive --format=tar.gz --prefix=voicecontroller/ -o "$work/source.tar.gz" "$ref"
cp "$here/container-build.sh" "$here/container-test.sh" "$work/"

failed=()
for target in "${targets[@]}"; do
    image="$(image_of "$target")"
    out="$work/out-$target"
    mkdir -p "$out"
    echo "==> [$target] building in $image"
    if ! "$engine" run --rm -v "$work:/work:Z" -e TARGET="$target" "$image" \
            bash /work/container-build.sh > "$work/$target.log" 2>&1; then
        echo "    build FAILED, last lines of the log:"; tail -n 25 "$work/$target.log"
        failed+=("$target"); continue
    fi
    pkg="$(ls "$out"/* 2>/dev/null | head -n1)"
    if [[ $test -eq 1 ]]; then
        echo "==> [$target] installing $(basename "$pkg") into a fresh container"
        if ! "$engine" run --rm -v "$work:/work:Z" -e TARGET="$target" -e PKG="/work/out-$target/$(basename "$pkg")" \
                "$image" bash /work/container-test.sh > "$work/$target-test.log" 2>&1; then
            echo "    install test FAILED:"; tail -n 25 "$work/$target-test.log"
            failed+=("$target"); continue
        fi
        tail -n 3 "$work/$target-test.log" | sed 's/^/    /'
    fi
    # GitHub turns "~" in release asset names into ".", so do the same up front.
    name="$(basename "$pkg")"
    cp "$pkg" "$root/dist/${name//\~/.}"
    echo "    -> dist/${name//\~/.}"
done

if [[ ${#failed[@]} -gt 0 ]]; then
    echo "Failed targets: ${failed[*]}" >&2
    exit 1
fi
echo "All packages are in $root/dist"
