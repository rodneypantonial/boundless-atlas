@echo off
rem Builds and runs the pixel core self-check (docs/066) (x86, like atlas.asi) into out\. Needs Visual Studio with the x86 C++ tools.
rem Arguments go to the check: --lots <lots.csv> adds the census count check.
setlocal
set "HERE=%CD%"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
cl /nologo /O2 /MT /W4 /WX /EHa /D_CRT_SECURE_NO_WARNINGS /Fo"out\\" /Fe"out\pixels.exe" pixels.cpp || exit /b 1
cd /d "%HERE%"
"%~dp0out\pixels.exe" %*
