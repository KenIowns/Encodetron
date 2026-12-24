#!/usr/bin/env bash
set -euo pipefail
PKG_DIR="${1:-Encodetron_Win98_x86}"
mkdir -p "$PKG_DIR/bin/32bit" "$PKG_DIR/redist" "$PKG_DIR/config/obs-studio"
curl -fL "https://aka.ms" -o "$PKG_DIR/redist/vc_redist.x86.exe" || true
curl -fL "https://microsoft.com" -o "$PKG_DIR/redist/directx_Jun2010_redist.exe" || true
curl -fL "https://sourceforge.net" -o "$PKG_DIR/redist/KernelEx-4.5.2.exe" || true
curl -fL "https://microsoft.com" -o "$PKG_DIR/redist/unicows.exe" || true
if command -v 7z >/dev/null 2>&1; then
  [ -f "$PKG_DIR/redist/unicows.exe" ] && 7z e -y "$PKG_DIR/redist/unicows.exe" -o"$PKG_DIR/bin/32bit" "*.dll" >/dev/null 2>&1 || true
  [ -f "$PKG_DIR/redist/directx_Jun2010_redist.exe" ] && 7z e -y "$PKG_DIR/redist/directx_Jun2010_redist.exe" -o"$PKG_DIR/redist/dx9" >/dev/null 2>&1 || true
  for cab in "$PKG_DIR/redist/dx9"/*d3d9*.cab "$PKG_DIR/redist/dx9"/*d3dx9*.cab; do
    [ -f "$cab" ] && 7z e -y "$cab" -o"$PKG_DIR/bin/32bit" "*.dll" >/dev/null 2>&1 || true
  done
fi
printf "[Video]\nRenderer=Direct3D 9\n[General]\nLanguage=de-DE\n" > "$PKG_DIR/config/obs-studio/global.ini"
echo "Windows 98 / XP offline package prepared in $PKG_DIR"
