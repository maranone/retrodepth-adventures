# VR self-test in the simulated headset: bash tools/vrtest.sh [prefix] [args...]
p=${1:-output/vr/t}; shift; RDS_XR_RUNTIME=output/bin/xrmock.json XRMOCK_FOVL=48 XRMOCK_FOVR=48 XRMOCK_FOVU=45 XRMOCK_FOVD=48 timeout ${RDS_TIME:-85} output/bin/rds_vr.exe ${RDS_GAME:-gamedata/dott-en} --selftest $p "$@" 2>$p.err | grep -E '^VR|MOCK-ERROR'
