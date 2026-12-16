@echo off
rem Renders one view to a PNG and quits, for example:
rem   shot.bat -screenshot=C:\temp\site.png -date=2027-03-16 -focus=12
setlocal
call "%~dp0env.bat"
"%EDITOR%" "%PROJ%" -game -windowed -ResX=1600 -ResY=900 -unattended -nosplash -nosound %*
exit /b %ERRORLEVEL%
