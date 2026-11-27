// Far description store in the host (docs/045 §3.8, protocol 5 ops 19-27), included by plugin.cpp inside its namespace.
//
// The records of one game key live in host memory (shared, immutable buffers). Every Put and Drop gets a sequence
// number; the fd thread writes them behind to <fdRoot>\<key16>\host\<group16>.fdr (.tmp, flush, rename) and reports
// the highest number below which every op is on disk (durable). The game client keeps each op until it is durable, so
// a host loss loses nothing: it copies host\ to work\ and replays what was not durable yet (fardesc.cpp).
// Begin (world load): host\ = save\, every record loaded. Commit (save gate, before EA writes the .sims3): everything
// flushed to host\ (Save As: copied to the new key's host\); the game side then promotes host\ to save\ with the file
// store's own rotation. The host writes host\ folders only: never work\ or save\ (hung-host safety). Each host process
// has its own session folder host\<session>\ (FdSession), so an old host still alive after Apex relaunched the game
// never writes the new one's; Begin removes the key's session folders whose owner process is gone.
//
// Threads: the handler (host workers, g_mu held) only copies under g_fdMu; the fd thread does every file operation
// without g_fdMu and never takes g_mu. Quit or a new Begin changes the epoch: the fd thread stops at the next file.
// Log: key lines (hello, begin, commit, quit, write errors, cap) with sizes; Verbose adds one line per Put and Drop.
// Lines go back to the game with FdStatus (rate-limited per key as Line does).
// needs <memory> and <unordered_map> (plugin.cpp includes them at file scope)

typedef std::shared_ptr<const std::vector<BYTE>> FdBlob;
const uint64_t kFdHostCap = 2048ull << 20;  // records held in memory at most; over it a Put fails (the client falls back)

struct FdState {
  std::mutex mu;
  std::condition_variable cv;
  bool hello = false, stoodDown = false, verbose = false, busy = false;
  std::wstring root;  // ...\ts3native\atlas\fd\ as sent, accepted only when its final path is the same folder
  uint32_t state = kAoFdNone, epoch = 0, commits = 0;
  uint64_t key = 0, bytes = 0, seq = 0, durable = 0;
  int32_t beginRc = 0, commitRc = 0;
  std::unordered_map<uint64_t, std::pair<FdBlob, uint64_t>> recs;  // group -> record, seq of its Put
  std::map<uint64_t, FdBlob> dirty;                                 // group -> bytes to write, null: delete
  struct Job { uint32_t op, epoch; uint64_t from, to; } job{};
  bool jobQueued = false;
  std::vector<BYTE> stage;  // a Put in chunks: the bytes so far
  uint64_t stageGroup = 0;
  uint32_t stageTotal = 0;
  uint32_t writes = 0, writeErrors = 0, worstWriteUs = 0, worstJobMs = 0, suppressed = 0, dropped = 0;
  std::deque<std::string> lines;
  std::map<std::string, uint32_t> seen;
} g_fd;

void FdLine(const char* key, const char* fmt, ...) {  // with g_fd.mu held
  if ((g_fd.seen.size() >= kMaxKeys && !g_fd.seen.count(key)) || ++g_fd.seen[key] > kRepeat) { g_fd.suppressed++; return; }
  char s[512];
  va_list a; va_start(a, fmt); _vsnprintf_s(s, sizeof s, _TRUNCATE, fmt, a); va_end(a);
  if (g_api && g_api->log) { wchar_t w[540]; swprintf_s(w, L"[atlas:fd-host] %S\n", s); g_api->log(w); }
  if (g_fd.lines.size() >= kMaxLines) { g_fd.lines.pop_front(); g_fd.dropped++; }
  g_fd.lines.push_back(s);
}

void FdLargest(uint64_t* group, uint32_t* bytes) {  // with g_fd.mu held
  *group = 0, *bytes = 0;
  for (const auto& r : g_fd.recs) if (r.second.first->size() > *bytes) *group = r.first, *bytes = (uint32_t)r.second.first->size();
}

void FdDropAll() {  // with g_fd.mu held: the store leaves memory (files stay: the next Begin resets host\)
  g_fd.recs.clear(), g_fd.dirty.clear(), g_fd.stage.clear(), g_fd.stage.shrink_to_fit();
  g_fd.bytes = 0, g_fd.key = 0, g_fd.stageTotal = 0;
}

// ---- files (fd thread only, no lock) ----

// <root><key16>\<sub>\ ; created when make. False: refused (a reparse point, or it does not exist).
bool FdDirOf(const std::wstring& root, uint64_t key, const wchar_t* sub, std::wstring& out, bool make) {
  wchar_t k[24]; swprintf_s(k, L"%016llx", (unsigned long long)key);
  out = root + k;
  for (int step = 0; step < 2; step++) {
    if (step == 1) { if (!sub) break; out += L"\\"; out += sub; }
    if (make) CreateDirectoryW(out.c_str(), nullptr);
    const DWORD a = GetFileAttributesW(out.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) return false;  // never follow a link below the root
    if (make && a == INVALID_FILE_ATTRIBUTES) return false;
  }
  out += L"\\";
  return true;
}
bool FdExists(const std::wstring& d) { return GetFileAttributesW(d.c_str()) != INVALID_FILE_ATTRIBUTES; }
std::wstring FdNoSlash(std::wstring d) { if (!d.empty() && d.back() == L'\\') d.pop_back(); return d; }
std::wstring FdRecName(uint64_t g) { wchar_t n[32]; swprintf_s(n, L"%016llx.fdr", (unsigned long long)g); return n; }

bool FdName(const wchar_t* c, uint64_t* id) {  // <16 hex>.fdr
  if (wcslen(c) != 20 || wcscmp(c + 16, L".fdr")) return false;
  uint64_t v = 0;
  for (int i = 0; i < 16; i++) {
    const wchar_t h = c[i];
    const int x = h >= L'0' && h <= L'9' ? h - L'0' : h >= L'a' && h <= L'f' ? h - L'a' + 10 : -1;
    if (x < 0) return false;
    v = v << 4 | (uint64_t)x;
  }
  *id = v;
  return true;
}

int FdWrite(const std::wstring& path, const std::vector<BYTE>& d) {  // the file store's WriteWhole: 0 ok, else its step
  const std::wstring tmp = path + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return 4;
  DWORD put = 0;
  const BOOL ok = WriteFile(f, d.data(), (DWORD)d.size(), &put, nullptr) && put == d.size() && FlushFileBuffers(f);
  CloseHandle(f);
  if (!ok) { DeleteFileW(tmp.c_str()); return 5; }
  if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(tmp.c_str()); return 6; }
  return 0;
}

bool FdEmptyFiles(const std::wstring& dir) {  // every plain file of dir\ deleted
  CreateDirectoryW(FdNoSlash(dir).c_str(), nullptr);
  WIN32_FIND_DATAW w;
  HANDLE h = FindFirstFileW((dir + L"*").c_str(), &w);
  bool ok = true;
  if (h != INVALID_HANDLE_VALUE) {
    do { if (!(w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !DeleteFileW((dir + w.cFileName).c_str())) ok = false; } while (FindNextFileW(h, &w));
    FindClose(h);
  }
  return ok;
}

int FdCopyRecords(const std::wstring& from, const std::wstring& to) {  // to\ emptied, then every record of from\; count or -1
  if (!FdEmptyFiles(to)) return -1;
  WIN32_FIND_DATAW w;
  HANDLE h = FindFirstFileW((from + L"*.fdr").c_str(), &w);
  if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? 0 : -1;
  int n = 0, rc = 0;
  do {
    uint64_t id;
    if ((w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !FdName(w.cFileName, &id)) continue;
    if (!CopyFileW((from + w.cFileName).c_str(), (to + w.cFileName).c_str(), FALSE)) { rc = -1; break; }
    n++;
  } while (FindNextFileW(h, &w));
  FindClose(h);
  return rc < 0 ? -1 : n;
}

void FdRemoveTree(const std::wstring& dir) {  // dir ends with a backslash; links are not followed
  WIN32_FIND_DATAW w;
  HANDLE h = FindFirstFileW((dir + L"*").c_str(), &w);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!wcscmp(w.cFileName, L".") || !wcscmp(w.cFileName, L"..")) continue;
      if (w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (!(w.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) FdRemoveTree(dir + w.cFileName + L"\\"); }
      else DeleteFileW((dir + w.cFileName).c_str());
    } while (FindNextFileW(h, &w));
    FindClose(h);
  }
  RemoveDirectoryW(FdNoSlash(dir).c_str());
}

// This host's session folder name: its pid, its creation time (a reused pid gets another one) and a start counter.
const std::wstring& FdSession() {
  static const std::wstring s = [] {
    FILETIME c{}, x{}, k{}, u{};
    GetProcessTimes(GetCurrentProcess(), &c, &x, &k, &u);
    LARGE_INTEGER q{};
    QueryPerformanceCounter(&q);
    wchar_t n[kAoFdSession];
    swprintf_s(n, L"%08lx-%08lx%08lx-%08lx", GetCurrentProcessId(), c.dwHighDateTime, c.dwLowDateTime, (unsigned long)q.LowPart);
    return std::wstring(n);
  }();
  return s;
}
// <root><key16>\host\<session>\ (created)
bool FdSessDir(const std::wstring& root, uint64_t key, std::wstring& out) {
  if (!FdDirOf(root, key, L"host", out, true)) return false;
  out += FdSession();
  CreateDirectoryW(out.c_str(), nullptr);
  const DWORD a = GetFileAttributesW(out.c_str());
  if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
  out += L"\\";
  return true;
}
// A session folder whose owner is gone: no process with that pid, one that exited, or one created at another time.
// Unparsable names are kept (not ours to judge); a process we may not open counts as alive.
bool FdOwnerGone(const wchar_t* name) {
  unsigned long pid = 0, hi = 0, lo = 0, ctr = 0;
  wchar_t tail = 0;
  if (wcslen(name) != 34 || swscanf_s(name, L"%8lx-%8lx%8lx-%8lx%c", &pid, &hi, &lo, &ctr, &tail, 1) != 4) return false;
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!p) return GetLastError() == ERROR_INVALID_PARAMETER;
  FILETIME c{}, x{}, k{}, u{};
  DWORD code = 0;
  const bool gone = !GetProcessTimes(p, &c, &x, &k, &u) || c.dwHighDateTime != hi || c.dwLowDateTime != lo || (GetExitCodeProcess(p, &code) && code != STILL_ACTIVE);
  CloseHandle(p);
  return gone;
}
// Begin's sweep: session folders of this key whose owner process is gone (an old host still alive keeps its folder).
void FdSweep(const std::wstring& root, uint64_t key, uint32_t* swept, uint32_t* kept) {
  std::wstring host;
  if (!FdDirOf(root, key, L"host", host, true)) return;
  WIN32_FIND_DATAW w;
  HANDLE h = FindFirstFileW((host + L"*").c_str(), &w);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (!(w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (w.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || w.cFileName[0] == L'.' || FdSession() == w.cFileName) continue;
    if (FdOwnerGone(w.cFileName)) FdRemoveTree(host + w.cFileName + L"\\"), ++*swept;
    else ++*kept;
  } while (FindNextFileW(h, &w));
  FindClose(h);
}

// Begin's file part: stale sessions swept, then this session's folder = save\ (save\ only read: the game side repaired
// it first), every record read. Records or -(step).
int FdBeginFiles(const std::wstring& root, uint64_t key, std::unordered_map<uint64_t, std::pair<FdBlob, uint64_t>>& out, uint64_t* bytes, uint32_t* swept, uint32_t* kept) {
  std::wstring host, save;
  FdSweep(root, key, swept, kept);
  if (!FdSessDir(root, key, host) || !FdDirOf(root, key, L"save", save, false)) return -1;
  const int n = FdExists(FdNoSlash(save)) ? FdCopyRecords(save, host) : (FdEmptyFiles(host) ? 0 : -1);
  if (n < 0) return -3;
  WIN32_FIND_DATAW w;
  HANDLE h = FindFirstFileW((host + L"*.fdr").c_str(), &w);
  if (h == INVALID_HANDLE_VALUE) return 0;
  int rc = 0;
  do {
    uint64_t id;
    if ((w.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !FdName(w.cFileName, &id)) continue;
    std::vector<BYTE> b;
    HANDLE f = CreateFileW((host + w.cFileName).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    LARGE_INTEGER sz{};
    bool ok = f != INVALID_HANDLE_VALUE && GetFileSizeEx(f, &sz) && sz.QuadPart > 0 && sz.QuadPart <= kAoFdMaxRecord;
    DWORD got = 0;
    if (ok) { b.resize((size_t)sz.QuadPart); ok = ReadFile(f, b.data(), (DWORD)b.size(), &got, nullptr) && got == b.size(); }
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (!ok || *bytes + b.size() > kFdHostCap) { rc = -4; break; }
    *bytes += b.size();
    out[id] = {std::make_shared<const std::vector<BYTE>>(std::move(b)), 0};
  } while (FindNextFileW(h, &w));
  FindClose(h);
  return rc < 0 ? rc : (int)out.size();
}

// Commit's file part after the flush: on Save As host\ of the old key is copied to the new key's host\. The host never
// writes save\ or work\ (the game side promotes host\ to save\ after this answer), so a host that hangs and wakes up
// late can only touch host\ folders, which the game no longer reads once it fell back. 0 ok, 5 copy failed.
int FdCommitFiles(const std::wstring& root, uint64_t from, uint64_t to) {
  if (from == to) return 0;
  std::wstring work, toWork;
  if (!FdSessDir(root, from, work) || !FdSessDir(root, to, toWork)) return 1;
  return FdCopyRecords(work, toWork) < 0 ? 5 : 0;
}

// Writes the dirty records of the epoch (lock taken and given back). False: a write failed (the store turns bad).
bool FdFlush(std::unique_lock<std::mutex>& lk, uint32_t epoch) {
  while (!g_fd.dirty.empty() && g_fd.epoch == epoch && g_fd.state != kAoFdBad) {
    std::map<uint64_t, FdBlob> snap;
    snap.swap(g_fd.dirty);
    const uint64_t upTo = g_fd.seq, key = g_fd.key;
    const std::wstring root = g_fd.root;
    lk.unlock();
    std::wstring dir;
    int bad = 0;
    uint64_t badGroup = 0;
    uint32_t worst = 0, n = 0;
    const bool dirOk = FdSessDir(root, key, dir);
    for (const auto& r : snap) {
      if (!dirOk || bad) break;
      { std::lock_guard<std::mutex> g(g_fd.mu); if (g_fd.epoch != epoch) break; }  // Quit or a new Begin: stop at this file
      const double t0 = Us();
      const std::wstring path = dir + FdRecName(r.first);
      if (r.second) bad = FdWrite(path, *r.second);
      else if (!DeleteFileW(path.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) bad = 2;
      if (bad) badGroup = r.first;
      worst = std::max(worst, (uint32_t)(Us() - t0)), n++;
    }
    if (!dirOk) bad = 7;
    lk.lock();
    g_fd.writes += n, g_fd.worstWriteUs = std::max(g_fd.worstWriteUs, worst);
    if (g_fd.epoch != epoch) return true;
    if (bad) {
      g_fd.writeErrors++, g_fd.state = kAoFdBad;
      FdLine("fdwrite", "fd write error: key %016llx group %016llx step %d (error %lu); the store turns bad, the game falls back to its files",
             (unsigned long long)key, (unsigned long long)badGroup, bad, GetLastError());
      return false;
    }
    g_fd.durable = upTo;
  }
  return g_fd.state != kAoFdBad;
}

DWORD WINAPI FdWorker(void*) {
  std::unique_lock<std::mutex> lk(g_fd.mu);
  for (;;) {
    g_fd.busy = false;
    g_fd.cv.wait(lk, [] { return g_fd.jobQueued || (!g_fd.dirty.empty() && g_fd.state == kAoFdReady); });
    g_fd.busy = true;
    if (!g_fd.jobQueued) { FdFlush(lk, g_fd.epoch); continue; }
    const FdState::Job j = g_fd.job;
    g_fd.jobQueued = false;
    const std::wstring root = g_fd.root;
    const double t0 = Us();
    if (j.op == kAoFdBegin) {
      std::unordered_map<uint64_t, std::pair<FdBlob, uint64_t>> recs;
      uint64_t bytes = 0;
      lk.unlock();
      int rc = -5;
      uint32_t swept = 0, kept = 0;
      try { rc = FdBeginFiles(root, j.from, recs, &bytes, &swept, &kept); } catch (...) { rc = -6; }
      lk.lock();
      const uint32_t ms = (uint32_t)((Us() - t0) / 1000);
      g_fd.worstJobMs = std::max(g_fd.worstJobMs, ms);
      if (g_fd.epoch != j.epoch) continue;  // quit or another Begin meanwhile: drop what was read
      g_fd.beginRc = rc;
      if (rc < 0) { g_fd.state = kAoFdBad; FdLine("fdbegin", "fd begin key %016llx: step %d failed, %u ms", (unsigned long long)j.from, -rc, ms); continue; }
      g_fd.recs.swap(recs), g_fd.bytes = bytes, g_fd.state = kAoFdReady;
      uint64_t lg; uint32_t lb; FdLargest(&lg, &lb);
      FdLine("fdbegin", "fd begin key %016llx: %d records, %llu bytes, largest group %016llx %u bytes, %u ms; session %S, %u stale session(s) swept, %u kept (owner alive)",
             (unsigned long long)j.from, rc, (unsigned long long)bytes, (unsigned long long)lg, lb, ms, FdSession().c_str(), swept, kept);
    } else {  // Commit
      int rc = 0;
      if (!FdFlush(lk, j.epoch)) rc = 6;
      if (g_fd.epoch != j.epoch) continue;
      const uint64_t upTo = g_fd.seq;
      if (!rc) {
        lk.unlock();
        try { rc = FdCommitFiles(root, j.from, j.to); } catch (...) { rc = 7; }
        lk.lock();
      }
      const uint32_t ms = (uint32_t)((Us() - t0) / 1000);
      g_fd.worstJobMs = std::max(g_fd.worstJobMs, ms);
      if (g_fd.epoch != j.epoch) continue;
      g_fd.commitRc = rc, g_fd.commits++;
      if (!rc) { g_fd.key = j.to; g_fd.durable = std::max(g_fd.durable, upTo); }
      g_fd.state = rc == 0 ? kAoFdReady : rc == 6 ? kAoFdBad : kAoFdReady;  // a failed rotation keeps the store; the save is refused
      uint64_t lg; uint32_t lb; FdLargest(&lg, &lb);
      FdLine(rc ? "fdcommitbad" : "fdcommit", "fd commit key %016llx -> %016llx: %s%d, %zu records, %llu bytes, largest group %016llx %u bytes, %u ms",
             (unsigned long long)j.from, (unsigned long long)j.to, rc ? "FAILED step " : "rc ", rc, g_fd.recs.size(), (unsigned long long)g_fd.bytes,
             (unsigned long long)lg, lb, ms);
    }
  }
}

// FdHello: the fd root must be ...\ts3native\atlas\fd\ and so must its final path, which becomes the base of every
// file (a redirected Documents folder is fine; a link below the root is never followed, FdDirOf).
bool FdRootOk(const wchar_t* r) {
  static const wchar_t kTail[] = L"\\ts3native\\atlas\\fd\\";
  const size_t t = wcslen(kTail);
  wchar_t root[kAoPath];
  memcpy(root, r, sizeof root);
  root[kAoPath - 1] = 0;
  const size_t n = wcslen(root);
  if (n <= t + 2 || root[1] != L':' || wcsstr(root, L"..") || _wcsicmp(root + n - t, kTail)) return false;
  HANDLE d = CreateFileW(root, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (d == INVALID_HANDLE_VALUE) return false;
  std::wstring fin = FinalPath(d);
  CloseHandle(d);
  if (!fin.empty() && fin.back() != L'\\') fin += L'\\';
  if (fin.size() <= t + 2 || fin[1] != L':' || _wcsicmp(fin.c_str() + fin.size() - t, kTail)) return false;
  g_fd.root = fin;
  return true;
}

bool FdHandle(uint32_t op, uint32_t arg, uint8_t* io, uint32_t inLen, uint32_t* outLen, uint32_t cap) {
  std::lock_guard<std::mutex> lk(g_fd.mu);
  if (op == kAoFdHello) {
    AoFdHelloIn h;
    if (inLen < sizeof h) return false;
    memcpy(&h, io, sizeof h);
    const bool same = h.proto == kAtlasOopProto, rootOk = same && FdRootOk(h.fdRoot);
    g_fd.hello = same && rootOk, g_fd.verbose = h.verbose != 0;
    if (g_fd.hello) g_fd.stoodDown = false;
    if (g_fd.state == kAoFdStoodDown) g_fd.state = kAoFdNone;
    FdLine("fdhello", "fd hello: client protocol %u, plugin %u / %u: %s, fd root %s, verbose %u", h.proto, kAtlasOopProto, kAtlasOopPluginVersion,
           same ? "match" : "MISMATCH", rootOk ? "ok" : "REFUSED (not ...\\ts3native\\atlas\\fd\\, a link, or missing)", h.verbose);
    AoFdHelloOut out{kAtlasOopProto, kAtlasOopPluginVersion, rootOk ? 1u : 0u, 0, {}};
    wcsncpy_s(out.session, FdSession().c_str(), _TRUNCATE);
    memcpy(io, &out, sizeof out), *outLen = sizeof out;
    return true;
  }
  AoFdIn in;
  if (inLen < sizeof in) return false;
  memcpy(&in, io, sizeof in);
  if (op == kAoFdStatus) {
    AoFdStatus s{};
    s.state = g_fd.stoodDown ? kAoFdStoodDown : g_fd.state, s.epoch = g_fd.epoch, s.records = (uint32_t)g_fd.recs.size(), s.commits = g_fd.commits;
    s.key = g_fd.key, s.bytes = g_fd.bytes, s.seq = g_fd.seq, s.durable = g_fd.durable, s.beginRc = g_fd.beginRc, s.commitRc = g_fd.commitRc;
    s.writes = g_fd.writes, s.writeErrors = g_fd.writeErrors, s.worstWriteUs = g_fd.worstWriteUs, s.worstJobMs = g_fd.worstJobMs;
    FdLargest(&s.largestGroup, &s.largestBytes);
    s.suppressed = g_fd.suppressed, s.dropped = g_fd.dropped;
    s.busy = g_fd.busy || g_fd.jobQueued;
    uint32_t at = sizeof s;
    while (!g_fd.lines.empty() && at + g_fd.lines.front().size() + 1 <= cap) {
      memcpy(io + at, g_fd.lines.front().c_str(), g_fd.lines.front().size() + 1);
      at += (uint32_t)g_fd.lines.front().size() + 1, s.lines++;
      g_fd.lines.pop_front();
    }
    memcpy(io, &s, sizeof s), *outLen = at;
    return true;
  }
  if (op == kAoFdQuit) {
    if (g_fd.key || g_fd.bytes)
      FdLine("fdquit", "fd quit key %016llx: %zu records, %llu bytes dropped from memory%s", (unsigned long long)g_fd.key, g_fd.recs.size(),
             (unsigned long long)g_fd.bytes, arg == 1 ? " (stand down: the game uses its files)" : "");
    FdDropAll();
    g_fd.epoch = 0, g_fd.jobQueued = false, g_fd.state = arg == 1 ? kAoFdStoodDown : kAoFdNone;
    if (arg == 1) g_fd.stoodDown = true, g_fd.hello = false;
    g_fd.seen.clear();  // the next world gets its first lines again
    return true;
  }
  if (!g_fd.hello || g_fd.stoodDown) return false;
  if (op == kAoFdBegin) {
    if (!in.epoch || !in.key) return false;
    FdDropAll();  // reset on world change: nothing of another key stays
    g_fd.epoch = in.epoch, g_fd.key = in.key, g_fd.state = kAoFdLoading, g_fd.beginRc = 0, g_fd.seq = g_fd.durable = 0;
    g_fd.job = {kAoFdBegin, in.epoch, in.key, in.key}, g_fd.jobQueued = true;
    g_fd.cv.notify_one();
    return true;
  }
  if (in.epoch != g_fd.epoch || in.key != g_fd.key || !g_fd.epoch) return false;
  if (op == kAoFdCommit) {
    if (g_fd.state != kAoFdReady || !in.group) return false;
    g_fd.state = kAoFdCommitting;
    g_fd.job = {kAoFdCommit, in.epoch, in.key, in.group}, g_fd.jobQueued = true;
    g_fd.cv.notify_one();
    return true;
  }
  if (g_fd.state != kAoFdReady) return false;
  if (op == kAoFdPut) {
    const uint32_t n = inLen - (uint32_t)sizeof in;
    if (!in.total || in.total > kAoFdMaxRecord || in.offset + (uint64_t)n > in.total) return false;
    if (in.offset == 0) g_fd.stage.clear(), g_fd.stageGroup = in.group, g_fd.stageTotal = in.total;
    else if (in.group != g_fd.stageGroup || in.total != g_fd.stageTotal || in.offset != g_fd.stage.size()) return false;
    g_fd.stage.insert(g_fd.stage.end(), io + sizeof in, io + inLen);
    AoFdAck ack{0, g_fd.durable};
    if (g_fd.stage.size() == in.total) {
      auto it = g_fd.recs.find(in.group);
      const uint64_t old = it == g_fd.recs.end() ? 0 : it->second.first->size();
      if (g_fd.bytes - old + in.total > kFdHostCap) {
        g_fd.stage.clear();
        FdLine("fdcap", "fd store over its cap of %llu MB: put of group %016llx refused", (unsigned long long)(kFdHostCap >> 20), (unsigned long long)in.group);
        return false;
      }
      FdBlob b = std::make_shared<const std::vector<BYTE>>(std::move(g_fd.stage));
      g_fd.stage = std::vector<BYTE>();
      ack.seq = ++g_fd.seq;
      g_fd.recs[in.group] = {b, ack.seq};
      g_fd.dirty[in.group] = b;
      g_fd.bytes = g_fd.bytes - old + in.total;
      if (g_fd.verbose) FdLine("fdput", "fd put group %016llx: %u bytes, store %zu records %llu bytes", (unsigned long long)in.group, in.total, g_fd.recs.size(),
                               (unsigned long long)g_fd.bytes);
      g_fd.cv.notify_one();
    }
    memcpy(io, &ack, sizeof ack), *outLen = sizeof ack;
    return true;
  }
  if (op == kAoFdDrop) {
    auto it = g_fd.recs.find(in.group);
    if (it != g_fd.recs.end()) g_fd.bytes -= it->second.first->size(), g_fd.recs.erase(it);
    g_fd.dirty[in.group] = nullptr;
    const AoFdAck ack{++g_fd.seq, g_fd.durable};
    if (g_fd.verbose) FdLine("fddrop", "fd drop group %016llx: store %zu records %llu bytes", (unsigned long long)in.group, g_fd.recs.size(), (unsigned long long)g_fd.bytes);
    g_fd.cv.notify_one();
    memcpy(io, &ack, sizeof ack), *outLen = sizeof ack;
    return true;
  }
  if (op == kAoFdGet) {
    AoFdGetOut g{};
    auto it = g_fd.recs.find(in.group);
    uint32_t n = 0;
    if (it != g_fd.recs.end()) {
      const std::vector<BYTE>& b = *it->second.first;
      if (in.offset > b.size()) return false;
      g.found = 1, g.total = (uint32_t)b.size(), g.seq = it->second.second;
      n = std::min<uint32_t>(cap - (uint32_t)sizeof g, g.total - in.offset);
      if (n) memcpy(io + sizeof g, b.data() + in.offset, n);
    }
    memcpy(io, &g, sizeof g), *outLen = (uint32_t)sizeof g + n;
    return true;
  }
  if (op == kAoFdList) {
    // rows in group order, so a list in pieces is stable while nothing is put
    std::vector<std::pair<uint64_t, uint32_t>> all;
    all.reserve(g_fd.recs.size());
    for (const auto& r : g_fd.recs) all.push_back({r.first, (uint32_t)r.second.first->size()});
    std::sort(all.begin(), all.end());
    AoFdListOut l{(uint32_t)all.size(), 0, g_fd.bytes};
    const uint32_t room = (cap - (uint32_t)sizeof l) / (uint32_t)sizeof(AoFdRow);
    for (uint32_t i = in.offset; i < all.size() && l.n < room; i++, l.n++) {
      const AoFdRow row{all[i].first, all[i].second, 0};
      memcpy(io + sizeof l + (size_t)l.n * sizeof row, &row, sizeof row);
    }
    memcpy(io, &l, sizeof l), *outLen = (uint32_t)(sizeof l + (size_t)l.n * sizeof(AoFdRow));
    return true;
  }
  return false;
}
