// Generated 2026-11-27; 2026-12-03 docs/034 §8: the 9 inferred rows verified (whole-function masked compare) from native/atlas/sites-ea169.json by tools/ea169-sites.ts (docs/034 §6, docs/059): Atlas TS3W.exe
// sites, Steam 1.67 -> EA app 1.69.47. Addresses only, no EA bytes. how: 0 unmatched (feature must stand down),
// 1 verified (unique masked byte match + caller / call-target / vtable check agree), 2 verified by xref only (bytes not
// unique; unique callers or vtable slots name it), 4 inferred (unique byte match, no xref check, or one caller only).
// Only how 1-2 may be used without a shape check on the EA image; 4 needs the feature's shape check to pass on EA first.
// mask: bit per json feature tag (atlas_sites.h kAtlasTag*). Read by sites.cpp only (AtlasAddr, the gates).
#pragma once
#define ATLAS_EA169_PE 0x6707155C
#define ATLAS_EA169_SIZE 0x00EB5000   // EA testers also run 0x00EB7000 (grown .ooa stub, same code)
struct AtlasSitePair { unsigned long steam, ea; unsigned char how; unsigned short mask; };
static const AtlasSitePair kAtlasEa169[] = {
    {0x0044C470, 0x0044C5D0, 2, 0x0002},  // rebase: gap sweep shape 0x8CEABC: rel32 call target
    {0x004A8F70, 0x004A8EC0, 1, 0x0003},  // p1+rebase: aPkgCtor
    {0x004AFDA0, 0x004AFB10, 1, 0x0002},  // rebase: FindDatabase
    {0x004DDA90, 0x004DDC30, 1, 0x0004},  // w8192: g_writeByte
    {0x004DDB00, 0x004DDC80, 1, 0x0008},  // stream-height: kEaWrite
    {0x004E16F0, 0x004E18E0, 1, 0x0002},  // rebase: aLockEnter
    {0x004E17B0, 0x004E19A0, 1, 0x0002},  // rebase: aLockLeave
    {0x004E3F70, 0x004E41C0, 2, 0x001A},  // stream-height+rebase+stream-terrain: kGetter
    {0x004E3F90, 0x004E41E0, 1, 0x0002},  // rebase: heap alloc (pond re-entry)
    {0x004E3FB0, 0x004E4200, 1, 0x0002},  // rebase: Atlas/StripTD
    {0x004E4170, 0x004E43C0, 1, 0x0003},  // p1+rebase: aNew
    {0x004E41F0, 0x004E4480, 2, 0x0001},  // p1: aNewTagged
    {0x004E51B0, 0x004E5410, 1, 0x0002},  // rebase: heap free: null returns
    {0x004E69D0, 0x004E6C30, 2, 0x0008},  // stream-height: kGetter
    {0x004F3A21, 0x004F3BF1, 1, 0x0020},  // born: born: skip list parsed, junk and comments left out
    {0x005044C0, 0x00732B00, 1, 0x0042},  // physics+rebase: aAddRef
    {0x0058C380, 0x0058B990, 1, 0x0080},  // core: kCfgReg
    {0x00593550, 0x005932C0, 1, 0x0002},  // rebase: UH-4 consume switch 0x593550: xchg [this+0xF8]
    {0x00593633, 0x005933A3, 1, 0x0002},  // rebase: UH-4 publish writes the write index +0x6C
    {0x00594300, 0x00594070, 1, 0x0002},  // rebase: aPauseSet
    {0x00594314, 0x00594084, 1, 0x0002},  // rebase: pause bits clock+0x40
    {0x00594330, 0x005940A0, 1, 0x0002},  // rebase: aPauseClear
    {0x00594453, 0x005941C3, 1, 0x0042},  // physics+rebase: frame count clock+0x4C
    {0x005A9583, 0x005A9C33, 1, 0x0002},  // rebase: transform bit global read
    {0x005FE380, 0x0057DDF0, 2, 0x0004},  // w8192: g_readByte
    {0x006211B8, 0x006221D8, 1, 0x0002},  // rebase: UH-3 entry rooms +0x90
    {0x00627100, 0x006284B0, 1, 0x0002},  // rebase: rebase-uh.inl:834
    {0x00627E2E, 0x006291DE, 1, 0x0002},  // rebase: UH-1 lot hash next +0x190
    {0x00628B8E, 0x00629F0E, 1, 0x0002},  // rebase: UH-1 internal node vtable 0xFEC0C0
    {0x0063DC60, 0x0063F250, 1, 0x0004},  // w8192: R1
    {0x00652EB7, 0x00654507, 1, 0x0002},  // rebase: FindClosest block chunk key +0x28
    {0x006540E9, 0x006553C9, 1, 0x0002},  // rebase: G-519 W init calls 0x6735C0(W+0x18; R, G)
    {0x006540FB, 0x006553DB, 1, 0x0002},  // rebase: FindClosest object W+0xE0 (init call 0x654101)
    {0x0065479F, 0x00655A3F, 1, 0x0002},  // rebase: FindClosest gather empties candidates +0x30 / +0x34
    {0x00654A57, 0x00655CF7, 1, 0x0002},  // rebase: FindClosest gather clears flag 0x400
    {0x00654D83, 0x00656023, 1, 0x0002},  // rebase: locomotion manager global 0x11D9140
    {0x00654E83, 0x00656123, 1, 0x0004},  // w8192: R2
    {0x00655514, 0x006567B4, 1, 0x0004},  // w8192: R3
    {0x00657650, 0x00658860, 1, 0x0002},  // rebase: aClosedInit
    {0x006576D4, 0x006588E4, 1, 0x0002},  // rebase: G-519 footprint node free ret 8
    {0x00657F8D, 0x0065904D, 1, 0x0002},  // rebase: G-519 W reset: W+0xC4 = empty buckets 0x114C900
    {0x00658091, 0x00659151, 1, 0x0002},  // rebase: G-519 W reset frees the old footprint nodes via 0x657650
    {0x0065C47C, 0x0065D53C, 1, 0x0004},  // w8192: R4
    {0x0065C786, 0x0065D846, 1, 0x0004},  // w8192: R5
    {0x0065CA9B, 0x0065DB5B, 1, 0x0004},  // w8192: R6
    {0x006643FA, 0x0066548A, 1, 0x0002},  // rebase: UH-2 footprint hash key u64 +0
    {0x0066465E, 0x006656EE, 1, 0x0002},  // rebase: UH-1 tree vtable 0xFED994
    {0x0066CE10, 0x0066E270, 1, 0x0002},  // rebase: kSomPP
    {0x0066CE40, 0x0066E2A0, 1, 0x0002},  // rebase: colour index, u32 per chunk
    {0x0066F8E2, 0x00670DE2, 1, 0x0002},  // rebase: shoreline find: anchor G+0x30
    {0x0066F8F0, 0x00670DF0, 1, 0x0002},  // rebase: shoreline find: key +0x10, left +4
    {0x0066FC44, 0x00671144, 1, 0x0002},  // rebase: G cell index z * width (+4) + x
    {0x006735BB, 0x00674B9B, 1, 0x0002},  // rebase: G-519 closed-list init body ret 8
    {0x006735C0, 0x00674BA0, 1, 0x0002},  // rebase: aClosedInit
    {0x00681776, 0x00682BC6, 1, 0x0040},  // physics: tree ctor: vtable 0xFEFB8C
    {0x00681786, 0x00682BD6, 1, 0x0040},  // physics: tree ctor: inline levels at +0x2C
    {0x006818F0, 0x00682D40, 1, 0x0040},  // physics: aReset
    {0x00681922, 0x00682D72, 1, 0x0002},  // rebase: shape position +0x10
    {0x00681962, 0x00682DB2, 1, 0x0042},  // physics+rebase: insert: drop count +0x14
    {0x0068196D, 0x00682DBD, 1, 0x0040},  // physics: insert: ret 4
    {0x0068197B, 0x00682DCB, 1, 0x0040},  // physics: insert: shape entry +0x48
    {0x006819B0, 0x00682E00, 1, 0x0002},  // rebase: site: exact
    {0x006819C8, 0x00682E18, 1, 0x0040},  // physics: reinsert: ret 4 (one argument)
    {0x00681A70, 0x00682EC0, 1, 0x0040},  // physics: aReset
    {0x00681A99, 0x00682EE9, 1, 0x0040},  // physics: reset: root node at tree+8
    {0x00681AE4, 0x00682F34, 1, 0x0040},  // physics: reset: level vector at tree+0x18
    {0x00681E40, 0x00683290, 2, 0x0042},  // physics+rebase: tree at realm +4
    {0x00682080, 0x006834D0, 1, 0x0002},  // rebase: rebase-gaps.inl:84
    {0x0068208E, 0x006834DE, 1, 0x0002},  // rebase: realm remove reads the index +0x38
    {0x00682337, 0x00683787, 1, 0x0180},  // core+houseboat: kRootAddr
    {0x006823E0, 0x00683830, 1, 0x0002},  // rebase: rebase-gaps.inl:83
    {0x006823EF, 0x0068383F, 1, 0x0042},  // physics+rebase: realm shape vector +8 / +0xC
    {0x006823FF, 0x0068384F, 1, 0x0002},  // rebase: realm add stores the index +0x38
    {0x00682780, 0x00683BC0, 1, 0x0002},  // rebase: SetUserData 0x682780 writes +0x40 / +0x44
    {0x00682909, 0x00683D59, 1, 0x0002},  // rebase: shape base ctor zeroes +0x40 / +0x44
    {0x00682986, 0x00683DB6, 1, 0x0002},  // rebase: shape copy ctor copies +0x40 / +0x44
    {0x00686A90, 0x006880A0, 1, 0x0042},  // physics+rebase: physics world global
    {0x00686ED0, 0x006884D0, 2, 0x0002},  // rebase: physics add
    {0x00686EDA, 0x006884DA, 1, 0x0002},  // rebase: physics add compares the current thread
    {0x00686F42, 0x00688542, 1, 0x0002},  // rebase: physics add's direct path: [world+8] 0x6823E0
    {0x00686F50, 0x00688550, 1, 0x0002},  // rebase: physics remove
    {0x00686FBB, 0x006885BB, 1, 0x0002},  // rebase: physics remove's direct path: [world+8] 0x682080
    {0x0068719C, 0x0068879C, 1, 0x0042},  // physics+rebase: realm at physics world +8
    {0x00692720, 0x00A77970, 1, 0x0042},  // physics+rebase: aRelease
    {0x00693796, 0x00694D06, 1, 0x0002},  // rebase: UH-4 consume skips while +0xF8 is set
    {0x006E4920, 0x006E56E0, 2, 0x0002},  // rebase: R-9 strip shape 0x6E84C0: rel32 jmp target
    {0x006E8330, 0x006E90F0, 1, 0x0002},  // rebase: renderer getter
    {0x006E8340, 0x006E9100, 1, 0x0080},  // core: kSceneMgrPtr
    {0x006E84C0, 0x006E9270, 1, 0x0002},  // rebase: renderer remove
    {0x006F51C0, 0x006F5EF0, 1, 0x0002},  // rebase: model writer compare entry
    {0x006FAC70, 0x006FB8D0, 1, 0x0002},  // rebase: SceneNode_MarkDirty 0x6FAC70
    {0x006FCF50, 0x006FDBB0, 1, 0x0002},  // rebase: scene model writer 0x6FCF50 (matrix arg)
    {0x006FDE10, 0x006FEA90, 1, 0x0002},  // rebase: scene object manager global 0x11D1CF8
    {0x006FE3C0, 0x006FF080, 1, 0x0002},  // rebase: scene buckets at SOM+4
    {0x006FE3D9, 0x006FF099, 1, 0x0002},  // rebase: scene node at model+8
    {0x006FE8C0, 0x006FF580, 1, 0x0002},  // rebase: UH-5 fog map buckets SOM+0x118C
    {0x00701F85, 0x00702C55, 1, 0x0002},  // rebase: UH-5 fog writer map SOM+0x1188
    {0x00720DBF, 0x00721ADF, 1, 0x0002},  // rebase: UH-6 EffectsManager global 0x11D2E50
    {0x00742A50, 0x007438C0, 1, 0x0200},  // rings: aSave
    {0x00742A56, 0x007438C6, 1, 0x0200},  // rings: stub asm immediate (push)
    {0x00742D00, 0x00743B70, 1, 0x0002},  // rebase: kWrPondVt
    {0x0074E3A7, 0x0074F2E7, 1, 0x0002},  // rebase: UH-7 register takes R+8 with EA's lock 0x4E16F0
    {0x0074E410, 0x0074F350, 1, 0x0002},  // rebase: route unregister 0x74E410
    {0x0075377C, 0x0075467C, 1, 0x0002},  // rebase: UH-7 route list head +0x38
    {0x00753819, 0x00754719, 1, 0x0002},  // rebase: UH-7 RouteManager global 0x11D40C4
    {0x0075D640, 0x0075E600, 1, 0x0002},  // rebase: route dtor 0x75D640
    {0x0075D651, 0x0075E611, 1, 0x0002},  // rebase: route dtor writes the route vtable
    {0x00760DE1, 0x00761DA1, 1, 0x0400},  // longroute: kGuardSite
    {0x007692B0, 0x0076A230, 1, 0x0200},  // rings: aSaveImpl
    {0x0076B37F, 0x0076C26F, 1, 0x0042},  // physics+rebase: clock 0x11CDD48
    {0x00784F74, 0x00786144, 1, 0x0200},  // rings: regen call 0x784F74
    {0x0078F2B0, 0x00790440, 1, 0x0002},  // rebase: rebase-wr-check.inl:271
    {0x007CFC00, 0x007D09A0, 1, 0x0001},  // p1: new id
    {0x007D3C30, 0x007D3AC0, 2, 0x0001},  // p1: aReaderCtor
    {0x007D3C60, 0x007D3AF0, 2, 0x0001},  // p1: aReaderDtor
    {0x007D3EC0, 0x007D3D70, 1, 0x0001},  // p1: aWriterDtor
    {0x007D3F70, 0x007D3E20, 1, 0x0001},  // p1: aWriterCtor
    {0x007D4420, 0x007D42D0, 1, 0x0001},  // p1: aWriterInit
    {0x007D6660, 0x007D65E0, 1, 0x0001},  // p1: aTableDtor
    {0x007D6710, 0x007D6690, 1, 0x0001},  // p1: aTableSave
    {0x007D69B0, 0x007D6930, 1, 0x0001},  // p1: aTableCtor
    {0x007D71C0, 0x007D7140, 1, 0x0001},  // p1: aTableLoad
    {0x007D76F0, 0x007D7670, 1, 0x0003},  // p1+rebase: aCtxCtor
    {0x007D7760, 0x007D76E0, 1, 0x0003},  // p1+rebase: aCtxDtor
    {0x007D8290, 0x007D8210, 1, 0x0001},  // p1: pkg ctor
    {0x007D9810, 0x007D9790, 1, 0x0042},  // physics+rebase: aQuery
    {0x007D9840, 0x007D97C0, 1, 0x0002},  // rebase: dispatch: job fn 0x7D9840
    {0x007D98C0, 0x007D9840, 1, 0x0042},  // physics+rebase: aDispatch
    {0x007D994E, 0x007D98CE, 1, 0x0002},  // rebase: dispatch: job fn 0x7D9840
    {0x007D99D0, 0x007D9950, 1, 0x0002},  // rebase: main thread id
    {0x007D99F0, 0x007D9970, 1, 0x0042},  // physics+rebase: sim thread id
    {0x00807AA0, 0x00806D50, 1, 0x0002},  // rebase: rebase-uh.inl:886
    {0x0080E130, 0x0080D3E0, 1, 0x0002},  // rebase: footprint vt+0x6C 0x80E130 (lot count down)
    {0x0080EED0, 0x0080E1E0, 1, 0x0002},  // rebase: rebase-uh.inl:884
    {0x0080EEE3, 0x0080E1F3, 1, 0x0002},  // rebase: UH-8 footprint base vtable 0x1020AE8 in the base ctor
    {0x0080F2F0, 0x0080E610, 1, 0x0002},  // rebase: rebase-uh.inl:885
    {0x0081A11B, 0x008192CB, 1, 0x0002},  // rebase: 0x81A0E0 plain record, point 0
    {0x0081AC07, 0x00819DB7, 1, 0x0002},  // rebase: 0xE99B65D5 re-tags the plain record
    {0x0081B168, 0x0081A318, 1, 0x0002},  // rebase: 0x443F45CE record after the portal record
    {0x0081C194, 0x0081B344, 1, 0x0002},  // rebase: segment record type to path +0xB0
    {0x0081C1AF, 0x0081B35F, 1, 0x0002},  // rebase: segment record point to path +0xC0
    {0x0081FA20, 0x0081E980, 1, 0x0002},  // rebase: path copy ctor 0x81FA20
    {0x0081FF60, 0x0081EEC0, 1, 0x0002},  // rebase: path dtor 0x81FF60
    {0x008204B0, 0x0081F410, 1, 0x0002},  // rebase: path ctor 0x8204B0
    {0x00829374, 0x00828134, 1, 0x0002},  // rebase: routing lock +0x918, counter 0x1021CF0
    {0x00829C0E, 0x008289AE, 1, 0x0002},  // rebase: world planner W at routing world +0x960
    {0x0082A030, 0x00828DD0, 1, 0x0002},  // rebase: WaterGrid_BuildFromWorld 0x82A030 (thiscall routing world)
    {0x0082A1CF, 0x00828F6F, 1, 0x0004},  // w8192: log text
    {0x0082A1D4, 0x00828F74, 1, 0x0004},  // w8192: R7
    {0x0082C6E0, 0x0082B3B0, 1, 0x0400},  // longroute: g_planLocked
    {0x0082F9A1, 0x0082E611, 1, 0x0002},  // rebase: graph at routing world +0x54
    {0x008352E4, 0x00833F54, 1, 0x0002},  // rebase: build/buy exit tail: routing world +0x983 test before 0x82A030
    {0x00836200, 0x00834E70, 1, 0x0002},  // rebase: routing world global
    {0x00839D75, 0x00838AA5, 1, 0x0002},  // rebase: locomotion body slot agent+0x30
    {0x0083CEA7, 0x0083BB17, 1, 0x0002},  // rebase: rail track hash count +8, buckets +4
    {0x0083CEF3, 0x0083BB63, 1, 0x0002},  // rebase: locomotion agent list head +0x40
    {0x0083CF2C, 0x0083BB9C, 1, 0x0002},  // rebase: locomotion agent link +0x40
    {0x00854BB8, 0x00853858, 1, 0x0002},  // rebase: stairs body vtable 0x1027390
    {0x00857236, 0x00855EF6, 1, 0x0002},  // rebase: rail body vtable 0x1027690
    {0x0085761C, 0x008562DC, 1, 0x0002},  // rebase: rail body point +0x100
    {0x008CEAAF, 0x008CF70F, 1, 0x0002},  // rebase: Distribute stop message id +0x124
    {0x008CEABC, 0x008CF71C, 1, 0x0002},  // rebase: Distribute stop: call 0x44C470, test eax
    {0x008FD2F8, 0x008FDDF8, 1, 0x0002},  // rebase: UH-6 Particles interface vtable at +8
    {0x008FE234, 0x008FED34, 1, 0x0002},  // rebase: UH-6 Particles live list sentinel +0x1C
    {0x00907AD9, 0x00908569, 1, 0x0002},  // rebase: UH-6 Ribbon interface vtable at +4
    {0x009086B1, 0x009092E1, 1, 0x0002},  // rebase: UH-6 Ribbon points +0x13C
    {0x00911800, 0x009120E0, 1, 0x0004},  // w8192: kCawReadRva
    {0x009173CF, 0x00917BFF, 1, 0x0002},  // rebase: UH-6 world hash buckets mgr+0x368
    {0x0091A76A, 0x0091AE3A, 1, 0x0002},  // rebase: UH-6 pending effect index vector +0x40
    {0x0091BB16, 0x0091C1E6, 1, 0x0002},  // rebase: UH-6 live effect index vector +0x50
    {0x0091BC0A, 0x0091C2DA, 1, 0x0002},  // rebase: UH-6 update recomputes a dirty effect 0x92E0C0
    {0x0092DA15, 0x0092DFE5, 1, 0x0002},  // rebase: UH-6 Start keeps its argument at +0x3C
    {0x0092DA2D, 0x0092DFFD, 1, 0x0002},  // rebase: UH-6 effect components +0x220 / +0x224
    {0x0092E0C0, 0x0092E690, 2, 0x0002},  // rebase: UH shape 0x91BC0A: rel32 call target
    {0x00935770, 0x00935BE0, 1, 0x0002},  // rebase: component mask +0x2C
    {0x009357B3, 0x00935C23, 1, 0x0002},  // rebase: components from +0x34
    {0x00936CE0, 0x009370B0, 1, 0x0001},  // p1: aSetDtor
    {0x00936DB0, 0x00937180, 1, 0x0001},  // p1: aSetMode
    {0x00936EB0, 0x00937280, 1, 0x0001},  // p1: aSetInit
    {0x009375A0, 0x00937970, 1, 0x0001},  // p1: aSetFill
    {0x00938B50, 0x00938F10, 1, 0x0002},  // rebase: object service global
    {0x0093910C, 0x009394CC, 1, 0x0002},  // rebase: id hash 0x409 buckets (push edi; mov edi, 0x409; div edi)
    {0x0093912D, 0x009394ED, 1, 0x0002},  // rebase: id hash chain +0x10
    {0x00939420, 0x009397E0, 1, 0x0001},  // p1: new id
    {0x0094ED90, 0x0094F4B0, 1, 0x0001},  // p1: aScriptSaveBegin
    {0x0094EF80, 0x0094F6A0, 1, 0x0001},  // p1: script drain
    {0x0094FB60, 0x00950240, 1, 0x0001},  // p1: script-context vtable slot 3 compare
    {0x0094FF00, 0x009505E0, 1, 0x0001},  // p1: script drain
    {0x00950240, 0x00950920, 1, 0x0001},  // p1: script-context vtable slot 2 compare
    {0x00958EEC, 0x009595FC, 1, 0x0002},  // rebase: transform parent +0x30
    {0x00958EFC, 0x0095960C, 1, 0x0002},  // rebase: transform position +0x20
    {0x0096B489, 0x0096BA19, 1, 0x0002},  // rebase: camera main +0x94
    {0x0096B4A2, 0x0096BA32, 1, 0x0002},  // rebase: camera +0x98
    {0x0096B551, 0x0096BAE1, 1, 0x0002},  // rebase: camera edit +0xB0
    {0x00971629, 0x00971C69, 1, 0x0002},  // rebase: camera target +0x770
    {0x00973B62, 0x009741E2, 1, 0x0002},  // rebase: camera controller vtable
    {0x00AA8300, 0x00AA6DC0, 1, 0x0008},  // stream-height: kGetter
    {0x00AA83BC, 0x00AA6E7C, 1, 0x0008},  // stream-height: heightpager.cpp:71
    {0x00AA83D0, 0x00AA6E90, 1, 0x0008},  // stream-height: kGetter
    {0x00AA8410, 0x00AA6ED0, 1, 0x0008},  // stream-height: kGetter
    {0x00AA86FB, 0x00AA71BB, 1, 0x0008},  // stream-height: heightpager.cpp:70
    {0x00AA8717, 0x00AA71D7, 1, 0x0008},  // stream-height: heightpager.cpp:70
    {0x00AA87ED, 0x00AA72AD, 1, 0x0008},  // stream-height: heightpager.cpp:71
    {0x00AB2C8E, 0x00AB185E, 1, 0x0002},  // rebase: UH-3 builders read lot+0x1A0
    {0x00AB2D14, 0x00AB18E4, 1, 0x0002},  // rebase: UH-3 builders read lot+0x190
    {0x00AB2E30, 0x00AB1A00, 1, 0x0002},  // rebase: rebase-uh.inl:833
    {0x00AB2F00, 0x00AB1AD0, 2, 0x0002},  // rebase: rebase-uh.inl:832
    {0x00AB5130, 0x00AB3D00, 1, 0x0021},  // born+p1: kBornSlot
    {0x00AB854F, 0x00AB71BF, 1, 0x0002},  // rebase: lot origin +0x190
    {0x00AB8CF0, 0x00AB7960, 1, 0x0002},  // rebase: aLotMoved
    {0x00AB8D02, 0x00AB7972, 1, 0x0002},  // rebase: lot matrix +0x1B0
    {0x00ABCDEF, 0x00ABBBBF, 1, 0x0020},  // born: born.inl:543
    {0x00ABD3DA, 0x00ABC1AA, 1, 0x0002},  // rebase: remote call result byte +8
    {0x00ABE43C, 0x00ABD37C, 1, 0x0002},  // rebase: lot corners +0x134
    {0x00AC1130, 0x00AC07B0, 1, 0x0001},  // p1: aLotToScene
    {0x00AC3680, 0x00AC2DD0, 1, 0x0200},  // rings: aMarkDirty
    {0x00AC368A, 0x00AC2DDA, 1, 0x0200},  // rings: stub asm immediate (push)
    {0x00AD9C00, 0x00AD92A0, 1, 0x0200},  // rings: aImpFree
    {0x00AD9F80, 0x00AD9620, 1, 0x0200},  // rings: aShow
    {0x00AD9F86, 0x00AD9626, 1, 0x0200},  // rings: stub asm immediate (push)
    {0x00AEB35A, 0x00AE9D8A, 1, 0x0200},  // rings: show call 0xAEB35A
    {0x00AEB35F, 0x00AE9D8F, 1, 0x0200},  // rings: stub asm immediate (cmp)
    {0x00B605E0, 0x00B5ED40, 1, 0x0002},  // rebase: pond ctor entry
    {0x00B60A11, 0x00B5F171, 1, 0x0800},  // rebase-sea: rebase-sea-check.inl:70
    {0x00B60B33, 0x00B5F293, 1, 0x0800},  // rebase-sea: rebase-sea-check.inl:70
    {0x00B61E50, 0x00B605B0, 1, 0x0802},  // rebase-sea+rebase: rebase-sea-check.inl:49
    {0x00B62900, 0x00B61000, 1, 0x0800},  // rebase-sea: rebase-sea-check.inl:49
    {0x00B63340, 0x00B61A40, 1, 0x0002},  // rebase: rebase-wr-check.inl:271
    {0x00B71860, 0x00B70190, 1, 0x0002},  // rebase: intersection recompute (thiscall, ret)
    {0x00B76020, 0x00B748C0, 1, 0x0002},  // rebase: spline recompute (thiscall, ret)
    {0x00B767C0, 0x00B75060, 1, 0x0002},  // rebase: bridge recompute (thiscall, ret)
    {0x00B7E960, 0x00B7CDE0, 1, 0x0002},  // rebase: wr site: the RN teardown entry is listed
    {0x00B85078, 0x00B83578, 1, 0x0002},  // rebase: road partition dirty byte +0xC
    {0x00C0BB60, 0x00C09EB0, 1, 0x0800},  // rebase-sea: sea range site: Sea_PostLoad calls Sea_UpdateBounds 0xC0BB60
    {0x00C0DD43, 0x00C0C093, 1, 0x0800},  // rebase-sea: sea range site: Sea_PostLoad calls Sea_UpdateBounds 0xC0BB60
    {0x00C0DD48, 0x00C0C098, 1, 0x0800},  // rebase-sea: sea range site: Sea_PostLoad calls Sea_UpdateBounds 0xC0BB60
    {0x00C0E670, 0x00C0C9C0, 1, 0x0800},  // rebase-sea: rebase-sea-check.inl:49
    {0x00C0E679, 0x00C0C9C9, 1, 0x0800},  // rebase-sea: sea tile rebuild: null rect test
    {0x00C0E6E5, 0x00C0CA35, 1, 0x0800},  // rebase-sea: sea tile grid init call 0xB62900
    {0x00C0E6EA, 0x00C0CA3A, 1, 0x0800},  // rebase-sea: rebase-sea-check.inl:49
    {0x00C0E71E, 0x00C0CA6E, 1, 0x0800},  // rebase-sea: sea tile surface call 0xB61E50
    {0x00C0E723, 0x00C0CA73, 1, 0x0800},  // rebase-sea: rebase-sea-check.inl:49
    {0x00C12E7E, 0x00C1118E, 1, 0x0200},  // rings: fog near store 0xC12E7E
    {0x00C12E85, 0x00C11195, 1, 0x0200},  // rings: fog far store 0xC12E85
    {0x00C1335F, 0x00C1166F, 1, 0x0200},  // rings: fog near read 0xC1335F
    {0x00C13386, 0x00C11696, 1, 0x0200},  // rings: fog far read 0xC13386
    {0x00C21A85, 0x00C1FE35, 1, 0x0004},  // w8192: header bound
    {0x00C21B60, 0x00C1FF10, 1, 0x1000},  // stream-paint: paintpager.cpp:640
    {0x00C21BC0, 0x00C1FF70, 1, 0x1000},  // stream-paint: paintpager.cpp:642
    {0x00C21C20, 0x00C1FFD0, 1, 0x1000},  // stream-paint: paintpager.cpp:641
    {0x00C21FF0, 0x00C203A0, 1, 0x1000},  // stream-paint: paintpager.cpp:646
    {0x00C22360, 0x00C20710, 1, 0x1000},  // stream-paint: paintpager.cpp:643
    {0x00C228DC, 0x00C20C8C, 1, 0x0004},  // w8192: saver flag write 1
    {0x00C22905, 0x00C20CB5, 1, 0x0004},  // w8192: saver flag write 2
    {0x00C22A70, 0x00C20E20, 1, 0x1000},  // stream-paint: paintpager.cpp:647
    {0x00C22A9B, 0x00C20E4B, 1, 0x0004},  // w8192: saver 1 tag
    {0x00C22C54, 0x00C21004, 1, 0x0004},  // w8192: saver 2 tag
    {0x00C22EF0, 0x00C212A0, 1, 0x1000},  // stream-paint: paintpager.cpp:645
    {0x00C23800, 0x00C21CC0, 1, 0x1000},  // stream-paint: paintpager.cpp:644
    {0x00C238E0, 0x00C21DA0, 1, 0x1000},  // stream-paint: paintpager.cpp:648
    {0x00C23BD4, 0x00C22094, 1, 0x0004},  // w8192: reader 1 index
    {0x00C23C75, 0x00C22135, 1, 0x0004},  // w8192: g_paintFail1
    {0x00C23F4A, 0x00C2240A, 1, 0x0004},  // w8192: reader 2 index
    {0x00C23FD1, 0x00C22491, 1, 0x0004},  // w8192: g_paintFail1
    {0x00C2422C, 0x00C226EC, 1, 0x0008},  // stream-height: heightpager.cpp:62
    {0x00C243A9, 0x00C22869, 1, 0x0008},  // stream-height: heightpager.cpp:63
    {0x00C245F7, 0x00C22AB7, 1, 0x0008},  // stream-height: heightpager.cpp:64
    {0x00C24F9C, 0x00C2345C, 1, 0x0008},  // stream-height: heightpager.cpp:62
    {0x00C251F7, 0x00C23697, 1, 0x0008},  // stream-height: heightpager.cpp:69
    {0x00C25C53, 0x00C24153, 1, 0x0008},  // stream-height: heightpager.cpp:66
    {0x00C2815C, 0x00C266BC, 1, 0x0008},  // stream-height: heightpager.cpp:65
    {0x00C29B80, 0x00C280E0, 1, 0x0008},  // stream-height: kEaWrite
    {0x00C29BC0, 0x00C28120, 1, 0x0008},  // stream-height: kEaWrite
    {0x00C29C60, 0x00C281D0, 1, 0x0008},  // stream-height: kSlotSample
    {0x00C29CC0, 0x00B94300, 2, 0x0008},  // stream-height: kSlotSample
    {0x00C29CE0, 0x00C28230, 1, 0x0002},  // rebase: ok
    {0x00C29DB0, 0x00C28300, 1, 0x0002},  // rebase: ok
    {0x00C29F69, 0x00C284B9, 1, 0x0008},  // stream-height: heightpager.cpp:67
    {0x00C2A040, 0x00C28590, 1, 0x0002},  // rebase: shape clone
    {0x00C2A240, 0x00C28790, 1, 0x0008},  // stream-height: kEaWrite
    {0x00C2A840, 0x00C28D90, 1, 0x0002},  // rebase: descriptor shape
    {0x00C2A9B8, 0x00C28F08, 1, 0x0008},  // stream-height: heightpager.cpp:68
    {0x00C2AA32, 0x00C28F82, 1, 0x0008},  // stream-height: heightpager.cpp:72
    {0x00C2AB18, 0x00C290A8, 1, 0x0008},  // stream-height: heightpager.cpp:72
    {0x00C2C4D0, 0x00C2A9B0, 1, 0x0002},  // rebase: ok
    {0x00C2CCD0, 0x00C2B1B0, 1, 0x0002},  // rebase: rebase-strip-grid.inl:27
    {0x00C2DC70, 0x00C2C150, 1, 0x0002},  // rebase: ok
    {0x00C61FE0, 0x00C613B0, 1, 0x0002},  // rebase: WorldManager_PostWaterGridDirty 0xC61FE0 (WM+0x1B4 test)
    {0x00C622D0, 0x00C61660, 1, 0x0002},  // rebase: rebase-wr-check.inl:271
    {0x00C625CC, 0x00C6195C, 1, 0x0002},  // rebase: road network WM+0x5C
    {0x00C6277A, 0x00C61B0A, 1, 0x0002},  // rebase: world init ret 8
    {0x00C62C49, 0x00C61FD9, 1, 0x0008},  // stream-height: heightpager.cpp:73
    {0x00C645F0, 0x00C63A10, 1, 0x0002},  // rebase: WM+0x46 set (0xC645F0)
    {0x00C686CB, 0x00C67A4B, 1, 0x0002},  // rebase: lot list WM+0x9C / +0xA0
    {0x00C68779, 0x00C67AF9, 1, 0x0002},  // rebase: world origin z WM+0xB8
    {0x00C6888F, 0x00C67C0F, 1, 0x0002},  // rebase: lot index dirty WM+0x1CC
    {0x00C6AF92, 0x00C6A312, 1, 0x0002},  // rebase: pond alloc tag 0x1079974, size 0x550
    {0x00C6AFC8, 0x00C6A348, 1, 0x0002},  // rebase: H1b pond in edi (mov ecx, edi)
    {0x00C6AFCD, 0x00C6A34D, 1, 0x0002},  // rebase: wr site H1b: the call gets rel32 to the thunk
    {0x00C6AFD2, 0x00C6A352, 1, 0x0002},  // rebase: wr site H1b: the call gets rel32 to the thunk
    {0x00C6AFE6, 0x00C6A366, 1, 0x0002},  // rebase: pond list WM+0x100
    {0x00C6B032, 0x00C6A3B2, 1, 0x0002},  // rebase: H1b false frees edi
    {0x00C6BCCA, 0x00C6B04A, 1, 0x0002},  // rebase: WM+0x46 test before the rebuild (0xC6BCCC)
    {0x00C6C06F, 0x00C6B3EF, 1, 0x0002},  // rebase: WM+0x46 clear (0xC6C072)
    {0x00C6CF80, 0x00C6C300, 1, 0x0002},  // rebase: aLoadWorld
    {0x00C6D16E, 0x00C6C4EE, 1, 0x0002},  // rebase: wr site H1: the push gets the thunk address
    {0x00C6D3E1, 0x00C6C761, 1, 0x0002},  // rebase: H2 event 0x0A pushed
    {0x00C6D3E4, 0x00C6C764, 1, 0x0002},  // rebase: H2 call of world event 0x78F2B0
    {0x00C6D3E9, 0x00C6C769, 1, 0x0002},  // rebase: rebase-wr-check.inl:271
    {0x00C6D825, 0x00C6CBA5, 1, 0x0200},  // rings: sky 0xC6D825
    {0x00C6F520, 0x00C6E890, 1, 0x0001},  // p1: aLotSave
    {0x00C70320, 0x00C6F690, 1, 0x0021},  // born+p1: aLotLoad
    {0x00C71740, 0x00C70A70, 1, 0x0001},  // p1: aLotNames
    {0x00C7ED34, 0x00C7E364, 1, 0x0002},  // rebase: C 0xB2D882 key in 0xC7ECE0 (package writer)
    {0x00C7F8CA, 0x00C7EF3A, 1, 0x0002},  // rebase: D 0xB2D882 key in 0xC7F750
    {0x00C7F997, 0x00C7F007, 1, 0x0002},  // rebase: E 0xB2D882 key in 0xC7F750
    {0x00C8035E, 0x00C7F9CE, 1, 0x0002},  // rebase: A 0xAE39399F key in 0xC80300
    {0x00C82762, 0x00C81DC2, 1, 0x0002},  // rebase: G 0xB2D882 key in 0xC825F0
    {0x00C82E6B, 0x00C824CB, 1, 0x0002},  // rebase: H 0xB2D882 key from the cell centre in 0xC825F0 (R-8)
    {0x00C83D00, 0x00C83360, 1, 0x0002},  // rebase: cell stream step
    {0x00C83D70, 0x00C833D0, 1, 0x0002},  // rebase: B 0xAE39399F key in 0xC83D00
    {0x00C8489D, 0x00C83EFD, 1, 0x0002},  // rebase: F 0xB2D882 key in 0xC845C0
    {0x00C84AE0, 0x00C84140, 1, 0x0002},  // rebase: frame update restream test
    {0x00C85F10, 0x00C85560, 1, 0x0002},  // rebase: cell dtor
    {0x00C86170, 0x00C857C0, 1, 0x0002},  // rebase: cell ctor
    {0x00C875AD, 0x00C86BFD, 1, 0x0008},  // stream-height: heightpager.cpp:69
    {0x00C87C30, 0x00C87950, 1, 0x0010},  // stream-terrain: terrainpager.cpp:564
    {0x00C883E0, 0x00C87A30, 1, 0x0010},  // stream-terrain: terrainpager.cpp:562
    {0x00C885B9, 0x00C87D79, 1, 0x0010},  // stream-terrain: terrainpager.cpp:565
    {0x00C88806, 0x00C87FC6, 1, 0x0010},  // stream-terrain: terrainpager.cpp:566
    {0x00C88B30, 0x00C882F0, 1, 0x0010},  // stream-terrain: terrainpager.cpp:563
    {0x00CF9000, 0x00CF87F0, 1, 0x0004},  // w8192: kCawStamp
    {0x00D38B08, 0x00665DB8, 1, 0x0002},  // rebase: blocked find: key mod count +0x364, buckets +0x360
    {0x00D38B1F, 0x00665DCF, 1, 0x0002},  // rebase: blocked find: key +0, next +8
    {0x00D4E575, 0x00B792C5, 1, 0x0002},  // rebase: rail track hash next +0x14
    {0x00D78130, 0x00D783A0, 2, 0x2000},  // loaderA: loader A list append, rel32 target of the bind shapes 0xD7EE2B / 0xD7F82C
    {0x00D78153, 0x00D783C3, 1, 0x2000},  // loaderA: 89 37 8B 4E 04 89 4F 04 8B 56 04 89 3A 89 7E 04
    {0x00D7EE2B, 0x00D7F1EB, 1, 0x2000},  // loaderA: 8D 8E D0 0B 00 00 E8 FA 92 FF FF
    {0x00D7F35D, 0x00D7F71D, 1, 0x2000},  // loaderA: 8D 48 08 A3 14 E5 1E 01
    {0x00D7F82C, 0x00D7FBEC, 1, 0x2000},  // loaderA: 8D 8E D8 0B 00 00 E8 F9 88 FF FF
    {0x00D80C26, 0x00D80FE6, 1, 0x2000},  // loaderA: 8B 43 20 85 C0
    {0x00D80C60, 0x00D81020, 1, 0x2000},  // loaderA: C7 47 18 01 00 00 00
    {0x00D80F3D, 0x00D812FD, 1, 0x2000},  // loaderA: 83 F8 02
    {0x00D810F1, 0x00D814B1, 1, 0x2000},  // loaderA: 83 F8 02
    {0x00D811EB, 0x00D815AB, 1, 0x2000},  // loaderA: 83 F8 03 0F 85 86 FA FF FF
    {0x00D81CF5, 0x00D820B5, 1, 0x2000},  // loaderA: 8B CB E8 67 E1 FF FF
    {0x00D81D12, 0x00D820D2, 1, 0x2000},  // loaderA: 8B CB E8 67 E1 FF FF
    {0x00E82550, 0x00E82570, 1, 0x0080},  // core: kLogHostStamp
    {0x00EC9D23, 0x00EC9D03, 1, 0x0080},  // core: kBoxMovss
    {0x00EC9D49, 0x00EC9D29, 1, 0x0080},  // core: kBoxMovss
    {0x00F1D820, 0x007AA710, 2, 0x0008},  // stream-height: kGetter
    {0x00F20C20, 0x00A3D350, 1, 0x0002},  // rebase: camera glue +0x14
    {0x00F95158, 0x00FDF158, 2, 0x0002},  // rebase: gap sweep shape 0x686EDA: import slot operand
    {0x00F98A58, 0x00FE2B70, 1, 0x0002},  // rebase: aClosedInit
    {0x00FB2600, 0x00FFC7A8, 1, 0x0003},  // p1+rebase: kLotVtable
    {0x00FB2DA0, 0x00FFCF18, 1, 0x0002},  // rebase: kResManP
    {0x00FB2F6C, 0x00FFD0E4, 1, 0x0800},  // rebase-sea: rebase-sea-check.inl:70
    {0x00FD7C84, 0x01021EBC, 2, 0x0002},  // rebase: GameClock pause set / clear: pushed operand
    {0x00FEB5F8, 0x01036B58, 1, 0x0002},  // rebase: rebase-gaps-check.inl:180
    {0x00FEB664, 0x01036BC4, 2, 0x0002},  // rebase: footprint vtable +0x6C is 0x80E130
    {0x00FEB720, 0x01036C80, 2, 0x0002},  // rebase: rebase-uh.inl:476
    {0x00FEB848, 0x01036DA8, 1, 0x0002},  // rebase: rebase-uh.inl:476
    {0x00FEB970, 0x01036ED0, 1, 0x0002},  // rebase: rebase-uh.inl:476
    {0x00FEBA98, 0x01036FF8, 1, 0x0002},  // rebase: rebase-uh.inl:476
    {0x00FEBBC0, 0x01037120, 1, 0x0002},  // rebase: rebase-uh.inl:476
    {0x00FEBD10, 0x01037270, 1, 0x0002},  // rebase: rebase-uh.inl:476
    {0x00FEBE38, 0x01037398, 1, 0x0002},  // rebase: rebase-uh.inl:476
    {0x00FEC0C0, 0x01037610, 1, 0x0002},  // rebase: kUhTreeVt
    {0x00FED994, 0x01038EDC, 1, 0x0002},  // rebase: kUhTreeVt
    {0x00FEFA48, 0x0103AF8C, 2, 0x0002},  // rebase: descriptor shape vtable +0xC is SetUserData
    {0x00FEFB8C, 0x0103B0CC, 1, 0x0040},  // physics: kPhysWorldPP
    {0x00FEFBCC, 0x0103B10C, 2, 0x0180},  // core+houseboat: kRootAddr
    {0x00FF97F8, 0x01044D20, 1, 0x0002},  // rebase: m
    {0x00FF9818, 0x01044D40, 2, 0x0002},  // rebase: model vtable 0xFF97F8 +0x20 = 0x6F51C0
    {0x00FF99D8, 0x01044EE0, 1, 0x0002},  // rebase: kUhArrayVt
    {0x01000000, 0x01000000, 1, 0x0002},  // rebase: rebase-p3.inl:211
    {0x010041C8, 0x0104F780, 1, 0x0002},  // rebase: rebase-uh-check.inl:91
    {0x0100421C, 0x0104F7D4, 1, 0x0002},  // rebase: uh7-goal-unknown
    {0x0100423C, 0x0104F7F4, 2, 0x0002},  // rebase: rebase-uh.inl:406
    {0x0100425C, 0x0104F814, 1, 0x0002},  // rebase: uh7-goal-unknown
    {0x0100429C, 0x0104F854, 1, 0x0002},  // rebase: rebase-gaps-check.inl:126
    {0x010047CC, 0x0104FD84, 1, 0x0002},  // rebase: kUhRouteMgrPP
    {0x01020AE8, 0x0106BB40, 1, 0x0002},  // rebase: rebase-uh.inl:476
    {0x01020C78, 0x0106BCD0, 1, 0x0002},  // rebase: kLotVt
    {0x010214D8, 0x0106C530, 1, 0x0002},  // rebase: kGsPathVt
    {0x01021CF0, 0x0106CD48, 1, 0x0002},  // rebase: kLotVt
    {0x01027000, 0x01072068, 2, 0x0002},  // rebase: rebase.cpp:1411
    {0x01027390, 0x010723F8, 1, 0x0002},  // rebase: kVtRail
    {0x01027690, 0x010726F8, 1, 0x0002},  // rebase: kVtRail
    {0x0103B9D8, 0x010869F0, 1, 0x0002},  // rebase: kFxParticles
    {0x0103BF20, 0x01086F38, 1, 0x0002},  // rebase: rebase-uh.inl:696
    {0x0103C3D8, 0x010873F0, 1, 0x0002},  // rebase: rebase-uh.inl:701
    {0x0103CD10, 0x01087D28, 1, 0x0002},  // rebase: rebase-uh.inl:700
    {0x0103D2F8, 0x01088328, 1, 0x0002},  // rebase: rebase-uh.inl:699
    {0x0103D428, 0x01088458, 2, 0x0002},  // rebase: rebase-uh.inl:696
    {0x0103E150, 0x01089180, 1, 0x0002},  // rebase: rebase-uh-check.inl:43
    {0x0103E408, 0x01089438, 1, 0x0002},  // rebase: rebase-uh.inl:696
    {0x0103EDD0, 0x01089DF0, 1, 0x0002},  // rebase: kFxParticles
    {0x0103F9E8, 0x0108AA08, 1, 0x0002},  // rebase: kFxParticles
    {0x010405E0, 0x0108B600, 1, 0x0002},  // rebase: rebase-uh.inl:696
    {0x01040810, 0x0108B830, 1, 0x0002},  // rebase: rebase-uh.inl:696
    {0x01040A88, 0x0108BAA8, 1, 0x0002},  // rebase: rebase-uh.inl:696
    {0x01040B58, 0x0108BB78, 1, 0x0002},  // rebase: rebase-uh.inl:696
    {0x01042528, 0x0108D550, 1, 0x0002},  // rebase: kFxParticles
    {0x01043F8C, 0x0108EF9C, 1, 0x0001},  // p1: kLotVtable
    {0x01045CF8, 0x01090D00, 1, 0x0002},  // rebase: kVtLot
    {0x010641B0, 0x010AEAA8, 1, 0x0003},  // p1+rebase: kAtlasLayerVtable (world tree layer node)
    {0x01065268, 0x010AFB50, 1, 0x0203},  // p1+rebase+rings: kLotVtable
    {0x01065269, 0x010AFB51, 2, 0x0020},  // born: born: other lot class not skipped
    {0x0106528C, 0x010AFB74, 2, 0x0020},  // born: kBornSlot
    {0x0106DDF0, 0x010B86C8, 1, 0x0002},  // rebase: kWrPondVt
    {0x0106EDEC, 0x010B96C4, 2, 0x0002},  // rebase: bridge vtable +0x44 = 0xB767C0
    {0x0106EE8C, 0x010B976C, 2, 0x0002},  // rebase: intersection vtable +0x44 = 0xB71860
    {0x0106EEF4, 0x010B97D4, 2, 0x0002},  // rebase: sticker vtable +0x44 = 0xB71860
    {0x0106EF6C, 0x010B984C, 2, 0x0002},  // rebase: spline vtable +0x44 = 0xB76020
    {0x01076334, 0x010C0CD4, 1, 0x0002},  // rebase: rebase-strip-grid-check.inl:45
    {0x0107690C, 0x010C12AC, 1, 0x0008},  // stream-height: kEaWrite
    {0x01076934, 0x010C12D4, 2, 0x0008},  // stream-height: kSlotSample
    {0x01076B0C, 0x010C14AC, 1, 0x0002},  // rebase: rebase-strip-grid-check.inl:14
    {0x010795A8, 0x010C3F48, 2, 0x0080},  // core: scene box default 2048.0, operand of the movss at 0xEC9D23
    {0x01079974, 0x010C4314, 2, 0x0002},  // rebase: rebase-wr.inl:742
    {0x0107A538, 0x010B2D5C, 1, 0x000A},  // stream-height+rebase: kSlotSample
    {0x0107A664, 0x010C5010, 1, 0x0002},  // rebase: kCellOwnerVt
    {0x0114C900, 0x011A1900, 1, 0x0002},  // rebase: rebase.cpp:1331
    {0x011601E0, 0x011B5FD0, 2, 0x0200},  // rings: save slot 0x11601E0
    {0x0118454C, 0x011DA42C, 2, 0x0010},  // stream-terrain: terrainpager.cpp:49
    {0x011C78D8, 0x01221958, 1, 0x0002},  // rebase: kResManP
    {0x011CB864, 0x012258E4, 2, 0x0002},  // rebase: window restore shape 0xC6B032: absolute operand
    {0x011CDD00, 0x01227D80, 1, 0x0080},  // core: kCfgReg
    {0x011CDD2C, 0x01227DAC, 1, 0x0002},  // rebase: kUhTreeVt
    {0x011CDD48, 0x01227DC8, 1, 0x0042},  // physics+rebase: kPhysWorldPP
    {0x011CF490, 0x01229540, 1, 0x00C2},  // core+physics+rebase: kPhysicsWorld
    {0x011D1860, 0x0122B910, 1, 0x0082},  // core+rebase: kSceneMgrPtr
    {0x011D1CF8, 0x0122BDA8, 1, 0x0002},  // rebase: kUhTreeVt
    {0x011D2E50, 0x0122CF00, 1, 0x0002},  // rebase: kUhFxMgrPP
    {0x011D40C4, 0x0122E174, 1, 0x0002},  // rebase: kUhRouteMgrPP
    {0x011D8900, 0x012329B0, 1, 0x0001},  // p1: kWorldMgrPP
    {0x011D8A88, 0x01232B38, 1, 0x0002},  // rebase: kMainIdP
    {0x011D8A8C, 0x01232B3C, 1, 0x0042},  // physics+rebase: kPhysWorldPP
    {0x011D9128, 0x012331D8, 1, 0x4406},  // longroute+oop+rebase+w8192: kRoutingWorldPP
    {0x011D9140, 0x012331F0, 1, 0x0002},  // rebase: kSomPP
    {0x011DC350, 0x012363F0, 1, 0x0003},  // p1+rebase: kWorldMgrPP
    {0x011E9158, 0x012431F8, 1, 0x0002},  // rebase: kObjSvcPP
    {0x011E9400, 0x012434A0, 1, 0x0002},  // rebase: kCamSvcPP
    {0x011ECBC4, 0x01246C54, 1, 0x4707},  // houseboat+longroute+oop+p1+rebase+rings+w8192: kHbWmPtr
    {0x011EE514, 0x012485A4, 1, 0x0081},  // core+p1: kLogHostStamp
};
static const int kAtlasEa169Count = 446;
