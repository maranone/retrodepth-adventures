#!/bin/bash
# The Quest app: bash quest/build.sh          -> output/quest/retrodepth-adventures-<version>-quest.apk
#                QABI=x86_64 bash quest/build.sh test  -> output/quest/test.apk, with the simulated headset inside, for Android's emulator
# The key that signs it stays outside the project (RETRODEPTH_KEY, or .retrodepth in the home folder): updates must be signed with the same one.
set -euo pipefail; . "$(dirname "$0")/env.sh"; cd "$ROOT"; B=$QB/app; O=output/quest; P=$QB/package; mkdir -p $O
[ -f $QB/deps/lib/libmad.a ] || bash quest/build_deps.sh
[ -f $QB/scummvm/detect_objs.txt ] || bash quest/build_scummvm.sh
[ -f $B/build.ninja ] || "$CMAKE" "${QCMAKE[@]}" -S quest -B $B > $QB/cmake.log
"$CMAKE" --build $B > $QB/app.log 2>&1 || { grep -E "error|undefined" $QB/app.log | head -20; exit 1; }
v=$(sed -n 's/.*RDS_VERSION "\(.*\)".*/\1/p' src/version.h); IFS=. read -r a b c <<< "$v"; test=${1:-}; [ "$test" = test ] && apk=$O/test.apk || apk=$O/retrodepth-adventures-$v-quest.apk
rm -rf $P; mkdir -p $P/assets/engine-data $P/lib/$QABI
cp -r rooms $P/assets/rooms; cp third_party/scummvm/dists/engine-data/{kyra.dat,sky.cpt,grim-patch.lab,wintermute.zip} third_party/scummvm/gui/themes/scummremastered.zip $P/assets/engine-data/; cp third_party/scummvm/gui/themes/fonts/LiberationSans-{Regular,Bold}.ttf $P/assets/engine-data/; cp third_party/scummvm/gui/themes/fonts/LiberationSans-Regular.ttf $P/assets/engine-data/menu.ttf
cp docs/ROMS_README.txt "$P/assets/PUT GAMES HERE.txt"
mkdir $P/assets/licenses; cp LICENSE $P/assets/licenses/LICENSE.txt; cp third_party/scummvm/COPYRIGHT $P/assets/licenses/ScummVM-authors.txt; cp build/quest/src/oxr/META-INF/LICENSE $P/assets/licenses/OpenXR-loader.txt
for l in ogg:COPYING vorbis:COPYING flac:COPYING.Xiph png:LICENSE mad:COPYRIGHT; do cp build/quest/src/${l%%:*}/${l##*:} $P/assets/licenses/${l%%:*}.txt; done; cp -r docs/licenses/* third_party/scummvm/LICENSES/* $P/assets/licenses/
(cd $P/assets; echo "$v $(find rooms engine-data -type f -print0 | sort -z | xargs -0 cat | sha256sum | cut -c1-16)" > ../files.txt; find rooms engine-data -type f | sort >> ../files.txt; mv ../files.txt .)
"$TC/bin/llvm-strip" --strip-unneeded -o $P/lib/$QABI/libretrodepth.so $B/libretrodepth.so
if [ "$test" = test ]; then cp $B/librds_xrmock.so $P/lib/$QABI/; else cp build/quest/src/oxr/prefab/modules/openxr_loader/libs/android.$QABI/libopenxr_loader.so $P/lib/$QABI/; fi
"$BT/aapt2" compile --dir quest/res -o $P/res.zip
"$BT/aapt2" link -o $P/raw.apk -I "$PLATFORM" --manifest quest/AndroidManifest.xml -A $P/assets --version-code $((a * 10000 + b * 100 + c)) --version-name "$v" $P/res.zip
/c/Python314/python - $P $QABI <<'PY'
import sys, zipfile
p, abi = sys.argv[1:3]; z = zipfile.ZipFile(p + '/raw.apk', 'a', zipfile.ZIP_DEFLATED)
import os
for f in sorted(os.listdir(p + '/lib/' + abi)): z.write(p + '/lib/' + abi + '/' + f, 'lib/' + abi + '/' + f)
z.close()
PY
"$BT/zipalign" -f 4 $P/raw.apk $P/aligned.apk
K=${RETRODEPTH_KEY:-$HOME/.retrodepth}; if [ ! -f "$K/release.jks" ]; then mkdir -p "$K"; head -c 24 /dev/urandom | base64 | tr -d '/+=\n' > "$K/password.txt"
  "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$(cygpath -m "$K")/release.jks" -storepass "$(cat "$K/password.txt")" -alias retrodepth -keyalg RSA -keysize 3072 -validity 18250 -dname "CN=RetroDepth Adventures" 2>/dev/null; echo "new key in $K: keep a copy"; fi
RDK=$(cat "$K/password.txt") "$JAVA_HOME/bin/java" -jar "$BT/lib/apksigner.jar" sign --ks "$(cygpath -m "$K")/release.jks" --ks-pass env:RDK --ks-key-alias retrodepth --out $apk $P/aligned.apk
rm -f $apk.idsig; if unzip -l $apk | grep -iE "\.(000|001|la[0-9]|sou|so3|sof|bun|lfl|stk|vrm|dsk|dnr|rom|s[0-9][0-9]|bmp)$"; then echo "that must not be shared"; rm $apk; exit 1; fi
ls -la $apk
