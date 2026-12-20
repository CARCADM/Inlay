@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b %errorlevel%
set "PATH=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

pushd "%~dp0" || exit /b 1
cmake -S . -B build/inlay -G Ninja -DCMAKE_BUILD_TYPE=Release || goto finish
cmake --build build/inlay || goto finish
cmake --install build/inlay --prefix "%CD%\build\inlay-sdk" || goto finish
echo Built "%CD%\build\inlay-sdk\bin\Inlay.dll"

:finish
set "BUILD_RESULT=%errorlevel%"
popd
exit /b %BUILD_RESULT%
