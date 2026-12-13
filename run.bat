@echo off
rem 编译并启动编辑器
call "%~dp0build.bat"
if errorlevel 1 exit /b 1
cd /d "%~dp0build"
start "" STGMapEditor.exe
