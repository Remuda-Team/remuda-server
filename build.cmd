@echo off
rem Builds Remuda and runs the tests. Usage: build.cmd [debug|release]
setlocal
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=release"
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" echo Visual Studio 2022 is not installed.& exit /b 1
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if "%VS%"=="" echo The C++ workload of Visual Studio is not installed.& exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
rem The libraries come from vcpkg. Use the copy next to this folder, or set REMUDA_VCPKG to another one.
if "%REMUDA_VCPKG%"=="" set "REMUDA_VCPKG=%~dp0..\tools\vcpkg"
set "VCPKG_ROOT=%REMUDA_VCPKG%"
set "VCPKG_DISABLE_METRICS=1"
if exist "%~dp0..\tools\vcpkg-cache" (
  set "VCPKG_DOWNLOADS=%~dp0..\tools\vcpkg-cache\downloads"
  set "VCPKG_DEFAULT_BINARY_CACHE=%~dp0..\tools\vcpkg-cache\binary"
  set "X_VCPKG_REGISTRIES_CACHE=%~dp0..\tools\vcpkg-cache\registries"
)
cmake --preset %PRESET% || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
ctest --preset %PRESET% --parallel 4
