# Docs index

One line per doc: what it covers, key addresses, switches, queues.

- `001-caw-measure.md`: CAW install size (294 MB, 174 files) and code split (6.3 MB .NET incl. CAW.exe, 18 MB native Sims3Common + Sims3PipelineHelper), version 1.0.5004.18610.
- `002-caw-large-world-re.md` (2026-11-26, static, no run; handoff `handoffs/caw-re-1126.md`): CAW layout (CAW.exe .NET 32-bit, LAA set; engine `Sims3Common.dll` native, 1,044 P/Invokes via CSHostWrap), world-size limits (managed size list 256..2048 in `NewWorldDialog`; native `World::InitFromImage 0x10240110` unbounded; lot bounds test `0x1023EDD0`; max lot 64 `0x1036BD80`; physics root 4096 `0x10ABF334`; bounds resource 0x90624C1B read `0x102390C0` / write `0x10234820`), world files and export path, CAW memory, WS-0 recipe (2048 m stock first, 4096 m second), open list, claims V-002-1..11 / I-002-1..4.
