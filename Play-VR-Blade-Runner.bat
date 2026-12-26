@echo off
cd /d "%~dp0"
set "PATH=C:\msys64\mingw64\bin;%PATH%"
output\bin\rds_vr.exe gamedata\bladerunner-fr %*
if errorlevel 1 pause
