# Puts the shareable folder together: bash tools/dist.sh          (games in dist/roms and saves in dist/saves are never touched)
set -e; cd "$(dirname "$0")/.."; d=dist; mkdir -p $d/roms $d/saves $d/licenses
for p in rds_vr:retrodepth-vr rds_play:retrodepth-desktop; do /c/msys64/mingw64/bin/strip -o output/stripped.exe output/bin/${p%:*}.exe; cp output/stripped.exe $d/${p#*:}.exe; rm output/stripped.exe; done      # not stripped in place: a virus scanner may hold the new file
rm -rf $d/rooms; cp -r rooms $d/rooms
mkdir -p $d/engine-data; cp third_party/scummvm/dists/engine-data/{kyra.dat,sky.cpt,grim-patch.lab,wintermute.zip} third_party/scummvm/gui/themes/scummremastered.zip $d/engine-data/; cp third_party/scummvm/gui/themes/fonts/LiberationSans-{Regular,Bold}.ttf $d/engine-data/
cp LICENSE $d/LICENSE.txt; cp docs/PLAYER_README.txt $d/README.txt; cp docs/CONTROLS.pdf $d/CONTROLS.pdf; cp docs/ROMS_README.txt "$d/roms/PUT GAMES HERE.txt"
cp third_party/scummvm/COPYRIGHT $d/licenses/ScummVM-authors.txt; cp -r third_party/scummvm/LICENSES/* $d/licenses/ 2>/dev/null || true
for l in SDL2 libvorbis libogg libpng zlib; do s=$(ls -d /c/msys64/mingw64/share/licenses/$l 2>/dev/null) && mkdir -p $d/licenses/$l && cp -r $s/* $d/licenses/$l/; done
for l in flac libmad; do [ -d build/deps/mingw64/share/licenses/$l ] && mkdir -p $d/licenses/$l && cp -r build/deps/mingw64/share/licenses/$l/* $d/licenses/$l/; done
cp -r docs/licenses/* $d/licenses/
ls $d $d/licenses | tr '\n' ' '; echo; du -sh --exclude=roms --exclude=saves $d
