// Generated 2026-11-26 from native/atlas/sites-ea169.json (docs/034): Atlas TS3W.exe sites, Steam 1.67 -> EA app 1.69.47.
// Addresses only, no EA bytes. Not wired into any feature yet (docs/034 §4). how: 0 not found (feature must stand down),
// 1 EA bytes checked, 2 ts3native table + unique signature, 3 ts3native data-ref row, 4 inferred, neighbours agree, 5 inferred, nearest neighbour only.
// Only how 1-3 may be used without a byte check on the EA image; 4-5 need the shape check to pass on EA first.
#pragma once
#define ATLAS_EA169_PE 0x6707155C
#define ATLAS_EA169_SIZE 0x00EB5000   // EA testers also run 0x00EB7000 (grown .ooa stub, same code)
struct AtlasSitePair { unsigned long steam, ea; unsigned char how; };
static const AtlasSitePair kAtlasEa169[] = {
    {0x004A8F70, 0x00000000, 0},  // p1: aPkgCtor
    {0x004DDA90, 0x00000000, 0},  // w8192: g_writeByte
    {0x004E16F0, 0x004E18E0, 1},  // rebase: aLockEnter
    {0x004E17B0, 0x004E19A0, 1},  // rebase: aLockLeave
    {0x004E4170, 0x004E43C0, 5},  // p1: aNew
    {0x004E41F0, 0x004E4440, 5},  // p1: aNewTagged
    {0x005044C0, 0x00000000, 0},  // rebase: aAddRef
    {0x00594300, 0x00000000, 0},  // rebase: aPauseSet
    {0x00594314, 0x00000000, 0},  // rebase: pause bits clock+0x40
    {0x00594330, 0x00000000, 0},  // rebase: aPauseClear
    {0x00594453, 0x00000000, 0},  // rebase: frame count clock+0x4C
    {0x005A9583, 0x00000000, 0},  // rebase: transform bit global read
    {0x005FE380, 0x00000000, 0},  // w8192: g_readByte
    {0x0063DC60, 0x0063F250, 4},  // w8192: R1
    {0x00654E83, 0x00000000, 0},  // w8192: R2
    {0x00655514, 0x00000000, 0},  // w8192: R3
    {0x0065C47C, 0x0065D53C, 4},  // w8192: R4
    {0x0065C786, 0x0065D846, 4},  // w8192: R5
    {0x0065CA9B, 0x0065DB5B, 4},  // w8192: R6
    {0x0066CE40, 0x0066E2A0, 4},  // rebase: colour index, u32 per chunk
    {0x00681922, 0x00682D72, 4},  // rebase: shape position +0x10
    {0x00681962, 0x00682DB2, 4},  // rebase: tree drop count +0x14
    {0x006819B0, 0x00682E00, 2},  // rebase: site: exact
    {0x00681E40, 0x00683290, 4},  // rebase: aReinsert
    {0x00682337, 0x00683787, 4},  // atlas-core: kRootReader
    {0x006823EF, 0x0068383F, 4},  // rebase: realm shape vector +8 / +0xC
    {0x00686A90, 0x006880A0, 3},  // rebase: physics world global
    {0x0068719C, 0x0068879C, 4},  // rebase: realm at physics world +8
    {0x00692720, 0x00000000, 0},  // rebase: aRelease
    {0x006E8340, 0x00000000, 0},  // atlas-core: kSceneMgrSetter
    {0x00742A50, 0x007438D0, 5},  // rings: aSave
    {0x00742A56, 0x007438D6, 5},  // rings: stub asm immediate (push)
    {0x007692B0, 0x00000000, 0},  // rings: aSaveImpl
    {0x0076B37F, 0x0076C26F, 5},  // rebase: clock 0x11CDD48
    {0x00784F74, 0x00786144, 4},  // rings: regen call 0x784F74
    {0x007CFC00, 0x007D09A0, 5},  // p1: new id
    {0x007D3C30, 0x00000000, 0},  // p1: aReaderCtor
    {0x007D3C60, 0x00000000, 0},  // p1: aReaderDtor
    {0x007D3EC0, 0x00000000, 0},  // p1: aWriterDtor
    {0x007D3F70, 0x00000000, 0},  // p1: aWriterCtor
    {0x007D4420, 0x00000000, 0},  // p1: aWriterInit
    {0x007D6660, 0x00000000, 0},  // p1: aTableDtor
    {0x007D6710, 0x00000000, 0},  // p1: aTableSave
    {0x007D69B0, 0x00000000, 0},  // p1: aTableCtor
    {0x007D71C0, 0x00000000, 0},  // p1: aTableLoad
    {0x007D76F0, 0x007D7670, 4},  // p1: aCtxCtor
    {0x007D7760, 0x007D76E0, 4},  // p1: aCtxDtor
    {0x007D8290, 0x007D8210, 4},  // p1: ctx open
    {0x007D9810, 0x007D9790, 4},  // rebase: aQuery
    {0x007D9840, 0x007D97C0, 4},  // rebase: dispatch job fn (operand of the 0x7D994E store)
    {0x007D98C0, 0x007D9840, 1},  // rebase: aDispatch
    {0x007D994E, 0x007D98CE, 5},  // rebase: dispatch: job fn 0x7D9840
    {0x007D99D0, 0x007D9950, 5},  // rebase: main thread id
    {0x007D99F0, 0x007D9970, 5},  // rebase: sim thread id
    {0x00829374, 0x00828134, 4},  // rebase: routing lock +0x918, counter 0x1021CF0
    {0x0082A1CF, 0x00828F6F, 2},  // w8192: log text
    {0x0082A1D4, 0x00828F74, 1},  // w8192: R7
    {0x0082A1D9, 0x00828F79, 4},  // w8192: log text
    {0x0082F9A1, 0x0082E611, 4},  // rebase: graph at routing world +0x54
    {0x00836200, 0x00834E70, 2},  // rebase: routing world global
    {0x00935770, 0x00935BE0, 2},  // rebase: component mask +0x2C
    {0x009357B3, 0x00935C23, 5},  // rebase: components from +0x34
    {0x00936CE0, 0x009370B0, 5},  // p1: aSetDtor
    {0x00936DB0, 0x00937180, 5},  // p1: aSetMode
    {0x00936EB0, 0x00937280, 5},  // p1: aSetInit
    {0x009375A0, 0x00000000, 0},  // p1: aSetFill
    {0x00938B50, 0x00938F10, 2},  // rebase: object service global
    {0x0093910C, 0x009394CC, 4},  // rebase: id hash 0x409 buckets (push edi; mov edi, 0x409; div edi)
    {0x0093912D, 0x009394ED, 4},  // rebase: id hash chain +0x10
    {0x00939420, 0x009397E0, 2},  // p1: destroy by id
    {0x0094ED90, 0x00000000, 0},  // p1: aScriptSaveBegin
    {0x0094EF80, 0x00000000, 0},  // p1: script drain
    {0x0094FB60, 0x00000000, 0},  // p1: script-context vtable slot 3 compare
    {0x0094FF00, 0x00000000, 0},  // p1: script load begin
    {0x00950240, 0x00000000, 0},  // p1: script-context vtable slot 2 compare
    {0x00958EEC, 0x009595FC, 4},  // rebase: transform parent +0x30
    {0x00958EFC, 0x0095960C, 4},  // rebase: transform position +0x20
    {0x0096B489, 0x00000000, 0},  // rebase: camera main +0x94
    {0x0096B4A2, 0x00000000, 0},  // rebase: camera +0x98
    {0x0096B551, 0x00000000, 0},  // rebase: camera edit +0xB0
    {0x00971629, 0x00000000, 0},  // rebase: camera target +0x770
    {0x00973B62, 0x00000000, 0},  // rebase: camera controller vtable
    {0x00AB5130, 0x00000000, 0},  // p1: log text
    {0x00AB854F, 0x00AB71BF, 4},  // rebase: lot origin +0x190
    {0x00AB8CF0, 0x00AB7960, 4},  // rebase: aLotMoved
    {0x00AB8D02, 0x00AB7972, 4},  // rebase: lot matrix +0x1B0
    {0x00ABD3DA, 0x00ABC1AA, 4},  // rebase: remote call result byte +8
    {0x00ABE43C, 0x00000000, 0},  // rebase: lot corners +0x134
    {0x00AC1130, 0x00AC07B0, 2},  // loader-a+p1: aLotToScene
    {0x00AC3680, 0x00AC2DD0, 4},  // rings: aMarkDirty
    {0x00AC368A, 0x00AC2DDA, 4},  // rings: stub asm immediate (push)
    {0x00AD9C00, 0x00000000, 0},  // rings: aImpFree
    {0x00AD9F80, 0x00000000, 0},  // rings: aShow
    {0x00AD9F86, 0x00000000, 0},  // rings: stub asm immediate (push)
    {0x00AEB35A, 0x00000000, 0},  // rings: show call 0xAEB35A
    {0x00AEB35F, 0x00000000, 0},  // rings: stub asm immediate (cmp)
    {0x00C12E7E, 0x00000000, 0},  // rings: fog near store 0xC12E7E
    {0x00C12E85, 0x00000000, 0},  // rings: fog far store 0xC12E85
    {0x00C1335F, 0x00000000, 0},  // rings: fog near read 0xC1335F
    {0x00C13386, 0x00000000, 0},  // rings: fog far read 0xC13386
    {0x00C21A85, 0x00000000, 0},  // w8192: header bound
    {0x00C228DC, 0x00000000, 0},  // w8192: saver flag write 1
    {0x00C22905, 0x00000000, 0},  // w8192: saver flag write 2
    {0x00C22A9B, 0x00000000, 0},  // w8192: saver 1 tag
    {0x00C22C54, 0x00000000, 0},  // w8192: saver 2 tag
    {0x00C23BD4, 0x00000000, 0},  // w8192: reader 1 index
    {0x00C23C75, 0x00000000, 0},  // w8192: g_paintFail1
    {0x00C23F4A, 0x00000000, 0},  // w8192: reader 2 index
    {0x00C23FD1, 0x00000000, 0},  // w8192: g_paintFail2
    {0x00C686CB, 0x00C67A4B, 4},  // rebase: lot list WM+0x9C / +0xA0
    {0x00C68779, 0x00C67AF9, 4},  // rebase: world origin z WM+0xB8
    {0x00C6888F, 0x00C67C0F, 4},  // rebase: lot index dirty WM+0x1CC
    {0x00C6D825, 0x00C6CBA5, 4},  // rings: sky 0xC6D825
    {0x00C6F520, 0x00000000, 0},  // p1: aLotSave
    {0x00C70320, 0x00000000, 0},  // p1: aLotLoad
    {0x00C71740, 0x00000000, 0},  // p1: aLotNames
    {0x00D78153, 0x00000000, 0},  // loader-a: append: node+0 next, +4 prev, at the tail
    {0x00D7EE2B, 0x00D7F1EB, 4},  // loader-a: bind: append to the list at H+0xBD8
    {0x00D7F35D, 0x00D7F71D, 4},  // loader-a: [0x11EE514] = host object, interface at +8
    {0x00D7F82C, 0x00D7FBEC, 4},  // loader-a: second append path 0xD7F6F0 (host methods 0xD80B80 / 0xD80BA0)
    {0x00D80C26, 0x00D80FE6, 4},  // loader-a: ScriptTick: state = node+0x20
    {0x00D80C60, 0x00D81020, 4},  // loader-a: state 0 -> 1
    {0x00D80F3D, 0x00D812FD, 4},  // loader-a: ScriptTick state compare 1
    {0x00D810F1, 0x00D814B1, 4},  // loader-a: ScriptTick state compare 2
    {0x00D811EB, 0x00D815AB, 4},  // loader-a: last compare; else next node (0xD80C7A)
    {0x00D81CF5, 0x00D820B5, 4},  // loader-a: ScriptTick, then the init walk
    {0x00D81D12, 0x00D820D2, 4},  // loader-a: ScriptTick, then the init walk
    {0x00E82550, 0x00E82570, 2},  // freeze+oop+p1+rebase+rings: aAddIcall
    {0x00F20C20, 0x00000000, 0},  // rebase: camera glue +0x14
    {0x00FB2600, 0x00FFC7A8, 5},  // p1: kPkgVtable
    {0x00FEFBCC, 0x00000000, 0},  // atlas-core: kRootAddr
    {0x01020C78, 0x0106BCD0, 4},  // rebase: kChunkM
    {0x01021CF0, 0x0106CD48, 3},  // rebase: kRtLockCounter
    {0x01043F8C, 0x00000000, 0},  // p1: kScriptCtxVtable
    {0x01045CF8, 0x00000000, 0},  // rebase: kVtCam
    {0x01065268, 0x00000000, 0},  // p1+rebase+rings: kLotVtable
    {0x011601E0, 0x011B5FD0, 4},  // rings: save slot 0x11601E0
    {0x011CDD48, 0x01227DC8, 5},  // rebase: kClock
    {0x011CF490, 0x01229540, 3},  // rebase: kPhysWorldPP
    {0x011D1860, 0x0122B910, 4},  // atlas-core: kSceneMgrPtr
    {0x011D8900, 0x012329B0, 4},  // p1: kLastIdP
    {0x011D8A88, 0x01232B38, 3},  // rebase: kMainIdP
    {0x011D8A8C, 0x01232B3C, 3},  // rebase: kSimIdP
    {0x011D9128, 0x012331D8, 3},  // rebase+w8192: g_ppRouteWorld
    {0x011DC350, 0x012363F0, 3},  // p1+rebase: kObjSvcPP
    {0x011E9158, 0x012431F8, 3},  // rebase: kTransformBitP
    {0x011E9400, 0x012434A0, 4},  // rebase: kCamSvcPP
    {0x011ECBC4, 0x01246C54, 3},  // p1+rebase+rings+w8192: kWorldMgrPP
    {0x011EE514, 0x012485A4, 3},  // freeze+oop+p1+rebase+rings: kScriptHostPP
};
static const int kAtlasEa169Count = 149;
