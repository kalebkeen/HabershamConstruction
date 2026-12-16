@echo off
rem Makes the materials and the map (Scripts\make_assets.py). Run after the first build.
setlocal
call "%~dp0env.bat"
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_assets.py" -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
