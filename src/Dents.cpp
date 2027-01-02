// See Dents.h

#include <Windows.h>
#include <d3d9.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include "Dents.h"
#include "Shadow.h"
#include "Impact.h"
#include "Life.h"
#include "Marks.h"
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
static float DentChance() {
  static unsigned n = 424243;
  n = n * 1664525u + 1013904223u;
  return (n >> 8) / 16777216.0f;
}

struct KeptDent {
  Dent d;
  double born;
  float seed;
};
static std::vector<KeptDent> g_dents;
static unsigned g_dentWorld = 0;
static bool g_dentsNew = false;
static double g_newest = -10;
// the maps are so wide, in cm
static const float kWide = 2560;
static IDirect3DTexture9 *g_field = nullptr, *g_fineMap = nullptr, *g_burnMap = nullptr;
static IDirect3DVertexDeclaration9* g_dentLayout = nullptr;
static float g_fieldSet[4] = {};
struct DentCorner {
  float at[2], q[4], how[4], more[4];
};

struct FireCell {
  float y, fuel, heat, burnt, straw, lasts, own;
  double done;
  int state;
};
struct Blaze {
  float x, y, z;
  int cells;
  double since;
};
static std::unordered_map<unsigned long long, FireCell> g_cells;
static std::vector<Blaze> g_blazes;
static bool g_cellsNew = false;
static const float kFireCell = 25;

// Ground where a fight goes on for a while: steps add up. First the grass lies down, then the earth is bare, then it is torn up. One number for each 20 cm
struct Worn {
  float y, much;
};
static std::unordered_map<unsigned long long, Worn> g_worn;
static const float kWornCell = 20;
static void DentWorld() {
  if (g_dentWorld == Scene_Known()) return;
  g_dentWorld = Scene_Known();
  Dents_Clear();
}
void Dents_Clear() {
  g_dents.clear();
  g_worn.clear();
  g_cells.clear();
  g_blazes.clear();
  g_dentsNew = g_cellsNew = true;
}
struct SavedDent {
  Dent d;
  float age, seed;
};
struct SavedWorn {
  unsigned long long at;
  Worn w;
};
struct SavedCell {
  unsigned long long at;
  float y, fuel, burnt, straw, lasts, own, age;
  int state;
};
void Dents_Keep(Pack& to) {
  const double now = Marks_Time();
  std::vector<SavedDent> dents;
  std::vector<SavedWorn> worn;
  std::vector<SavedCell> cells;
  for (const KeptDent& k : g_dents) dents.push_back({ k.d, (float)(now - k.born), k.seed });
  for (const auto& w : g_worn) worn.push_back({ w.first, w.second });
  // a fire does not go on after a load, what it has burnt stays burnt
  for (const auto& e : g_cells) {
    const FireCell& c = e.second;
    if (c.burnt > 0.02f || c.straw > 0.02f)
      cells.push_back(
          { e.first, c.y, c.state == 1 ? 0 : c.fuel, c.burnt, c.straw, c.lasts, c.own, c.state == 2 ? (float)(now - c.done) : 0, c.state == 1 ? 2 : c.state });
  }
  to.All(dents);
  to.All(worn);
  to.All(cells);
}
void Dents_Restore(Unpack& from) {
  DentWorld();
  const double now = Marks_Time();
  for (const SavedDent& k : from.All<SavedDent>())
    if (g_dents.size() < 512) g_dents.push_back({ k.d, now - k.age, k.seed });
  for (const SavedWorn& w : from.All<SavedWorn>()) g_worn[w.at] = w.w;
  for (const SavedCell& c : from.All<SavedCell>()) g_cells[c.at] = { c.y, c.fuel, 0, c.burnt, c.straw, c.lasts, c.own, now - c.age, c.state };
  g_dentsNew = g_cellsNew = true;
}
// a bridge above it would get the same shape
static bool Covered(const float at[3]) {
  SceneHit h;
  const float from[3] = { at[0], at[1] + 600, at[2] }, down[3] = { 0, -570, 0 };
  return Scene_Trace(from, down, h) && h.at[1] > at[1] + 40 && h.n[1] > 0.5f;
}
void Dents_Add(const Dent& d) {
  if (g_set.dents <= 0) return;
  DentWorld();
  if (d.kind != DENT_FOOT && d.kind != DENT_MOW && d.kind != DENT_BLOOD && Covered(d.at)) return;
  const double now = Marks_Time();
  // the same crater twice is one that is a little deeper
  if (d.kind == DENT_CRATER)
    for (KeptDent& k : g_dents)
      if (k.d.kind == DENT_CRATER) {
        const float dx = k.d.at[0] - d.at[0], dz = k.d.at[2] - d.at[2];
        if (dx * dx + dz * dz > d.wide * d.wide * 0.09f) continue;
        k.d.rise = std::min(k.d.rise * 1.12f, 34.0f);
        k.born = now - 0.5;
        g_dentsNew = true;
        return;
      }
  if (g_dents.size() >= 512) {
    // footprints go first
    const auto foot =
        std::find_if(g_dents.begin(), g_dents.end(), [](const KeptDent& k) { return k.d.kind == DENT_FOOT || k.d.kind == DENT_MOW || k.d.kind == DENT_BLOOD; });
    g_dents.erase(foot == g_dents.end() ? g_dents.begin() : foot);
  }
  static const bool tell = GetEnvironmentVariableA("ZVISUALS_MARKLOG", nullptr, 0) > 0;
  if (tell && d.kind != DENT_BLOOD)
    Log("DENT %d at %.0f %.0f %.0f, %.0f x %.0f, rise %.1f, press %.1f, time %.2f", d.kind, d.at[0], d.at[1], d.at[2], d.wide, d.long_, d.rise, d.press, now);
  g_dents.push_back({ d, now, DentChance() });
  if (d.kind == DENT_BLOOD) {
    g_cellsNew = true;
    return;
  }
  g_dentsNew = true;
  g_newest = now;
}
// steps bend the grass. They never wear it down to bare earth: a meadow must not vanish around a fight
static const float kMostWorn = 0.50f;
void Dents_Wear(const float at[3], float much, float size) {
  if (g_set.dents <= 0) return;
  DentWorld();
  const float reach = std::clamp(size * 1.7f, 26.0f, 60.0f);
  const int r = (int)ceilf(reach / kWornCell), cx = (int)floorf(at[0] / kWornCell + 0.5f), cz = (int)floorf(at[2] / kWornCell + 0.5f);
  if (g_worn.size() > 5000) return;
  for (int x = cx - r; x <= cx + r; x++)
    for (int z = cz - r; z <= cz + r; z++) {
      const float dx = x * kWornCell - at[0], dz = z * kWornCell - at[2], k = 1 - (dx * dx + dz * dz) / (reach * reach);
      if (k <= 0) continue;
      Worn& w = g_worn[(unsigned long long)(unsigned)x << 32 | (unsigned)z];
      w.y = at[1];
      w.much += much * k * (2 - k) * std::max(1 - w.much / kMostWorn, 0.0f);
    }
  g_dentsNew = true;
  g_newest = Marks_Time();
}
unsigned Dents_Large(float lowX, float lowZ, float highX, float highZ, std::vector<LargeDent>* out) {
  unsigned sum = 0;
  int count = 0;
  for (size_t i = g_dents.size(); i-- > 0 && count < 14;) {
    const KeptDent& k = g_dents[i];
    if (k.d.kind == DENT_BLOOD) continue;
    if (k.d.kind != DENT_CRATER && k.d.kind != DENT_BODY) continue;
    const float reach = std::max(k.d.wide, k.d.long_) * 1.15f + 10;
    if (k.d.at[0] < lowX - reach || k.d.at[0] > highX + reach || k.d.at[2] < lowZ - reach || k.d.at[2] > highZ + reach) continue;
    count++;
    sum += (unsigned)(k.seed * 1000003) + 1;
    if (out) out->push_back({ k.d.at[0], k.d.at[2], reach });
  }
  return sum;
}

// ---------------------------------------------------------------- the fire
static unsigned long long CellKey(int x, int z) { return (unsigned long long)(unsigned)x << 32 | (unsigned)z; }
static int CellOf(float v) { return (int)floorf(v / kFireCell); }
static FireCell* CellAt(int x, int z, float nearY, bool onlyGrass) {
  const auto it = g_cells.find(CellKey(x, z));
  if (it != g_cells.end()) return &it->second;
  SceneHit h;
  const float from[3] = { (x + 0.5f) * kFireCell, nearY + 70, (z + 0.5f) * kFireCell }, down[3] = { 0, -170, 0 };
  if (!Scene_Trace(from, down, h) || h.n[1] < 0.5f || h.inside || g_cells.size() > 6000) return nullptr;
  if (onlyGrass && !h.grassy) return nullptr;
  // some tufts are too green
  const float own = DentChance();
  // nothing burns where a fight has worn the ground
  const auto bare =
      g_worn.find((unsigned long long)(unsigned)(int)floorf(from[0] / kWornCell + 0.5f) << 32 | (unsigned)(int)floorf(from[2] / kWornCell + 0.5f));
  if (bare != g_worn.end() && bare->second.much > 0.55f) h.grassy = false;
  return &(g_cells[CellKey(x, z)] = { h.at[1], h.grassy && own > 0.13f ? 0.55f + 0.6f * DentChance() : 0.0f, 0, 0, 0, 2.5f + 2.5f * DentChance(), own, 0, 0 });
}
void Fire_Char(const float at[3], float radius, float much, bool hot) {
  if (g_set.dents <= 0) return;
  DentWorld();
  const int r = (int)ceilf(radius / kFireCell), cx = CellOf(at[0]), cz = CellOf(at[2]);
  for (int x = cx - r; x <= cx + r; x++)
    for (int z = cz - r; z <= cz + r; z++) {
      const float dx = (x + 0.5f) * kFireCell - at[0], dz = (z + 0.5f) * kFireCell - at[2], l = sqrtf(dx * dx + dz * dz) / radius;
      if (l > 1) continue;
      FireCell* c = CellAt(x, z, at[1], false);
      if (!c || c->state == 1) continue;
      c->burnt = std::max(c->burnt, std::clamp((1.25f - l * (0.9f + 0.5f * c->own)) * much, 0.0f, 1.0f));
      if (c->burnt > 0.5f) {
        if (hot) c->heat = std::max(c->heat, (1 - l) * 0.9f);
        c->fuel = 0;
      }
      c->state = 2;
      c->done = Marks_Time();
    }
  g_cellsNew = true;
}
static void Ignite(FireCell& c, Blaze* b) {
  c.state = 1;
  c.heat = 0.1f;
  if (b) b->cells++;
  g_cellsNew = true;
}
void Fire_Start(const float at[3], float radius) {
  if (g_set.dents <= 0 || Impact_Rain() > 0.5f) return;
  DentWorld();
  if (g_blazes.size() > 7) g_blazes.erase(g_blazes.begin());
  g_blazes.push_back({ at[0], at[1], at[2], 0, Marks_Time() });
  const int r = (int)ceilf(radius / kFireCell), cx = CellOf(at[0]), cz = CellOf(at[2]);
  for (int x = cx - r; x <= cx + r; x++)
    for (int z = cz - r; z <= cz + r; z++) {
      const float dx = (x + 0.5f) * kFireCell - at[0], dz = (z + 0.5f) * kFireCell - at[2], l = sqrtf(dx * dx + dz * dz) / radius;
      if (l > 0.75f + 0.5f * DentChance()) continue;
      FireCell* c = CellAt(x, z, at[1], true);
      if (c && c->state != 1 && c->fuel > 0) Ignite(*c, &g_blazes.back());
    }
}
bool Fire_Out(const float at[3], float radius) {
  int count = 0;
  for (auto& e : g_cells) {
    const float dx = ((int)(unsigned)(e.first >> 32) + 0.5f) * kFireCell - at[0], dz = ((int)(unsigned)e.first + 0.5f) * kFireCell - at[2];
    if (dx * dx + dz * dz > radius * radius || fabsf(e.second.y - at[1]) > 150) continue;
    if (e.second.state == 1) {
      e.second.state = 2;
      e.second.done = Marks_Time();
      count++;
    }
    if (e.second.heat > 0.15f) count++;
    e.second.heat = 0;
  }
  if (count) g_cellsNew = true;
  return count > 1;
}
void Fire_Blow(const float at[3], float radius, std::vector<Torn>& torn) {
  struct Jump {
    int x, z;
    float y, wx, wz, far_;
  };
  std::vector<Jump> jumps;
  for (auto& e : g_cells) {
    FireCell& c = e.second;
    if (c.state != 1 || fabsf(c.y - at[1]) > 150) continue;
    const int cx = (int)(unsigned)(e.first >> 32), cz = (int)(unsigned)e.first;
    const float dx = (cx + 0.5f) * kFireCell - at[0], dz = (cz + 0.5f) * kFireCell - at[2], l = sqrtf(dx * dx + dz * dz);
    if (l > radius) continue;
    const float wx = l > 5 ? dx / l : c.own * 2 - 1, wz = l > 5 ? dz / l : 1 - c.own;
    if (torn.size() < 40) torn.push_back({ { at[0] + dx, c.y + 20, at[2] + dz }, { wx, 0.45f, wz } });
    // the nearer, the farther it is thrown
    jumps.push_back({ cx, cz, c.y, wx, wz, (1.25f - l / radius) * 150 });
    // blown out where it stood, only the coals go on glowing
    if (l < radius * (0.55f + 0.3f * c.own)) {
      c.state = 2;
      c.done = Marks_Time();
      c.burnt = std::max(c.burnt, 0.75f);
      c.heat = 0.55f;
      c.fuel = 0;
    }
  }
  if (jumps.empty()) return;
  Blaze* own = nullptr;
  float best = 1e12f;
  for (Blaze& b : g_blazes) {
    const float d = (b.x - at[0]) * (b.x - at[0]) + (b.z - at[2]) * (b.z - at[2]);
    if (d < best) {
      best = d;
      own = &b;
    }
  }
  for (const Jump& j : jumps)
    for (float far_ : { 0.55f, 1.0f }) {
      if (DentChance() > 0.6f) continue;
      const float d = j.far_ * far_ * (0.8f + 0.4f * DentChance()) + kFireCell;
      FireCell* c = CellAt(CellOf((j.x + 0.5f) * kFireCell + j.wx * d), CellOf((j.z + 0.5f) * kFireCell + j.wz * d), j.y, true);
      if (c && c->state == 0 && c->fuel > 0) Ignite(*c, own);
    }
  g_cellsNew = true;
}
bool Fire_Drag(const float at[3]) {
  if (g_cells.empty()) return false;
  const auto it = g_cells.find(CellKey(CellOf(at[0]), CellOf(at[2])));
  if (it == g_cells.end() || it->second.state != 1 || at[1] > it->second.y + 85 || at[1] < it->second.y - 30) return false;
  return true;
}
bool Fire_Light(const float at[3]) {
  FireCell* c = CellAt(CellOf(at[0]), CellOf(at[2]), at[1], true);
  if (!c || c->state != 0 || c->fuel <= 0 || g_blazes.empty()) return false;
  Ignite(*c, &g_blazes.back());
  return true;
}
void Fire_Bare(const float at[3], float radius) {
  DentWorld();
  const int r = (int)ceilf(radius / kFireCell), cx = CellOf(at[0]), cz = CellOf(at[2]);
  for (int x = cx - r; x <= cx + r; x++)
    for (int z = cz - r; z <= cz + r; z++) {
      const float dx = (x + 0.5f) * kFireCell - at[0], dz = (z + 0.5f) * kFireCell - at[2];
      if (dx * dx + dz * dz > radius * radius) continue;
      FireCell* c = CellAt(x, z, at[1], true);
      if (c && c->state == 0) {
        c->fuel = 0;
        c->state = 2;
        c->done = Marks_Time();
      }
    }
}
static const float kWindX = 0.85f, kWindZ = 0.53f;
static float WindNow(double now) {
  const float t = (float)fmod(now, 1000.0);
  return std::clamp(0.62f + 0.42f * sinf(t * 0.9f) + 0.25f * sinf(t * 2.3f + 1), 0.15f, 1.25f);
}
void Fire_Frame(float dt) {
  DentWorld();
  if (g_cells.empty()) return;
  static float waited = 0;
  waited += dt;
  if (waited < 0.1f) return;
  const float step = std::min(waited, 0.2f);
  waited = 0;
  const double now = Marks_Time();
  const float rain = Impact_Rain(), gust = WindNow(now);
  static std::vector<std::pair<int, int>> burning;
  burning.clear();
  for (auto it = g_cells.begin(); it != g_cells.end();) {
    FireCell& c = it->second;
    if (c.state == 1) {
      burning.push_back({ (int)(unsigned)(it->first >> 32), (int)(unsigned)it->first });
      c.burnt += step / c.lasts * (1 + rain);
      const float t = c.burnt;
      c.heat = std::min(t * 6, 1.0f) * (1 - 0.55f * std::clamp((t - 0.6f) / 0.4f, 0.0f, 1.0f));
      if (t >= 1) {
        c.burnt = 1;
        c.state = 2;
        c.done = now;
      }
      g_cellsNew = true;
    } else if (c.state == 2) {
      if (c.heat > 0) {
        c.heat = std::max(c.heat - step * (0.10f + 0.4f * rain), 0.0f);
        g_cellsNew = true;
      }
      // green comes back after some minutes
      if (now - c.done > 300) {
        c.burnt -= step / 60;
        g_cellsNew = true;
        if (c.burnt <= 0) {
          it = g_cells.erase(it);
          continue;
        }
      }
    } else if (c.straw > 0) {
      c.straw -= step * 0.06f;
      g_cellsNew = true;
    }
    ++it;
  }
  if (burning.empty()) {
    g_blazes.clear();
    return;
  }
  static double scared = 0;
  for (const auto& b : burning) {
    const FireCell from = g_cells[CellKey(b.first, b.second)];
    const float x = (b.first + 0.5f) * kFireCell, z = (b.second + 0.5f) * kFireCell, at[3] = { x, from.y, z };
    if (now - scared > 1) {
      scared = now;
      Life_Scare(at, 900);
    }
    if (DentChance() < step * 0.55f) Impact_Smoke(at, from.heat, rain);
    if (rain > 0.3f || from.heat < 0.35f) continue;
    Blaze* own = nullptr;
    float best = 1e12f;
    for (Blaze& f : g_blazes) {
      const float d = (f.x - x) * (f.x - x) + (f.z - z) * (f.z - z);
      if (d < best) {
        best = d;
        own = &f;
      }
    }
    if (!own || own->cells > 220 || best > 235.0f * 235.0f) continue;
    for (int i = -1; i <= 1; i++)
      for (int j = -1; j <= 1; j++) {
        if (!i && !j) continue;
        const float l = sqrtf((float)(i * i + j * j)), along = (i * kWindX + j * kWindZ) / l;
        const float p = 0.060f * step * 10 / l * std::max(0.32f + 1.9f * along * gust, 0.10f) * (1 - rain);
        if (DentChance() > p) {
          // what is about to burn dries first
          const auto n = g_cells.find(CellKey(b.first + i, b.second + j));
          if (n != g_cells.end() && n->second.state == 0) n->second.straw = std::min(n->second.straw + step * 0.9f, 1.0f);
          else if (n == g_cells.end() && DentChance() < 0.25f)
            if (FireCell* c = CellAt(b.first + i, b.second + j, from.y, true)) c->straw = 0.1f;
          continue;
        }
        FireCell* c = CellAt(b.first + i, b.second + j, from.y, true);
        if (c && c->state == 0 && c->fuel > 0 && fabsf(c->y - from.y) < 60) Ignite(*c, own);
      }
  }
}
void Fire_Glow(std::vector<GlowBit>& to, bool lights) {
  if (g_cells.empty()) return;
  const double now = Marks_Time();
  const float t = (float)fmod(now, 1000.0), gust = WindNow(now), much = std::min(g_set.impact, 1.3f);
  if (lights) {
    // three lights for each fire: behind, in the middle, at its front
    for (const Blaze& b : g_blazes) {
      float sum[3][4] = {};
      for (const auto& e : g_cells) {
        if (e.second.state != 1) continue;
        const float x = ((int)(unsigned)(e.first >> 32) + 0.5f) * kFireCell - b.x, z = ((int)(unsigned)e.first + 0.5f) * kFireCell - b.z;
        if (x * x + z * z > 300.0f * 300.0f) continue;
        const float along = x * kWindX + z * kWindZ;
        float* s = sum[along < -20 ? 0 : along < 70 ? 1 : 2];
        s[0] += x * e.second.heat;
        s[1] += (e.second.y - b.y) * e.second.heat;
        s[2] += z * e.second.heat;
        s[3] += e.second.heat;
      }
      for (int i = 0; i < 3; i++) {
        const float w = sum[i][3];
        if (w < 0.3f) continue;
        const float flick = 0.80f + 0.12f * sinf(t * 57 + i * 2.1f) + 0.14f * sinf(t * 31 + i * 4.7f), k = std::min(sqrtf(w) * 0.20f, 0.75f) * flick * much;
        to.push_back({ { b.x + sum[i][0] / w, b.y + sum[i][1] / w + 45, b.z + sum[i][2] / w }, 620, {}, 0, { 1.0f * k, 0.48f * k, 0.16f * k, 0 } });
      }
    }
    return;
  }
  int count = 0;
  for (const auto& e : g_cells) count += e.second.state == 1;
  const int every = count / 170 + 1;
  int i = 0;
  for (const auto& e : g_cells) {
    const FireCell& c = e.second;
    if (c.state != 1 || c.heat < 0.12f || ++i % every) continue;
    const float x = ((int)(unsigned)(e.first >> 32) + 0.2f + 0.6f * c.own) * kFireCell,
                z = ((int)(unsigned)e.first + 0.2f + 0.6f * fmodf(c.own * 7.3f, 1)) * kFireCell;
    const float dance = 0.80f + 0.22f * sinf(t * (6 + 5 * c.own) + c.own * 40), high = (26 + 46 * c.own * c.own + 14 * c.fuel) * c.heat * dance,
                lean = high * 0.42f * gust;
    to.push_back({ { x, c.y - 2, z },
                   (13 + 9 * fmodf(c.own * 3.7f, 1)) * (0.5f + 0.5f * c.heat),
                   { kWindX * lean, high, kWindZ * lean },
                   1,
                   { 1.15f * much, 1.0f * much, 0.9f * much, c.own } });
  }
}

// ---------------------------------------------------------------- the maps
void Dents_Drop() {
  Drop(g_field);
  Drop(g_fineMap);
  Drop(g_burnMap);
  Drop(g_dentLayout);
  g_fieldSet[3] = 0;
  g_dentsNew = g_cellsNew = true;
}
static bool MakeMaps(IDirect3DDevice9* device) {
  if (g_burnMap) return true;
  const D3DVERTEXELEMENT9 layout[] = { { 0, 0, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_POSITION, 0 },
                                       { 0, 8, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 0 },
                                       { 0, 24, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 1 },
                                       { 0, 40, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 2 },
                                       D3DDECL_END() };
  if (!g_dentLayout && FAILED(device->CreateVertexDeclaration(layout, &g_dentLayout))) return false;
  return SUCCEEDED(device->CreateTexture(1024, 1024, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &g_field, nullptr)) &&
         SUCCEEDED(device->CreateTexture(2048, 2048, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_fineMap, nullptr)) &&
         SUCCEEDED(device->CreateTexture(256, 256, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_burnMap, nullptr));
}
static void Corners(std::vector<DentCorner>& to, float x, float z, float ax, float az, float wide, float long_, const float how[4], const float more[2]) {
  static const float k[6][2] = { { -1, -1 }, { -1, 1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { 1, -1 } };
  for (auto& e : k) {
    const float a = e[0] * wide, b = e[1] * long_, px = x + az * a + ax * b, pz = z - ax * a + az * b;
    to.push_back({ { px, pz }, { a, b, wide, long_ }, { how[0], how[1], how[2], how[3] }, { more[0], more[1], px, pz } });
  }
}
bool Dents_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const Place& place, bool elevens) {
  DentWorld();
  const double now = Marks_Time();
  static double drawn = 0, healed = 0;
  static float dryTime = 0;
  // the first picture draws a stamp of no strength: a renderer prepares a shader when it is first used, and that must not happen in the middle of a fight
  static bool warm = false;
  const bool warming = !warm && g_set.dents > 0;
  g_dents.erase(std::remove_if(g_dents.begin(), g_dents.end(), [&](const KeptDent& k) { return now - k.born > k.d.life; }), g_dents.end());
  // rain makes earth smooth again
  if (now - healed > 0.5) {
    const float r = Impact_Rain();
    if (r > 0.1f)
      for (KeptDent& k : g_dents) k.born -= (now - healed) * r;
    healed = now;
  }
  // ten minutes, then grass stands there again
  static double grown_ = 0;
  if (now - grown_ > 2) {
    const float less = (float)std::min(now - grown_, 4.0) / 600;
    grown_ = now;
    for (auto it = g_worn.begin(); it != g_worn.end();) {
      it->second.much -= less;
      if (it->second.much <= 0) it = g_worn.erase(it);
      else ++it;
    }
  }
  if (g_set.dents <= 0 || (g_dents.empty() && g_cells.empty() && g_worn.empty() && !warming)) {
    g_fieldSet[3] = 0;
    return false;
  }
  const float eye[2] = { place.world[0][3], place.world[2][3] };
  // the camera looks ahead, so the maps lie a little in front of it
  const float mx = eye[0] + place.world[0][2] * 500, mz = eye[1] + place.world[2][2] * 500;
  const bool moved = fabsf(mx - g_fieldSet[0]) > 260 || fabsf(mz - g_fieldSet[1]) > 260;
  if (g_fieldSet[3] > 0 && !moved && !g_dentsNew && !g_cellsNew && drawn - g_newest > 0.5 && now - drawn < 2) return true;
  if (!MakeMaps(device)) {
    g_fieldSet[3] = 0;
    return false;
  }
  const bool fields = g_fieldSet[3] <= 0 || moved || g_dentsNew || drawn - g_newest <= 0.5 || now - drawn >= 2,
             fires = g_fieldSet[3] <= 0 || moved || g_cellsNew ||
                     (now - drawn >= 2 && std::any_of(g_dents.begin(), g_dents.end(), [](const KeptDent& k) { return k.d.kind == DENT_BLOOD; }));
  if (g_fieldSet[3] <= 0 || moved) {
    const float s = 20;
    g_fieldSet[0] = floorf(mx / s) * s;
    g_fieldSet[1] = floorf(mz / s) * s;
  }
  g_fieldSet[2] = 1 / kWide;
  g_fieldSet[3] = 1;
  if (fields) drawn = now;
  g_dentsNew = g_cellsNew = false;
  static std::vector<DentCorner> stamps, cells;
  stamps.clear();
  cells.clear();
  auto outside = [&](float x, float z, float r) { return fabsf(x - g_fieldSet[0]) > kWide / 2 + r || fabsf(z - g_fieldSet[1]) > kWide / 2 + r; };
  if (fields)
    for (const KeptDent& k : g_dents) {
      if (k.d.kind == DENT_BLOOD) continue;
      const float r = std::max(k.d.wide, k.d.long_), age = (float)(now - k.born);
      if (outside(k.d.at[0], k.d.at[2], r)) continue;
      // up within a blink, and slowly back
      const float left = std::clamp((k.d.life - age) / (k.d.life * 0.45f), 0.0f, 1.0f),
                  grown = k.d.kind == DENT_CRATER || k.d.kind == DENT_RING ? std::clamp(age / 0.16f, 0.15f, 1.0f) : 1;
      const float how[4] = { (float)k.d.kind, left * (2 - left) * grown, k.seed, age }, more[2] = { k.d.rise, k.d.press };
      Corners(stamps, k.d.at[0], k.d.at[2], k.d.along[0], k.d.along[1], k.d.wide, k.d.long_, how, more);
    }
  // each square between four of the numbers, so that nothing shows where they are
  if (fields && !g_worn.empty()) {
    static std::vector<std::pair<int, int>> squares;
    squares.clear();
    for (const auto& e : g_worn) {
      const int x = (int)(unsigned)(e.first >> 32), z = (int)(unsigned)e.first;
      if (outside(x * kWornCell, z * kWornCell, 40)) continue;
      for (int i = 0; i < 4; i++) squares.push_back({ x - (i & 1), z - (i >> 1) });
    }
    std::sort(squares.begin(), squares.end());
    squares.erase(std::unique(squares.begin(), squares.end()), squares.end());
    auto worn = [](int x, int z) {
      const auto it = g_worn.find((unsigned long long)(unsigned)x << 32 | (unsigned)z);
      return it == g_worn.end() ? 0.0f : it->second.much;
    };
    for (const auto& s : squares) {
      const float v[4] = { worn(s.first, s.second), worn(s.first + 1, s.second), worn(s.first, s.second + 1), worn(s.first + 1, s.second + 1) };
      static const int k[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
      for (auto& e : k) {
        const float px = (s.first + e[0]) * kWornCell, pz = (s.second + e[1]) * kWornCell;
        stamps.push_back({ { px, pz }, { 0, 0, 1, 1 }, { 7, 1, 0.5f, 0 }, { v[e[0] + e[1] * 2], 0, px, pz } });
      }
    }
  }
  if (fires)
    for (const KeptDent& k : g_dents) {
      if (k.d.kind != DENT_BLOOD || outside(k.d.at[0], k.d.at[2], k.d.wide)) continue;
      const float how[4] = { 11, 0, 0, 0 }, more[2] = { k.seed, k.d.rise * std::clamp((float)(k.d.life - (now - k.born)) / (k.d.life * 0.75f), 0.0f, 1.0f) };
      Corners(cells, k.d.at[0], k.d.at[2], k.d.along[0], k.d.along[1], k.d.wide, k.d.long_, how, more);
    }
  if (fires)
    for (const auto& e : g_cells) {
      const float x = ((int)(unsigned)(e.first >> 32) + 0.5f) * kFireCell, z = ((int)(unsigned)e.first + 0.5f) * kFireCell;
      const FireCell& c = e.second;
      if (outside(x, z, 40) || c.burnt + c.heat + c.straw < 0.02f) continue;
      const float how[4] = { 10, c.burnt, c.heat, c.straw }, more[2] = { c.own, 0 };
      Corners(cells, x, z, 0, 1, 36, 36, how, more);
    }
  if (warming) {
    warm = true;
    const float none[4] = { 1, 0, 0, 0 }, fire[4] = { 10, 0, 0, 0 }, more[2] = {};
    Corners(stamps, g_fieldSet[0], g_fieldSet[1], 0, 1, 1, 1, none, more);
    Corners(cells, g_fieldSet[0], g_fieldSet[1], 0, 1, 1, 1, fire, more);
  }
  device->SetVertexDeclaration(g_dentLayout);
  device->SetVertexShader(vs);
  device->SetPixelShader(ps);
  device->SetVertexShaderConstantF(126, g_fieldSet, 1);
  device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
  device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
  device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
  // with the largest one it does not matter which comes first, and twice is as good as once
  device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_MAX);
  IDirect3DTexture9* const maps[3] = { g_field, g_fineMap, g_burnMap };
  const int sizes[3] = { 1024, 2048, 256 };
  for (int i = 0; i < 3; i++) {
    if (!(i < 2 ? fields : fires)) continue;
    IDirect3DSurface9* top = nullptr;
    if (FAILED(maps[i]->GetSurfaceLevel(0, &top))) continue;
    device->SetRenderTarget(0, top);
    const D3DVIEWPORT9 all = { 0, 0, (DWORD)sizes[i], (DWORD)sizes[i], 0, 1 };
    device->SetViewport(&all);
    device->ColorFill(top, nullptr, 0);
    const float set[4] = { (float)i, 0, 0, 0 }, half = elevens ? 0 : 1.0f / sizes[i], shift[4] = { -half, half, 0, 0 };
    device->SetPixelShaderConstantF(181, set, 1);
    device->SetVertexShaderConstantF(127, shift, 1);
    const std::vector<DentCorner>& from = i < 2 ? stamps : cells;
    for (size_t at = 0; at < from.size(); at += 6000)
      device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)std::min(from.size() - at, (size_t)6000) / 3, from.data() + at, sizeof(DentCorner));
    top->Release();
  }
  device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
  Post_Opaque(device);
  static const bool test = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
  static size_t told = 0;
  if (test && g_dents.size() + g_cells.size() / 25 != told) {
    told = g_dents.size() + g_cells.size() / 25;
    Log("TEST ground: %d stamps, %d cells of fire", (int)g_dents.size(), (int)g_cells.size());
  }
  return true;
}
IDirect3DTexture9* Post_Blank();
static void BindMap(IDirect3DDevice9* device, DWORD slot, IDirect3DTexture9* map) {
  device->SetTexture(slot, map ? map : Post_Blank());
  for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) device->SetSamplerState(slot, a, D3DTADDRESS_CLAMP);
  for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) device->SetSamplerState(slot, a, D3DTEXF_LINEAR);
  device->SetSamplerState(slot, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  device->SetSamplerState(slot, D3DSAMP_SRGBTEXTURE, FALSE);
}
void Dents_ForCorners(IDirect3DDevice9* device) {
  device->SetVertexShaderConstantF(126, g_fieldSet, 1);
  BindMap(device, D3DVERTEXTEXTURESAMPLER2, g_field);
  BindMap(device, D3DVERTEXTEXTURESAMPLER3, g_burnMap);
}
void Dents_ForPixels(IDirect3DDevice9* device, bool lifted) {
  const float set[4] = { 0, lifted ? 0.0f : 1.0f, 0, 0 };
  device->SetPixelShaderConstantF(180, g_fieldSet, 1);
  device->SetPixelShaderConstantF(181, set, 1);
  BindMap(device, 6, g_field);
  BindMap(device, 7, g_fineMap);
  BindMap(device, 8, g_burnMap);
}

}  // namespace ENGINE
