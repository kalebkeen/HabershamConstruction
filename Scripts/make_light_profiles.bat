@echo off
rem Imports the light beam shapes (Config\ies\*.ies) as light profiles, after a light type is added or changed.
rem Run with the simulator closed. Takes a minute or two.
setlocal
call "%~dp0env.bat"
set ONLY=lights
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_assets.py" -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
