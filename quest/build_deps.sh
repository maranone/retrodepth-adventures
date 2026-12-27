#!/bin/bash
# Fetches (once) and builds ogg, vorbis, FLAC, libmad, libpng, libjpeg-turbo, libtheora, libmpeg2 and FreeType for the Quest, and the OpenXR loader: bash quest/build_deps.sh
set -euo pipefail; . "$(dirname "$0")/env.sh"; Q=$ROOT/$QB; S=$ROOT/build/quest/src; mkdir -p "$S" "$Q"; cd "$S"
get() {      # name, address, sha256: checked, unpacked into a folder of its own
  [ -d "$1" ] && return; [ -f "$1.pack" ] || curl -sSL --max-time 300 -o "$1.pack" "$2"
  echo "$3 *$1.pack" | sha256sum -c --quiet; mkdir "$1"; case $2 in *.aar) unzip -qo "$1.pack" -d "$1" ;; *) tar -xf "$1.pack" -C "$1" --strip-components=1 ;; esac; }
get ogg https://downloads.xiph.org/releases/ogg/libogg-1.3.5.tar.gz 0eb4b4b9420a0f51db142ba3f9c64b333f826532dc0f48c6410ae51f4799b664
get vorbis https://downloads.xiph.org/releases/vorbis/libvorbis-1.3.7.tar.gz 0e982409a9c3fc82ee06e08205b1355e5c6aa4c36bca58146ef399621b0ce5ab
get flac https://downloads.xiph.org/releases/flac/flac-1.4.3.tar.xz 6c58e69cd22348f441b861092b825e591d0b822e106de6eb0ee4d05d27205b70
get png https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.43.tar.gz fecc95b46cf05e8e3fc8a414750e0ba5aad00d89e9fdf175e94ff041caf1a03a
get freetype https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.gz 5c3a8e78f7b24c20b25b54ee575d6daa40007a5f4eea2845861c3409b3021747
get mad https://downloads.sourceforge.net/project/mad/libmad/0.15.1b/libmad-0.15.1b.tar.gz bbfac3ed6bfbc2823d3775ebb931087371e142bb0e9bb1bee51a76a6e0078690
get jpeg https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.0.4/libjpeg-turbo-3.0.4.tar.gz 99130559e7d62e8d695f2c0eaeef912c5828d5b84a0537dcb24c9678c9d5b76b
get theora https://downloads.xiph.org/releases/theora/libtheora-1.1.1.tar.bz2 b6ae1ee2fa3d42ac489287d3ec34c5885730b1296f0801ae577a35193d3affbc
get mpeg2 https://deb.debian.org/debian/pool/main/m/mpeg2dec/mpeg2dec_0.5.1.orig.tar.gz dee22e893cb5fc2b2b6ebd60b88478ab8556cb3b93f9a0d7ce8f3b61851871d4
get oxr https://repo1.maven.org/maven2/org/khronos/openxr/openxr_loader_for_android/1.1.43/openxr_loader_for_android-1.1.43.aar 7e1b36141f9a4f1fa4a7e061936344fd9fcd36bce6c47eae2ad09812736167b6
"$CMAKE" "${QCMAKE[@]}" -S "$ROOT/quest/deps" -B "$Q/deps-build" -DSRC="$S" -DCMAKE_INSTALL_PREFIX="$Q/deps" > "$Q/deps.log"
"$CMAKE" --build "$Q/deps-build" --target install >> "$Q/deps.log" || { tail -30 "$Q/deps.log"; exit 1; }
"$CMAKE" "${QCMAKE[@]}" -S "$S/freetype" -B "$Q/ft-build" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON -DCMAKE_INSTALL_PREFIX="$Q/deps" >> "$Q/deps.log"
"$CMAKE" --build "$Q/ft-build" --target install >> "$Q/deps.log" || { tail -30 "$Q/deps.log"; exit 1; }
"$CMAKE" "${QCMAKE[@]}" -S "$S/jpeg" -B "$Q/jpeg-build" -DCMAKE_BUILD_TYPE=Release -DENABLE_SHARED=OFF -DWITH_TURBOJPEG=OFF -DWITH_SIMD=$([ $QABI = arm64-v8a ] && echo ON || echo OFF) -DCMAKE_INSTALL_PREFIX="$Q/deps" -DCMAKE_INSTALL_LIBDIR="$Q/deps/lib" >> "$Q/deps.log"
"$CMAKE" --build "$Q/jpeg-build" --target install >> "$Q/deps.log" || { tail -30 "$Q/deps.log"; exit 1; }
