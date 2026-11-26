@echo off
rem Builds atlas.asi (32-bit, static CRT) into out\. Needs Visual Studio with the x86 C++ tools.
setlocal
set OUT=%~dp0out
if not exist "%OUT%" mkdir "%OUT%"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /LD /O2 /MT /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fo"%OUT%\\" /Fe"%OUT%\atlas.asi" atlas.cpp pagedlots.cpp world8192.cpp rings.cpp freeze.cpp rebase.cpp seedsims.cpp /link /DLL kernel32.lib advapi32.lib || exit /b 1
echo built %OUT%\atlas.asi
