#!/bin/bash
# ScummVM (the engines of our games only) for the Quest, as static libraries: bash quest/build_scummvm.sh       (MSYS2 or Git Bash with make)
set -euo pipefail; . "$(dirname "$0")/env.sh"; Q=$ROOT/$QB; mkdir -p "$Q/scummvm" "$Q/ndk"; cd "$Q/scummvm"
if [ ! -f config.mk ]; then
  # Its configure insists on one version of the NDK; ours is newer and does the same.
  v=$(grep ndkVersion ../../../third_party/scummvm/dists/android/build.gradle | sed 's/[^0-9.]//g'); echo "Pkg.Revision = $v" > ../ndk/source.properties
  export ANDROID_SDK_ROOT=$SDK ANDROID_NDK_ROOT=../ndk ANDROID_TOOLCHAIN=$TC PKG_CONFIG_LIBDIR=none
  CXX="$TC/bin/clang++ --target=$TRIPLE$API" CXXFLAGS="-fsigned-char" ../../../third_party/scummvm/configure --host=android-$QABI --backend=null --disable-all-engines \
    --enable-engine=scumm,scumm-7-8,sci,sci32,sky,agos,sword1,saga,ihnm,mohawk,myst,gob,kyra,bladerunner,grim,ags,wintermute,foxtail,herocraft --enable-release --disable-debug --disable-eventrecorder --disable-sdlnet --disable-libcurl --disable-readline --disable-cloud \
    --disable-tts --disable-taskbar --disable-freetype2 --disable-fribidi --opengl-mode=none --disable-fluidsynth --with-flac-prefix=../deps --with-mad-prefix=../deps --with-ogg-prefix=../deps --with-vorbis-prefix=../deps --with-png-prefix=../deps --enable-jpeg --with-jpeg-prefix=../deps --enable-theoradec --with-theoradec-prefix=../deps --enable-mpeg2 --with-mpeg2-prefix=../deps > cfg.log 2>&1 || { tail -n 20 cfg.log; tail -n 20 config.log; exit 1; }
  # Not ScummVM's own Android program (its Java, sound and window): only its engines, for our own backend.
  sed -i -E 's/ -Os\b/ -O2/; s/^BACKEND := .*/BACKEND := null/; s#backends/platform/android#backends/platform/null#; s/ -DNONSTANDARD_PORT| -DANDROID_BACKEND//g; s/ -IC:[^ ]*libpng16//; s/^DEFINES \+= /DEFINES += -DUSE_NULL_DRIVER /; /^port_mk/d; /^NEED_ANDROID/d; /^USE_(HTTP|BASIC_NET|CURL) /d' config.mk
  sed -i -E '/#define USE_(HTTP|BASIC_NET|CURL)$/d; s/^#undef USE_FREETYPE2/#define USE_FREETYPE2/' config.h
  sed -i 's/^# USE_FREETYPE2 = 1/USE_FREETYPE2 = 1/; s#^INCLUDES += #INCLUDES += -I../deps/include/freetype2 #' config.mk
fi
make -j${JOBS:-20} base/libbase.a > make.log 2>&1 || { grep -n -m20 -E 'error:|Error ' make.log; exit 1; }
make -pn base/libbase.a > vars.txt 2>/dev/null || true
grep -m1 '^DETECT_OBJS' vars.txt | sed 's/^[^=]*= *//' | tr ' ' '\n' | grep '\.o$' > detect_objs.txt; rm vars.txt
make -j${JOBS:-20} $(cat detect_objs.txt) >> make.log 2>&1
tail -2 make.log
