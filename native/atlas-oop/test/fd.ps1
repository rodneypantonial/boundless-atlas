param([string]$OutDir=(Join-Path $env:TEMP 'AtlasFdChecks'))
# Far description store checks (protocol 5, docs/045 §3.8), no game and no Apex checkout: the x64 unit checks of
# atlas-oop.dll (page store and fd store, unit.cpp), then the game-side client (native/atlas/fardesc.cpp) against an x86
# build of the same plugin code (fdclient.cpp), with host losses on demand. /W4 /WX as the shipped builds. Windows only.
$ErrorActionPreference='Stop'
$here=$PSScriptRoot
$atlas=(Resolve-Path (Join-Path $here '../../atlas')).Path
$plugin=(Resolve-Path (Join-Path $here '..')).Path
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(-not $vs){throw 'No installed MSVC toolchain found'}
$dev=Join-Path $vs 'Common7/Tools/VsDevCmd.bat'
$pch=(& node (Join-Path $atlas 'pagecore-hash.ts') 2>$null)
if($pch -notmatch '^0x[0-9A-F]{8}$'){throw "pagecore-hash.ts failed: $pch"}
$common="/nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /DNOMINMAX /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /DATLAS_PAGECORE_HASH=$pch"
function Cl([string]$arch,[string]$args_){
  & cmd.exe /d /c ('call "' + $dev + '" -no_logo -arch=' + $arch + ' -host_arch=x64 >nul && cl.exe ' + $args_)
  if($LASTEXITCODE -ne 0){throw "compile failed: $args_"}
}
Push-Location -LiteralPath $OutDir
try {
  Get-ChildItem -Filter *.obj | Remove-Item -Force
  foreach($d in 'unit-work','fdclient-work'){ if(Test-Path $d){ Remove-Item -Recurse -Force $d } }
  Cl 'x64' "$common /LD /Featlas-oop.dll `"$plugin/plugin.cpp`""
  Cl 'x64' "$common /Feunit.exe `"$here/unit.cpp`""
  Get-ChildItem -Filter *.obj | Remove-Item -Force
  Cl 'x86' "$common /LD /Featlas-oop-x86.dll `"$plugin/plugin.cpp`""
  Cl 'x86' "$common /Fefdclient.exe `"$here/fdclient.cpp`" advapi32.lib"
  $fail=0
  & '.\unit.exe' (Join-Path $OutDir 'atlas-oop.dll') (Join-Path $OutDir 'unit-work')
  if($LASTEXITCODE -ne 0){$fail++}
  & '.\fdclient.exe' (Join-Path $OutDir 'atlas-oop-x86.dll') (Join-Path $OutDir 'fdclient-work')
  if($LASTEXITCODE -ne 0){$fail++; Write-Host "  log: $(Join-Path $OutDir 'fdclient-work\atlas.log')"}
  if($fail){throw "$fail far description store check run(s) failed"}
  Write-Host 'all far description store checks passed'
} finally {Pop-Location}
