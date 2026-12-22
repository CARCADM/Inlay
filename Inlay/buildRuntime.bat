@echo off
call "%~dp0buildInlay.bat" --runtime
exit /b %errorlevel%
