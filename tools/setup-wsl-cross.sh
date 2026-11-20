#!/usr/bin/env bash
# Install the WSL toolchain that cross-compiles the Windows executables, without Visual Studio:
#   - LLVM: clang-cl (MSVC-compatible compiler), lld-link, llvm-rc, llvm-mt, llvm-lib
#   - xwin: downloads the MSVC CRT and the Windows SDK (headers + import libraries)
#   - vcpkg: same dependency manager as the MSVC build
#
#   tools/setup-wsl-cross.sh --accept-msvc-license
#
# The CRT and SDK are Microsoft software: downloading them with xwin means accepting the
# Microsoft license terms, hence the explicit flag. They stay on this machine and are never
# redistributed with Pad2Link.
set -euo pipefail

LLVM_VERSION="${LLVM_VERSION:-20}"
XWIN_VERSION="${XWIN_VERSION:-0.10.0}"
XWIN_DIR="${PAD2LINK_XWIN_DIR:-$HOME/.xwin}"
VCPKG_DIR="${VCPKG_ROOT:-$HOME/vcpkg}"
BIN_DIR="$HOME/.local/bin"

accept=0
for arg in "$@"; do
    case "$arg" in
        --accept-msvc-license) accept=1 ;;
        -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
        *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done
if [[ $accept -ne 1 ]]; then
    echo "xwin downloads the Microsoft CRT and Windows SDK: rerun with --accept-msvc-license" >&2
    echo "to accept the Microsoft license terms." >&2
    exit 1
fi

echo "==> LLVM $LLVM_VERSION"
sudo apt-get update -qq
sudo apt-get install -y -qq "clang-$LLVM_VERSION" "lld-$LLVM_VERSION" "llvm-$LLVM_VERSION" \
    curl git zip unzip tar pkg-config ninja-build cmake

echo "==> xwin $XWIN_VERSION"
mkdir -p "$BIN_DIR"
if ! "$BIN_DIR/xwin" --version 2>/dev/null | grep -qF "$XWIN_VERSION"; then
    name="xwin-$XWIN_VERSION-x86_64-unknown-linux-musl"
    url="https://github.com/Jake-Shadle/xwin/releases/download/$XWIN_VERSION/$name.tar.gz"
    tmp="$(mktemp -d)"
    trap 'rm -rf "$tmp"' EXIT
    curl -fsSL -o "$tmp/$name.tar.gz" "$url"
    curl -fsSL -o "$tmp/$name.tar.gz.sha256" "$url.sha256"
    expected="$(awk '{print $1}' "$tmp/$name.tar.gz.sha256")"
    actual="$(sha256sum "$tmp/$name.tar.gz" | awk '{print $1}')"
    if [[ "$expected" != "$actual" ]]; then
        echo "xwin checksum mismatch: expected $expected, got $actual" >&2
        exit 1
    fi
    tar -xzf "$tmp/$name.tar.gz" -C "$tmp"
    install -m 0755 "$tmp/$name/xwin" "$BIN_DIR/xwin"
fi

echo "==> MSVC CRT + Windows SDK in $XWIN_DIR"
if [[ ! -d "$XWIN_DIR/sdk/include" ]]; then
    # Keep xwin's download cache out of the repository (it defaults to ./.xwin-cache).
    "$BIN_DIR/xwin" --accept-license --arch x86_64 --cache-dir "$HOME/.cache/xwin" \
        splat --include-debug-libs --output "$XWIN_DIR"
fi

# xwin lowercases every header and only symlinks the casings the SDK itself includes. C++/WinRT
# top-level headers (winrt/Windows.Devices.Bluetooth.Advertisement.h, ...) need their canonical
# casing, which the winrt/impl/ file names carry.
cppwinrt="$XWIN_DIR/sdk/include/cppwinrt/winrt"
if [[ -d "$cppwinrt/impl" ]]; then
    for impl in "$cppwinrt"/impl/*.0.h; do
        name="$(basename "$impl" .0.h).h"
        lower="${name,,}"
        if [[ "$name" != "$lower" && ! -e "$cppwinrt/$name" && -e "$cppwinrt/$lower" ]]; then
            ln -s "$lower" "$cppwinrt/$name"
        fi
    done
fi

echo "==> vcpkg in $VCPKG_DIR"
if [[ ! -x "$VCPKG_DIR/vcpkg" ]]; then
    [[ -d "$VCPKG_DIR/.git" ]] || git clone https://github.com/microsoft/vcpkg.git "$VCPKG_DIR"
    "$VCPKG_DIR/bootstrap-vcpkg.sh" -disableMetrics
fi

echo "Toolchain ready. tools/win-build.sh uses VCPKG_ROOT=$VCPKG_DIR and PAD2LINK_XWIN_DIR=$XWIN_DIR"
