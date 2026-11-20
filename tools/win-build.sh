#!/usr/bin/env bash
# Build the Windows executables from WSL and run the tests on Windows.
#
#   tools/win-build.sh [preset]        # default: windows-cross-debug
#
# windows-cross-debug, windows-cross-release:
#   cross-compiled in WSL with clang-cl + lld-link against the xwin CRT/SDK, no Visual Studio
#   (install once with tools/setup-wsl-cross.sh). The test executables run on Windows through
#   WSL interop.
# windows-debug, windows-release, windows-asan:
#   native MSVC build (Visual Studio Build Tools, see tools/setup-windows.ps1). MSVC and vcpkg do
#   not work well on \\wsl$ paths, so the sources are mirrored to a Windows folder first:
#   PAD2LINK_WIN_DIR=/mnt/d/Pad2Link tools/win-build.sh windows-release
set -euo pipefail

PRESET="${1:-windows-cross-debug}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

case "$PRESET" in
    windows-cross-*)
        export VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"
        if [[ ! -x "$VCPKG_ROOT/vcpkg" ]]; then
            echo "vcpkg not found in $VCPKG_ROOT: run tools/setup-wsl-cross.sh first." >&2
            exit 1
        fi
        cd "$REPO"
        cmake --preset "$PRESET"
        cmake --build --preset "$PRESET"
        ctest --preset "$PRESET"
        echo "Executables: $REPO/build/$PRESET/apps/"
        ;;
    windows-*)
        WIN_DIR="${PAD2LINK_WIN_DIR:-/mnt/c/dev/Pad2Link}"
        CMD=/mnt/c/Windows/System32/cmd.exe
        VSWHERE="/mnt/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
        if [[ ! -x "$VSWHERE" ]]; then
            echo "Visual Studio Build Tools not found: run tools/setup-windows.ps1 on Windows," >&2
            echo "or use the windows-cross-debug preset (no Visual Studio needed)." >&2
            exit 1
        fi
        VS_PATH="$("$VSWHERE" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
            -property installationPath | tr -d '\r')"
        if [[ -z "$VS_PATH" ]]; then
            echo "MSVC x64 component not found in Visual Studio." >&2
            exit 1
        fi
        mkdir -p "$WIN_DIR"
        # --delete keeps the mirror exact; excluded paths (build output) are left alone on the Windows side.
        rsync -a --delete --exclude '/build/' --exclude '/.git/' --exclude '/out/' "$REPO/" "$WIN_DIR/"
        WIN_DIR_W="$(wslpath -w "$WIN_DIR")"
        cd /mnt/c  # cmd.exe refuses a UNC current directory
        "$CMD" /d /c "call \"$VS_PATH\\VC\\Auxiliary\\Build\\vcvars64.bat\" >nul && cd /d \"$WIN_DIR_W\" && cmake --preset $PRESET && cmake --build --preset $PRESET && ctest --preset $PRESET" \
            | tr -d '\r'
        echo "Executables: $WIN_DIR/build/$PRESET/apps/"
        ;;
    *)
        echo "unknown preset: $PRESET (expected windows-cross-debug, windows-cross-release, windows-debug, ...)" >&2
        exit 2
        ;;
esac
