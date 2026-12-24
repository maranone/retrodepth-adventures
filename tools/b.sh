# Build from any shell; stops with an error if it fails: bash tools/b.sh
cd "$(dirname "$0")/.."; mkdir -p output
MSYSTEM=MINGW64 timeout 115 /c/msys64/usr/bin/bash -lc "cd '$PWD' && bash ./build.sh 2>&1" > output/build.log; r=$?
grep -E "error:|CMake Error|undefined|build stopped|Cannot find" output/build.log | cut -c1-260 | head -20; grep -q "build stopped\|error:\|CMake Error" output/build.log && r=1; exit $r
