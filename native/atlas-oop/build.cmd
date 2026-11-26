@echo off
rem Builds atlas-oop.dll (64-bit, static CRT): the Atlas plugin of Apex Radiance's restart host (docs/025), into out\
rem (or %ATLAS_OUT%). Needs Visual Studio with the x64 C++ tools and Node. Install: next to ts3wrap.exe, and
rem [oop] plugins = ["atlas-oop.dll"] in ApexRadiance.toml.
setlocal
set OUT=%~dp0out
if not "%ATLAS_OUT%"=="" set "OUT=%ATLAS_OUT%"
if not exist "%OUT%" mkdir "%OUT%"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
for /f "usebackq delims=" %%h in (`node "%~dp0..\atlas\pagecore-hash.ts" 2^>nul`) do set "PCH=%%h"
if not defined PCH (echo node pagecore-hash.ts failed & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /LD /O2 /MT /W4 /WX /EHsc /std:c++17 /D_CRT_SECURE_NO_WARNINGS /DATLAS_PAGECORE_HASH=%PCH% /Fo"%OUT%\\" /Fe"%OUT%\atlas-oop.dll" plugin.cpp /link /DLL kernel32.lib || exit /b 1
echo built %OUT%\atlas-oop.dll (page core %PCH%)
