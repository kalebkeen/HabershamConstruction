@echo off
setlocal
call "%~dp0env.bat"
start "" "%EDITOR%" "%PROJ%"
