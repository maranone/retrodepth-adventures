@echo off
rem Builds rdscumm with MSYS2 MinGW64.
set MSYSTEM=MINGW64
C:\msys64\usr\bin\bash.exe -lc "cd \"$(cygpath -u '%~dp0')\" && bash ./build.sh"
