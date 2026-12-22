@echo off
rem Makes the sounds of the weapons in zombie mode and puts them in Content\Habersham4D\Sounds.
rem Run with the simulator closed, after changing make_weapon_sounds.py.
setlocal
call "%~dp0env.bat"
py -3.12 "%~dp0make_weapon_sounds.py"
if not "%ERRORLEVEL%"=="0" exit /b 1
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_weapon_sounds.py" -AllowCommandletAudio -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
