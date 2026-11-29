@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install.ps1" %*
set "setup_exit=%errorlevel%"
pause
exit /b %setup_exit%
