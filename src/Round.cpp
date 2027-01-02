// People, animals and trunks of trees are made of few triangles, and their outline shows it. While one of them is drawn, its triangles are cut
// into four and the new corners are moved out to where a round body would have them (Phong tessellation). Corners at the same place always move
// together, and open edges stay where they are, so no gap opens.

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <unordered_map>
#include <smmintrin.h>
#include <intrin.h>
#include "Scene.h"
#include "Shadow.h"

namespace ENGINE {

struct RoundPoint {
  float at[3], n[3], u, v;
};
static int g_roundLevel = 0;
void Post_Round(int level) { g_roundLevel = level; }
int Round_Level() { return g_roundLevel; }

// The buffers of the game lie in memory that is slow to read: each plain read waits for the bus. Streaming reads fetch 64 bytes at once
static void Fetch(void* to, const void* from, size_t bytes) {
  static const bool able = [] {
    int r[4];
    __cpuid(r, 1);
    return (r[2] >> 19 & 1) != 0;
  }();
  if (!able) {
    memcpy(to, from, bytes);
    return;
  }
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

// What belongs to what in a mesh is the same in each picture, only its corners move. So it is found once and kept: corners at the same place, edges, and
// the triangles that come out
struct Mesh {
  std::vector<int> corners, same, uses, sides, a, b, out;
  // the new corners: between which two, and on which edge
  struct Middle {
    int a, b, edge;
  };
  std::vector<Middle> middles;
  std::vector<BYTE> used;
  // the same for the second step
  Mesh* finer = nullptr;
  unsigned seen = 0;
  int points = 0;
  size_t Bytes() const {
    return (corners.size() + same.size() + uses.size() + sides.size() + a.size() + b.size() + out.size()) * 4 + used.size() + middles.size() * sizeof(Middle) +
           sizeof(Mesh);
  }
  ~Mesh() { delete finer; }
};
static std::unordered_map<unsigned long long, Mesh*> g_meshes;
static size_t g_meshBytes = 0;
static unsigned g_meshTime = 0;

static size_t BytesOf(const Mesh* m) {
  size_t n = 0;
  for (; m; m = m->finer) n += m->Bytes();
  return n;
}
static void Connect(Mesh& mesh, const std::vector<int>& corners, const std::vector<RoundPoint>& from) {
  const int count = (int)from.size(), triangles = (int)corners.size() / 3;
  mesh.points = count;
  mesh.corners = corners;
  // corners at the same place
  static std::vector<int> table, places;
  std::vector<int>& same = mesh.same;
  int size = 64;
  while (size < count * 2) size <<= 1;
  table.assign(size, -1);
  same.resize(count);
  for (int i = 0; i < count; i++) {
    const int k[3] = { (int)floorf(from[i].at[0] * 50 + 0.5f), (int)floorf(from[i].at[1] * 50 + 0.5f), (int)floorf(from[i].at[2] * 50 + 0.5f) };
    unsigned h = (unsigned)k[0] * 73856093u ^ (unsigned)k[1] * 19349663u ^ (unsigned)k[2] * 83492791u;
    h ^= h >> 15;
    for (h &= size - 1;; h = (h + 1) & (size - 1)) {
      const int o = table[h];
      if (o < 0) {
        table[h] = i;
        same[i] = i;
        break;
      }
      const float dx = from[o].at[0] - from[i].at[0], dy = from[o].at[1] - from[i].at[1], dz = from[o].at[2] - from[i].at[2];
      if (dx * dx + dy * dy + dz * dz < 0.0008f) {
        same[i] = o;
        break;
      }
    }
  }
  mesh.uses.assign(count, 0);
  for (int c : corners) mesh.uses[c]++;
  // edges
  int room = 64;
  while (room < triangles * 6) room <<= 1;
  places.assign(room, -1);
  mesh.a.clear();
  mesh.b.clear();
  mesh.used.clear();
  mesh.sides.resize(triangles * 3);
  for (int t = 0; t < triangles; t++)
    for (int c = 0; c < 3; c++) {
      int a = same[corners[t * 3 + c]], b = same[corners[t * 3 + (c + 1) % 3]];
      if (a > b) std::swap(a, b);
      unsigned h = (unsigned)a * 2654435761u ^ (unsigned)b * 40503u * 65537u;
      h ^= h >> 13;
      int e = -1;
      for (h &= room - 1;; h = (h + 1) & (room - 1)) {
        if (places[h] < 0) {
          e = places[h] = (int)mesh.a.size();
          mesh.a.push_back(a);
          mesh.b.push_back(b);
          mesh.used.push_back(0);
          break;
        }
        if (mesh.a[places[h]] == a && mesh.b[places[h]] == b) {
          e = places[h];
          break;
        }
      }
      mesh.sides[t * 3 + c] = e;
      if (mesh.used[e] < 3) mesh.used[e]++;
    }
  // Two triangles share the middle of their edge only if picture and direction are the same at it, which means that they share its ends
  places.assign(room, -1);
  mesh.middles.clear();
  mesh.out.resize(triangles * 12);
  for (int t = 0; t < triangles; t++) {
    const int* c = &corners[t * 3];
    int m[3];
    for (int s = 0; s < 3; s++) {
      const int a = std::min(c[s], c[(s + 1) % 3]), b = std::max(c[s], c[(s + 1) % 3]);
      unsigned h = (unsigned)a * 2654435761u ^ (unsigned)b * 40503u * 65537u;
      h ^= h >> 13;
      for (h &= room - 1;; h = (h + 1) & (room - 1)) {
        if (places[h] < 0) {
          places[h] = (int)mesh.middles.size();
          mesh.middles.push_back({ a, b, mesh.sides[t * 3 + s] });
          break;
        }
        if (mesh.middles[places[h]].a == a && mesh.middles[places[h]].b == b) break;
      }
      m[s] = count + places[h];
    }
    const int all[12] = { c[0], m[0], m[2], m[0], c[1], m[1], m[2], m[1], c[2], m[0], m[1], m[2] };
    memcpy(&mesh.out[t * 12], all, sizeof(all));
  }
}
// corners that were at the same place still have to be there
static bool Holds(const Mesh& mesh, const std::vector<RoundPoint>& from) {
  const int count = (int)from.size();
  for (int i = 0; i < count; i++) {
    const int o = mesh.same[i];
    if (o == i) continue;
    const float dx = from[o].at[0] - from[i].at[0], dy = from[o].at[1] - from[i].at[1], dz = from[o].at[2] - from[i].at[2];
    if (!(dx * dx + dy * dy + dz * dz < 0.0012f)) return false;
  }
  return true;
}
static Mesh* MeshOf() {
  unsigned long long key = 14695981039346656037ull ^ g_from.size();
  for (int c : g_corners) key = (key ^ (unsigned)c) * 1099511628211ull;
  Mesh*& m = g_meshes[key];
  if (m && (m->points != (int)g_from.size() || m->corners != g_corners || !Holds(*m, g_from))) {
    g_meshBytes -= BytesOf(m);
    delete m;
    m = nullptr;
  }
  if (!m) {
    m = new Mesh;
    Connect(*m, g_corners, g_from);
    g_meshBytes += BytesOf(m);
  }
  m->seen = ++g_meshTime;
  Mesh* const mine = m;
  // memory is short in this game: what has not been seen for the longest time goes
  while (g_meshBytes > 12u << 20 && g_meshes.size() > 1) {
    auto old = g_meshes.end();
    for (auto it = g_meshes.begin(); it != g_meshes.end(); ++it)
      if (it->second != mine && (old == g_meshes.end() || it->second->seen < old->second->seen)) old = it;
    if (old == g_meshes.end()) break;
    g_meshBytes -= BytesOf(old->second);
    delete old->second;
    g_meshes.erase(old);
  }
  return mine;
}

static __m128 Load3(const float* p) { return _mm_movelh_ps(_mm_loadl_pi(_mm_setzero_ps(), (const __m64*)p), _mm_load_ss(p + 2)); }
static float Dot(__m128 a, __m128 b) {
  const __m128 m = _mm_mul_ps(a, b);
  return _mm_cvtss_f32(_mm_add_ss(_mm_add_ss(m, _mm_shuffle_ps(m, m, 1)), _mm_movehl_ps(m, m)));
}
static __m128 Cross(__m128 a, __m128 b) {
  const __m128 c = _mm_sub_ps(_mm_mul_ps(a, _mm_shuffle_ps(b, b, _MM_SHUFFLE(3, 0, 2, 1))), _mm_mul_ps(_mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 0, 2, 1)), b));
  return _mm_shuffle_ps(c, c, _MM_SHUFFLE(3, 0, 2, 1));
}
static __m128 Times(__m128 a, float f) { return _mm_mul_ps(a, _mm_set1_ps(f)); }
// 1 / root, exact enough after one step
static __m128 Inverse(__m128 v) {
  const __m128 r = _mm_rsqrt_ps(v);
  return _mm_mul_ps(_mm_mul_ps(_mm_set1_ps(0.5f), r), _mm_sub_ps(_mm_set1_ps(3), _mm_mul_ps(_mm_mul_ps(v, r), r)));
}
static __m128 Unit(__m128 v) {
  const __m128 m = _mm_mul_ps(v, v), l = _mm_add_ss(_mm_add_ss(m, _mm_shuffle_ps(m, m, 1)), _mm_movehl_ps(m, m)),
               i = Inverse(_mm_max_ss(l, _mm_set_ss(1e-12f)));
  return _mm_mul_ps(v, _mm_shuffle_ps(i, i, 0));
}
// one step: each triangle becomes four. The corners come from g_from and go there, the new triangles are in mesh.out
static void Finer(const Mesh& mesh) {
  const int count = (int)g_from.size(), triangles = (int)mesh.corners.size() / 3, edges = (int)mesh.a.size();
  static std::vector<__m128> at, n, means, moved;
  static std::vector<float> least, high;
  at.resize(count);
  n.resize(count);
  moved.resize(edges);
  means.assign(count, _mm_setzero_ps());
  least.assign(count, 1);
  high.assign(edges, 1e9f);
  const int *const same = mesh.same.data(), *const corners = mesh.corners.data(), *const sides = mesh.sides.data();
  for (int i = 0; i < count; i++) {
    at[i] = Load3(g_from[i].at);
    n[i] = Load3(g_from[i].n);
    if (mesh.uses[i]) means[same[i]] = _mm_add_ps(means[same[i]], Times(n[i], (float)mesh.uses[i]));
  }
  for (int i = 0; i < count; i++)
    if (same[i] == i) means[i] = Times(means[i], 1 / std::max(sqrtf(Dot(means[i], means[i])), 1e-6f));
  for (int t = 0; t < triangles; t++) {
    const int* const c = corners + t * 3;
    const __m128 a = at[c[0]], x = _mm_sub_ps(at[c[1]], a), y = _mm_sub_ps(at[c[2]], a), z = _mm_sub_ps(at[c[2]], at[c[1]]);
    __m128 flat = Cross(x, y);
    const float l = sqrtf(Dot(flat, flat));
    // the triangles of a mesh may be turned either way, its normals tell which
    flat = Times(flat, (Dot(flat, n[c[0]]) < 0 ? -1 : 1) / std::max(l, 1e-6f));
    for (int k = 0; k < 3; k++) {
      const int s = same[c[k]];
      least[s] = std::min(least[s], Dot(means[s], flat));
    }
    // how far the third corner of the flatter triangle beside an edge is away
    const __m128 t0 = _mm_unpacklo_ps(x, y), t1 = _mm_unpackhi_ps(x, y), xs = _mm_movelh_ps(t0, z), ys = _mm_shuffle_ps(t0, z, _MM_SHUFFLE(1, 1, 3, 2)),
                 zs = _mm_shuffle_ps(t1, z, _MM_SHUFFLE(2, 2, 1, 0));
    // one below the other: x, y, z
    alignas(16) float far_[4];
    _mm_store_ps(far_, Times(Inverse(_mm_max_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(xs, xs), _mm_mul_ps(ys, ys)), _mm_mul_ps(zs, zs)), _mm_set1_ps(1e-6f))), l));
    {
      float *const h0 = &high[sides[t * 3]], *const h1 = &high[sides[t * 3 + 1]], *const h2 = &high[sides[t * 3 + 2]];
      *h0 = std::min(*h0, far_[0]);
      *h1 = std::min(*h1, far_[2]);
      *h2 = std::min(*h2, far_[1]);
    }
  }
  // where the middle of each edge goes
  const __m128 half = _mm_set1_ps(0.5f);
  for (int i = 0; i < edges; i++) {
    const int ia = mesh.a[i], ib = mesh.b[i];
    const __m128 a = at[ia], b = at[ib], m = _mm_mul_ps(_mm_add_ps(a, b), half);
    moved[i] = m;
    // sharp things stay sharp
    const float soft = mesh.used[i] == 2 ? std::clamp((std::min(least[ia], least[ib]) - 0.02f) / 0.30f, 0.0f, 1.0f) * 0.85f : 0;
    if (soft <= 0) continue;
    const __m128 across = _mm_sub_ps(a, b);
    // The shaft of a staff is one long thin triangle from end to end: its ends look outwards, and it would swell like a balloon
    const float long_ = sqrtf(Dot(across, across)), slim = std::clamp((8 - long_ / std::max(high[i], 1e-3f)) / 4, 0.0f, 1.0f);
    if (slim <= 0) continue;
    const __m128 way = Times(_mm_add_ps(Times(means[ia], Dot(_mm_sub_ps(m, a), means[ia])), Times(means[ib], Dot(_mm_sub_ps(m, b), means[ib]))), -0.5f * soft);
    const float w = Dot(way, way), most = std::min(long_ * 0.16f, high[i] * 0.30f) * slim, f = w > most * most ? most / sqrtf(w) : 1;
    moved[i] = _mm_add_ps(m, Times(way, f));
  }
  g_to.resize(count + mesh.middles.size());
  memcpy(g_to.data(), g_from.data(), count * sizeof(RoundPoint));
  RoundPoint* to = g_to.data() + count;
  for (const Mesh::Middle& e : mesh.middles) {
    // place, then direction, then the picture: 32 bytes
    const RoundPoint &a = g_from[e.a], &b = g_from[e.b];
    _mm_storeu_ps(to->at, moved[e.edge]);
    _mm_storeu_ps(to->n, Unit(_mm_add_ps(n[e.a], n[e.b])));
    to->u = (a.u + b.u) * 0.5f;
    to->v = (a.v + b.v) * 0.5f;
    to++;
  }
  g_from.swap(g_to);
}

// ---------------------------------------------------------------- wounds change the shape
// Near a wound the triangles are cut again until they are about a centimetre long. Whether an edge is cut depends on nothing but its two ends, so both
// triangles beside it do the same and no gap opens. Then pieces are taken out, in blocks. PS_Body colors the same shapes: see Cut there
static float g_wounds[64][4];
static int g_woundCount = 0;
void Round_Wounds(int count, const float (*rows)[4]) {
  g_woundCount = std::max(count, 0);
  if (count > 0) memcpy(g_wounds, rows, sizeof(g_wounds));
}
bool Round_Torn() { return g_woundCount > 0; }
static float Frac(float v) { return v - floorf(v); }
static float Soft(float a, float b, float v) {
  v = std::clamp((v - a) / (b - a), 0.0f, 1.0f);
  return v * v * (3 - 2 * v);
}
// The edge of a tear: straight pieces, some long and some short. The same as in Shader.hlsl
static float Tooth(float k, float seed) {
  const float v = Frac(k * 0.7548777f + seed * 7.31f);
  return Frac(v * v * 37.7f);
}
static float Jag(float x, float seed) {
  const float k = floorf(x / 2.4f), f = x / 2.4f - k;
  return Tooth(k, seed) * (1 - f) + Tooth(k + 1, seed) * f;
}
static float HalfWide(int kind, float heavy) {
  return kind == 4 ? (heavy < 0.14f ? 0.35f : 1.9f + 2.2f * heavy) : 0.35f + 4.4f * heavy + 4 * std::max(heavy - 0.55f, 0.0f);
}
// How far the skin goes in, in cm. x, y: along and across the cut. A blade opens a narrow furrow with edges that stand up, a club presses a soft dent
static float Pit(int kind, float x, float y, float size, float heavy, float seed) {
  if (kind == 3) {
    const float r = sqrtf(x * x + y * y) / size + (Jag(x * 0.45f, seed) + Jag(y * 0.45f, seed + 0.3f) - 1) * 0.22f;
    return Soft(0.85f, 0.50f, r) * (0.5f + 2.2f * heavy) *
           (0.35f + 0.8f * (Jag(x * 0.8f + y * 0.3f, seed + 0.1f) + Jag(y * 0.8f - x * 0.3f, seed + 0.6f)) * 0.8f);
  }
  if (kind == 2) {
    const float u = x / (size * 1.20f), w = y / (size * 0.85f), r2 = u * u + w * w;
    return r2 < 1.7f ? Soft(1, 0.05f, r2) * std::min(2.0f + 11.0f * heavy, size * 0.55f) - Soft(0.7f, 1.15f, r2) * Soft(1.7f, 1.15f, r2) * (0.2f + 1.2f * heavy)
                     : 0;
  }
  if (kind == 1) {
    const float r = sqrtf(x * x + y * y) / (1.2f + 0.8f * heavy);
    return std::max(1 - r, 0.0f) * (0.8f + 1.6f * heavy);
  }
  float lens, wide, away, most, flap = 0;
  if (kind == 5) {
    const float gap = std::clamp(size * 0.27f, 2.6f, 5.0f), row = std::clamp(floorf(y / gap + 0.5f), -1.0f, 2.0f), r = Tooth(row + 5, seed),
                s = x / (size * (0.75f + 0.4f * r)) + 0.12f * row + 0.1f;
    lens = Soft(-1, -0.72f, s) * std::clamp(1 - s, 0.0f, 1.0f);
    wide = std::max((0.35f + 1.15f * heavy) * (0.7f + 0.6f * r), 1.1f) * lens * (0.55f + 0.8f * Jag(x, seed + row * 0.21f));
    away = fabsf(y - row * gap - (r - 0.5f) * 1.2f);
    most = 0.4f + 5.5f * heavy;
    flap = 0.3f + 1.1f * heavy;
  } else {
    const float l = kind == 4 ? std::clamp(size * 0.42f, 5.0f, 17.0f) : size, a = x / l, side = y < 0 ? seed + 0.37f : seed;
    lens = std::max(1 - a * a, 0.0f);
    wide = std::max(HalfWide(kind, heavy), 1.1f) * lens * (0.45f + 0.9f * Jag(x, side));
    away = fabsf(y);
    most = kind == 4 ? (heavy < 0.14f ? 0.3f : 1.8f + 1.5f * heavy) : 0.4f + 7.5f * heavy + 6 * std::max(heavy - 0.55f, 0.0f);
    // one lip of a cut stands up, both of those that ice has burst, in pieces
    flap = (kind == 4 ? (heavy < 0.14f ? 0.2f : 2.3f + 3.2f * heavy) : (0.2f + 2.6f * heavy) * (y > 0 ? 1.0f : 0.35f)) *
           (kind == 4 ? 0.05f + 1.4f * Jag(x * 0.7f, side + 0.11f) : 0.25f + 1.1f * Jag(x * 0.8f, side + 0.11f));
  }
  if (lens <= 0) return 0;
  // steep walls and a floor, not a funnel
  const float in = Soft(0, 0.75f, 1 - away / std::max(wide, 0.05f)) * most * sqrtf(lens), out = (away - wide - 0.7f) / 1.1f;
  return in - (away > wide ? expf(-out * out) * flap * sqrtf(lens) : 0);
}
struct Hole {
  float at[3], out[3], along[3], over[3], size, heavy, seed, reach, shake, cap;
  int kind;
};
// a thin limb cannot be cut deeper than it is thick
static float Capped(float in, float cap) { return in > 0 && cap > 0 ? cap * (1 - expf(-in / cap)) : in; }
static void Tear(IDirect3DDevice9* device) {
  D3DMATRIX w, v;
  device->GetTransform(D3DTS_WORLD, &w);
  device->GetTransform(D3DTS_VIEW, &v);
  float m[4][3];
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 3; c++) {
      m[r][c] = r == 3 ? v.m[3][c] : 0;
      for (int k = 0; k < 3; k++) m[r][c] += w.m[r][k] * v.m[k][c];
    }
  const float s2 = std::max(m[0][0] * m[0][0] + m[0][1] * m[0][1] + m[0][2] * m[0][2], 1e-6f), s = sqrtf(s2);
  std::vector<Hole> holes;
  for (int i = 0; i < g_woundCount && i < 8; i++) {
    const float(*o)[4] = g_wounds + i * 3;
    Hole h{};
    h.kind = (int)floorf(o[0][3]);
    if (h.kind == 6 || h.kind == 7) continue;
    memcpy(h.at, o[0], 12);
    memcpy(h.out, o[1], 12);
    memcpy(h.along, o[2], 12);
    h.cap = g_wounds[30 + i / 4][i % 4];
    h.size = o[2][3];
    h.seed = Frac(o[0][3]);
    h.heavy = floorf(o[1][3] / 1000) / 100;
    const float age = o[1][3] - 1000 * floorf(o[1][3] / 1000);
    h.shake = 1 + 0.9f * expf(-age * 6.5f) * cosf(age * 27);
    h.reach = h.kind == 4   ? std::clamp(h.size * 0.42f, 5.0f, 17.0f) * 1.2f + 3
              : h.kind == 2 ? h.size * 1.65f + 2
              : h.kind == 3 ? h.size * 0.95f + 2
                            : h.size * 1.2f + 3;
    holes.push_back(h);
  }
  for (Hole& h : holes)
    for (int k = 0; k < 3; k++) h.over[k] = h.out[(k + 1) % 3] * h.along[(k + 2) % 3] - h.out[(k + 2) % 3] * h.along[(k + 1) % 3];
  auto turn = [&](float* p, bool place) {
    float r[3];
    for (int c = 0; c < 3; c++) r[c] = p[0] * m[0][c] + p[1] * m[1][c] + p[2] * m[2][c] + (place ? m[3][c] : 0);
    memcpy(p, r, 12);
  };
  auto back = [&](float* p, bool place) {
    const float q[3] = { p[0] - (place ? m[3][0] : 0), p[1] - (place ? m[3][1] : 0), p[2] - (place ? m[3][2] : 0) };
    for (int r = 0; r < 3; r++) p[r] = (q[0] * m[r][0] + q[1] * m[r][1] + q[2] * m[r][2]) / (place ? s2 : s2);
  };
  float closest = 1e9f;
  for (RoundPoint& p : g_from) {
    turn(p.at, true);
    for (const Hole& h : holes) {
      const float x = p.at[0] - h.at[0], y = p.at[1] - h.at[1], z = p.at[2] - h.at[2];
      closest = std::min(closest, sqrtf(x * x + y * y + z * z) - h.reach);
    }
  }
  static int told = 0;
  if (told < 6 && GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0) {
    told++;
    Log("TEST tear: %d holes, closest corner %.1f cm outside, scale %.2f, %u corners", (int)holes.size(), closest, s, (unsigned)g_from.size());
  }
  // far away a triangle covers less of the picture, so it may be larger
  float near2 = 1e12f;
  for (const Hole& h : holes) near2 = std::min(near2, h.at[0] * h.at[0] + h.at[1] * h.at[1] + h.at[2] * h.at[2]);
  const float fine = std::clamp(sqrtf(near2) / 270, 1.5f, 8.0f);
  auto split = [&](const float* a, const float* b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2], l = x * x + y * y + z * z;
    if (l < fine * fine) return false;
    for (const Hole& h : holes) {
      const float px = (a[0] + b[0]) / 2 - h.at[0], py = (a[1] + b[1]) / 2 - h.at[1], pz = (a[2] + b[2]) / 2 - h.at[2], reach = h.reach + sqrtf(l) / 2;
      if (px * px + py * py + pz * pz < reach * reach) return true;
    }
    return false;
  };
  if (closest < 12)
    for (int pass = 0; pass < 5 && g_corners.size() < 100000; pass++) {
      g_next.clear();
      bool any = false;
      const size_t all = g_corners.size();
      // two triangles share the middle of their edge
      struct Middle {
        int a, b, at;
      };
      static std::vector<Middle> middles;
      size_t room = 256;
      while (room < all) room <<= 1;
      middles.assign(room, { -1, -1, -1 });
      for (size_t t = 0; t < all; t += 3) {
        int c[3] = { g_corners[t], g_corners[t + 1], g_corners[t + 2] }, mid[3] = { -1, -1, -1 }, count = 0;
        for (int e = 0; e < 3; e++)
          if (split(g_from[c[e]].at, g_from[c[(e + 1) % 3]].at)) {
            const int low = std::min(c[e], c[(e + 1) % 3]), high = std::max(c[e], c[(e + 1) % 3]);
            size_t place = ((unsigned)low * 2654435761u ^ (unsigned)high * 2246822519u) >> 7 & (room - 1);
            size_t tries = 0;
            while (middles[place].at >= 0 && (middles[place].a != low || middles[place].b != high) && tries++ < 64) place = (place + 1) & (room - 1);
            if (middles[place].at >= 0 && middles[place].a == low && middles[place].b == high) {
              mid[e] = middles[place].at;
              count++;
              continue;
            }
            const RoundPoint a = g_from[low], b = g_from[high];
            RoundPoint p;
            float l = 0;
            for (int k = 0; k < 3; k++) {
              p.at[k] = (a.at[k] + b.at[k]) / 2;
              p.n[k] = a.n[k] + b.n[k];
              l += p.n[k] * p.n[k];
            }
            l = std::max(sqrtf(l), 1e-6f);
            for (float& f : p.n) f /= l;
            p.u = (a.u + b.u) / 2;
            p.v = (a.v + b.v) / 2;
            mid[e] = (int)g_from.size();
            g_from.push_back(p);
            count++;
            if (middles[place].at < 0) middles[place] = { low, high, mid[e] };
          }
        auto put = [&](int a, int b, int d) {
          g_next.push_back(a);
          g_next.push_back(b);
          g_next.push_back(d);
        };
        any |= count > 0;
        if (count == 0) put(c[0], c[1], c[2]);
        else if (count == 3) {
          put(c[0], mid[0], mid[2]);
          put(mid[0], c[1], mid[1]);
          put(mid[2], mid[1], c[2]);
          put(mid[0], mid[1], mid[2]);
        } else {
          // so that the first edge is cut, and with two of them the second as well
          int r = 0;
          while (count == 1 ? mid[r] < 0 : mid[r] < 0 || mid[(r + 1) % 3] < 0) r++;
          const int a = c[r], b = c[(r + 1) % 3], d = c[(r + 2) % 3], x = mid[r], y = mid[(r + 1) % 3];
          if (count == 1) {
            put(a, x, d);
            put(x, b, d);
          } else {
            put(x, b, y);
            put(a, x, y);
            put(a, y, d);
          }
        }
      }
      g_corners.swap(g_next);
      if (!any) break;
    }
  float deepest = 0;
  int moved = 0, near_ = 0;
  for (RoundPoint& p : g_from) {
    if (closest < 12) {
      turn(p.n, false);
      const float nl = std::max(sqrtf(p.n[0] * p.n[0] + p.n[1] * p.n[1] + p.n[2] * p.n[2]), 1e-6f);
      for (float& f : p.n) f /= nl;
      const float old[3] = { p.at[0], p.at[1], p.at[2] };
      const float n[3] = { p.n[0], p.n[1], p.n[2] };
      float gone = 0, raised = 0;
      for (const Hole& h : holes) {
        const float d[3] = { old[0] - h.at[0], old[1] - h.at[1], old[2] - h.at[2] };
        if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > h.reach * h.reach) continue;
        const float x = d[0] * h.along[0] + d[1] * h.along[1] + d[2] * h.along[2];
        const float y = d[0] * h.over[0] + d[1] * h.over[1] + d[2] * h.over[2], z = d[0] * h.out[0] + d[1] * h.out[1] + d[2] * h.out[2];
        const float face = Soft(h.kind == 2 ? -0.4f : -0.05f, h.kind == 2 ? 0.45f : 0.35f, n[0] * h.out[0] + n[1] * h.out[1] + n[2] * h.out[2]) *
                           Soft(h.reach, h.reach * 0.6f, fabsf(z)) * Soft(9, 4, z) * h.shake;
        near_++;
        if (face <= 0) continue;
        const float raw = Pit(h.kind, x, y, h.size, h.heavy, h.seed), in = Capped(raw, h.cap) * face,
                    gx = (Pit(h.kind, x + 0.9f, y, h.size, h.heavy, h.seed) - raw) / 0.9f * face,
                    gy = (Pit(h.kind, x, y + 0.9f, h.size, h.heavy, h.seed) - raw) / 0.9f * face;
        if (in == 0 && gx == 0 && gy == 0) continue;
        if (in > deepest) deepest = in;
        moved++;
        // where wounds meet, the second one finds a hollow already
        const float more = in > 0 ? std::max(in - gone, in * 0.25f) : gone > 0 ? 0 : std::min(in - raised, 0.0f);
        raised = std::min(raised, in);
        gone = std::max(gone, in);
        for (int k = 0; k < 3; k++) {
          p.at[k] -= h.out[k] * more;
          p.n[k] += (h.along[k] * gx + h.over[k] * gy) * (h.kind == 4 ? 0.35f : 0.7f);
        }
      }
      const float l = std::max(sqrtf(p.n[0] * p.n[0] + p.n[1] * p.n[1] + p.n[2] * p.n[2]), 1e-6f);
      for (float& f : p.n) f *= s / l;
      back(p.n, false);
    }
    back(p.at, true);
  }
  static int said = 0;
  if (near_ && GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0 && said++ % 60 == 0 && said < 600)
    Log("TEST tear: %d corners near, %d moved, deepest %.1f cm, wound 0: kind %d size %.1f heavy %.2f shake %.2f, %u triangles", near_, moved, deepest,
        holes[0].kind, holes[0].size, holes[0].heavy, holes[0].shake, (unsigned)g_corners.size() / 3);
}

// true: what the game wanted to draw is in points and corners, finer
bool Round_Make(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, bool indexed, INT base, UINT start, UINT count, const void** points, const void** corners,
                UINT* pointCount, UINT* triangles) {
  if (g_roundLevel <= 0 || count < 8 || count > 6000 || type != D3DPT_TRIANGLELIST) return false;
  DWORD fvf = 0;
  device->GetFVF(&fvf);
  static int other = 0;
  if (fvf != (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1)) {
    if (g_roundLevel > 0 && other++ < 3) Log("TEST round: format %08lX, %u triangles", fvf, count);
    return false;
  }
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
      fine = SUCCEEDED(ib->Lock(start * wide, all * wide, &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) ||
             SUCCEEDED(ib->Lock(start * wide, all * wide, &p, D3DLOCK_READONLY));
      static std::vector<BYTE> read;
      read.resize(all * 4);
      if (fine) {
        Fetch(read.data(), p, all * wide);
        ib->Unlock();
        for (UINT i = 0; i < all; i++) g_corners[i] = base + (wide == 4 ? (int)((DWORD*)read.data())[i] : ((WORD*)read.data())[i]);
      }
    } else
      for (UINT i = 0; i < all; i++) g_corners[i] = start + i;
  }
  if (fine) {
    const auto range = std::minmax_element(g_corners.begin(), g_corners.end());
    const int low = *range.first, high = *range.second;
    void* p = nullptr;
    fine = low >= 0 && high - low < 40000 &&
           (SUCCEEDED(vb->Lock(offset + low * stride, (high - low + 1) * stride, &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) ||
            SUCCEEDED(vb->Lock(offset + low * stride, (high - low + 1) * stride, &p, D3DLOCK_READONLY)));
    if (fine) {
      g_from.resize(high - low + 1);
      Fetch(g_from.data(), p, g_from.size() * stride);
      vb->Unlock();
      for (int& c : g_corners) c -= low;
      // a buffer that cannot be read gives nothing or nonsense
      float sum = 0;
      for (const RoundPoint& r : g_from) {
        const float l = r.n[0] * r.n[0] + r.n[1] * r.n[1] + r.n[2] * r.n[2];
        if (!(l > 0.5f && l < 1.6f) || !(fabsf(r.at[0]) < 1e6f)) sum++;
      }
      fine = sum < g_from.size() * 0.05f;
    }
  }
  static int told[3] = {};
  if (told[std::min(g_roundLevel, 2)] < 4 && GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0) {
    told[std::min(g_roundLevel, 2)]++;
    Log("TEST round (level %d, fvf ok): %s, %u triangles, %u corners, stride %u, indexed %d, base %d, start %u", g_roundLevel, fine ? "read" : "not read",
        count, (unsigned)g_from.size(), stride, indexed, base, start);
  }
  if (vb) vb->Release();
  if (ib) ib->Release();
  LARGE_INTEGER t1, t2, hz;
  QueryPerformanceCounter(&t1);
  if (!fine) return false;
  const std::vector<int>* triangles_ = &g_corners;
  Mesh* mesh = MeshOf();
  for (int i = 0; i < g_roundLevel && triangles_->size() < 120000; i++) {
    if (i) {
      if (mesh->finer && !Holds(*mesh->finer, g_from)) {
        g_meshBytes -= BytesOf(mesh->finer);
        delete mesh->finer;
        mesh->finer = nullptr;
      }
      if (!mesh->finer) {
        mesh->finer = new Mesh;
        Connect(*mesh->finer, mesh->out, g_from);
        g_meshBytes += BytesOf(mesh->finer);
      }
      mesh = mesh->finer;
    }
    Finer(*mesh);
    triangles_ = &mesh->out;
  }
  // they are cut again there
  if (g_woundCount > 0) {
    if (triangles_ != &g_corners) g_corners = *triangles_;
    triangles_ = &g_corners;
    Tear(device);
  }
  QueryPerformanceCounter(&t2);
  static const bool test = GetEnvironmentVariableA("ZVISUALS_PROFILE", nullptr, 0) > 0;
  if (test) {
    static double read = 0, work = 0;
    static int times = 0, all = 0;
    QueryPerformanceFrequency(&hz);
    read += (t1.QuadPart - t0.QuadPart) * 1000.0 / hz.QuadPart;
    work += (t2.QuadPart - t1.QuadPart) * 1000.0 / hz.QuadPart;
    all += (int)triangles_->size() / 3;
    if (++times == 400) {
      Log("ROUND: one mesh takes %.3f ms to read, %.3f ms to make, %d triangles", read / times, work / times, all / times);
      read = work = 0;
      times = all = 0;
    }
  }
  *points = g_from.data();
  *corners = triangles_->data();
  *pointCount = (UINT)g_from.size();
  *triangles = (UINT)triangles_->size() / 3;
  return true;
}

}  // namespace ENGINE
