// People, animals and trunks of trees are made of few triangles, and their outline shows it. While one of them is drawn, its triangles are cut
// into four and the new corners are moved out to where a round body would have them (Phong tessellation). Corners at the same place always move
// together, and open edges stay where they are, so no gap opens.

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <smmintrin.h>
#include <intrin.h>
#include "Scene.h"
#include "Shadow.h"

namespace ENGINE {

struct RoundPoint { float at[3], n[3], u, v; };
static int g_roundLevel = 0;
void Post_Round(int level) { g_roundLevel = level; }
int Round_Level() { return g_roundLevel; }

// The buffers of the game lie in memory that is slow to read: each plain read waits for the bus. Streaming reads fetch 64 bytes at once
static void Fetch(void* to, const void* from, size_t bytes) {
  static const bool able = [] { int r[4]; __cpuid(r, 1); return (r[2] >> 19 & 1) != 0; }();
  if (!able) { memcpy(to, from, bytes); return; }
  const BYTE* begin = (const BYTE*)((size_t)from & ~(size_t)15);
  const size_t skip = (const BYTE*)from - begin, blocks = (skip + bytes + 15) / 16;
  static std::vector<BYTE> room;
  room.resize(blocks * 16 + 16);
  BYTE* out = (BYTE*)(((size_t)room.data() + 15) & ~(size_t)15);
  _mm_mfence();
  for (size_t i = 0; i < blocks; i++) _mm_store_si128((__m128i*)(out + i * 16), _mm_stream_load_si128((__m128i*)(begin + i * 16)));
  memcpy(to, out + skip, bytes);
}
static std::vector<RoundPoint> g_from, g_to;
static std::vector<int> g_corners, g_next;

// one step: each triangle becomes four
static void Finer() {
  const int count = (int)g_from.size();
  // corners at the same place
  static std::vector<int> table, same;
  int size = 64;
  while (size < count * 2) size <<= 1;
  table.assign(size, -1);
  same.resize(count);
  for (int i = 0; i < count; i++) {
    const int k[3] = { (int)floorf(g_from[i].at[0] * 50 + 0.5f), (int)floorf(g_from[i].at[1] * 50 + 0.5f), (int)floorf(g_from[i].at[2] * 50 + 0.5f) };
    unsigned h = (unsigned)k[0] * 73856093u ^ (unsigned)k[1] * 19349663u ^ (unsigned)k[2] * 83492791u;
    h ^= h >> 15;
    for (h &= size - 1;; h = (h + 1) & (size - 1)) {
      const int o = table[h];
      if (o < 0) { table[h] = i; same[i] = i; break; }
      const float dx = g_from[o].at[0] - g_from[i].at[0], dy = g_from[o].at[1] - g_from[i].at[1], dz = g_from[o].at[2] - g_from[i].at[2];
      if (dx * dx + dy * dy + dz * dz < 0.0008f) { same[i] = o; break; }
    }
  }
  struct Mean { float n[3], least; };
  static std::vector<Mean> means;
  means.assign(count, { { 0, 0, 0 }, 1 });
  const int triangles = (int)g_corners.size() / 3;
  static std::vector<float> flat;
  flat.resize(triangles * 3);
  for (int t = 0; t < triangles; t++) {
    const float* a = g_from[g_corners[t * 3]].at, * b = g_from[g_corners[t * 3 + 1]].at, * c = g_from[g_corners[t * 3 + 2]].at;
    const float x[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, y[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
    float n[3] = { x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0] };
    const float l = std::max(sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-6f);
    // the triangles of a mesh may be turned either way, its normals tell which
    const float* m = g_from[g_corners[t * 3]].n;
    const float s = (n[0] * m[0] + n[1] * m[1] + n[2] * m[2] < 0 ? -1 : 1) / l;
    for (int k = 0; k < 3; k++) { flat[t * 3 + k] = n[k] * s; for (int c2 = 0; c2 < 3; c2++) means[same[g_corners[t * 3 + c2]]].n[k] += g_from[g_corners[t * 3 + c2]].n[k]; }
  }
  for (Mean& m : means) { const float l = std::max(sqrtf(m.n[0] * m.n[0] + m.n[1] * m.n[1] + m.n[2] * m.n[2]), 1e-6f); for (float& v : m.n) v /= l; }
  for (int t = 0; t < triangles; t++) for (int c = 0; c < 3; c++) { Mean& m = means[same[g_corners[t * 3 + c]]]; m.least = std::min(m.least, m.n[0] * flat[t * 3] + m.n[1] * flat[t * 3 + 1] + m.n[2] * flat[t * 3 + 2]); }
  // edges
  struct Edge { int a, b, used; };
  static std::vector<Edge> edges;
  static std::vector<int> places;
  int room = 64;
  while (room < triangles * 6) room <<= 1;
  places.assign(room, -1);
  edges.clear();
  auto find = [&](int i, int j) -> int {
    int a = same[i], b = same[j];
    if (a > b) std::swap(a, b);
    unsigned h = (unsigned)a * 2654435761u ^ (unsigned)b * 40503u * 65537u;
    h ^= h >> 13;
    for (h &= room - 1;; h = (h + 1) & (room - 1)) {
      if (places[h] < 0) { places[h] = (int)edges.size(); edges.push_back({ a, b, 0 }); return places[h]; }
      const Edge& e = edges[places[h]];
      if (e.a == a && e.b == b) return places[h];
    }
  };
  static std::vector<int> sides;
  sides.resize(triangles * 3);
  for (int t = 0; t < triangles; t++) for (int c = 0; c < 3; c++) edges[sides[t * 3 + c] = find(g_corners[t * 3 + c], g_corners[t * 3 + (c + 1) % 3])].used++;
  // where the middle of each edge goes
  static std::vector<float> moved;
  moved.resize(edges.size() * 3);
  for (size_t i = 0; i < edges.size(); i++) {
    const Edge& e = edges[i];
    const float* a = g_from[e.a].at, * b = g_from[e.b].at;
    const Mean& na = means[e.a], & nb = means[e.b];
    // sharp things stay sharp
    const float soft = std::clamp((std::min(na.least, nb.least) - 0.02f) / 0.30f, 0.0f, 1.0f) * (e.used == 2 ? 0.85f : 0);
    float m[3], da = 0, db = 0, l = 0;
    for (int k = 0; k < 3; k++) { m[k] = (a[k] + b[k]) / 2; l += (a[k] - b[k]) * (a[k] - b[k]); }
    for (int k = 0; k < 3; k++) { da += (m[k] - a[k]) * na.n[k]; db += (m[k] - b[k]) * nb.n[k]; }
    float way[3], w = 0;
    for (int k = 0; k < 3; k++) { way[k] = -(da * na.n[k] + db * nb.n[k]) * 0.5f * soft; w += way[k] * way[k]; }
    const float most = sqrtf(l) * 0.16f, f = w > most * most ? most / sqrtf(w) : 1;
    for (int k = 0; k < 3; k++) moved[i * 3 + k] = m[k] + way[k] * f;
  }
  g_to = g_from;
  g_next.clear();
  g_next.reserve(triangles * 12);
  // the middle of an edge is shared by the two triangles only if picture and direction are the same, so each triangle gets its own
  for (int t = 0; t < triangles; t++) {
    const int* c = &g_corners[t * 3];
    const int first = (int)g_to.size();
    for (int s = 0; s < 3; s++) {
      const RoundPoint& a = g_from[c[s]], & b = g_from[c[(s + 1) % 3]];
      RoundPoint m;
      memcpy(m.at, &moved[sides[t * 3 + s] * 3], 12);
      float l = 0;
      for (int k = 0; k < 3; k++) { m.n[k] = a.n[k] + b.n[k]; l += m.n[k] * m.n[k]; }
      l = std::max(sqrtf(l), 1e-6f);
      for (float& v : m.n) v /= l;
      m.u = (a.u + b.u) / 2; m.v = (a.v + b.v) / 2;
      g_to.push_back(m);
    }
    const int all[12] = { c[0], first, first + 2, first, c[1], first + 1, first + 2, first + 1, c[2], first, first + 1, first + 2 };
    g_next.insert(g_next.end(), all, all + 12);
  }
  g_from.swap(g_to);
  g_corners.swap(g_next);
}

// true: what the game wanted to draw is in points and corners, finer
bool Round_Make(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, bool indexed, INT base, UINT start, UINT count, const void** points, const void** corners, UINT* pointCount, UINT* triangles) {
  if (g_roundLevel <= 0 || count < 8 || count > 6000 || type != D3DPT_TRIANGLELIST) return false;
  DWORD fvf = 0;
  device->GetFVF(&fvf);
  static int other = 0;
  if (fvf != (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1)) { if (g_roundLevel > 0 && other++ < 3) Log("TEST round: format %08lX, %u triangles", fvf, count); return false; }
  LARGE_INTEGER t0;
  QueryPerformanceCounter(&t0);
  IDirect3DVertexBuffer9* vb = nullptr;
  IDirect3DIndexBuffer9* ib = nullptr;
  UINT offset = 0, stride = 0;
  bool fine = SUCCEEDED(device->GetStreamSource(0, &vb, &offset, &stride)) && vb && stride == sizeof(RoundPoint);
  if (fine && indexed) fine = SUCCEEDED(device->GetIndices(&ib)) && ib;
  g_corners.clear();
  g_from.clear();
  if (fine) {
    const UINT all = count * 3;
    g_corners.resize(all);
    if (indexed) {
      D3DINDEXBUFFER_DESC d{};
      ib->GetDesc(&d);
      void* p = nullptr;
      const UINT wide = d.Format == D3DFMT_INDEX32 ? 4 : 2;
      fine = SUCCEEDED(ib->Lock(start * wide, all * wide, &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) || SUCCEEDED(ib->Lock(start * wide, all * wide, &p, D3DLOCK_READONLY));
      static std::vector<BYTE> read;
      read.resize(all * 4);
      if (fine) { Fetch(read.data(), p, all * wide); ib->Unlock(); for (UINT i = 0; i < all; i++) g_corners[i] = base + (wide == 4 ? (int)((DWORD*)read.data())[i] : ((WORD*)read.data())[i]); }
    }
    else for (UINT i = 0; i < all; i++) g_corners[i] = start + i;
  }
  if (fine) {
    const auto range = std::minmax_element(g_corners.begin(), g_corners.end());
    const int low = *range.first, high = *range.second;
    void* p = nullptr;
    fine = low >= 0 && high - low < 40000 && (SUCCEEDED(vb->Lock(offset + low * stride, (high - low + 1) * stride, &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) || SUCCEEDED(vb->Lock(offset + low * stride, (high - low + 1) * stride, &p, D3DLOCK_READONLY)));
    if (fine) {
      g_from.resize(high - low + 1);
      Fetch(g_from.data(), p, g_from.size() * stride);
      vb->Unlock();
      for (int& c : g_corners) c -= low;
      // a buffer that cannot be read gives nothing or nonsense
      float sum = 0;
      for (const RoundPoint& r : g_from) { const float l = r.n[0] * r.n[0] + r.n[1] * r.n[1] + r.n[2] * r.n[2]; if (!(l > 0.5f && l < 1.6f) || !(fabsf(r.at[0]) < 1e6f)) sum++; }
      fine = sum < g_from.size() * 0.05f;
    }
  }
  static int told[3] = {};
  if (told[std::min(g_roundLevel, 2)] < 4 && GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0) { told[std::min(g_roundLevel, 2)]++; Log("TEST round (level %d, fvf ok): %s, %u triangles, %u corners, stride %u, indexed %d, base %d, start %u", g_roundLevel, fine ? "read" : "not read", count, (unsigned)g_from.size(), stride, indexed, base, start); }
  if (vb) vb->Release();
  if (ib) ib->Release();
  LARGE_INTEGER t1, t2, hz;
  QueryPerformanceCounter(&t1);
  if (!fine) return false;
  for (int i = 0; i < g_roundLevel && g_corners.size() < 120000; i++) Finer();
  QueryPerformanceCounter(&t2);
  static const bool test = GetEnvironmentVariableA("ZVISUALS_PROFILE", nullptr, 0) > 0;
  if (test) {
    static double read = 0, work = 0;
    static int times = 0, all = 0;
    QueryPerformanceFrequency(&hz);
    read += (t1.QuadPart - t0.QuadPart) * 1000.0 / hz.QuadPart; work += (t2.QuadPart - t1.QuadPart) * 1000.0 / hz.QuadPart; all += (int)g_corners.size() / 3;
    if (++times == 400) { Log("ROUND: one mesh takes %.3f ms to read, %.3f ms to make, %d triangles", read / times, work / times, all / times); read = work = 0; times = all = 0; }
  }
  *points = g_from.data();
  *corners = g_corners.data();
  *pointCount = (UINT)g_from.size();
  *triangles = (UINT)g_corners.size() / 3;
  return true;
}

} // namespace ENGINE
