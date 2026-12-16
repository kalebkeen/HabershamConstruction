@echo off
rem Compiles the C++ (editor build, which also runs the viewer with -game).
setlocal
call "%~dp0env.bat"
call "%UE%\Engine\Build\BatchFiles\Build.bat" Habersham4DEditor Win64 Development -Project="%PROJ%" -WaitMutex
exit /b %ERRORLEVEL%
