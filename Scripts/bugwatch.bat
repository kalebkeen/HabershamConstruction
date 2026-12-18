@echo off
rem Watches bug_reports for Shift+I bug notes and hands each one to Claude Code on this PC.
rem Needs Claude Code installed and signed in. Close this window to stop.
setlocal
title Habersham bug notes
where claude >nul 2>&1 || (echo Claude Code is not installed on this PC, or not on PATH. Install it, run "claude" once to sign in, then start this again.& pause & exit /b 1)
set PY=
py -3 -c "import sys" >nul 2>&1 && set PY=py -3
if not defined PY python -c "import sys" >nul 2>&1 && set PY=python
if not defined PY for /d %%B in ("C:\Program Files\Blender Foundation\Blender *") do for /d %%V in ("%%~B\*") do if exist "%%~V\python\bin\python.exe" set PY="%%~V\python\bin\python.exe"
if not defined PY (echo No Python found. Install Python 3 from python.org, then start this again.& pause & exit /b 1)
%PY% "%~dp0bugwatch\bugwatch.py" "%~dp0..\bug_reports"
pause
