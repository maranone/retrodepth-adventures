@echo off
cd /d "%~dp0"
set "PATH=C:\msys64\mingw64\bin;%PATH%"
if "%~1"=="" (output\bin\rds_view.exe gamedata\dott-en --room 38) else (output\bin\rds_view.exe gamedata\dott-en --room %~1)
if errorlevel 1 pause
