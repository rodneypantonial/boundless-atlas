@echo off
rem Offline self-check of native/atlas/fardesc.cpp (docs/045 MH-3, MH-8): builds store-test.cpp (x86, as atlas.asi)
rem into mods\atlas\out\selftest\ and runs it against a scratch root under %TEMP%. Needs Visual Studio with the x86 tools.
setlocal
set OUT=%~dp0..\..\..\mods\atlas\out\selftest
if not exist "%OUT%" mkdir "%OUT%"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /O2 /MT /W3 /WX /D_CRT_SECURE_NO_WARNINGS /Fo"%OUT%\\" /Fe"%OUT%\fardesc-store-test.exe" store-test.cpp /link kernel32.lib advapi32.lib >"%OUT%\fardesc-store-build.log" || (type "%OUT%\fardesc-store-build.log" & exit /b 1)
set "FD_TEST_ROOT=%TEMP%\atlas-fd-selftest-%RANDOM%"
"%OUT%\fardesc-store-test.exe"
set RC=%ERRORLEVEL%
if exist "%FD_TEST_ROOT%" rmdir /s /q "%FD_TEST_ROOT%"
exit /b %RC%
