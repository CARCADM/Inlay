@echo off
setlocal
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    set "VSROOT="
    for /f "delims=" %%I in ('"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VSROOT=%%I"
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" if defined VSROOT call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Open an x64 developer prompt or install Visual Studio with Desktop development with C++.
    exit /b 1
)
set "PATH=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

pushd "%~dp0" || exit /b 1
cmake -S . -B build/inlay -G Ninja -DCMAKE_BUILD_TYPE=Release || goto finish
cmake --build build/inlay || goto finish
cmake --install build/inlay --prefix "%CD%\build\inlay-sdk" || goto finish
echo Built "%CD%\build\inlay-sdk\bin\Inlay.dll"

if /i not "%~1"=="--runtime" goto finish
cmake -S Launcher -B build/launcher -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%CD%\build\inlay-sdk" || goto finish
cmake --build build/launcher || goto finish
cmake --install build/launcher --prefix "%CD%\build\runtime" || goto finish
echo Built Lua runtime in "%CD%\build\runtime"

:finish
set "BUILD_RESULT=%errorlevel%"
popd
exit /b %BUILD_RESULT%
