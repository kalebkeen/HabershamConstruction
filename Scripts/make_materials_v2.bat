@echo off
rem Imports the textures and makes the v2 materials (Scripts\make_materials_v2.py). Run with the simulator closed.
setlocal
call "%~dp0env.bat"
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_materials_v2.py" -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
