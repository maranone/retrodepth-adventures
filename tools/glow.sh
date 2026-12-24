# Pictures of a room with a border around everything that can be used: bash tools/glow.sh GAME room... -> output/glow/
g=$1; shift; mkdir -p output/glow
for r in "$@"; do p=output/glow/${g%-*}_$r; mkdir -p ${p}_data; cp output/$g/play_data/*.s01 ${p}_data/
  RDS_GLOW=1 timeout 14 output/bin/rds_view.exe gamedata/$g --slot 1 --room $r --shot $p 2>/dev/null | grep GLOW | sed "s/^/$g /"; done
