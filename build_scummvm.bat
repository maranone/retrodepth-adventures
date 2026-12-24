@echo off
rem ScummVM (SCUMM only) as static libraries, with MSYS2 MinGW64.
set MSYSTEM=MINGW64
C:\msys64\usr\bin\bash.exe -lc "cd \"$(cygpath -u '%~dp0')\" && bash ./build_scummvm.sh"
