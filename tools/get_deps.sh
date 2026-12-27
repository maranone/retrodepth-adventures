#!/bin/bash
# What a fresh copy of the source needs, once: bash tools/get_deps.sh       (Git Bash or MSYS2; about 700 MB with ScummVM)
# MSYS2 itself: https://www.msys2.org, then in its MINGW64 window:
#   pacman -S mingw-w64-x86_64-{gcc,cmake,ninja,pkgconf,SDL2,libvorbis,libpng,zlib} make git zstd
set -euo pipefail; cd "$(dirname "$0")/.."
if ! grep -qs g_rdsBlastHook third_party/scummvm/engines/scumm/object.cpp; then      # not there yet, or without our changes
  [ -d third_party/scummvm ] || git clone --depth 1 -c advice.detachedHead=false -c core.autocrlf=false --branch v2026.3.0 https://github.com/scummvm/scummvm.git third_party/scummvm
  git -C third_party/scummvm apply ../../patches/scummvm-hooks.patch
fi
mkdir -p build/deps; cd build/deps
for p in flac-1.5.0-1 libmad-0.15.1b-5 libjpeg-turbo-3.2.0-1 libtheora-1.2.0-1 libmpeg2-0.5.1-1; do
  f=mingw-w64-x86_64-$p-any.pkg.tar.zst; [ -f $f ] || curl -fLO https://mirror.msys2.org/mingw/mingw64/$f; tar --zstd -xf $f 2>/dev/null || /c/Windows/System32/tar.exe -xf $f
done
echo "ready: now run build.bat"
