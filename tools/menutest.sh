# The menu of games, tested on the finished program in dist (simulated headset, own saves, no developer tools on PATH).
R=$(cd "$(dirname "$0")/.." && pwd -W); cd "$R"; rm -rf output/menu_saves; mkdir -p output/menu; cd /c
env PATH=/c/Windows/system32:/c/Windows RDS_XR_RUNTIME=$R/output/bin/xrmock.json RDS_MENU_GAMES=${GAMES:-4} RDS_MENU_FROM=${FROM:-0} XRMOCK_FOVL=48 XRMOCK_FOVR=48 XRMOCK_FOVU=45 XRMOCK_FOVD=48 /usr/bin/timeout 105 "$R/dist/retrodepth-vr.exe" --saves "$R/output/menu_saves" --selftest "$R/output/menu/v" 2>"$R/output/menu/err.txt"; echo "exit $?"
env PATH=/c/Windows/system32:/c/Windows /usr/bin/timeout 60 "$R/dist/retrodepth-desktop.exe" --saves "$R/output/menu_saves2" --selftest "$R/output/menu/p" 2>>"$R/output/menu/err.txt"; echo "exit $?"
