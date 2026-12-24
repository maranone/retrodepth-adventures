#!/bin/bash
# Builds everything. Run in MSYS2 MinGW64 (build.bat does).
set -euo pipefail
cd "$(dirname "$0")"
[ -f build/scummvm-static/base/libbase.a ] || bash ./build_scummvm.sh
[ -f build/app/build.ninja ] || cmake -G Ninja -S . -B build/app > build/cmake.log || { tail -20 build/cmake.log; exit 1; }
cmake --build build/app
