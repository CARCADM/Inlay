@echo off
setlocal
pushd "%~dp0" || exit /b 1

if not exist "Runtime\Launcher.exe" goto incomplete
if not exist "Definitions\Inlay.lua" goto incomplete
if not exist ".luarc.json" goto incomplete
where code.cmd >nul 2>&1
if errorlevel 1 (
    if exist "%LocalAppData%\Programs\Microsoft VS Code\bin\code.cmd" set "PATH=%LocalAppData%\Programs\Microsoft VS Code\bin;%PATH%"
    if exist "%ProgramFiles%\Microsoft VS Code\bin\code.cmd" set "PATH=%ProgramFiles%\Microsoft VS Code\bin;%PATH%"
)
where code.cmd >nul 2>&1
if errorlevel 1 (
    echo Install VS Code with its Add to PATH option, then run setup.bat again.
    goto failed
)

call :hasLua
if errorlevel 1 (
    echo Installing the Lua language server for VS Code...
    call code.cmd --install-extension sumneko.lua
    if errorlevel 1 goto failed
    call :hasLua
    if errorlevel 1 goto failed
)

python -c "import sys; sys.exit(sys.version_info < (3, 10))" >nul 2>&1
if errorlevel 1 echo Packaging needs Python 3.10 or newer on PATH. Running Lua scenes works without Python.
echo LuaDevelopment is ready. Use Tasks: Run Task to run the scene or Ctrl+Shift+B to package it.
if /i "%~1"=="--no-open" goto done
call code.cmd --new-window .
if errorlevel 1 goto failed
:done
popd
exit /b 0

:hasLua
for /f "delims=" %%E in ('call code.cmd --list-extensions') do if /i "%%E"=="sumneko.lua" exit /b 0
exit /b 1

:incomplete
echo Extract the complete LuaDevelopment archive, including the hidden configuration folders.
:failed
echo Setup failed. Check the message above and retry.
if /i not "%~1"=="--no-open" pause
popd
exit /b 1
