# 001. CAW install: size and code split (2026-11-23)

Installer `worldtool.exe` from thesims3.com (InstallShield, unsigned, 179,881,574 bytes, SHA256 AE1301CD...79410). Silent install fails (exit 0x80044000, InstallScript needs a response file); installed by hand to `D:\Program Files\Electronic Arts\The Sims 3 Create a World Tool`. Local copy in `caw-copy/` (ignored). CAW.exe file version 1.0.5004.18610.

## Size [measured]

174 files, 294 MB. Largest by type: `.precomp` 88 MB (1), `.world` 71 MB (2), `.dds` 32 MB (37), `.layer` 27 MB (3), `.dll` 24 MB (32), `.package` 19 MB (2).

## Code split [measured: CLI header check]

| Binary | KB | Kind |
|---|---:|---|
| Sims3Common.dll | 12,856 | native (engine: terrain, scene, rendering; inferred) |
| Sims3PipelineHelper.dll | 5,188 | native |
| CAW.exe | 2,512 | .NET |
| DotNetMagic.DLL | 1,060 | .NET (third-party UI library) |
| SimIFace.dll, CSHostWrap.dll, ScriptCore.dll, Sims3Pipeline.dll, Sims3Metadata.dll, DbDataLayer.dll, SharedDotNet.dll, ToolUtil.dll, LDAL.dll, Sims3MetadataToolsOnly.dll, GameEngine.dll, DBDataLib.dll | 2,772 | .NET |

Managed 6.3 MB, native 18.0 MB (localized `WorldBuilderCS.resources.dll` satellites excluded). The editor and its world logic are .NET (decompilable from our copy); the engine is two native DLLs. CSHostWrap may be mixed-mode C++/CLI [inferred, check].

## Next

Static pass: where the 2048 m map limit and placement bounds live (managed vs Sims3Common), the layer save path, the Edit in Game launch path, and whether world build and save can be called without the UI (for the CAW agent harness).
