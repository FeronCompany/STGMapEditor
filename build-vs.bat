@echo off
setlocal
rem ============================================================================
rem  Build with the "Visual Studio" generator so the project can be opened and
rem  debugged inside Visual Studio. Generates build-vs\STGMapEditor.sln.
rem  Usage: build-vs.bat [Release^|Debug]     (default Release)
rem  NOTE: keep this file ASCII-only, cmd.exe reads .bat with the OEM codepage.
rem ============================================================================

set "HERE=%~dp0"
set "BUILD_DIR=%HERE%build-vs"
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

rem ---- 1. locate the Visual Studio installation ------------------------------
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSINSTALL="
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        set "VSINSTALL=%%i"
    )
)

rem ---- 2. locate cmake: PATH first, then the copy shipped with Visual Studio ---
set "CMAKE_EXE="
where cmake >nul 2>nul
if not errorlevel 1 set "CMAKE_EXE=cmake"
if not defined CMAKE_EXE (
    if not defined VSINSTALL goto :no_cmake
    if exist "%VSINSTALL%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
        set "CMAKE_EXE=%VSINSTALL%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    )
)

if not defined CMAKE_EXE goto :no_cmake

rem ---- 3. configure + build --------------------------------------------------
"%CMAKE_EXE%" -S "%HERE%." -B "%BUILD_DIR%" -G "Visual Studio 18 2026" -A x64
if errorlevel 1 (
    echo [build] cmake configure failed. Try build.bat with Ninja if this generator is unavailable.
    exit /b 1
)

"%CMAKE_EXE%" --build "%BUILD_DIR%" --config %CONFIG%
if errorlevel 1 exit /b 1

echo [build] ok -^> %BUILD_DIR%\%CONFIG%\STGMapEditor.exe
exit /b 0

:no_cmake
echo [build] cmake not found. Install CMake 3.21+ and add it to PATH.
exit /b 1
