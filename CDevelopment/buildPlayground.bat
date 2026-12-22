@echo off
setlocal
set "WORKSPACE=%~1"
if not defined WORKSPACE set "WORKSPACE=project"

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
cmake -S "%WORKSPACE%" -B build/playground -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%CD%\SDK" || goto finish
cmake --build build/playground || goto finish
for %%D in (msvcp140.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll) do (
    cmake -E copy_if_different "Runtime/%%D" "build/playground/Release/%%D" || goto finish
)
echo Built "%CD%\build\playground\Release\Playground.exe"

if /i "%~2"=="--check" cmake --build build/playground --target check || goto finish

:finish
set "BUILD_RESULT=%errorlevel%"
popd
exit /b %BUILD_RESULT%
