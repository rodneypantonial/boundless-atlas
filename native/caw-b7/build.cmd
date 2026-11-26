@echo off
rem Builds the CAW patch DLL (32-bit, static CRT) as out\winmm.dll. Run through `node tools/caw/caw-b7.ts build`, which
rem writes out\winmm-forwards.h from this machine's winmm first. Needs Visual Studio with the x86 C++ tools.
setlocal
set OUT=%~dp0out
if not exist "%OUT%\winmm-forwards.h" (echo out\winmm-forwards.h missing: run node tools/caw/caw-b7.ts build & exit /b 1)
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /LD /O2 /MT /W4 /WX /D_CRT_SECURE_NO_WARNINGS /I"%OUT%" /Fo"%OUT%\\" /Fe"%OUT%\winmm.dll" cawb7.cpp ..\atlas\world8192.cpp /link /DLL kernel32.lib || exit /b 1
echo built %OUT%\winmm.dll
