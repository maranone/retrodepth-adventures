#!/bin/bash
# Builds ScummVM (the engines of our games only) as static libraries. Run with MSYS2 MINGW64 bash: see build.bat.
# build/deps/mingw64 holds the static FLAC and libmad libraries (MSYS2 packages, unpacked there): music and voices in
# FLAC (.fla, .sof) and MP3 (.mp3, .so3); libmpeg2: films of some copies of Broken Sword; and libjpeg-turbo and libtheora: pictures and films of Wintermute's games. Networking and the text console are left out: they need two dozen DLLs.
set -euo pipefail
root="$(cd "$(dirname "$0")" && pwd)"; out="$root/build/scummvm-all"; deps="../deps/mingw64"
mkdir -p "$out"; cd "$out"
# FreeType draws the letters of Adventure Game Studio's games: built here, static and without anything else.
if [ ! -f ../deps/ft/lib/libfreetype.a ]; then
  mkdir -p ../ft-src; (cd ../ft-src; [ -f ft.tgz ] || curl -sSL --max-time 300 -o ft.tgz https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.gz
    echo "5c3a8e78f7b24c20b25b54ee575d6daa40007a5f4eea2845861c3409b3021747 *ft.tgz" | sha256sum -c --quiet; tar xzf ft.tgz
    cmake -G Ninja -S freetype-2.13.3 -B out -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON -DCMAKE_INSTALL_PREFIX="$root/build/deps/ft" > c.log 2>&1
    cmake --build out --target install >> c.log 2>&1) || { tail -20 ../ft-src/c.log; exit 1; }
fi
if [ ! -f config.mk ]; then
  CXXFLAGS="-DFLAC__NO_DLL -I/mingw64/include/SDL2" ../../third_party/scummvm/configure --backend=null --disable-all-engines --enable-engine=scumm,scumm-7-8,sci,sci32,sky,agos,sword1,saga,ihnm,mohawk,myst,gob,kyra,bladerunner,grim,ags,wintermute,foxtail,herocraft \
    --enable-release --disable-debug --disable-eventrecorder --disable-sdlnet --disable-libcurl --disable-readline --disable-cloud \
    --disable-tts --disable-taskbar --with-flac-prefix="$deps" --with-mad-prefix="$deps" --enable-jpeg --with-jpeg-prefix="$deps" --enable-theoradec --with-theoradec-prefix="$deps" --enable-mpeg2 --with-mpeg2-prefix="$deps" > cfg.log 2>&1 || { tail -20 cfg.log config.log; exit 1; }
  sed -i 's/^# USE_FREETYPE2 = 1/USE_FREETYPE2 = 1/; s#^INCLUDES += #INCLUDES += -I../deps/ft/include/freetype2 #' config.mk; sed -i 's/^#undef USE_FREETYPE2/#define USE_FREETYPE2/' config.h
fi
# base/libbase.a holds version.o, which depends on every other library. (The null-backend scummvm.exe itself
# does not link on Windows and is not used.)
make -j16 base/libbase.a > make.log 2>&1 || { grep -n -m20 -E 'error:|Error ' make.log; exit 1; }
make -pn base/libbase.a > vars.txt 2>/dev/null || true
grep -m1 '^DETECT_OBJS' vars.txt | sed 's/^[^=]*= *//' | tr ' ' '\n' | grep '\.o$' > detect_objs.txt; rm vars.txt
make -j16 $(cat detect_objs.txt) >> make.log 2>&1
tail -2 make.log
