// Paint block store of atlas-oop.dll (docs/044 TP-6), included by plugin.cpp inside its namespace. The game uploads
// the 256-byte paint blocks of one map after EA's loader returns and fetches them back per reader footprint. One map
// at a time, keyed by the game's generation number: a Put of a new generation drops the old map, so a stale Get fails
// instead of returning another map's bytes. Nothing is written to disk (the game keeps its own sidecar for rollback).
// Handlers run with g_mu held.

struct Paint {
  uint32_t gen = 0, served = 0;
  std::unordered_map<uint32_t, uint32_t> at;  // key -> block index in bytes
  std::vector<uint8_t> bytes;
};
Paint g_paint;

void PaintFree() {
  std::unordered_map<uint32_t, uint32_t>().swap(g_paint.at);
  std::vector<uint8_t>().swap(g_paint.bytes);
  g_paint.gen = 0;
}

bool PaintHandle(uint32_t op, uint8_t* io, uint32_t inLen, uint32_t* outLen, uint32_t cap) {
  AoPaintIn h;
  if (inLen < sizeof h) return false;
  memcpy(&h, io, sizeof h);
  if (op == kAoPaintForget) {
    if (h.gen == g_paint.gen) PaintFree();
    return true;
  }
  if (!h.gen) return false;
  if (op == kAoPaintPut) {
    if ((uint64_t)h.count * kAoPaintRec + sizeof h > inLen || cap < 4) return false;
    if (h.gen != g_paint.gen) PaintFree(), g_paint.gen = h.gen;
    try {
      for (uint32_t i = 0; i < h.count; i++) {
        const uint8_t* rec = io + sizeof h + (size_t)i * kAoPaintRec;
        uint32_t key;
        memcpy(&key, rec, 4);
        auto it = g_paint.at.find(key);
        uint32_t b = it != g_paint.at.end() ? it->second : (uint32_t)(g_paint.bytes.size() / 256);
        if (it == g_paint.at.end()) g_paint.bytes.resize(g_paint.bytes.size() + 256), g_paint.at[key] = b;
        memcpy(g_paint.bytes.data() + (size_t)b * 256, rec + 4, 256);
      }
    } catch (...) {
      PaintFree();  // out of memory: the game rolls back on the failed call
      return false;
    }
    const uint32_t held = (uint32_t)g_paint.at.size();
    memcpy(io, &held, 4), *outLen = 4;
    return true;
  }
  if (op == kAoPaintGet) {
    if (h.gen != g_paint.gen || (uint64_t)h.count * 4 + sizeof h > inLen || (uint64_t)h.count * 256 > cap) return false;
    std::vector<uint32_t> keys(h.count);
    if (h.count) memcpy(keys.data(), io + sizeof h, (size_t)h.count * 4);  // copy first: the answer overwrites io
    for (uint32_t i = 0; i < h.count; i++) {
      auto it = g_paint.at.find(keys[i]);
      if (it == g_paint.at.end()) return false;
      memcpy(io + (size_t)i * 256, g_paint.bytes.data() + (size_t)it->second * 256, 256);
    }
    g_paint.served += h.count;
    *outLen = h.count * 256;
    return true;
  }
  return false;
}
