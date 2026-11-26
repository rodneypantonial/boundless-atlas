@echo off
rem Builds and runs the height pager self-check (x86, like atlas.asi) into out\. Needs Visual Studio with the x86 C++ tools.
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
cl /nologo /O2 /MT /W4 /WX /EHa /D_CRT_SECURE_NO_WARNINGS /Fo"out\\" /Fe"out\heights.exe" heights.cpp || exit /b 1
out\heights.exe
