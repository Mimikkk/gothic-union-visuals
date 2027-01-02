// See Marks.h

#include <Windows.h>
#include <d3d9.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "Marks.h"
#include "Shadow.h"
#include "Dents.h"
#include "Scene.h"
#include "Traces.h"
#include "Visuals.h"

namespace ENGINE {

template <class T> static void Drop(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}

struct KeptMark {
  Mark m;
  double born;
  float washed, seed;
};
struct MarkCorner {
  float at[3], center[4], along[4], n[4], more[4];
};
static const size_t kMostMarks = 640;
static std::vector<KeptMark> g_marks, g_marksNow;
struct Press {
  float at[3], radius, much;
  double born;
};
static std::vector<Press> g_presses;
static unsigned g_marksWorld = 0;
// seconds of rain so far: it washes everything away
static float g_washed = 0;
static IDirect3DVertexBuffer9* g_boxes = nullptr;
static IDirect3DIndexBuffer9* g_boxCorners = nullptr;
static IDirect3DVertexDeclaration9* g_boxLayout = nullptr;

static double RawTime() {
  static LARGE_INTEGER first{}, hz{};
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  if (!hz.QuadPart) {
    QueryPerformanceFrequency(&hz);
    first = now;
  }
  return (double)(now.QuadPart - first.QuadPart) / hz.QuadPart;
}
// The clock of all effects. One picture that takes long would eat a whole blow: no picture counts for more than 0.04 s
static double g_tickRaw = 0, g_tickTime = 0;
double Marks_Time() { return g_tickTime + std::min(RawTime() - g_tickRaw, 0.04); }
void Marks_Tick() {
  const double t = Marks_Time();
  g_tickRaw = RawTime();
  g_tickTime = t;
}
static float MarkChance() {
  static unsigned n = 77771;
  n = n * 1664525u + 1013904223u;
  return (n >> 8) / 16777216.0f;
}
static void World() {
  if (g_marksWorld != Scene_Known()) {
    g_marksWorld = Scene_Known();
    g_marks.clear();
    g_presses.clear();
  }
}
void Marks_Clear() {
  g_marks.clear();
  g_marksNow.clear();
  g_presses.clear();
}
// in a save: how old it is, and how much rain it has had
struct SavedMark {
  Mark m;
  float age, rain, seed;
};
void Marks_Keep(Pack& to) {
  std::vector<SavedMark> all;
  for (const KeptMark& k : g_marks) all.push_back({ k.m, (float)(Marks_Time() - k.born), g_washed - k.washed, k.seed });
  to.All(all);
}
void Marks_Restore(Unpack& from) {
  World();
  for (const SavedMark& k : from.All<SavedMark>())
    if (g_marks.size() < kMostMarks) g_marks.push_back({ k.m, Marks_Time() - k.age, g_washed - k.rain, k.seed });
}
void Marks_Age(float seconds) {
  for (KeptMark& k : g_marks) k.born -= seconds;
}
void Marks_Add(const Mark& mark) {
  static const bool tell = GetEnvironmentVariableA("ZVISUALS_MARKLOG", nullptr, 0) > 0;
  if (tell)
    Log("MARK %d at %.0f %.0f %.0f, %.0f x %.0f, strength %.2f, time %.2f", mark.kind, mark.at[0], mark.at[1], mark.at[2], mark.wide, mark.long_, mark.strong,
        Marks_Time());
  World();
  // Soot and frost at the same place get stronger, not more
  for (KeptMark& k : g_marks)
    if (k.m.kind == mark.kind && (mark.kind == MARK_SCORCH || mark.kind == MARK_RIME || mark.kind == MARK_POOL)) {
      const float dx = k.m.at[0] - mark.at[0], dy = k.m.at[1] - mark.at[1], dz = k.m.at[2] - mark.at[2];
      if (dx * dx + dy * dy + dz * dz > mark.wide * mark.wide * 0.12f) continue;
      if (mark.kind == MARK_POOL) return;
      k.m.strong = std::min(k.m.strong + mark.strong * 0.25f, 1.0f);
      k.m.wide = std::max(k.m.wide, mark.wide);
      k.m.long_ = std::max(k.m.long_, mark.long_);
      k.born = Marks_Time();
      return;
    }
  if (g_marks.size() >= kMostMarks) g_marks.erase(g_marks.begin(), g_marks.begin() + 40);
  g_marks.push_back({ mark, Marks_Time(), g_washed, MarkChance() });
  // The grass around it is sprinkled, farther than the ground is
  if ((mark.kind == MARK_POOL || mark.kind == MARK_SPLAT) && mark.n[1] > 0.6f && mark.wide > 4) {
    const float more = mark.kind == MARK_POOL ? 1.35f : 1.6f;
    Dents_Add({ DENT_BLOOD,
                { mark.at[0], mark.at[1], mark.at[2] },
                { mark.along[0], mark.along[2] },
                mark.wide * more + 16,
                mark.long_ * more + 16,
                mark.kind == MARK_POOL ? 1.0f : 0.85f * std::min(mark.strong, 1.0f),
                0,
                300 });
  }
}
void Marks_Now(const Mark& mark) { g_marksNow.push_back({ mark, Marks_Time() - 1, g_washed, 0.37f }); }
int Marks_Near(int kind, const float at[3], float radius, float* where, bool remove) {
  int count = 0;
  for (size_t i = g_marks.size(); i-- > 0;) {
    const Mark& m = g_marks[i].m;
    const float dx = m.at[0] - at[0], dy = m.at[1] - at[1], dz = m.at[2] - at[2];
    if (m.kind != kind || dx * dx + dy * dy + dz * dz > radius * radius) continue;
    if (where && !count)
      for (int k = 0; k < 3; k++) where[k] = m.at[k];
    count++;
    if (remove) g_marks.erase(g_marks.begin() + i);
  }
  return count;
}
bool Marks_Bloody(const float at[3], float* strong) {
  const double now = Marks_Time();
  for (const KeptMark& k : g_marks) {
    if (k.m.kind != MARK_POOL && k.m.kind != MARK_SPLAT) continue;
    // dry blood does not stick to a boot
    const float age = (float)(now - k.born), reach = k.m.wide * (k.m.kind == MARK_POOL ? 0.75f * (1 - expf(-(age + 0.7f) / 5)) : 0.45f);
    if (age > 45 || reach < 5) continue;
    const float dx = k.m.at[0] - at[0], dy = k.m.at[1] - at[1], dz = k.m.at[2] - at[2];
    if (dx * dx + dz * dz < (reach + 6) * (reach + 6) && fabsf(dy) < 40) {
      *strong = std::min(reach / 18, 1.0f) * (1 - age / 60);
      return true;
    }
  }
  return false;
}

void Marks_Press(const float at[3], float radius, float much) {
  World();
  if (g_presses.size() > 24) g_presses.erase(g_presses.begin());
  g_presses.push_back({ { at[0], at[1], at[2] }, radius, much, Marks_Time() });
}
int Marks_Grass(float (*place)[4], float (*much)[4], int most) {
  const double now = Marks_Time();
  int count = 0;
  g_presses.erase(std::remove_if(g_presses.begin(), g_presses.end(), [&](const Press& p) { return now - p.born > 1.6; }), g_presses.end());
  for (size_t i = g_presses.size(); i-- > 0 && count < most;) {
    const Press& p = g_presses[i];
    const float age = (float)(now - p.born);
    // outwards at once, then it swings back
    for (int k = 0; k < 3; k++) place[count][k] = p.at[k];
    place[count][3] = p.radius * std::min(0.35f + age * 5, 1.0f);
    much[count][0] = 0;
    much[count][1] = p.much * expf(-age * 2.6f) * cosf(age * 7);
    much[count][2] = 0;
    much[count][3] = 1;
    count++;
  }
  return count;
}

void Marks_Drop() {
  Drop(g_boxes);
  Drop(g_boxCorners);
  Drop(g_boxLayout);
}
static bool Boxes(IDirect3DDevice9* device) {
  if (g_boxes) return true;
  const D3DVERTEXELEMENT9 layout[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 },  { 0, 12, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 0 },
                                       { 0, 28, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 1 }, { 0, 44, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 2 },
                                       { 0, 60, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 3 }, D3DDECL_END() };
  if (!g_boxLayout && FAILED(device->CreateVertexDeclaration(layout, &g_boxLayout))) return false;
  const UINT most = (UINT)kMostMarks + 16;
  if (!g_boxCorners) {
    WORD* to = nullptr;
    if (FAILED(device->CreateIndexBuffer(most * 36 * 2, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &g_boxCorners, nullptr)) ||
        FAILED(g_boxCorners->Lock(0, 0, (void**)&to, 0))) {
      Drop(g_boxCorners);
      return false;
    }
    static const WORD kBox[36] = { 0, 1, 3, 0, 3, 2, 4, 7, 5, 4, 6, 7, 0, 5, 1, 0, 4, 5, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 7, 3, 1, 5, 7 };
    for (UINT i = 0; i < most; i++)
      for (WORD k : kBox) *to++ = (WORD)(i * 8 + k);
    g_boxCorners->Unlock();
  }
  return SUCCEEDED(device->CreateVertexBuffer(most * 8 * sizeof(MarkCorner), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &g_boxes, nullptr));
}

bool Marks_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float strength) {
  World();
  static double last = 0;
  const double now = Marks_Time();
  // not under a roof
  g_washed += (float)std::min(now - last, 0.1) * place.clouds[1] * place.rain[3];
  last = now;
  g_marks.erase(std::remove_if(g_marks.begin(), g_marks.end(),
                               [&](const KeptMark& k) {
                                 return now - k.born > k.m.life || (k.m.kind != MARK_SCORCH && k.m.kind != MARK_NICK && g_washed - k.washed > 30);
                               }),
                g_marks.end());
  static std::vector<MarkCorner> all;
  all.clear();
  const float* const w[3] = { place.world[0], place.world[1], place.world[2] };
  auto add = [&](const KeptMark& k) {
    const Mark& m = k.m;
    const float to[3] = { m.at[0] - w[0][3], m.at[1] - w[1][3], m.at[2] - w[2][3] }, large = std::max(m.wide, m.long_) + m.high;
    const float ahead = to[0] * w[0][2] + to[1] * w[1][2] + to[2] * w[2][2];
    if (ahead < -large || to[0] * to[0] + to[1] * to[1] + to[2] * to[2] > 4500.0f * 4500.0f) return;
    // across = n x along
    const float *n = m.n, *a = m.along;
    const float side[3] = { a[1] * n[2] - a[2] * n[1], a[2] * n[0] - a[0] * n[2], a[0] * n[1] - a[1] * n[0] };
    const float age = (float)(now - k.born), wash = std::clamp(1 - (g_washed - k.washed) / 30, 0.0f, 1.0f),
                left = std::clamp((m.life - age) / (m.life * 0.25f), 0.0f, 1.0f);
    const float low = m.kind == MARK_SMEAR ? m.high : std::min(m.high, 26.0f);
    for (int i = 0; i < 8; i++) {
      MarkCorner c;
      const float x = i & 1 ? m.wide : -m.wide, y = i & 2 ? m.long_ : -m.long_, z = i & 4 ? m.high : -low;
      for (int j = 0; j < 3; j++) {
        c.at[j] = m.at[j] + side[j] * x + a[j] * y + n[j] * z;
        c.center[j] = m.at[j];
        c.along[j] = a[j];
        c.n[j] = n[j];
      }
      c.center[3] = (float)m.kind;
      c.along[3] = m.long_;
      c.n[3] = m.wide;
      c.more[0] = age;
      c.more[1] = k.seed;
      c.more[2] = m.strong * strength * left * (m.kind == MARK_SCORCH || m.kind == MARK_NICK ? 1 : wash);
      c.more[3] = m.high;
      all.push_back(c);
    }
  };
  for (const KeptMark& k : g_marks) add(k);
  static bool warm = false;
  if (!warm) {
    warm = true;
    KeptMark k{};
    for (int j = 0; j < 3; j++) k.m.at[j] = w[j][3] + w[j][2] * 300;
    k.m.n[1] = 1;
    k.m.along[0] = 1;
    k.m.wide = k.m.long_ = k.m.high = 1;
    k.m.life = 1;
    k.born = now;
    add(k);
  }  // see Dents_Draw
  for (const KeptMark& k : g_marksNow)
    if (all.size() < (kMostMarks + 16) * 8) add(k);
  g_marksNow.clear();
  if (all.empty() || !Boxes(device)) return false;
  void* to = nullptr;
  if (FAILED(g_boxes->Lock(0, (UINT)(all.size() * sizeof(MarkCorner)), &to, D3DLOCK_DISCARD))) return false;
  memcpy(to, all.data(), all.size() * sizeof(MarkCorner));
  g_boxes->Unlock();
  device->SetVertexDeclaration(g_boxLayout);
  device->SetVertexShader(vs);
  device->SetPixelShader(ps);
  device->SetVertexShaderConstantF(3, &eye.nearest, 1);
  device->SetVertexShaderConstantF(33, place.world[0], 8);
  float feet[8][4] = {}, speed[8] = {};
  const float at[3] = { w[0][3], w[1][3], w[2][3] };
  Scene_Feet(at, feet, speed);
  device->SetPixelShaderConstantF(110, feet[0], 8);
  device->SetStreamSource(0, g_boxes, 0, sizeof(MarkCorner));
  device->SetIndices(g_boxCorners);
  // what is stronger wins: two pools are not twice as red, and the front and the back of a box paint the same
  device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
  device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
  device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
  device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_MAX);
  device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, (UINT)all.size(), 0, (UINT)all.size() / 8 * 12);
  device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
  Post_Opaque(device);
  return true;
}

}  // namespace ENGINE
