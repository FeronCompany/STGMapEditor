@echo off
setlocal
rem ============================================================================
rem  Build STGMapEditor (including the bundled core engine) with CMake + Ninja + MSVC.
rem  Usage: build.bat [Release^|Debug] [package]     (default Release)
rem  Dependency notes: see Readme.md, section "Build and dependencies".
rem  NOTE: keep this file ASCII-only, cmd.exe reads .bat with the OEM codepage.
rem ============================================================================

set "HERE=%~dp0"
set "BUILD_DIR=%HERE%build"
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

rem ---- 1. locate the Visual Studio C++ toolchain -----------------------------
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSINSTALL="
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        set "VSINSTALL=%%i"
    )
)

if not defined VSINSTALL (
    echo [build] Visual Studio C++ toolchain not found.
    echo [build] Install the "Desktop development with C++" workload, or run this from a VS developer prompt.
    exit /b 1
)

rem ---- 2. locate cmake: PATH first, then the copy shipped with Visual Studio ---
set "CMAKE_EXE="
where cmake >nul 2>nul
if not errorlevel 1 set "CMAKE_EXE=cmake"
if not defined CMAKE_EXE (
    if exist "%VSINSTALL%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
        set "CMAKE_EXE=%VSINSTALL%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    )
)
if not defined CMAKE_EXE (
    echo [build] cmake not found. Install CMake 3.21+ and add it to PATH.
    exit /b 1
)

rem ---- 3. locate ninja: PATH first, then the copy shipped with Visual Studio ---
set "NINJA_EXE="
where ninja >nul 2>nul
if not errorlevel 1 set "NINJA_EXE=ninja"
if not defined NINJA_EXE (
    if exist "%VSINSTALL%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" (
        set "NINJA_EXE=%VSINSTALL%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
    )
)
if not defined NINJA_EXE (
    echo [build] ninja not found. Install ninja, or use build-vs.bat with the Visual Studio generator.
    exit /b 1
)

rem ---- 4. initialise the MSVC environment (cl.exe, Windows SDK, CRT) ----------
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
    echo [build] failed to initialise the MSVC environment.
    exit /b 1
)

rem ---- 5. configure + build --------------------------------------------------
echo [build] cmake  : %CMAKE_EXE%
echo [build] ninja  : %NINJA_EXE%
echo [build] config : %CONFIG%

"%CMAKE_EXE%" -S "%HERE%." -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% -DCMAKE_MAKE_PROGRAM="%NINJA_EXE%"
if errorlevel 1 (
    echo [build] cmake configure failed.
    exit /b 1
)

"%CMAKE_EXE%" --build "%BUILD_DIR%" --config %CONFIG%
if errorlevel 1 (
    echo [build] build failed.
    exit /b 1
)

echo [build] ok -^> %BUILD_DIR%\STGMapEditor.exe
echo [build] core dll: %BUILD_DIR%\cec_core.dll
echo [build] selftest: %BUILD_DIR%\cec_selftest.exe

if /i "%~2"=="package" (
    "%CMAKE_EXE%" --build "%BUILD_DIR%" --target package
    if errorlevel 1 (
        echo [build] package failed.
        exit /b 1
    )
    echo [build] package -^> %BUILD_DIR%\dist
)
