@echo off
rem Runs the viewer in a window. Extra options pass through, for example:
rem   run.bat -date=2027-03-16 -focus=12 -no-skin
setlocal
call "%~dp0env.bat"
start "" "%EDITOR%" "%PROJ%" -game -windowed -ResX=1600 -ResY=900 %*
