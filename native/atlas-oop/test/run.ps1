param(
  [Parameter(Mandatory=$true)][string]$ApexDir,   # an Apex Radiance checkout with PR #158 (branch feature/oop-plugin-host)
  [string]$OutDir=(Join-Path $env:TEMP 'AtlasOopChecks')
)
# Atlas store checks (docs/025): x64 unit checks of atlas-oop.dll, then the x86 client (oop.cpp) against Apex's real
# 64-bit host with the plugin loaded, one process per mode. No game. Windows only: MSVC and the Windows section/event
# channel of the Apex host (the same toolchain as Apex's own tools/oop_helper_test/run.ps1).
$ErrorActionPreference='Stop'
$here=$PSScriptRoot
$atlas=(Resolve-Path (Join-Path $here '../../atlas')).Path
$plugin=(Resolve-Path (Join-Path $here '..')).Path
$ApexDir=(Resolve-Path $ApexDir).Path
foreach($f in 'native/ts3wrap/oop_host.cpp','native/ts3wrap/oop_plugin.h','features/oop_client.cpp','tools/oop_helper_test/check.cpp'){
  if(-not (Test-Path (Join-Path $ApexDir $f))){throw "Apex checkout has no $f (needs PR #158)"}
}
# the vendored ABI header must still be Apex's
$vend=(Get-Content (Join-Path $plugin 'apex/oop_plugin.h') | Select-Object -Skip 3) -join "`n"
$apexAbi=(Get-Content (Join-Path $ApexDir 'native/ts3wrap/oop_plugin.h')) -join "`n"
if($vend -ne $apexAbi){throw 'native/atlas-oop/apex/oop_plugin.h differs from the Apex checkout: refresh the vendored copy'}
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
  # x64: the plugin (as build.cmd builds it), a plugin with another page-core hash, the unit checks, Apex's test host
  Cl 'x64' "$common /LD /Featlas-oop.dll `"$plugin/plugin.cpp`""
  Cl 'x64' ($common.Replace("/DATLAS_PAGECORE_HASH=$pch",'/DATLAS_PAGECORE_HASH=0x1') + " /LD /Featlas-oop-badhash.dll `"$plugin/plugin.cpp`"")
  Cl 'x64' "$common /Feunit.exe `"$here/unit.cpp`""
  Cl 'x64' "$common /DOOP_TEST_HOST /Feoop_host.exe `"$ApexDir/tools/oop_helper_test/check.cpp`" `"$ApexDir/native/ts3wrap/oop_host.cpp`""
  # x86: the game's side. Apex's client unchanged (stub config and log), a ts3native stand-in, the Atlas client in a test exe
  Cl 'x86' "$common /LD /I`"$here/apexstub`" /I`"$ApexDir/features`" /FeApexRadiance.asi `"$here/apexstub/apex_stub.cpp`" `"$ApexDir/features/oop_client.cpp`""
  Cl 'x86' "$common /LD /Fets3native.asi `"$here/ts3native_stub.cpp`""
  Cl 'x86' "$common /DATLAS_OOP_TEST /Feroundtrip.exe `"$here/roundtrip.cpp`" `"$atlas/oop.cpp`" advapi32.lib"
  $fail=0
  & node (Join-Path $here '../../../tools/lr-cut.ts') fixture (Join-Path $OutDir 'fixture.lrts') 2>$null | Out-Null
  if($LASTEXITCODE -ne 0){throw 'tools/lr-cut.ts fixture failed'}
  & '.\unit.exe' (Join-Path $OutDir 'atlas-oop.dll') (Join-Path $OutDir 'unit-work') (Join-Path $OutDir 'fixture.lrts')
  if($LASTEXITCODE -ne 0){$fail++}
  foreach($m in 'full','off','noapex','noplugin','badhash','nots3native','noscript','late','worldup'){
    & '.\roundtrip.exe' $m (Join-Path $OutDir 'oop_host.exe') (Join-Path $OutDir "rt-$m")
    if($LASTEXITCODE -ne 0){$fail++; Write-Host "  log: $(Join-Path $OutDir "rt-$m\atlas.log")"}
  }
  Get-Process oop_host -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$OutDir*" } | Stop-Process -Force
  if($fail){throw "$fail Atlas store check run(s) failed"}
  Write-Host 'all Atlas store checks passed'
} finally {Pop-Location}
