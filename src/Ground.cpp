// The ground close to the camera. The land of the game is made of large flat triangles. Here they are cut into small ones and lifted a little by
// noise, so that meadows, paths and sand have bumps and hollows. The old ground stays below it. Where something else begins (rock, a wall, water, a
// floor) the bumps end, and below feet and things that lie there the ground is pressed down.

#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <memory>
#include <unordered_map>
#include "Scene.h"
#include "Shadow.h"
#include "Dents.h"

namespace ENGINE {

template <class T> static void Drop(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}

// loose: how far the ground may be lifted, 0 at borders, light: as the world has it
struct GroundPoint {
  float x, y, z, u, v;
  DWORD set;
};
struct GroundPart {
  const void* picture;
  UINT from, triangles, lowest, count;
  int kind;
};
struct GroundMade {
  std::vector<GroundPoint> points;
  std::vector<DWORD> corners;
  std::vector<GroundPart> parts;
};
struct GroundCell {
  IDirect3DVertexBuffer9* points = nullptr;
  IDirect3DIndexBuffer9* corners = nullptr;
  std::vector<GroundPart> parts;
  bool ready = false;
  std::future<GroundMade> work;
  unsigned dents = 0;
};
static std::unordered_map<unsigned, GroundCell> g_ground;
static IDirect3DVertexDeclaration9* g_groundLayout = nullptr;
static unsigned g_groundWorld = 0;
static const float kFine = 34, kBorder = 70;

static unsigned long long Spot(const float* p) {
  unsigned long long h = 14695981039346656037ull;
  for (int i = 0; i < 3; i++) h = (h ^ (unsigned long long)(long long)floorf(p[i] * 4 + 0.5f)) * 1099511628211ull;
  return h ^ h >> 29;
}
static unsigned long long BoxOf(float x, float y, float z) {
  return (unsigned long long)((int)floorf(x / 100) & 0xFFFFF) << 40 | (unsigned long long)((int)floorf(y / 100) & 0xFFFFF) << 20 |
         (unsigned long long)((int)floorf(z / 100) & 0xFFFFF);
}

static GroundMade Build(const std::vector<GroundTriangle>& from, const std::vector<LargeDent>& dents) {
  GroundMade made;
  // how long an edge may be, squared. It depends on nothing but the edge, so both of its triangles are cut in the same place
  auto limit = [&](const float* p, const float* q) {
    float least = kFine;
    const float x = (p[0] + q[0]) / 2, z = (p[2] + q[2]) / 2, half = sqrtf((p[0] - q[0]) * (p[0] - q[0]) + (p[2] - q[2]) * (p[2] - q[2])) / 2;
    for (const LargeDent& d : dents) {
      const float away = sqrtf((x - d.x) * (x - d.x) + (z - d.z) * (z - d.z)) - half - d.reach;
      least = std::min(least, 6.5f + std::max(away, 0.0f) * 0.35f);
    }
    return least * least * 2;
  };
  std::unordered_map<unsigned long long, int> edges;
  auto edge = [](unsigned long long a, unsigned long long b) { return a < b ? a * 31 + b : b * 31 + a; };
  for (const auto& t : from)
    for (int i = 0; i < 3; i++) edges[edge(Spot(t.p[i]), Spot(t.p[(i + 1) % 3]))]++;
  // places along the borders
  struct Mark {
    float x, y, z;
  };
  std::unordered_map<unsigned long long, std::vector<Mark>> marks;
  for (const auto& t : from)
    for (int i = 0; i < 3; i++) {
      const float *a = t.p[i], *b = t.p[(i + 1) % 3];
      if (edges[edge(Spot(a), Spot(b))] > 1) continue;
      const float l = sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
      const int n = std::clamp((int)(l / 25) + 1, 1, 400);
      for (int k = 0; k <= n; k++) {
        const float s = (float)k / n;
        const Mark m{ a[0] + (b[0] - a[0]) * s, a[1] + (b[1] - a[1]) * s, a[2] + (b[2] - a[2]) * s };
        auto& box = marks[BoxOf(m.x, m.y, m.z)];
        if (box.size() < 60) box.push_back(m);
      }
    }
  auto loose = [&](const float* p) {
    float best = kBorder * kBorder;
    for (int x = -1; x <= 1; x++)
      for (int y = -1; y <= 1; y++)
        for (int z = -1; z <= 1; z++) {
          const auto it = marks.find(BoxOf(p[0] + x * 100, p[1] + y * 100, p[2] + z * 100));
          if (it != marks.end())
            for (const Mark& m : it->second) best = std::min(best, (m.x - p[0]) * (m.x - p[0]) + (m.y - p[1]) * (m.y - p[1]) + (m.z - p[2]) * (m.z - p[2]));
        }
    // the samples lie 25 cm apart, so what is close to them counts as the border itself
    return std::clamp((sqrtf(best) - 14) / (kBorder - 14), 0.0f, 1.0f);
  };
  std::vector<const GroundTriangle*> sorted;
  for (const auto& t : from)
    if (t.mine) sorted.push_back(&t);
  std::sort(sorted.begin(), sorted.end(), [](auto* a, auto* b) { return a->picture < b->picture; });
  struct Corner {
    float at[5], light;
  };
  struct Piece {
    Corner c[3];
  };
  std::vector<Piece> todo;
  std::unordered_map<unsigned long long, DWORD> known;
  for (size_t i = 0; i < sorted.size(); i++) {
    const GroundTriangle& t = *sorted[i];
    if (made.parts.empty() || made.parts.back().picture != t.picture) {
      made.parts.push_back({ t.picture, (UINT)made.corners.size(), 0, (UINT)made.points.size(), 0, t.kind });
      known.clear();
    }
    Piece first;
    for (int k = 0; k < 3; k++) {
      memcpy(first.c[k].at, t.p[k], 20);
      first.c[k].light = t.light[k];
    }
    todo.assign(1, first);
    while (!todo.empty() && made.points.size() < 400000) {
      const Piece a = todo.back();
      todo.pop_back();
      int longest = 0;
      float most = 0;
      for (int k = 0; k < 3; k++) {
        const float *p = a.c[k].at, *q = a.c[(k + 1) % 3].at;
        const float l = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
        if (l > most + 0.01f && l > limit(p, q)) {
          most = l;
          longest = k;
        }
      }
      if (most > 0) {
        const int x = longest, y = (x + 1) % 3, z = (x + 2) % 3;
        Corner m;
        for (int c = 0; c < 5; c++) m.at[c] = (a.c[x].at[c] + a.c[y].at[c]) / 2;
        m.light = (a.c[x].light + a.c[y].light) / 2;
        todo.push_back({ { a.c[x], m, a.c[z] } });
        todo.push_back({ { m, a.c[y], a.c[z] } });
        continue;
      }
      for (const Corner& c : a.c) {
        unsigned long long key = Spot(c.at);
        key = (key ^ (unsigned long long)(long long)floorf(c.at[3] * 512) * 7919 ^ (unsigned long long)(long long)floorf(c.at[4] * 512) * 104729) *
              1099511628211ull;
        const auto it = known.emplace(key, (DWORD)made.points.size());
        if (it.second)
          made.points.push_back({ c.at[0], c.at[1], c.at[2], c.at[3], c.at[4], D3DCOLOR_COLORVALUE(loose(c.at), 0, 0, std::clamp(c.light, 0.0f, 1.0f)) });
        made.corners.push_back(it.first->second);
      }
      made.parts.back().triangles++;
      made.parts.back().count = (UINT)made.points.size() - made.parts.back().lowest;
    }
  }
  return made;
}
static void Clear(GroundCell& c) {
  Drop(c.points);
  Drop(c.corners);
  c.parts.clear();
}
void Ground_Drop() {
  for (auto& c : g_ground) {
    if (c.second.work.valid()) c.second.work.wait();
    Clear(c.second);
  }
  g_ground.clear();
  Drop(g_groundLayout);
}
bool Ground_Near(IDirect3DDevice9* device, const Place& place) {
  const unsigned world = Scene_World();
  if (!world) return false;
  if (world != g_groundWorld) {
    Ground_Drop();
    g_groundWorld = world;
  }
  const int cx = (int)floorf(place.world[0][3] / kCell), cz = (int)floorf(place.world[2][3] / kCell);
  bool busy = false, any = false;
  for (auto it = g_ground.begin(); it != g_ground.end();) {
    const int x = (int)(it->first >> 16) - 32768, z = (int)(it->first & 0xFFFF) - 32768;
    GroundCell& c = it->second;
    if (c.work.valid()) {
      if (busy || c.work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        busy = true;
        ++it;
        continue;
      }
      const GroundMade made = c.work.get();
      busy = true;
      const UINT a = (UINT)(made.points.size() * sizeof(GroundPoint)), b = (UINT)(made.corners.size() * 4);
      Clear(c);
      void* to = nullptr;
      if (a && b && SUCCEEDED(device->CreateVertexBuffer(a, D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &c.points, nullptr)) &&
          SUCCEEDED(c.points->Lock(0, a, &to, 0))) {
        memcpy(to, made.points.data(), a);
        c.points->Unlock();
        if (SUCCEEDED(device->CreateIndexBuffer(b, D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_DEFAULT, &c.corners, nullptr)) &&
            SUCCEEDED(c.corners->Lock(0, b, &to, 0))) {
          memcpy(to, made.corners.data(), b);
          c.corners->Unlock();
          c.parts = made.parts;
        }
      }
      if (c.parts.empty()) Clear(c);
      static const bool test = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
      if (test)
        Log("TEST ground: %u points, %u triangles, %u pictures", (unsigned)made.points.size(), (unsigned)made.corners.size() / 3, (unsigned)made.parts.size());
    } else if (std::max(abs(x - cx), abs(z - cz)) > 2) {
      Clear(c);
      it = g_ground.erase(it);
      continue;
    }
    // something has torn it up: once more, with small triangles there. Until then the old one stays
    else if (!busy && c.points && !Memory_Tight()) {
      std::vector<LargeDent> dents;
      const unsigned now = Dents_Large(x * kCell, z * kCell, (x + 1) * kCell, (z + 1) * kCell, &dents);
      if (now && now != c.dents) {
        c.dents = now;
        auto from = std::make_shared<std::vector<GroundTriangle>>();
        if (Scene_CopyGround(x, z, *from)) {
          c.work = std::async(std::launch::async, [from, dents] { return Build(*from, dents); });
          busy = true;
        }
      }
    }
    any |= c.points != nullptr;
    ++it;
  }
  for (int r = 0; r <= 1 && !busy; r++)
    for (int x = cx - r; x <= cx + r && !busy; x++)
      for (int z = cz - r; z <= cz + r && !busy; z++) {
        GroundCell& c = g_ground[(unsigned)(x + 32768) << 16 | (unsigned)(z + 32768) & 0xFFFF];
        if (c.ready || Memory_Tight()) continue;
        c.ready = true;
        auto from = std::make_shared<std::vector<GroundTriangle>>();
        if (!Scene_CopyGround(x, z, *from)) continue;
        std::vector<LargeDent> dents;
        c.dents = Dents_Large(x * kCell, z * kCell, (x + 1) * kCell, (z + 1) * kCell, &dents);
        c.work = std::async(std::launch::async, [from, dents] { return Build(*from, dents); });
        busy = true;
      }
  return any;
}
// after Post_Cliff: the shader of the relief has its numbers
void Ground_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float strength) {
  if (!g_groundLayout) {
    const D3DVERTEXELEMENT9 layout[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 },
                                         { 0, 12, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0 },
                                         { 0, 20, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0 },
                                         D3DDECL_END() };
    if (FAILED(device->CreateVertexDeclaration(layout, &g_groundLayout))) return;
  }
  device->SetVertexDeclaration(g_groundLayout);
  device->SetVertexShader(vs);
  device->SetPixelShader(ps);
  device->SetVertexShaderConstantF(3, &eye.nearest, 1);
  device->SetVertexShaderConstantF(33, place.world[0], 8);
  float feet[24][4] = {}, light[2][4] = {}, speed[8] = {};
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  Scene_Feet(at, feet, speed);
  Scene_Items(at, feet + 8);
  device->SetVertexShaderConstantF(100, feet[0], 24);
  Scene_Light(light[0], light[1]);
  device->SetVertexShaderConstantF(124, light[0], 2);
  for (DWORD s : { 0, 1 }) {
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) device->SetSamplerState(s, a, D3DTADDRESS_WRAP);
    device->SetSamplerState(s, D3DSAMP_MINFILTER, s ? D3DTEXF_LINEAR : D3DTEXF_ANISOTROPIC);
    device->SetSamplerState(s, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
  }
  device->SetSamplerState(0, D3DSAMP_MAXANISOTROPY, 16);
  device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
  for (auto& cell : g_ground) {
    GroundCell& c = cell.second;
    if (!c.points || !c.corners) continue;
    device->SetStreamSource(0, c.points, 0, sizeof(GroundPoint));
    device->SetIndices(c.corners);
    for (const GroundPart& p : c.parts) {
      IDirect3DTexture9 *heights = nullptr, *picture = Post_TextureOf(p.picture, &heights);
      if (!picture || !heights) continue;
      device->SetTexture(0, picture);
      device->SetTexture(1, heights);
      Post_WallPicture(picture, false, 1);
      const float set[4] = { (p.kind == 0 ? 6.5f : p.kind == 1 ? 5.0f : 3.0f) * strength, 0, 0, 0 };
      device->SetVertexShaderConstantF(76, set, 1);
      device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, p.lowest, p.count, p.from, p.triangles);
    }
  }
}

}  // namespace ENGINE
