@echo off
rem Makes the stand-alone program in ..\habershamExe (beside this project). Close the simulator first.
setlocal
call "%~dp0env.bat"
set STAGE=%~dp0..\Saved\Package
set OUT=%~dp0..\..\habershamExe
call "%UE%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJ%" -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -prereqs -nodebuginfo -utf8output -unattended -stagingdirectory="%STAGE%" -applocaldirectory="%UE%\Engine\Binaries\ThirdParty\AppLocalDependencies"
if not "%ERRORLEVEL%"=="0" (echo Package FAILED - nothing was copied. & exit /b 1)
robocopy "%STAGE%\Windows" "%OUT%" /E /NFL /NDL /NJH /NP
rem The job data and the settings the program reads as plain files.
robocopy "%~dp0..\JobData" "%OUT%\Habersham4D\JobData" /E /NFL /NDL /NJH /NP
rem The plan sheets for the clipboard (Tab). They are inside the exe but not in the repository.
if not exist "%~dp0..\PlanSheets\index.json" echo WARNING: no PlanSheets folder, the exe will have no plan sheets.
if exist "%~dp0..\PlanSheets\index.json" robocopy "%~dp0..\PlanSheets" "%OUT%\Habersham4D\PlanSheets" /MIR /NFL /NDL /NJH /NP
robocopy "%~dp0..\Config" "%OUT%\Habersham4D\Config" *.json /NFL /NDL /NJH /NP
rem One file that carries all of it, for other computers.
py -3.12 "%~dp0onefile\make_onefile.py" "%OUT%" "%~dp0..\..\HabershamSimulator.exe"
exit /b %ERRORLEVEL%
