#!/bin/bash
# Builds ScummVM (the engines of our games only) as static libraries. Run with MSYS2 MINGW64 bash: see build.bat.
# build/deps/mingw64 holds the static FLAC and libmad libraries (MSYS2 packages, unpacked there): music and voices in
# FLAC (.fla, .sof) and MP3 (.mp3, .so3). Networking and the text console are left out: they need two dozen DLLs.
set -euo pipefail
root="$(cd "$(dirname "$0")" && pwd)"; out="$root/build/scummvm-all"; deps="../deps/mingw64"
mkdir -p "$out"; cd "$out"
if [ ! -f config.mk ]; then
  CXXFLAGS="-DFLAC__NO_DLL -I/mingw64/include/SDL2" ../../third_party/scummvm/configure --backend=null --disable-all-engines --enable-engine=scumm,scumm-7-8,sci,sci32,sky,agos,sword1,mohawk,myst,gob,kyra,bladerunner,grim \
    --enable-release --disable-debug --disable-eventrecorder --disable-sdlnet --disable-libcurl --disable-readline --disable-cloud \
    --disable-tts --disable-taskbar --with-flac-prefix="$deps" --with-mad-prefix="$deps" > cfg.log 2>&1 || { tail -20 cfg.log config.log; exit 1; }
fi
# base/libbase.a holds version.o, which depends on every other library. (The null-backend scummvm.exe itself
# does not link on Windows and is not used.)
make -j16 base/libbase.a > make.log 2>&1 || { grep -n -m20 -E 'error:|Error ' make.log; exit 1; }
make -pn base/libbase.a > vars.txt 2>/dev/null || true
grep -m1 '^DETECT_OBJS' vars.txt | sed 's/^[^=]*= *//' | tr ' ' '\n' | grep '\.o$' > detect_objs.txt; rm vars.txt
make -j16 $(cat detect_objs.txt) >> make.log 2>&1
tail -2 make.log
