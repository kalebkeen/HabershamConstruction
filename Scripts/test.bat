@echo off
rem Runs the automated tests headless (no window, no renderer) and reports pass / fail:
rem   smoke    data loads, every batch builds, the timeline steps forward
rem   freecam  free cam start, W flies, V lands on the ground, Esc gives the overview
rem   grades   ground between existing and design grade while grading, ground clicks, walking on it
rem Usage: test.bat [smoke] [freecam] [grades]   (all three when none is given)
rem Each test's log is in Saved\Logs\test_<name>.log. Exit code 0 when all pass, 1 otherwise.
rem Ports of the Godot project's tests\smoke_test.gd, freecam_test.gd and grades_test.gd.
setlocal EnableDelayedExpansion
call "%~dp0env.bat"
set LOGS=%~dp0..\Saved\Logs
if not exist "%LOGS%" mkdir "%LOGS%"
set TESTS=%*
if "%TESTS%"=="" set TESTS=smoke freecam grades header day doors patio walk lights weather mirrors colors takeoff cameras bugnote bugstatus reload carts carthits steps radios plans plannotes move bodycam zombies zombiedoors shapes weapons guns rounds crowd breach boards furniture floors windows voices
set FAILED=0
set SUMMARY=
for %%T in (%TESTS%) do (
	echo Running %%T ...
	"%EDITOR_CMD%" "%PROJ%" -game -nullrhi -unattended -nosplash -nosound -UseFixedTimeStep -FPS=60 -test=%%T -stdout -FullStdOutLogOutput > "%LOGS%\test_%%T.log" 2>&1
	set CODE=!ERRORLEVEL!
	findstr /C:"  ok    " /C:"  FAIL  " /C:"TEST PASSED" /C:"TEST FAILED" "%LOGS%\test_%%T.log" | findstr /V /C:"Running the"
	set RES=pass
	findstr /C:"TEST PASSED" "%LOGS%\test_%%T.log" > nul || set RES=FAIL
	if not "!CODE!"=="0" set RES=FAIL-exit-!CODE!
	if not "!RES!"=="pass" set FAILED=1
	set SUMMARY=!SUMMARY! %%T:!RES!
	echo.
)
echo Results:%SUMMARY%
if %FAILED%==0 (echo ALL TESTS PASSED) else (echo SOME TESTS FAILED)
exit /b %FAILED%
