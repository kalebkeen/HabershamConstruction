@echo off
rem Paints the blood and makes the stumps and bits for zombie mode (Scripts\make_gore.py). Run with the simulator closed.
setlocal
call "%~dp0env.bat"
py -3.12 "%~dp0make_gore.py"
if not "%ERRORLEVEL%"=="0" exit /b 1
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_gore.py" -EnablePlugins=GeometryScripting -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
