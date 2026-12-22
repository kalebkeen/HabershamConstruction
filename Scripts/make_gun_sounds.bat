@echo off
rem Cuts the shots of the four guns from the Free Firearm Sound Library and puts them in Content\Habersham4D\Sounds.
rem Run with the simulator closed: make_gun_sounds.bat "folder with the unpacked library"
setlocal
call "%~dp0env.bat"
py -3.12 "%~dp0make_gun_sounds.py" %1
if not "%ERRORLEVEL%"=="0" exit /b 1
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_gun_sounds.py" -AllowCommandletAudio -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
