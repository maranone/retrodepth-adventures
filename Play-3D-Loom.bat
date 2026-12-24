@echo off
cd /d "%~dp0"
set "PATH=C:\msys64\mingw64\bin;%PATH%"
output\bin\rds_play.exe gamedata\loom-en %*
if errorlevel 1 pause
