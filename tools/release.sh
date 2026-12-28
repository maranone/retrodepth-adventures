#!/bin/bash
# The files of a release, in output/release: bash tools/release.sh       (after build.bat; version from src/version.h)
#   the zip to play (no games, no saves), the Quest app, the source of ScummVM with our changes, and version.txt, which older versions read
set -euo pipefail; cd "$(dirname "$0")/.."; v=$(sed -n 's/.*RDS_VERSION "\(.*\)".*/\1/p' src/version.h); o=output/release; rm -rf $o; mkdir -p $o
grep -qx "version $v" version.txt || { echo "version.txt does not say $v"; exit 1; }
bash tools/dist.sh > /dev/null
n=retrodepth-adventures-$v; mkdir -p $o/$n/roms $o/$n/saves; for f in dist/*; do case $f in dist/roms|dist/saves|dist/my-rooms) ;; *) cp -r "$f" $o/$n/ ;; esac; done
cp "dist/roms/PUT GAMES HERE.txt" $o/$n/roms/; echo "Your saved games go here." > $o/$n/saves/readme.txt
if find $o/$n -iname '*.rom' -o -iname '*.00[01]' -o -iname '*.la[0-9]' -o -iname '*.san' -o -iname "*.bun" -o -iname "*.bnd" -o -iname '*.nut' -o -iname 'language.tab' -o -iname '*.sou' -o -iname '*.sof' -o -iname '*.so3' -o -iname '*.lfl' -o -iname '*.stk' -o -iname '*.imd' -o -iname 'resource.*' -o -iname '*.pak' -o -iname '*.vrm' -o -iname '*.emc' -o -iname '*.s[0-9][0-9]' -o -iname '*.bmp' -o -iname '*.dsk' -o -iname '*.dnr' -o -iname '*.mix' -o -iname '*.tlk' -o -iname 'hdframes*' -o -iname 'cdframes*' -o -iname 'coreanim*' -o -iname '*.vqa' -o -iname '*.kpf' -o -iname '*.lab' ! -name grim-patch.lab -o -iname '*.mus' -o -iname 'grim.tab' -o -iname 'gfupd*' -o -iname '*.gsv' -o -iname '*.ags' -o -iname 'ac2game.dat' -o -iname '*.tra' -o -iname '*.dcp' -o -iname '*.clu' -o -iname '*.clf' -o -iname '*.cl3' -o -iname '*.clv' -o -iname '*.rif' -o -iname '*.smk' -o -iname '*.mp2' -o -iname '*.res' -o -iname '*.re_' -o -iname 'sample.ad' -o -iname 'sample.opl' | grep .; then echo "that must not be shared"; exit 1; fi
/c/Python314/python -c "import shutil,sys; shutil.make_archive(sys.argv[1], 'zip', sys.argv[2], sys.argv[3])" $o/$n-windows $o $n; rm -rf $o/$n
# ScummVM without what our build never uses: other engines, installers, themes, icons, documentation of its developers.
s=third_party/scummvm; (cd $s; git ls-files | grep -vE '^(dists|devtools|doc|icons|test|gui/themes)/|^engines/[^/]+/' ; git ls-files engines/{scumm,sci,gob,kyra,sky,agos,sword1,mohawk,bladerunner,grim,ags,wintermute,saga} devtools/create_kyradat dists/engine-data/kyra.dat dists/engine-data/{sky.cpt,grim-patch.lab,wintermute.zip} gui/themes/{scummremastered,common,common-svg,scummremastered.zip}) > $o/list.txt
tar -C $s --transform "s,^,scummvm-2026.3.0-retrodepth-adventures/," -cJf $o/scummvm-2026.3.0-retrodepth-adventures-source.tar.xz -T $o/list.txt; rm $o/list.txt
cp output/quest/retrodepth-adventures-$v-quest.apk $o/      # from quest/build.sh
cp version.txt $o/; ls -la $o
