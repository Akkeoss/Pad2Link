#!/usr/bin/env bash
# Build Pad2Link with MSVC from WSL.
#
# The repository lives in WSL; MSVC/CMake/vcpkg do not work well on \\wsl$ paths, so the
# sources are mirrored to a Windows folder and built there.
#
#   tools/win-build.sh [preset]        # default: windows-debug
#   PAD2LINK_WIN_DIR=/mnt/d/Pad2Link tools/win-build.sh windows-release
set -euo pipefail

PRESET="${1:-windows-debug}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WIN_DIR="${PAD2LINK_WIN_DIR:-/mnt/c/dev/Pad2Link}"
CMD=/mnt/c/Windows/System32/cmd.exe
VSWHERE="/mnt/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"

if [[ ! -x "$VSWHERE" ]]; then
    echo "Visual Studio Build Tools introuvable : lance d'abord tools/setup-windows.ps1 sous Windows." >&2
    exit 1
fi
VS_PATH="$("$VSWHERE" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
    -property installationPath | tr -d '\r')"
if [[ -z "$VS_PATH" ]]; then
    echo "Composant MSVC x64 introuvable dans Visual Studio." >&2
    exit 1
fi

mkdir -p "$WIN_DIR"
# --delete keeps the mirror exact; excluded paths (build output) are left alone on the Windows side.
rsync -a --delete --exclude '/build/' --exclude '/.git/' --exclude '/out/' "$REPO/" "$WIN_DIR/"

WIN_DIR_W="$(wslpath -w "$WIN_DIR")"
cd /mnt/c  # cmd.exe refuses a UNC current directory
"$CMD" /d /c "call \"$VS_PATH\\VC\\Auxiliary\\Build\\vcvars64.bat\" >nul && cd /d \"$WIN_DIR_W\" && cmake --preset $PRESET && cmake --build --preset $PRESET && ctest --preset $PRESET" \
    | tr -d '\r'

echo "Exécutables : $WIN_DIR/build/$PRESET/apps/"
