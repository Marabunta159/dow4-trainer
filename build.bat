@echo off
rem Builds the trainer with the Visual Studio C++ Build Tools (2019 or newer):
rem   build\agent.dll        runs inside the game (hooks, game logic)
rem   dist\DoW4-Trainer.exe  window + hotkeys, carries agent.dll as a resource
setlocal
cd /d "%~dp0"
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo Visual Studio C++ Build Tools not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
if not exist dist mkdir dist
set MH=third_party\minhook\src
set CF=/nologo /O1 /MT /GS- /W3 /EHsc /std:c++17 /utf-8 /Fobuild\
cl %CF% /LD /Febuild\agent.dll src\agent\agent.cpp %MH%\hook.c %MH%\buffer.c %MH%\trampoline.c %MH%\hde\hde64.c /link /OPT:REF /OPT:ICF || exit /b 1
rc /nologo /fo build\app.res src\app\app.rc || exit /b 1
cl %CF% /Fedist\DoW4-Trainer.exe src\app\main.cpp build\app.res /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF user32.lib gdi32.lib shell32.lib ole32.lib winhttp.lib comctl32.lib || exit /b 1
echo Built dist\DoW4-Trainer.exe
