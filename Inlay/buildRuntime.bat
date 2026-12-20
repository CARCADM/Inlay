@echo off
setlocal
call "%~dp0buildInlay.bat"
if errorlevel 1 exit /b %errorlevel%

call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b %errorlevel%
set "PATH=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

pushd "%~dp0" || exit /b 1
cmake -S Launcher -B build/launcher -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%CD%\build\inlay-sdk" || goto finish
cmake --build build/launcher || goto finish
cmake --install build/launcher --prefix "%CD%\build\runtime" || goto finish
echo Built Lua runtime in "%CD%\build\runtime"

:finish
set "BUILD_RESULT=%errorlevel%"
popd
exit /b %BUILD_RESULT%
