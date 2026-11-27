// Far description store checks (protocol 5, fdstore.inl) through the plugin's handler; included by unit.cpp, which
// gives CHECK, Op and the loaded handler. work: the unit work folder (trailing backslash).
#include <algorithm>
static AoFdStatus FdStat(std::string* lines = nullptr) {
  AoFdIn in{};
  std::vector<BYTE> out;
  AoFdStatus s{};
  if (Op(kAoFdStatus, 0, &in, sizeof in, &out) && out.size() >= sizeof s) {
    memcpy(&s, out.data(), sizeof s);
    if (lines) for (size_t i = sizeof s; i < out.size(); i++) *lines += out[i] ? (char)out[i] : '\n';
  }
  return s;
}
static AoFdStatus FdWaitIdle(std::string* lines) {
  AoFdStatus s{};
  for (int i = 0; i < 2000; i++) {
    s = FdStat(lines);
    if (!s.busy && s.state != kAoFdLoading && s.state != kAoFdCommitting && s.durable == s.seq) break;
    Sleep(2);
  }
  return s;
}
static bool FdPut(uint32_t epoch, uint64_t key, uint64_t group, const std::vector<BYTE>& rec, AoFdAck* ack) {
  const uint32_t chunk = kPayload - (uint32_t)sizeof(AoFdIn);
  std::vector<BYTE> in, out;
  for (uint32_t off = 0; off < rec.size();) {
    const uint32_t n = std::min<uint32_t>(chunk, (uint32_t)rec.size() - off);
    AoFdIn h{epoch, 0, key, group, (uint32_t)rec.size(), off};
    in.assign((BYTE*)&h, (BYTE*)&h + sizeof h);
    in.insert(in.end(), rec.begin() + off, rec.begin() + off + n);
    if (!Op(kAoFdPut, 0, in.data(), (uint32_t)in.size(), &out) || out.size() != sizeof *ack) return false;
    memcpy(ack, out.data(), sizeof *ack);
    off += n;
  }
  return true;
}
static bool FdGet(uint32_t epoch, uint64_t key, uint64_t group, std::vector<BYTE>* rec, bool* found) {
  rec->clear();
  *found = false;
  std::vector<BYTE> out;
  for (;;) {
    AoFdIn h{epoch, 0, key, group, 0, (uint32_t)rec->size()};
    if (!Op(kAoFdGet, 0, &h, sizeof h, &out) || out.size() < sizeof(AoFdGetOut)) return false;
    AoFdGetOut g;
    memcpy(&g, out.data(), sizeof g);
    if (!g.found) return true;
    *found = true;
    rec->insert(rec->end(), out.begin() + sizeof g, out.end());
    if (rec->size() >= g.total) return rec->size() == g.total;
    if (out.size() == sizeof g) return false;
  }
}
static std::vector<BYTE> FdFile(const std::wstring& path) {
  std::vector<BYTE> b;
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return b;
  LARGE_INTEGER sz{};
  GetFileSizeEx(f, &sz);
  b.resize((size_t)sz.QuadPart);
  DWORD got = 0;
  if (!b.empty() && !ReadFile(f, b.data(), (DWORD)b.size(), &got, nullptr)) b.clear();
  CloseHandle(f);
  return b;
}

static void FarDescStore(const std::wstring& work) {
  const std::wstring root = work + L"ts3native\\atlas\\fd\\";
  CreateDirectoryW((work + L"ts3native\\atlas").c_str(), nullptr), CreateDirectoryW(root.c_str(), nullptr);
  const uint64_t K1 = 0x00000000000000f1ull, K2 = 0x00000000000000f2ull, G1 = 0x1122334455667788ull, G2 = 5, G3 = 6;
  std::vector<BYTE> r1(3000), r2(600u << 10), r3(100), got, out;
  for (size_t i = 0; i < r1.size(); i++) r1[i] = (BYTE)(i * 13);
  for (size_t i = 0; i < r2.size(); i++) r2[i] = (BYTE)(i * 7 + (i >> 11));
  for (size_t i = 0; i < r3.size(); i++) r3[i] = (BYTE)(255 - i);
  AoFdIn in{1, 0, K1, 0, 0, 0};
  AoFdAck ack{};
  bool found = false;
  std::string lines;

  // before FdHello: every op but Status and Quit fails
  CHECK(!Op(kAoFdBegin, 0, &in, sizeof in));
  AoFdHelloIn hi{kAtlasOopProto, 1, {0, 0}, {}};
  wcsncpy_s(hi.fdRoot, (work + L"elsewhere\\").c_str(), _TRUNCATE);  // not ...\ts3native\atlas\fd\: refused
  CHECK(Op(kAoFdHello, 0, &hi, sizeof hi, &out) && out.size() == sizeof(AoFdHelloOut) && !((AoFdHelloOut*)out.data())->rootOk);
  CHECK(!Op(kAoFdBegin, 0, &in, sizeof in));
  hi.proto = kAtlasOopProto - 1;
  wcsncpy_s(hi.fdRoot, root.c_str(), _TRUNCATE);
  CHECK(Op(kAoFdHello, 0, &hi, sizeof hi, &out) && !Op(kAoFdBegin, 0, &in, sizeof in));  // another protocol: closed
  hi.proto = kAtlasOopProto;
  CHECK(Op(kAoFdHello, 0, &hi, sizeof hi, &out) && ((AoFdHelloOut*)out.data())->rootOk && ((AoFdHelloOut*)out.data())->proto == kAtlasOopProto);
  const std::wstring sess = ((AoFdHelloOut*)out.data())->session;
  CHECK(sess.size() == 34 && sess[8] == L'-' && sess[25] == L'-');  // <pid>-<creation time>-<start counter>

  // Begin on a new key: an empty store, ready
  CHECK(!Op(kAoFdBegin, 0, &(in = AoFdIn{0, 0, K1, 0, 0, 0}), sizeof in));  // epoch 0 refused
  in = {1, 0, K1, 0, 0, 0};
  CHECK(Op(kAoFdBegin, 0, &in, sizeof in));
  AoFdStatus s = FdWaitIdle(&lines);
  CHECK(s.state == kAoFdReady && s.beginRc == 0 && s.records == 0 && s.key == K1 && s.epoch == 1);
  CHECK(lines.find("fd begin key 00000000000000f1: 0 records") != std::string::npos);

  // Put (one chunk and three chunks), Get back, sizes, write-behind to host\ and durable
  CHECK(FdPut(1, K1, G1, r1, &ack) && ack.seq == 1);
  CHECK(FdPut(1, K1, G2, r2, &ack) && ack.seq == 2);
  CHECK(FdGet(1, K1, G1, &got, &found) && found && got == r1);
  CHECK(FdGet(1, K1, G2, &got, &found) && found && got == r2);
  CHECK(FdGet(1, K1, 99, &got, &found) && !found);
  CHECK(!FdPut(2, K1, G3, r3, &ack) && !FdPut(1, K2, G3, r3, &ack));  // stale epoch, other key
  { AoFdIn h{1, 0, K1, G3, 100, 50}; std::vector<BYTE> b((BYTE*)&h, (BYTE*)&h + sizeof h); b.resize(b.size() + 10); CHECK(!Op(kAoFdPut, 0, b.data(), (uint32_t)b.size())); }  // a chunk out of order
  { AoFdIn h{1, 0, K1, G3, kAoFdMaxRecord + 1, 0}; CHECK(!Op(kAoFdPut, 0, &h, sizeof h)); }  // over the record cap
  lines.clear();
  s = FdWaitIdle(&lines);
  CHECK(s.records == 2 && s.bytes == r1.size() + r2.size() && s.durable == 2 && s.largestGroup == G2 && s.largestBytes == r2.size() && s.writes == 2);
  CHECK(lines.find("fd put group 1122334455667788: 3000 bytes") != std::string::npos);  // Verbose 1: one line per put with sizes
  const std::wstring host1 = root + L"00000000000000f1\\host\\" + sess + L"\\";  // this host's session folder
  CHECK(FdFile(host1 + L"1122334455667788.fdr") == r1 && FdFile(host1 + L"0000000000000005.fdr") == r2);

  // List in group order, Drop
  in = {1, 0, K1, 0, 0, 0};
  CHECK(Op(kAoFdList, 0, &in, sizeof in, &out) && out.size() == sizeof(AoFdListOut) + 2 * sizeof(AoFdRow));
  { AoFdListOut l; AoFdRow a, b; memcpy(&l, out.data(), sizeof l); memcpy(&a, out.data() + 16, 16); memcpy(&b, out.data() + 32, 16);
    CHECK(l.total == 2 && l.n == 2 && l.bytes == r1.size() + r2.size() && a.group == G2 && a.bytes == r2.size() && b.group == G1); }
  in.offset = 1;
  CHECK(Op(kAoFdList, 0, &in, sizeof in, &out) && ((AoFdListOut*)out.data())->n == 1);
  CHECK(FdPut(1, K1, G3, r3, &ack) && ack.seq == 3);

  // Commit: everything flushed to host\; the host never writes save\ (the game side promotes host\)
  in = {1, 0, K1, K1, 0, 0};
  const uint32_t commits = FdStat().commits;
  CHECK(Op(kAoFdCommit, 0, &in, sizeof in));
  lines.clear();
  s = FdWaitIdle(&lines);
  CHECK(s.commits == commits + 1 && s.commitRc == 0 && s.durable == 3 && s.state == kAoFdReady);
  CHECK(lines.find("fd commit key 00000000000000f1 -> 00000000000000f1: rc 0, 3 records") != std::string::npos);
  const std::wstring save1 = root + L"00000000000000f1\\save\\";
  CHECK(FdFile(host1 + L"0000000000000006.fdr") == r3 && GetFileAttributesW(save1.c_str()) == INVALID_FILE_ATTRIBUTES);
  // the game side promotes host\ to save\ (here: a copy, as FdRotate does)
  CreateDirectoryW(save1.c_str(), nullptr);
  for (const wchar_t* f : {L"1122334455667788.fdr", L"0000000000000005.fdr", L"0000000000000006.fdr"}) CHECK(CopyFileW((host1 + f).c_str(), (save1 + f).c_str(), FALSE));

  // a drop after the save: gone from memory and host\, still in save\; a new Begin restores the saved set
  in = {1, 0, K1, G3, 0, 0};
  CHECK(Op(kAoFdDrop, 0, &in, sizeof in, &out) && out.size() == sizeof ack);
  s = FdWaitIdle(nullptr);
  CHECK(s.records == 2 && GetFileAttributesW((host1 + L"0000000000000006.fdr").c_str()) == INVALID_FILE_ATTRIBUTES);
  // Begin only reads save\ (a cut commit is the game side's to repair)
  in = {2, 0, K1, 0, 0, 0};
  CHECK(Op(kAoFdBegin, 0, &in, sizeof in));
  s = FdWaitIdle(nullptr);
  CHECK(s.state == kAoFdReady && s.beginRc == 3 && s.records == 3 && s.epoch == 2 && s.bytes == r1.size() + r2.size() + r3.size());
  CHECK(FdGet(2, K1, G3, &got, &found) && found && got == r3 && !FdGet(1, K1, G3, &got, &found));  // the old epoch is refused

  // Save As: host\ copied to the new key's host\ (the game side saves it there); the store goes on under it
  in = {2, 0, K1, K2, 0, 0};
  CHECK(Op(kAoFdCommit, 0, &in, sizeof in));
  s = FdWaitIdle(nullptr);
  CHECK(s.commitRc == 0 && s.key == K2);
  const std::wstring host2 = root + L"00000000000000f2\\host\\" + sess + L"\\";
  CHECK(FdFile(host2 + L"0000000000000005.fdr") == r2 && FdFile(host2 + L"0000000000000006.fdr") == r3 &&
        GetFileAttributesW((root + L"00000000000000f2\\save").c_str()) == INVALID_FILE_ATTRIBUTES);
  CHECK(FdGet(2, K2, G1, &got, &found) && found && got == r1 && !FdGet(2, K1, G1, &got, &found));

  // world quit: the store leaves memory (leak check), files stay for the next Begin
  in = {};
  lines.clear();
  CHECK(Op(kAoFdQuit, 0, &in, sizeof in));
  s = FdStat(&lines);
  CHECK(s.records == 0 && s.bytes == 0 && s.key == 0 && s.state == kAoFdNone && s.epoch == 0);
  CHECK(lines.find("fd quit key 00000000000000f2: 3 records") != std::string::npos);
  CHECK(!FdGet(2, K2, G1, &got, &found));
  // world change: a Begin of another key drops the old store first (K2 has no save yet: the host never writes one)
  in = {3, 0, K2, 0, 0, 0};
  CHECK(Op(kAoFdBegin, 0, &in, sizeof in));
  s = FdWaitIdle(nullptr);
  CHECK(s.records == 0 && s.key == K2 && s.beginRc == 0);
  in = {4, 0, K1, 0, 0, 0};
  CHECK(Op(kAoFdBegin, 0, &in, sizeof in));
  s = FdWaitIdle(nullptr);
  CHECK(s.records == 3 && s.key == K1 && s.epoch == 4 && !FdGet(3, K2, G1, &got, &found));

  // stand down (the client fell back): every op refused until the next FdHello
  in = {};
  CHECK(Op(kAoFdQuit, 1, &in, sizeof in) && FdStat().state == kAoFdStoodDown);
  in = {5, 0, K1, 0, 0, 0};
  CHECK(!Op(kAoFdBegin, 0, &in, sizeof in));
  CHECK(Op(kAoFdHello, 0, &hi, sizeof hi, &out) && Op(kAoFdBegin, 0, &in, sizeof in));
  s = FdWaitIdle(nullptr);
  CHECK(s.state == kAoFdReady && s.records == 3);
  in = {};
  CHECK(Op(kAoFdQuit, 0, &in, sizeof in));
  printf("fd store: writes %u, write errors %u, worst write %u us, worst job %u ms, suppressed %u\n", s.writes, s.writeErrors, s.worstWriteUs, s.worstJobMs, s.suppressed);
}
