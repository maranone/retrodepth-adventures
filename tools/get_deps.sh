#!/bin/bash
# What a fresh copy of the source needs, once: bash tools/get_deps.sh       (Git Bash or MSYS2; about 700 MB with ScummVM)
# MSYS2 itself: https://www.msys2.org, then in its MINGW64 window:
#   pacman -S mingw-w64-x86_64-{gcc,cmake,ninja,pkgconf,SDL2,libvorbis,libpng,zlib} make git
set -euo pipefail; cd "$(dirname "$0")/.."
if [ ! -d third_party/scummvm ]; then
  git clone --depth 1 -c advice.detachedHead=false --branch v2026.3.0 https://github.com/scummvm/scummvm.git third_party/scummvm
  git -C third_party/scummvm apply --whitespace=nowarn ../../patches/scummvm-hooks.patch
fi
mkdir -p build/deps; cd build/deps
for p in flac-1.5.0-1 libmad-0.15.1b-5; do
  f=mingw-w64-x86_64-$p-any.pkg.tar.zst; [ -f $f ] || curl -fLO https://mirror.msys2.org/mingw/mingw64/$f; tar --force-local --zstd -xf $f 2>/dev/null || tar -xf $f
done
echo "ready: now run build.bat"
