@echo off
rem Cuts the moving parts out of the weapons pack's guns (Scripts\make_weapon_parts.py). Run with the simulator closed.
setlocal
call "%~dp0env.bat"
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_weapon_parts.py" -EnablePlugins=GeometryScripting -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
