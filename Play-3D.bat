@echo off
cd /d "%~dp0"
set "PATH=C:\msys64\mingw64\bin;%PATH%"
output\bin\rds_play.exe gamedata\dott-en %*
if errorlevel 1 pause
