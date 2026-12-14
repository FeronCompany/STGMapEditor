@echo off
rem Build then launch the editor
call "%~dp0build.bat"
if errorlevel 1 exit /b 1
cd /d "%~dp0build"
start "" STGMapEditor.exe
