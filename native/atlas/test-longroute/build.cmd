@echo off
rem Builds and runs the long-route self-check (x86, like atlas.asi) into out\: game side LR-2 / LR-5 and the host's
rem tile store and graph (LR-4), with the store tools\lr-cut.ts writes (the TS cut and the C++ host must agree).
rem Needs Visual Studio with the x86 C++ tools and Node.
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
node ..\..\..\tools\lr-cut.ts fixture out\fixture.lrts || exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHa /D_CRT_SECURE_NO_WARNINGS /Fo"out\\" /Fe"out\longroute.exe" longroute.cpp || exit /b 1
out\longroute.exe out\fixture.lrts
