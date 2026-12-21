@echo off
rem Prepares the songs for the workers' radios: every .wav in Music_src becomes a sound in Content\WorkerRadio.
rem Run with the simulator closed, after adding or removing a song.
setlocal
call "%~dp0env.bat"
py -3.12 "%~dp0make_music.py"
if not "%ERRORLEVEL%"=="0" exit /b 1
"%EDITOR_CMD%" "%PROJ%" -run=pythonscript -script="%~dp0make_music.py" -AllowCommandletAudio -unattended -nop4 -nosplash -stdout -FullStdOutLogOutput
exit /b %ERRORLEVEL%
