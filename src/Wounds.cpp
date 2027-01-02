// Wounds. A blow finds the nearest place of the skin as the enemy sees it, and the wound stays on that bone. The skin around it is pushed in
// while this one body is drawn: the mesh belongs to all of its kind. What it looks like is up to the shader (PS_Body).
// Nothing of it is ever in a save

#include <Windows.h>
#include <Union/Hook.h>
#include <ZenGin/zGothicAPI.h>
#include "Visuals.h"
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include "Scene.h"
#include "Shapes.h"
#include "Marks.h"
#include "Traces.h"
#include "Impact.h"

namespace ENGINE {

enum { SLASH, PIERCE, BLUNT, BURN, FROST, CLAW, SHOCK, STUMP };
static const char* const kNames[] = { "slash", "pierce", "blunt", "burn", "frost", "claw", "shock", "stump" };
static const size_t kMost = 8;

struct V3 {
  float x, y, z;
};
struct Dent {
  zCMeshSoftSkin* skin;
  int offset;
  float by[3];
};
// A crystal of ice stands between two corners of the skin and goes with them. by: how far the dent below it is pushed in
struct Root {
  int bone;
  float weight;
  V3 at, by;
};
struct Crystal {
  std::vector<Root> roots;
  int bone;
  V3 way, slit;
  float length, thick, seed;
  ULONGLONG born;
  bool shaft = false;
};
struct Wound {
  int kind;
  zCModelNodeInst* bone;
  // in the space of the bone: place, out of the skin, along the cut
  float at[3], out[3], along[3];
  float size, seed;
  // 0 = a scratch, 1 = the body is open. Blows at the same place add up
  float heavy = 0;
  // how deep it may go: the body is not thicker there
  float cap = 0;
  // what healing has left of it, and where that is going
  float left = 1, goal = 1;
  ULONGLONG born;
  std::vector<Dent> dents;
  std::vector<Crystal> crystals;
};
// a limb that is gone: its corners all sit at the joint
struct CutCorner {
  zCMeshSoftSkin* skin;
  int offset, count;
};
// hollow: the middle of the opening, seen from the bone
struct Loose {
  zCMeshSoftSkin* skin;
  int offset;
  V3 at;
};
struct Cut {
  std::vector<std::pair<zCModelNodeInst*, zMAT4>> stiff, neck;
  std::vector<PieceCorner> lid;
  const void* lidName = nullptr;
  std::vector<Loose> loose;
  zCModelNodeInst* node;
  std::vector<CutCorner> corners;
  V3 hollow{};
  zCModelNodeInst* stays = nullptr;
  int key = 0, order = 0;
};  // stays: the bone before it. key, order: the picture of the lid
struct Body {
  std::vector<Wound> wounds;
  std::vector<Cut> cuts;
  int instance = 0, life = -1;
  bool dry = false;
  float person = 0;
  ULONGLONG seen = 0, died = 0;
  zCModel* model = nullptr;
};
static std::unordered_map<oCNpc*, Body> g_bodies;
static unsigned g_woundWorld = 0;

static V3 operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
static V3 operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static V3 operator*(V3 a, float f) { return { a.x * f, a.y * f, a.z * f }; }
static float Dot3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 Cross3(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static V3 Unit(V3 a) {
  const float l = sqrtf(Dot3(a, a));
  return l > 1e-5f ? a * (1 / l) : V3{ 0, 1, 0 };
}
static float Chance() {
  static unsigned n = GetTickCount();
  n = n * 1664525u + 1013904223u;
  return (n >> 8) / 16777216.0f;
}

// bone to world
struct Bone {
  float m[3][4];
};
static V3 Go(const Bone& b, V3 p) {
  return { b.m[0][0] * p.x + b.m[0][1] * p.y + b.m[0][2] * p.z + b.m[0][3], b.m[1][0] * p.x + b.m[1][1] * p.y + b.m[1][2] * p.z + b.m[1][3],
           b.m[2][0] * p.x + b.m[2][1] * p.y + b.m[2][2] * p.z + b.m[2][3] };
}
static V3 Turn(const Bone& b, V3 p) {
  return { b.m[0][0] * p.x + b.m[0][1] * p.y + b.m[0][2] * p.z, b.m[1][0] * p.x + b.m[1][1] * p.y + b.m[1][2] * p.z,
           b.m[2][0] * p.x + b.m[2][1] * p.y + b.m[2][2] * p.z };
}
// back: bones are turned and perhaps larger, but never bent
static V3 Back(const Bone& b, V3 w) {
  V3 r;
  float* const o[3] = { &r.x, &r.y, &r.z };
  for (int c = 0; c < 3; c++) {
    const float l = std::max(b.m[0][c] * b.m[0][c] + b.m[1][c] * b.m[1][c] + b.m[2][c] * b.m[2][c], 1e-6f);
    *o[c] = (b.m[0][c] * w.x + b.m[1][c] * w.y + b.m[2][c] * w.z) / l;
  }
  return r;
}
// bones that are shrunk while GD3D11 draws, and what they really are, see Wounds_Fold
static std::vector<std::pair<zCModelNodeInst*, zMAT4>> g_folded;
static const zMAT4& TrafoOf(const zCModelNodeInst* n) {
  for (const auto& f : g_folded)
    if (f.first == n) return f.second;
  return n->trafo;
}
// whoever strikes is drawn where he stood when the blade met the other one, see SlipOf. While the world is drawn the game knows that place itself
static bool g_moved = false;
void Wounds_Moved(bool on) { g_moved = on; }
static V3 SlipOf(const zCVob* vob);
static float TurnOf(const zCVob* vob);
static Bone BoneOf(zCVob* vob, zCModel* model, zCModelNodeInst* node) {
  zMAT4 inner = g_folded.empty() ? model->GetTrafoNodeToModel(node) : TrafoOf(node);
  if (!g_folded.empty())
    for (const zCModelNodeInst* up = node->parentNode; up; up = up->parentNode) {
      const zMAT4 a = TrafoOf(up), b = inner;
      for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) inner[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + (c == 3 ? a[r][3] : 0);
    }
  const zMAT4& outer = vob->trafoObjToWorld;
  const zVEC3 large = model->modelScaleOn ? model->modelScale : zVEC3(1, 1, 1);
  Bone b;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) b.m[r][c] = outer[r][0] * inner[0][c] * large[0] + outer[r][1] * inner[1][c] * large[1] + outer[r][2] * inner[2][c] * large[2];
    b.m[r][3] += outer[r][3];
  }
  if (!g_moved)
    if (const float turn = TurnOf(vob); turn != 0) {
      const float c = cosf(turn), s = sinf(turn);
      for (int k = 0; k < 4; k++) {
        const float ox = k == 3 ? outer[0][3] : 0, oz = k == 3 ? outer[2][3] : 0, x = b.m[0][k] - ox, z = b.m[2][k] - oz;
        b.m[0][k] = x * c + z * s + ox;
        b.m[2][k] = z * c - x * s + oz;
      }
    }
  if (!g_moved) {
    const V3 s = SlipOf(vob);
    b.m[0][3] += s.x;
    b.m[1][3] += s.y;
    b.m[2][3] += s.z;
  }
  return b;
}

// a corner of the skin as it is now. first: where its weights begin, count: how many
struct Skin {
  V3 at, out;
  int bone;
  zCMeshSoftSkin* mesh;
  int first, count;
};
struct Probe {
  oCNpc *npc = nullptr, *by = nullptr;
  int left = 0;
  V3 at{}, a{}, b{}, root{}, hand{};
  std::vector<V3> skin;
};
static Probe g_probe;
static bool Holds(oCNpc* by);
static void ProbeTake(oCNpc* npc, oCNpc* by, V3 off);
static void SkinOf(oCNpc* npc, zCModel* model, std::vector<Skin>& all, std::vector<Bone>& bones) {
  const int nodes = model->nodeList.GetNum();
  bones.resize(nodes);
  for (int i = 0; i < nodes; i++) bones[i] = BoneOf(npc, model, model->nodeList[i]);
  auto normals = [&](zCProgMeshProto* mesh, size_t first) {
    const int points = mesh->posList.GetNum();
    for (int s = 0; s < mesh->numSubMeshes; s++) {
      auto& sub = mesh->subMeshList[s];
      for (int t = 0; t < sub.triList.GetNum(); t++) {
        size_t k[3];
        bool good = true;
        for (int c = 0; c < 3; c++) {
          const int w = sub.triList[t].wedge[c];
          const int p = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : points;
          good &= p < points;
          k[c] = first + p;
        }
        if (!good) continue;
        const V3 n = Cross3(all[k[1]].at - all[k[0]].at, all[k[2]].at - all[k[0]].at);
        for (size_t i : k) all[i].out = all[i].out + n;
      }
    }
  };
  for (int s = 0; s < model->meshSoftSkinList.GetNum(); s++) {
    zCMeshSoftSkin* mesh = model->meshSoftSkinList[s];
    if (!mesh || !mesh->vertWeightStream) continue;
    const size_t first = all.size();
    const unsigned char* at = mesh->vertWeightStream;
    for (int v = 0; v < mesh->posList.GetNum(); v++) {
      int count;
      memcpy(&count, at, 4);
      at += 4;
      if (count < 0 || count > 32) {
        all.resize(first);
        break;
      }
      Skin k{ {}, {}, -1, mesh, (int)(at - mesh->vertWeightStream), count };
      float most = -1;
      for (int i = 0; i < count; i++, at += 17) {
        float w;
        V3 p;
        memcpy(&w, at, 4);
        memcpy(&p, at + 4, 12);
        const int bone = at[16];
        if (bone >= nodes) continue;
        k.at = k.at + Go(bones[bone], p) * w;
        if (w > most) {
          most = w;
          k.bone = bone;
        }
      }
      all.push_back(k);
    }
    if (all.size() > first) normals(mesh, first);
  }
  // heads, and those who are made of stiff parts
  for (int i = 0; i < nodes; i++) {
    auto* mesh = model->nodeList[i]->nodeVisual ? zDYNAMIC_CAST<zCProgMeshProto>(model->nodeList[i]->nodeVisual) : nullptr;
    const char* name = model->nodeList[i]->protoNode ? model->nodeList[i]->protoNode->nodeName.ToChar() : nullptr;
    // what is held in a hand is not hurt
    if (!mesh || (name && strstr(name, "ZS_"))) continue;
    const size_t first = all.size();
    for (int v = 0; v < mesh->posList.GetNum(); v++)
      all.push_back({ Go(bones[i], { mesh->posList[v][0], mesh->posList[v][1], mesh->posList[v][2] }), {}, i, nullptr, 0, 0 });
    normals(mesh, first);
  }
  const zTBBox3D& b = npc->bbox3D;
  const V3 mid{ (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 };
  for (Skin& s : all) {
    s.out = Unit(s.out);
    if (Dot3(s.out, s.at - mid) < 0) s.out = s.out * -1;
  }
}

static bool IsTest() {
  static const bool t = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
  return t;
}

// what is it made of, by the name of its model
static int StuffOf(oCNpc* npc) {
  zCModel* const model = npc->GetModel();
  const zSTRING name = model ? model->GetVisualName() : zSTRING("");
  const char* const n = name.ToChar();
  if (!n) return STUFF_FLESH;
  if (strstr(n, "SKE") || strstr(n, "GHOST") || strstr(n, "GEIST")) return STUFF_BONE;
  if (strstr(n, "GOLEM") || strstr(n, "GOL_")) return strstr(n, "FIRE") ? STUFF_FIRE : strstr(n, "ICE") ? STUFF_ICE : STUFF_STONE;
  return STUFF_FLESH;
}
// from: where the blow comes from. heavy: 0 = a scratch, 1 = deadly. high: height on the body, 0 to 1, below 0 = by chance
// what strikes: a blade from the hand to its tip, a mouth or a claw. move: where to
struct Touch {
  V3 a{}, b{}, move{};
};
static V3 OnLine(const Touch& t, V3 p) {
  const V3 l = t.b - t.a;
  return t.a + l * std::clamp(Dot3(p - t.a, l) / std::max(Dot3(l, l), 0.01f), 0.0f, 1.0f);
}
static bool Bowed(const oCNpc* npc);
static bool BladeOf(oCNpc* npc, V3 toward, Touch& t) {
  zCModel* model = npc->GetModel();
  if (!model) return false;
  static zSTRING hand("ZS_RIGHTHAND");
  oCItem* weapon = npc->GetWeapon();
  zCModelNodeInst* node = model->SearchNode(hand);
  if (weapon && node && weapon->visual) {
    const Bone b = BoneOf(npc, model, node);
    const zTBBox3D box = weapon->visual->GetBBox3D();
    // the blade is the longest way out of the hand
    int axis = 0;
    float most = 0;
    V3 tip{ (box.mins[0] + box.maxs[0]) / 2, (box.mins[1] + box.maxs[1]) / 2, (box.mins[2] + box.maxs[2]) / 2 };
    for (int i = 0; i < 3; i++)
      for (float e : { box.mins[i], box.maxs[i] })
        if (fabsf(e) > fabsf(most)) {
          most = e;
          axis = i;
        }
    (&tip.x)[axis] = most;
    t.a = Go(b, tip * 0.2f);
    t.b = Go(b, tip);
    return true;
  }
  // bare hands, paws and mouths: whatever is closest
  float best = 1e12f;
  for (int i = 0; i < model->nodeList.GetNum(); i++) {
    zCModelNodeInst* n = model->nodeList[i];
    const char* name = n && n->protoNode ? n->protoNode->nodeName.ToChar() : nullptr;
    if (!name || !(strstr(name, "HEAD") || strstr(name, "HAND") || strstr(name, "JAW") || strstr(name, "MOUTH"))) continue;
    const Bone b = BoneOf(npc, model, n);
    const V3 at{ b.m[0][3], b.m[1][3], b.m[2][3] }, d = toward - at;
    if (Dot3(d, d) < best) {
      best = Dot3(d, d);
      t.a = at;
      t.b = at + Unit(d) * 25;
    }
  }
  return best < 1e12f;
}
// how many pixels wide a blade is in the picture
static float WideOf(oCNpc* npc) {
  zCModel* const model = npc->GetModel();
  oCItem* const weapon = npc->GetWeapon();
  static zSTRING hand("ZS_RIGHTHAND");
  zCModelNodeInst* const node = model ? model->SearchNode(hand) : nullptr;
  if (!node || !weapon || !weapon->visual) return 99;
  const Bone b = BoneOf(npc, model, node);
  const zTBBox3D box = weapon->visual->GetBBox3D();
  int order[3] = { 0, 1, 2 };
  auto size = [&](int i) { return box.maxs[i] - box.mins[i]; };
  std::sort(order, order + 3, [&](int x, int y) { return size(x) < size(y); });
  auto way = [&](int i) { return Unit(V3{ b.m[0][i], b.m[1][i], b.m[2][i] }); };
  const float* e = Impact_Eye();
  const V3 look = Go(b, V3{ (box.mins[0] + box.maxs[0]) / 2, (box.mins[1] + box.maxs[1]) / 2, (box.mins[2] + box.maxs[2]) / 2 }) - V3{ e[0], e[1], e[2] },
           v = Unit(look);
  // the guard is wider than the blade, so only a part of the box is steel. Its thickness is about half a centimeter
  const float wide = std::min(size(order[1]) * 0.25f, 3.5f) * fabsf(Dot3(way(order[0]), v)) + 0.3f * fabsf(Dot3(way(order[1]), v));
  return wide / std::max(sqrtf(Dot3(look, look)), 30.0f) * 0.9f * (float)zrenderer->vid_ydim;
}
// where the blades were a moment ago: that says which way they go
// one picture of a swing: where the blade was, and how all bones stood
struct Past {
  V3 hand, tip, v;
  double at;
  zMAT4 root;
  std::vector<std::pair<zCModelNodeInst*, zMAT4>> pose;
};
struct Swing {
  std::vector<Past> past;
  V3 tip, before, hand;
  ULONGLONG time;
  V3 v{};
  double then = 0, met = 0, mown = 0, dripped = 0;
  float bloody = 0;
  double cut = 0;
  bool cast = true;
  float peak = 0;
  int trails = 0;
  struct {
    V3 at, v;
  } trail[8];
};
static std::unordered_map<oCNpc*, Swing> g_swings;
struct Fallen {
  double since;
  int done;
};
static std::unordered_map<oCNpc*, Fallen> g_fallen;
static void Bleed(V3 at, V3 out, V3 move, float share, int count);
static void DripFrom(V3 at, float size);
static void CastOff(const Swing& s);
// the dead lie down with some dust, and their blood runs out below them
static void LiesOff(oCNpc* npc, V3& off, bool& moved);
static void WhoFalls(oCNpc* npc) {
  if (npc->GetAttribute(0) > 0) {
    if (!g_fallen.empty()) g_fallen.erase(npc);
    return;
  }
  const double now = Marks_Time();
  if (g_fallen.size() > 100) g_fallen.clear();
  const auto it = g_fallen.find(npc);
  // whoever was dead already when we came makes no dust any more
  const auto known = g_bodies.find(npc);
  if (it == g_fallen.end()) {
    g_fallen[npc] = { now, known != g_bodies.end() && GetTickCount64() - known->second.died < 3000 ? 0 : 2 };
    return;
  }
  Fallen& f = it->second;
  const zTBBox3D& b = npc->bbox3D;
  const float mid[3] = { (b.mins[0] + b.maxs[0]) / 2, b.mins[1] + 30, (b.mins[2] + b.maxs[2]) / 2 },
              wide = std::min((b.maxs[0] - b.mins[0] + b.maxs[2] - b.mins[2]) * 0.25f, 150.0f);
  if (f.done == 0 && now - f.since > 0.85) {
    f.done = 1;
    {
      const zVEC3 up = npc->GetUpVectorWorld(), ahead = npc->GetAtVectorWorld();
      const float l = std::max(sqrtf(ahead[0] * ahead[0] + ahead[2] * ahead[2]), 0.01f);
      (void)up;
      Impact_Fall(mid, wide, ahead[0] / l, ahead[2] / l);
    }
  }
  if (f.done == 1 && now - f.since > 1.9) {
    f.done = 2;
    if (g_set.marks <= 0 || known == g_bodies.end() || known->second.dry) return;
    float open = 0;
    V3 at{ mid[0], mid[1], mid[2] };
    for (const Wound& w : known->second.wounds)
      if (w.kind == SLASH || w.kind == PIERCE || w.kind == CLAW || w.kind == STUMP) { open += 0.35f + w.heavy; }
    if (open <= 0) return;
    // below the largest wound that is not far from the middle
    float best = 0;
    if (zCModel* model = npc->GetModel())
      if (model == known->second.model)
        for (const Wound& w : known->second.wounds)
          if ((w.kind == SLASH || w.kind == PIERCE || w.kind == CLAW || w.kind == STUMP) && (w.kind == STUMP ? 3 : w.heavy + 0.1f) > best) {
            best = w.kind == STUMP ? 3 : w.heavy + 0.1f;
            at = Go(BoneOf(npc, model, w.bone), { w.at[0], w.at[1], w.at[2] });
          }
    SceneHit h;
    const float own = best >= 3 ? 1.0f : 0.6f, from[3] = { at.x * own + mid[0] * (1 - own), at.y + 40, at.z * own + mid[2] * (1 - own) },
                down[3] = { 0, -260, 0 };
    if (!Scene_Trace(from, down, h, true) || h.land == LAND_WATER || h.n[1] < 0.75f) return;
    const V3 n{ h.n[0], h.n[1], h.n[2] }, along = Unit(Cross3(n, { 1, 0.1f, 0.2f }));
    float seen_[3];
    if (Marks_Near(MARK_POOL, h.at, 45, seen_, false)) return;
    // downhill it runs a little farther
    const float size = std::clamp(wide * 0.62f, 16.0f, 78.0f) * std::min(0.55f + open * 0.30f, 1.15f);
    Marks_Add(
        { MARK_POOL, { h.at[0], h.at[1], h.at[2] }, { n.x, n.y, n.z }, { along.x, along.y, along.z }, size, size * 1.12f, h.grassy ? 16.0f : 9.0f, 1, 320 });
    if (IsTest()) Log("TEST pool below %s: %.0f cm, grass %d", npc->GetName(0).ToChar(), size, h.grassy);
  }
  // for tests: how high he lies over the ground when all is over
  if (IsTest() && f.done == 2 && now - f.since > 2.2 && npc->GetModel()) {
    f.done = 3;
    std::vector<Skin> skin;
    std::vector<Bone> bones;
    SkinOf(npc, npc->GetModel(), skin, bones);
    V3 off{};
    bool moved = false;
    LiesOff(npc, off, moved);
    float low = 1e9f, sum = 0;
    int count = 0;
    for (size_t i = 0; i < skin.size(); i += 7)
      if (skin[i].mesh) {
        const V3 s = skin[i].at + off;
        SceneHit h;
        const float from[3] = { s.x, s.y + 60, s.z }, down[3] = { 0, -400, 0 };
        if (!Scene_Trace(from, down, h, true)) continue;
        const float over = s.y - h.at[1];
        low = std::min(low, over);
        sum += over;
        count++;
      }
    Log("TEST lies: %s, lowest skin %.0f cm over the ground, on average %.0f, moved %d by %.0f %.0f %.0f", npc->GetName(0).ToChar(), low,
        sum / std::max(count, 1), moved, off.x, off.y, off.z);
  }
}
void Wounds_Track(zCVob* vob) {
  oCNpc* npc = (oCNpc*)vob;
  if (!npc->homeWorld) return;
  WhoFalls(npc);
  if (!g_set.shader || !npc->GetWeapon()) return;
  Touch t;
  if (!BladeOf(npc, {}, t)) return;
  if (g_swings.size() > 64) g_swings.clear();
  Swing& s = g_swings[npc];
  const double now = Marks_Time();
  const float dt = (float)(now - s.then);
  // GD3D11 and the shadows ask more than once in a picture
  if (dt < 0.0005f) return;
  s.before = s.tip;
  s.tip = t.b;
  s.hand = t.a;
  s.time = GetTickCount64();
  s.then = now;
  if (g_set.wounds <= 0 && g_set.impact <= 0 && g_set.marks <= 0) return;
  const V3 way = s.tip - s.before, blade = t.b - t.a;
  const float fast = dt < 0.12f ? sqrtf(Dot3(way, way)) / dt : 0;
  s.v = dt < 0.12f ? s.v * 0.35f + way * (0.65f / dt) : V3{};
  const int mode = npc->GetWeaponMode();
  // after a cut the blade throws what is on it along its way: a line of spots on the ground, on grass, on a wall
  if (s.bloody > 0.15f && !s.cast && now - s.cut < 0.7) {
    s.peak = std::max(s.peak, fast);
    s.trail[s.trails++ % 8] = { s.tip, way * (1 / std::max(dt, 0.004f)) };
    if (now - s.cut > 0.05 && s.peak > 500 && fast < s.peak * 0.60f) {
      s.cast = true;
      if (g_set.marks > 0) CastOff(s);
    }
  }
  if ((mode == 3 || mode == 4) && npc->GetAttribute(0) > 0) {
    if (!Bowed(npc)) {
      zCModel* const model = npc->GetModel();
      Past p{ t.a, t.b, s.v, now, npc->trafoObjToWorld };
      p.pose.reserve(model->nodeList.GetNum());
      for (int i = 0; i < model->nodeList.GetNum(); i++)
        if (model->nodeList[i]) p.pose.push_back({ model->nodeList[i], model->nodeList[i]->trafo });
      s.past.push_back(std::move(p));
      if (s.past.size() > 10) s.past.erase(s.past.begin());
    }
    // with nothing but a step or a turn the tip is slower
    if (fast > 480) {
      const V3 move = Unit(way);
      if (now - s.met > 0.30) {
        // from the hand to the tip: what is in between?
        SceneHit h;
        if (Scene_Trace(&t.a.x, &blade.x, h, false, true)) {
          s.met = now;
          Impact_Clash(h, &move.x, h.land == LAND_NONE, npc == oCNpc::player);
        }
      }
      if (now - s.mown > 0.035 && move.y > -0.95f) {
        SceneHit g;
        const float down[3] = { 0, -110, 0 };
        s.mown = now;
        if (Scene_Trace(&t.b.x, down, g) && g.grassy) Impact_Mow(g, &t.b.x, &move.x);
      }
    }
  }
  // what the blade has cut stays on it for a while, and drips
  if (s.bloody > 0 && g_set.marks > 0) {
    s.bloody -= dt < 0.12f ? dt * (0.016f + 0.05f * Impact_Rain()) : 0;
    const float l = sqrtf(Dot3(blade, blade));
    if (s.bloody > 0.02f && l > 20) {
      const V3 a = blade * (1 / l), n = Unit(Cross3(a, fabsf(a.y) > 0.8f ? V3{ 1, 0, 0 } : V3{ 0, 1, 0 })), mid = t.a + blade * 0.5f;
      // as long as the blade is in somebody only what is close to it: the skin around it must not be painted
      const float round_ = Holds(npc) ? 2.6f : 7;
      Marks_Now({ MARK_SMEAR, { mid.x, mid.y, mid.z }, { n.x, n.y, n.z }, { a.x, a.y, a.z }, round_, l * 0.5f, round_, std::min(s.bloody, 1.0f), 1000 });
      if (now - s.cut < 7 && now > s.dripped) {
        s.dripped = now + 0.12 + 0.5 * Chance() + (now - s.cut) * 0.10;
        DripFrom(t.b, 0.45f + 0.5f * Chance());
      }
    }
  }
  static const bool told = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_WOUND", v, sizeof(v)) > 0 && atoi(v) == 22;
  }();
  if (told && npc != oCNpc::player) {
    const zVEC3 p = npc->GetPositionWorld(), r = npc->GetRightVectorWorld(), f = npc->GetAtVectorWorld();
    const V3 d = t.b - V3{ p[0], p[1], p[2] };
    char anis[120] = {};
    zCModel* m = npc->GetModel();
    for (int i = 0; i < m->numActiveAnis && i < 6; i++)
      if (m->aniChannels[i] && m->aniChannels[i]->protoAni)
        sprintf_s(anis + strlen(anis), sizeof(anis) - strlen(anis), " %.30s@%.1f", m->aniChannels[i]->protoAni->aniName.ToChar(), m->aniChannels[i]->actFrame);
    if (strstr(anis, "ATTACK"))
      Log("TEST tip: right %.0f up %.0f ahead %.0f,%s", d.x * r[0] + d.y * r[1] + d.z * r[2], d.y, d.x * f[0] + d.y * f[1] + d.z * f[2], anis);
  }
}

// ---------------------------------------------------------------- blood that flies and stays on the ground
// where the one who struck last stood, only while that blow is worked out
static V3 g_bleedFrom{};
static bool g_bleedKnown = false;
struct Drop3 {
  V3 at, v;
  float size;
  V3 on, n;
  bool lies;
  ULONGLONG born;
  bool main = false, grassy = false;
  float far_ = 0;
};
static std::vector<Drop3> g_drops;
static bool Trace(V3 from, V3 way, V3& at, V3& n) {
  zCWorld* world = ogame ? ogame->GetGameWorld() : nullptr;
  if (!world || !world->TraceRayNearestHit(zVEC3(from.x, from.y, from.z), zVEC3(way.x, way.y, way.z), (zCVob*)nullptr,
                                           zTRACERAY_VOB_IGNORE | zTRACERAY_STAT_POLY | zTRACERAY_POLY_NORMAL | zTRACERAY_POLY_IGNORE_TRANSP))
    return false;
  const auto& r = world->traceRayReport;
  at = { r.foundIntersection[0], r.foundIntersection[1], r.foundIntersection[2] };
  n = Unit({ r.foundPolyNormal[0], r.foundPolyNormal[1], r.foundPolyNormal[2] });
  if (Dot3(n, way) > 0) n = n * -1;
  return true;
}
// Blood leaves a wound in some streams. Where each of them comes down is worked out at once, along its curve: on the ground, on a wall, on a rock.
// Its drops fly close to each other and land there
static void Bleed(V3 at, V3 out, V3 move, float share, int count) {
  const ULONGLONG now = GetTickCount64();
  const int streams = g_set.marks > 0 ? 6 + (int)(10 * std::min(share * 1.6f, 1.0f)) : 1;
  // most of it goes away from the one who struck
  V3 onward{};
  if (g_bleedKnown) {
    onward = V3{ at.x - g_bleedFrom.x, 0, at.z - g_bleedFrom.z };
    const float l = sqrtf(Dot3(onward, onward));
    onward = l > 1 ? onward * (1 / l) : V3{};
  }
  for (int s = 0; s < streams; s++) {
    const V3 any{ Chance() * 2 - 1, Chance() * 1.6f - 0.4f, Chance() * 2 - 1 };
    // the first ones only fall down, the last ones go far
    const float far_ = streams > 1 ? 0.35f + 1.05f * (s + Chance()) / streams : 1, fast = (90 + 250 * Chance()) * (0.55f + 0.75f * share) * far_;
    V3 v = (out * 0.6f + move * 0.9f + any * 0.60f) * fast;
    if (const float back_ = Dot3(v, onward); back_ < 0 && s % 4) v = v - onward * (back_ * 1.8f);
    V3 on{}, n{};
    bool grassy = false, there = false;
    if (streams > 1) {
      V3 p = at, w = v;
      for (int k = 0; k < 7 && !there; k++) {
        const float t = 0.07f + 0.05f * k;
        const V3 way{ w.x * t, w.y * t - 490 * t * t, w.z * t };
        SceneHit h;
        if (Scene_Trace(&p.x, &way.x, h, true)) {
          if (h.land == LAND_WATER) {
            Waves_Splash(h.at[0], h.at[2], h.at[1], 0.35f);
            break;
          }
          on = { h.at[0], h.at[1], h.at[2] };
          n = { h.n[0], h.n[1], h.n[2] };
          grassy = h.grassy;
          there = true;
        }
        p = p + way;
        w.y -= 980 * t;
      }
      if (!there) continue;
    } else if (!Trace(at + V3{ 0, 20, 0 }, { 0, -900, 0 }, on, n) || n.y < 0.3f) return;
    const int drops = std::max(count / streams, 1);
    for (int i = 0; i < drops; i++) {
      const V3 off{ Chance() * 2 - 1, Chance() * 1.6f - 0.4f, Chance() * 2 - 1 };
      const V3 own = streams > 1 ? v * (0.90f + 0.16f * Chance()) + off * (i ? 16.0f + 0.06f * fast : 0)
                                 : (out * 0.7f + move * 0.7f + off * 0.65f) * ((70 + 230 * Chance()) * (0.55f + 0.75f * share));
      Drop3 d{ at, own, (0.35f + 1.0f * Chance() * Chance()) * (0.7f + 0.6f * share), on, n, false, now };
      d.main = i == 0;
      d.grassy = grassy;
      if (d.main && streams > 1) {
        const float c = Chance();
        d.size = (0.12f + 1.55f * c * c * c) * (0.8f + 0.7f * share);
        d.far_ = sqrtf(Dot3(on - at, on - at) - (on.y - at.y) * (on.y - at.y));
      }
      g_drops.push_back(d);
    }
  }
  if (g_drops.size() > 700) g_drops.erase(g_drops.begin(), g_drops.begin() + (g_drops.size() - 700));
}
// a drop has landed: what it paints
static void Splat(const Drop3& d) {
  const float fast = sqrtf(Dot3(d.v, d.v)), into = std::max(-Dot3(d.v, d.n), 1.0f);
  V3 along = d.v - d.n * Dot3(d.v, d.n);
  const float slide = sqrtf(Dot3(along, along));
  along = slide > 3 ? Unit(along) : Unit(Cross3(d.n, { Chance() + 0.05f, 0.1f, Chance() }));
  // The flatter it comes in, the longer the spot: its width is to its length as the sine of the angle
  const float size = (d.main ? 5.0f + 13.0f * d.size : 2.2f + 3.4f * d.size) * (0.8f + 0.5f * Chance()),
              longer = std::max(std::clamp(fast / into, 1.0f, 3.2f), d.far_ > 60 ? std::min(2 + (d.far_ - 60) / 90, 3.0f) : 1.0f);
  Mark m{ MARK_SPLAT,    { d.at.x, d.at.y, d.at.z }, { d.n.x, d.n.y, d.n.z }, { along.x, along.y, along.z }, size,
          size * longer, d.grassy ? 40.0f : 8.0f,    d.main ? 1.0f : 0.85f,   d.main ? 260.0f : 170.0f };
  // on a wall it runs down
  if (d.main && fabsf(d.n.y) < 0.55f) {
    const V3 down = Unit(V3{ 0, -1, 0 } + d.n * d.n.y);
    m.kind = MARK_RUN;
    m.along[0] = down.x;
    m.along[1] = down.y;
    m.along[2] = down.z;
    m.wide = size * 1.15f;
    m.long_ = size * (2.2f + 2.4f * Chance());
    const V3 mid = d.at + down * (m.long_ * 0.62f);
    m.at[0] = mid.x;
    m.at[1] = mid.y;
    m.at[2] = mid.z;
    m.high = 8;
  }
  Marks_Add(m);
}
static void DripFrom(V3 at, float size) {
  SceneHit h;
  const float down[3] = { 0, -400, 0 };
  if (!Scene_Trace(&at.x, down, h, true) || h.land == LAND_WATER) return;
  Drop3 d{ at, { 0, -20, 0 }, size, { h.at[0], h.at[1], h.at[2] }, { h.n[0], h.n[1], h.n[2] }, false, GetTickCount64() };
  d.grassy = h.grassy;
  g_drops.push_back(d);
}
static void CastOff(const Swing& s) {
  const int known = std::min(s.trails, 8);
  int landed = 0;
  for (int i = 0; i < 10 && known > 1; i++) {
    const float f = (i + 0.6f * Chance()) / 10 * (known - 1);
    const int k = (int)f, one = (s.trails - known + k) % 8, two = (s.trails - known + std::min(k + 1, known - 1)) % 8;
    const V3 at = s.trail[one].at + (s.trail[two].at - s.trail[one].at) * (f - k), v = s.trail[one].v * (0.30f + 0.12f * Chance()) + V3{ 0, 30, 0 };
    V3 p = at, w = v;
    for (int j = 0; j < 7; j++) {
      const float t = 0.07f + 0.05f * j;
      const V3 way{ w.x * t, w.y * t - 490 * t * t, w.z * t };
      SceneHit h;
      if (Scene_Trace(&p.x, &way.x, h, true)) {
        if (h.land == LAND_WATER) break;
        Drop3 d{ at, v, 0.35f + 0.55f * Chance() * s.bloody, { h.at[0], h.at[1], h.at[2] }, { h.n[0], h.n[1], h.n[2] }, false, GetTickCount64() };
        d.main = i % 3 != 2;
        d.grassy = h.grassy;
        g_drops.push_back(d);
        landed++;
        break;
      }
      p = p + way;
      w.y -= 980 * t;
    }
  }
  if (IsTest()) Log("TEST cast off: %d drops from %d places", landed, known);
}
// once in each picture. Drops first, then what lies: place, normal, size, age in seconds
const std::vector<BloodSpot>& Wounds_Blood() {
  static std::vector<BloodSpot> all;
  static ULONGLONG last = 0;
  if (g_woundWorld != Scene_Known()) g_drops.clear();
  const ULONGLONG now = GetTickCount64();
  const float dt = std::min((now - last) / 1000.0f, 0.05f);
  last = now;
  all.clear();
  for (size_t i = 0; i < g_drops.size();) {
    Drop3& d = g_drops[i];
    const float age = (now - d.born) / 1000.0f;
    if (age > 100) {
      g_drops.erase(g_drops.begin() + i);
      continue;
    }
    if (!d.lies) {
      d.v.y -= 980 * dt;
      d.at = d.at + d.v * dt;
      const float high = Dot3(d.at - d.on, d.n);
      if (high < 0) {
        d.at = d.at - d.n * high;
        if (g_set.marks > 0) {
          Splat(d);
          g_drops.erase(g_drops.begin() + i);
          continue;
        }
        d.lies = true;
        d.size *= 2.6f + 3.6f * Chance();
      } else if (age > 4) {
        g_drops.erase(g_drops.begin() + i);
        continue;
      }
    }
    all.push_back({ { d.at.x, d.at.y, d.at.z }, { d.n.x, d.n.y, d.n.z }, { d.v.x, d.v.y, d.v.z }, d.size, age, d.lies });
    i++;
  }
  return all;
}

// ---------------------------------------------------------------- limbs that are cut off
struct Lid {
  const void* name;
  std::vector<PieceCorner> now;
};
static std::vector<Lid> g_lids;
static float Nearest(V3 a, V3 b, V3 c, V3 d, V3& on, V3& off) {
  float best = 1e9f;
  for (int i = 0; i < 9; i++) {
    const V3 p = a + (b - a) * (i / 8.0f), l = d - c, q = c + l * std::clamp(Dot3(p - c, l) / std::max(Dot3(l, l), 0.01f), 0.0f, 1.0f), e = p - q;
    if (Dot3(e, e) < best) {
      best = Dot3(e, e);
      on = p;
      off = q;
    }
  }
  return sqrtf(best);
}
static float Between(V3 a, V3 b, V3 c, V3 d) {
  V3 p, q;
  return Nearest(a, b, c, d, p, q);
}
struct Piece {
  oCNpc* who = nullptr;
  V3 low{}, tip{};
  float round = 0;
  int told = 0;
  float far_ = 0;
  V3 own[2]{};
  bool body = false;
  V3 by{};
  bool struck = false;
  V3 home{};
  oCNpc* npc;
  int key, order;
  zCTexture* skin;
  std::vector<PieceCorner> corners, now;
  V3 at, v, axis;
  float spin, angle, thick;
  bool rests;
  ULONGLONG born;
};
static std::vector<Piece> g_pieces;
// pictures of parts of a body get a number, and are known as soon as that body is drawn
static int g_keys = 0;
static ULONGLONG g_pieceTime = 0;
static PieceCorner Corner(V3 at, float u, float v, V3 n, DWORD set) { return { { at.x, at.y, at.z }, u, v, { n.x, n.y, n.z }, set }; }
static bool Under(zCModelNodeInst* n, zCModelNodeInst* top) {
  for (int guard = 0; n && guard < 100; n = n->parentNode, guard++)
    if (n == top) return true;
  return false;
}
// the picture that a part of a body wears now: people have several skins, which are the frames of one picture
static zCTexture* SkinOf(zCModel* model, zCMaterial* material) {
  zCTexture* t = material ? material->texture : nullptr;
  if (!t || !model->meshLibList.GetNum() || !model->meshLibList[0]) return t;
  const zCModelTexAniState& s = model->meshLibList[0]->texAniState;
  for (int k = 0; k < s.numNodeTex && k < 4 && s.nodeTexList; k++)
    if (s.nodeTexList[k] == t) {
      zCTexture* a = t;
      for (int c = 0; c < 2; c++)
        for (int i = s.actAniFrames[c][k]; i > 0 && i < 100000 && a->nextAni[c]; i--) a = a->nextAni[c];
      return a;
    }
  return t;
}
static zCTexture* HeadSkin(zCModel* model, int part);
// the same by the number of the part. Right after a load a body may not have its pictures yet
static zCTexture* SkinAt(zCModel* model, int order) {
  int at = 0;
  if (model && order >= 1000) return HeadSkin(model, order - 1000);
  if (model)
    for (int i = 0; i < model->meshSoftSkinList.GetNum(); i++)
      if (zCMeshSoftSkin* m = model->meshSoftSkinList[i])
        for (int s = 0; s < m->numSubMeshes; s++)
          if (at++ == order) return SkinOf(model, m->subMeshList[s].material);
  return nullptr;
}
static V3 g_mouth{};
// the wound that the last blow made or tore open: its bone and its place there
struct Struck {
  zCModelNodeInst* bone = nullptr;
  V3 at{};
};
static Struck g_struck;
static bool g_severed = false;  // did the last blow take a limb? Its pieces are the last ones of the list
static oCNpc* g_whoCuts = nullptr;
static bool g_dies = false;  // is this the end, or will he only lie on the ground?
static void Bleed(V3 at, V3 out, V3 along, float share, int count);
static const char* NameOfNode(const zCModelNodeInst* n) {
  const char* const s = n && n->protoNode ? n->protoNode->nodeName.ToChar() : nullptr;
  return s ? s : "";
}
static bool Leg(const zCModelNodeInst* n) {
  for (const char* part : { "THIGH", "CALF", "FOOT" })
    if (strstr(NameOfNode(n), part)) return true;
  return false;
}
// it flies off. calm: below 1 for what is heavy
static void Throw(oCNpc* npc, std::vector<Piece>& made, V3 middle, V3 mouth, V3 move, float share, float calm) {
  const V3 away = Unit(middle - mouth);
  V3 v = (away * 0.7f + move * 0.9f + V3{ 0, 0.9f, 0 }) * (150 + 130 * share);
  // An animal that fights somebody looks at him, so its head would fly into his face. It goes the way of the blade, to the side
  if (g_whoCuts) {
    const zVEC3 me = g_whoCuts->GetPositionWorld();
    const V3 toward = Unit(V3{ me[0] - mouth.x, 0, me[2] - mouth.z }), aside = V3{ toward.z, 0, -toward.x };
    const float left = Dot3(move, aside) < 0 ? -1.0f : 1.0f;
    v = aside * (left * (280 + 70 * share)) + V3{ 0, 160, 0 };
  }
  v = v * calm;
  const V3 axis = Unit({ Chance() - 0.5f, Chance() - 0.5f, Chance() - 0.5f });
  const float spin = 4 + 7 * Chance();
  float thick = 1e9f;
  zTBBox3D box;
  for (int i = 0; i < 3; i++) {
    box.mins[i] = 1e9f;
    box.maxs[i] = -1e9f;
  }
  for (const Piece& p : made)
    for (const PieceCorner& c : p.corners)
      for (int i = 0; i < 3; i++) {
        box.mins[i] = std::min(box.mins[i], c.at[i]);
        box.maxs[i] = std::max(box.maxs[i], c.at[i]);
      }
  for (int i = 0; i < 3; i++) thick = std::min(thick, (box.maxs[i] - box.mins[i]) * 0.40f);
  const ULONGLONG now = GetTickCount64();
  float far_ = 0;
  for (const Piece& p : made)
    for (const PieceCorner& c : p.corners) far_ = std::max(far_, sqrtf(c.at[0] * c.at[0] + c.at[1] * c.at[1] + c.at[2] * c.at[2]));
  for (Piece& p : made) {
    p.far_ = far_;
    if (g_whoCuts) {
      const zVEC3 me = g_whoCuts->GetPositionWorld();
      p.by = { me[0], me[1], me[2] };
      p.struck = g_whoCuts != oCNpc::player;
    }
    p.key = ++g_keys % 60000 + 1;
    p.at = middle + away * 5;
    p.v = v;
    p.axis = axis;
    p.spin = spin;
    p.thick = std::max(thick, 2.0f);
    p.born = now;
    p.home = mouth;
    p.who = g_whoCuts;
    p.low = mouth - middle;
    p.tip = p.low;
    {
      float most = 0;
      std::vector<float> all;
      for (const PieceCorner& c : p.corners) {
        const V3 d = V3{ c.at[0], c.at[1], c.at[2] } - p.low;
        if (Dot3(d, d) > most) {
          most = Dot3(d, d);
          p.tip = p.low + d;
        }
      }
      const V3 l = p.tip - p.low;
      for (const PieceCorner& c : p.corners) {
        const V3 d = V3{ c.at[0], c.at[1], c.at[2] } - p.low, e = d - l * std::clamp(Dot3(d, l) / std::max(Dot3(l, l), 1.0f), 0.0f, 1.0f);
        all.push_back(sqrtf(Dot3(e, e)));
      }
      if (all.size() > 9) {
        std::nth_element(all.begin(), all.begin() + all.size() * 9 / 10, all.end());
        p.round = std::clamp(all[all.size() * 9 / 10], 4.0f, 22.0f);
      }
    }
    {
      const zVEC3 c = npc->GetPositionWorld(), f = npc->GetAtVectorWorld();
      p.own[0] = { c[0] + f[0] * 30, c[1], c[2] + f[2] * 30 };
      p.own[1] = { c[0] - f[0] * 45, c[1], c[2] - f[2] * 45 };
      p.body = !npc->IsHuman();
    }
    // for tests: ZVISUALS_STILL=1 leaves it in the air where it was, to compare its size with that of the body
    static const bool still = IsTest() && GetEnvironmentVariableA("ZVISUALS_STILL", nullptr, 0) > 0;
    if (still) {
      p.at = middle;
      p.rests = true;
    }
    g_pieces.push_back(std::move(p));
  }
  if (g_pieces.size() > 24) g_pieces.erase(g_pieces.begin(), g_pieces.begin() + (g_pieces.size() - 24));
}
static void Spill(bool dry, V3 mouth, V3 away, V3 move) {
  {  // out of the neck and down, not back below the belly
    const float in = Dot3(move, away);
    const V3 side_ = move - away * std::min(in, 0.0f);
    Bleed(mouth, away, Unit(side_ * 0.35f + away * 0.5f - V3{ 0, 0.6f, 0 }), 1, dry ? 0 : 70);
  }
  if (g_set.marks > 0 && !dry) {
    SceneHit h;
    const V3 from = mouth + away * 6;
    const float down[3] = { 0, -320, 0 };
    if (Scene_Trace(&from.x, down, h, true) && h.land != LAND_WATER && h.n[1] > 0.6f) {
      const V3 n{ h.n[0], h.n[1], h.n[2] }, along = Unit(Cross3(n, { 1, 0.1f, 0.2f }));
      Marks_Add({ MARK_POOL, { h.at[0], h.at[1], h.at[2] }, { n.x, n.y, n.z }, { along.x, along.y, along.z }, 50, 54, h.grassy ? 16.0f : 9.0f, 2, 320 });
    }
  }
}
// The scripts make some people fat and others thin: the game moves each corner of the skin along its normal while it draws, up to 2 cm. A part that was cut off is
// as thick as it was on the body
static std::vector<Skin> Fattened(zCModel* model, const std::vector<Skin>& skin) {
  std::vector<Skin> all = skin;
  const float fat = std::clamp(model->fatness, -4.0f, 8.0f);
  if (fabsf(fat) < 0.05f) return all;
  std::vector<V3> n(all.size());
  size_t first = 0;
  for (int s = 0; s < model->meshSoftSkinList.GetNum(); s++) {
    zCMeshSoftSkin* const mesh = model->meshSoftSkinList[s];
    if (!mesh || first >= all.size() || all[first].mesh != mesh) continue;
    const int points = mesh->posList.GetNum();
    V3 mid{};
    for (int v = 0; v < points && first + v < all.size(); v++) mid = mid + all[first + v].at * (1.0f / points);
    float way = 0;
    for (int m = 0; m < mesh->numSubMeshes; m++) {
      auto& sub = mesh->subMeshList[m];
      for (int t = 0; t < sub.triList.GetNum(); t++) {
        size_t k[3];
        bool good = true;
        for (int c = 0; c < 3; c++) {
          const int w = sub.triList[t].wedge[c], at = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : points;
          good &= at < points && first + at < all.size();
          k[c] = first + at;
        }
        if (!good) continue;
        const V3 out = Cross3(all[k[1]].at - all[k[0]].at, all[k[2]].at - all[k[0]].at);
        way += Dot3(out, all[k[0]].at - mid);  // six times the room inside: its sign tells which way the triangles look
        for (size_t i : k) n[i] = n[i] + out;
      }
    }
    for (int v = 0; v < points && first + v < all.size(); v++) all[first + v].at = all[first + v].at + Unit(n[first + v]) * (way < 0 ? -fat : fat);
    first += points;
  }
  return all;
}
static bool Sever(oCNpc* npc, Body& body, zCModel* model, const std::vector<Skin>& thin, const std::vector<Bone>& bones, int hitBone, V3 hitAt, V3 move,
                  float share) {
  const std::vector<Skin> skin = Fattened(model, thin);
  const bool person = npc->IsHuman();
  auto limb = [](zCModelNodeInst* n) {
    const char* name = n && n->protoNode ? n->protoNode->nodeName.ToChar() : nullptr;
    if (!name) return false;
    for (const char* part : { "HEAD", "ARM", "HAND", "THIGH", "CALF", "FOOT", "LEG", "TAIL", "WING", "TOE", "FINGER", "JAW" })
      if (strstr(name, part)) return true;
    return false;
  };
  int all = 0;
  for (const Skin& s : skin) all += s.mesh != nullptr;
  zCModelNodeInst* node = model->nodeList[hitBone];
  while (node && !limb(node)) node = node->parentNode;
  // into the trunk: the limb whose joint is closest to the blade
  if (!node) {
    float best = 1e12f;
    for (int i = 0; i < model->nodeList.GetNum(); i++) {
      zCModelNodeInst* n = model->nodeList[i];
      if (!limb(n) || limb(n->parentNode)) continue;
      const V3 d = V3{ bones[i].m[0][3], bones[i].m[1][3], bones[i].m[2][3] } - hitAt;
      // rather the head than a leg, if it is about as near
      const float far_ = Dot3(d, d) * (strstr(n->protoNode->nodeName.ToChar(), "HEAD") ? 0.22f : 1.0f);
      if (far_ < best) {
        best = far_;
        node = n;
      }
    }
  }
  std::vector<char> in;
  for (int guard = 0; node && guard < 12; guard++) {
    in.assign(skin.size(), 0);
    int count = 0;
    for (size_t i = 0; i < skin.size(); i++) {
      const Skin& s = skin[i];
      if (!s.mesh) continue;
      float w = 0;
      for (int k = 0; k < s.count; k++) {
        float one;
        memcpy(&one, s.mesh->vertWeightStream + s.first + k * 17, 4);
        const int b = s.mesh->vertWeightStream[s.first + k * 17 + 16];
        if (b < model->nodeList.GetNum() && Under(model->nodeList[b], node)) w += one;
      }
      in[i] = w > 0.5f;
      count += in[i];
    }
    // more than a third is no limb any more, and very few corners are only a claw
    if (count > all * 0.36f) return false;
    if (count >= std::max(8, all / 40)) break;
    node = limb(node->parentNode) ? node->parentNode : nullptr;
  }
  if (!node) return false;
  // A head may begin with the skull, and the plane would go through the jaw. The joints of the neck are tried as well, and the narrowest opening wins
  if (strstr(node->protoNode->nodeName.ToChar(), "HEAD")) {
    auto wide = [&](const std::vector<char>& r) {
      std::vector<V3> edge;
      V3 inner{}, mid{};
      int inners = 0;
      size_t from = 0;
      for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) {
        zCMeshSoftSkin* mesh = model->meshSoftSkinList[m];
        if (!mesh || from >= skin.size() || skin[from].mesh != mesh) continue;
        for (int s = 0; s < mesh->numSubMeshes; s++) {
          auto& sub = mesh->subMeshList[s];
          for (int t = 0; t < sub.triList.GetNum(); t++) {
            int inside = 0;
            bool good = true;
            size_t k[3];
            for (int c = 0; c < 3; c++) {
              const int w = sub.triList[t].wedge[c], at = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : 1 << 30;
              good &= at < mesh->posList.GetNum() && from + at < skin.size();
              if (good) {
                k[c] = from + at;
                inside += r[k[c]];
              }
            }
            if (good && inside && inside < 3)
              for (size_t i : k)
                if (r[i]) {
                  inner = inner + skin[i].at;
                  inners++;
                } else if (std::none_of(edge.begin(), edge.end(), [&](const V3& e) {
                             const V3 d = e - skin[i].at;
                             return Dot3(d, d) < 0.25f;
                           }))
                  edge.push_back(skin[i].at);
          }
        }
        from += mesh->posList.GetNum();
      }
      if (edge.size() < 4 || !inners) return 1e9f;
      for (const V3& e : edge) mid = mid + e * (1.0f / edge.size());
      const V3 f = Unit(inner * (1.0f / inners) - mid);
      float sum = 0, ahead = 0;
      for (const V3& e : edge) {
        const V3 d = e - mid;
        const float z = Dot3(d, f);
        ahead = std::max(ahead, z);
        sum += sqrtf(std::max(Dot3(d, d) - z * z, 0.0f));
      }
      // an edge that runs aslant would leave a part of the skull on the neck
      return sum / edge.size() + ahead * 0.6f;
    };
    float least = wide(in);
    if (IsTest()) Log("TEST neck: %s %.1f cm", node->protoNode->nodeName.ToChar(), least);
    for (zCModelNodeInst* p = node->parentNode; p && p->protoNode && strstr(p->protoNode->nodeName.ToChar(), "NECK"); p = p->parentNode) {
      std::vector<char> more(skin.size(), 0);
      int count = 0;
      for (size_t i = 0; i < skin.size(); i++)
        if (skin[i].mesh) {
          float w = 0;
          for (int k = 0; k < skin[i].count; k++) {
            float one;
            memcpy(&one, skin[i].mesh->vertWeightStream + skin[i].first + k * 17, 4);
            const int b = skin[i].mesh->vertWeightStream[skin[i].first + k * 17 + 16];
            if (b < model->nodeList.GetNum() && Under(model->nodeList[b], p)) w += one;
          }
          count += more[i] = w > 0.5f;
        }
      const float w = wide(more);
      if (IsTest()) Log("TEST neck: %s %.1f cm, %d of %d corners", p->protoNode->nodeName.ToChar(), w, count, all);
      if (count > all * 0.36f) break;
      if (w < least * 0.95f) {
        least = w;
        node = p;
        in = more;
      }
    }
  }
  for (const Cut& c : body.cuts)
    if (Under(node, c.node)) return false;
  int nodeAt = 0;
  for (int i = 0; i < model->nodeList.GetNum(); i++)
    if (model->nodeList[i] == node) nodeAt = i;
  const V3 joint{ bones[nodeAt].m[0][3], bones[nodeAt].m[1][3], bones[nodeAt].m[2][3] };
  Cut cut{};
  cut.node = node;
  V3 middle{};
  int count = 0;
  for (size_t i = 0; i < skin.size(); i++)
    if (in[i]) {
      cut.corners.push_back({ skin[i].mesh, skin[i].first, skin[i].count });
      middle = middle + skin[i].at;
      count++;
    }
  middle = middle * (1.0f / count);
  // The middle of the opening. The joint itself may lie far inside of the limb: closed there, the stump would be a cone that sticks out
  V3 mouth{};
  int mouths = 0;
  {
    size_t from = 0;
    for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) {
      zCMeshSoftSkin* mesh = model->meshSoftSkinList[m];
      if (!mesh || from >= skin.size() || skin[from].mesh != mesh) continue;
      for (int s = 0; s < mesh->numSubMeshes; s++) {
        auto& sub = mesh->subMeshList[s];
        for (int t = 0; t < sub.triList.GetNum(); t++) {
          int inside = 0;
          bool good = true;
          size_t k[3];
          for (int c = 0; c < 3; c++) {
            const int w = sub.triList[t].wedge[c], at = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : 1 << 30;
            good &= at < mesh->posList.GetNum() && from + at < skin.size();
            if (good) {
              k[c] = from + at;
              inside += in[k[c]];
            }
          }
          if (good && inside && inside < 3)
            for (size_t i : k) {
              mouth = mouth + skin[i].at;
              mouths++;
            }
        }
      }
      from += mesh->posList.GetNum();
    }
  }
  mouth = mouths ? mouth * (1.0f / mouths) : joint;
  V3 facing_ = Unit(middle - mouth);
  // The edge of what stays is the cut: its middle, and the plane that lies best along it. A neck is seldom cut straight across
  {
    std::vector<V3> edge;
    size_t from = 0;
    for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) {
      zCMeshSoftSkin* mesh = model->meshSoftSkinList[m];
      if (!mesh || from >= skin.size() || skin[from].mesh != mesh) continue;
      for (int s = 0; s < mesh->numSubMeshes; s++) {
        auto& sub = mesh->subMeshList[s];
        for (int t = 0; t < sub.triList.GetNum(); t++) {
          int inside = 0;
          bool good = true;
          size_t k[3];
          for (int c = 0; c < 3; c++) {
            const int w = sub.triList[t].wedge[c], at = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : 1 << 30;
            good &= at < mesh->posList.GetNum() && from + at < skin.size();
            if (good) {
              k[c] = from + at;
              inside += in[k[c]];
            }
          }
          if (good && inside && inside < 3)
            for (size_t i : k)
              if (!in[i] && std::none_of(edge.begin(), edge.end(), [&](const V3& e) {
                    const V3 d = e - skin[i].at;
                    return Dot3(d, d) < 0.25f;
                  }))
                edge.push_back(skin[i].at);
        }
      }
      from += mesh->posList.GetNum();
    }
    if (edge.size() >= 4) {
      V3 mid{};
      for (const V3& e : edge) mid = mid + e;
      mid = mid * (1.0f / edge.size());
      const V3 x = Unit(Cross3(fabsf(facing_.y) < 0.8f ? V3{ 0, 1, 0 } : V3{ 1, 0, 0 }, facing_)), y = Cross3(facing_, x);
      std::sort(edge.begin(), edge.end(), [&](const V3& a, const V3& b) {
        const V3 p = a - mid, q = b - mid;
        return atan2f(Dot3(p, y), Dot3(p, x)) < atan2f(Dot3(q, y), Dot3(q, x));
      });
      V3 sum{};
      for (size_t i = 0; i < edge.size(); i++) sum = sum + Cross3(edge[i] - mid, edge[(i + 1) % edge.size()] - mid);
      const float l = sqrtf(Dot3(sum, sum));
      if (l > 1) {
        V3 plane = sum * (1 / l);
        if (Dot3(plane, facing_) < 0) plane = plane * -1;
        if (IsTest())
          Log("TEST plane: %d on the edge, %.2f to the way of the limb, middle moved %.1f cm", (int)edge.size(), Dot3(plane, facing_),
              sqrtf(Dot3(mid - mouth, mid - mouth)));
        if (Dot3(plane, facing_) > 0.45f) facing_ = plane;
      }
      mouth = mid;
    }
  }
  const V3 face = facing_, faceX = Unit(Cross3(fabsf(face.y) < 0.8f ? V3{ 0, 1, 0 } : V3{ 1, 0, 0 }, face)), faceY = Cross3(face, faceX);
  // flesh does not tear along a circle: each corner of the rim moves a little to and fro, on the piece and on the body alike
  std::vector<float> ragged(skin.size(), 0.0f);
  {
    size_t from = 0;
    for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) {
      zCMeshSoftSkin* mesh = model->meshSoftSkinList[m];
      if (!mesh || from >= skin.size() || skin[from].mesh != mesh) continue;
      for (int s = 0; s < mesh->numSubMeshes; s++) {
        auto& sub = mesh->subMeshList[s];
        for (int t = 0; t < sub.triList.GetNum(); t++) {
          int inside = 0;
          bool good = true;
          size_t k[3];
          for (int c = 0; c < 3; c++) {
            const int w = sub.triList[t].wedge[c], at = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : 1 << 30;
            good &= at < mesh->posList.GetNum() && from + at < skin.size();
            if (good) {
              k[c] = from + at;
              inside += in[k[c]];
            }
          }
          // by the place, not by the number: two corners at one place belong together
          if (good && inside && inside < 3)
            for (size_t i : k) {
              const V3 d = skin[i].at - mouth;
              const float turn = atan2f(Dot3(d, faceY), Dot3(d, faceX));
              ragged[i] = sinf(turn * 3 + 1.3f) * 0.6f + sinf(turn * 7 + 0.4f) * 0.4f + 0.001f;
            }
        }
      }
      from += mesh->posList.GetNum();
    }
  }
  // The plane goes to the foremost corner of what stays: the body has nothing beyond it, and what of the limb lies behind it stays with the body
  float front = -1e9f, wide_ = 0;
  int wides = 0;
  for (size_t i = 0; i < skin.size(); i++)
    if (skin[i].mesh && !in[i] && ragged[i] != 0) {
      const V3 d = skin[i].at - mouth;
      const float z = Dot3(d, face);
      front = std::max(front, z);
      wide_ += sqrtf(std::max(Dot3(d, d) - z * z, 0.0f));
      wides++;
    }
  if (!wides) return false;
  mouth = mouth + face * std::clamp(front, 0.0f, std::min(16.0f, wide_ / wides * 0.8f));
  g_mouth = mouth;
  auto toPlane = [&](size_t i) { return ragged[i] == 0 ? 0.0f : -std::clamp(Dot3(skin[i].at - mouth, face), 0.0f, 30.0f); };
  // Which bone carries the rim that stays? The neck may still bend, the shoulders do not
  int carries = -1;
  {
    std::vector<float> weight(model->nodeList.GetNum(), 0.0f);
    for (size_t i = 0; i < skin.size(); i++)
      if (skin[i].mesh && !in[i] && ragged[i] != 0)
        for (int k = 0; k < skin[i].count; k++) {
          float one;
          memcpy(&one, skin[i].mesh->vertWeightStream + skin[i].first + k * 17, 4);
          const int b = skin[i].mesh->vertWeightStream[skin[i].first + k * 17 + 16];
          if (b < (int)weight.size() && !Under(model->nodeList[b], node)) weight[b] += one;
        }
    for (int b = 0; b < (int)weight.size(); b++)
      if (weight[b] > 0 && (carries < 0 || weight[b] > weight[carries])) carries = b;
  }
  // Every triangle is cut where the plane meets it. What lies before it goes with the limb, what lies behind it stays with the body, and the points in
  // the plane are the rim of both ends: so neither is wider than the neck, and nothing hangs out of it
  struct Cutting {
    V3 at, n;
    float u, v, z;
  };
  struct Rim {
    V3 a, b;
  };
  int edges = 0;
  std::vector<PieceCorner> stays;
  auto slice = [&](const Cutting* t, bool ahead, std::vector<Cutting>& to, V3* line) {
    to.clear();
    int lines = 0;
    for (int i = 0; i < 3; i++) {
      const Cutting &a = t[i], &b = t[(i + 1) % 3];
      const bool in1 = ahead ? a.z >= 0 : a.z <= 0, in2 = ahead ? b.z >= 0 : b.z <= 0;
      if (in1) to.push_back(a);
      if (in1 != in2) {
        const float f = a.z / (a.z - b.z);
        Cutting c{ a.at + (b.at - a.at) * f, Unit(a.n + (b.n - a.n) * f), a.u + (b.u - a.u) * f, a.v + (b.v - a.v) * f, 0 };
        to.push_back(c);
        if (line && lines < 2) line[lines++] = c.at;
      }
    }
    return lines == 2;
  };
  // How far it is to the skin in each direction. A skull is wider than the neck: the end of the body must not flare out into a plate
  struct Outline {
    float at[40];
    void Make(const std::vector<std::pair<float, float>>& seen, float narrow) {
      for (int k = 0; k < 40; k++) {
        float sum = 0, weight = 0;
        for (const auto& s : seen) {
          float d = fabsf(s.first - (k * 6.2831853f / 40 - 3.14159265f));
          d = std::min(d, 6.2831853f - d);
          const float w = expf(-d * d * narrow) + 1e-5f;
          sum += s.second * w;
          weight += w;
        }
        at[k] = weight > 0 ? sum / weight : 8;
      }
    }
    float In(float turn) const {
      float f = (turn + 3.14159265f) / 6.2831853f * 40;
      f = std::clamp(f, 0.0f, 39.999f);
      const int k = (int)f;
      return at[k] + (at[(k + 1) % 40] - at[k]) * (f - k);
    }
  } neck;
  {
    std::vector<std::pair<float, float>> seen;
    for (size_t i = 0; i < skin.size(); i++)
      if (skin[i].mesh && !in[i] && ragged[i] != 0) {
        const V3 d = skin[i].at - mouth;
        const float x = Dot3(d, faceX), y = Dot3(d, faceY);
        seen.push_back({ atan2f(y, x), sqrtf(x * x + y * y) });
      }
    neck.Make(seen, 22);
    for (int k = 0; k < 40; k++) {
      const float a = k * 6.2831853f / 40;
      const float much = std::clamp(neck.at[k] * 0.13f, 0.4f, 1.7f);
      neck.at[k] += much * (0.55f * sinf(a * 5 + mouth.x) + 0.45f * sinf(a * 7 + mouth.z)) + 0.35f * sinf(a * 11 + mouth.z);
    }
  }
  // nor is it flat: the edge runs up and down
  float thin_ = 0;
  for (float r : neck.at) thin_ += r / 40;
  // a thin neck has a calm edge and short tufts in the color of its skin
  thin_ = 1 - std::clamp((thin_ - 8) / 4, 0.0f, 1.0f);
  auto wave = [&](float a) {
    const float much = std::clamp(neck.In(a) * 0.14f, 0.4f, 1.9f) * (1 - 0.6f * thin_);
    return much * (0.6f * sinf(a * 5 + mouth.z) + 0.4f * sinf(a * 7 + mouth.x * 2));
  };
  // Both ends have this one outline. In the plane all is on it, and farther away what is wider comes in to it
  auto pull = [&](V3 at, float more, float away_) {
    const V3 d = at - mouth;
    const float x = Dot3(d, faceX), y = Dot3(d, faceY), z = fabsf(Dot3(d, face)), r = sqrtf(x * x + y * y), most = neck.In(atan2f(y, x)) * more;
    const float much = std::clamp(1 - z / (r > most ? away_ : 0.4f), 0.0f, 1.0f);
    return r > 1 ? at + (faceX * x + faceY * y) * ((most / r - 1) * much) + face * (wave(atan2f(y, x)) * std::clamp(1 - z / 5, 0.0f, 1.0f)) : at;
  };
  // the edge in the plane gets more corners, so that it is round
  auto finer = [](std::vector<Cutting>& p) {
    static std::vector<Cutting> to;
    to.clear();
    for (size_t i = 0; i < p.size(); i++) {
      const Cutting &a = p[i], &b = p[(i + 1) % p.size()];
      to.push_back(a);
      if (a.z == 0 && b.z == 0)
        for (float f : { 0.25f, 0.5f, 0.75f })
          to.push_back({ a.at + (b.at - a.at) * f, Unit(a.n + (b.n - a.n) * f), a.u + (b.u - a.u) * f, a.v + (b.v - a.v) * f, 0 });
    }
    p = to;
  };
  // how soaked the fur is, from the cut on
  auto soaked = [](float z) { return (DWORD)(158 * std::clamp(1 - fabsf(z) / 5.5f, 0.0f, 1.0f)) << 16; };
  // GD3D11 has its own copy of the mesh: what hangs on the limb with a part of its weight is drawn into the neck there. The fur of those places is drawn once more, where it was
  std::vector<char> drawn(skin.size(), 0);
  if (Post_Is11())
    for (size_t i = 0; i < skin.size(); i++)
      if (skin[i].mesh && !in[i]) {
        float w = 0;
        for (int k = 0; k < skin[i].count; k++) {
          float one;
          memcpy(&one, skin[i].mesh->vertWeightStream + skin[i].first + k * 17, 4);
          const int b = skin[i].mesh->vertWeightStream[skin[i].first + k * 17 + 16];
          if (b < model->nodeList.GetNum() && Under(model->nodeList[b], node)) w += one;
        }
        drawn[i] = w > 0.01f;
      }
  // the piece itself, and how wide the place is where it was
  float ring = 0;
  int rings = 0, order = 0;
  size_t first = 0;
  std::vector<Piece> made;
  for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) {
    zCMeshSoftSkin* mesh = model->meshSoftSkinList[m];
    if (!mesh || first >= skin.size() || skin[first].mesh != mesh) continue;
    for (int s = 0; s < mesh->numSubMeshes; s++, order++) {
      auto& sub = mesh->subMeshList[s];
      Piece p{};
      p.npc = npc;
      p.order = order;
      p.skin = SkinOf(model, sub.material);
      for (int t = 0; t < sub.triList.GetNum(); t++) {
        size_t k[3];
        int inside = 0;
        bool good = true;
        for (int c = 0; c < 3; c++) {
          const int w = sub.triList[t].wedge[c], at = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : 1 << 30;
          good &= at < mesh->posList.GetNum() && first + at < skin.size();
          if (good) {
            k[c] = first + at;
            inside += in[k[c]];
          }
        }
        if (!good || (!inside && !drawn[k[0]] && !drawn[k[1]] && !drawn[k[2]])) continue;
        Cutting tri[3];
        for (int c = 0; c < 3; c++) {
          const auto& w = sub.wedgeList[sub.triList[t].wedge[c]];
          const Skin& at = skin[k[c]];
          tri[c] = { at.at, at.out, w.texUV[0], w.texUV[1], Dot3(at.at - mouth, face) };
        }
        static std::vector<Cutting> part;
        V3 line[2];
        if (inside) {
          if (slice(tri, true, part, line)) {
            edges++;
            for (const V3& e : line) {
              const V3 d = e - mouth;
              ring += sqrtf(Dot3(d, d));
              rings++;
            }
          }
          finer(part);
          for (size_t c = 2; c < part.size(); c++)
            for (const Cutting* e : { &part[0], &part[c - 1], &part[c] })
              p.corners.push_back(Corner(e->at - middle, e->u, e->v, e->n, 0x99000000 | soaked(e->z)));
        }
        slice(tri, false, part, nullptr);
        finer(part);
        if (made.empty())
          for (size_t c = 2; c < part.size(); c++)
            for (const Cutting* e : { &part[0], &part[c - 1], &part[c] }) stays.push_back(Corner(e->at, e->u, e->v, e->n, 0x99000000 | soaked(e->z)));
      }
      if (!p.corners.empty()) made.push_back(std::move(p));
    }
    first += mesh->posList.GetNum();
  }
  if (made.empty() || !rings) return false;
  ring = 0;
  for (float r : neck.at) ring += r / 40;
  if (person && ring > (strstr(NameOfNode(node), "THIGH") ? 17.0f : Leg(node) ? 16.0f : 14.0f)) {
    if (IsTest()) Log("TEST person: %s is %.1f cm wide, more than the limb", NameOfNode(node), ring);
    return false;
  }
  ring = std::clamp(ring, person ? 2.5f : 4.0f, 45.0f);
  // The face of the cut has no picture. It gets its place in cm instead, seen from the middle: a dark rim, muscle, and a little hollow or round
  const V3 heart = mouth;
  auto rimOf = [&](int k, float more) {
    auto at = [&](int i) {
      const float a = (i % 40) * 6.2831853f / 40 - 3.14159265f;
      return mouth + (faceX * cosf(a) + faceY * sinf(a)) * (neck.at[i % 40] * more) + face * wave(a);
    };
    return Rim{ at(k), at(k + 1) };
  };
  // Tufts of fur hang over the edge. fur: corners of the edge with their place in the picture. ahead: which way they hang
  auto tufts = [&](std::vector<PieceCorner>& to, V3 less, float ahead, float more) {
    std::vector<std::pair<float, const PieceCorner*>> fur;
    for (const PieceCorner& c : to) {
      const V3 d = V3{ c.at[0], c.at[1], c.at[2] } + less - mouth;
      const float a = atan2f(Dot3(d, faceY), Dot3(d, faceX));
      if (((c.set >> 8) & 0xFF) == 0 && fabsf(Dot3(d, face) - wave(a)) < 0.25f) fur.push_back({ a, &c });
    }
    if (fur.size() < 6 || person) return;
    std::vector<PieceCorner> made_;
    for (int k = 0; k < 40; k++) {
      const float dice = fabsf(sinf(k * 12.9898f + mouth.x) * 43.7f), own = dice - floorf(dice);
      if (own < 0.25f) continue;
      const float a = k * 6.2831853f / 40 - 3.14159265f;
      const PieceCorner* best = nullptr;
      float least = 0.25f;
      for (const auto& f : fur) {
        float d = fabsf(f.first - a);
        d = std::min(d, 6.2831853f - d);
        if (d < least) {
          least = d;
          best = f.second;
        }
      }
      if (!best) continue;
      const Rim r = rimOf(k, more + 0.01f);
      const V3 mid = (r.a + r.b) * 0.5f, out = Unit(mid - mouth), side = r.b - r.a,
               tip = mid + face * (ahead * std::min(1.2f + 2.6f * own, neck.at[k] * (0.4f - 0.25f * thin_)) * (1 - 1.6f * thin_)) +
                     side * ((own - 0.6f) * 1.4f) - out * (0.9f * own * (1 - 1.4f * thin_));
      const DWORD root = 0x99000000 | (DWORD)(136 - 96 * thin_) << 16, end_ = 0x99000000 | (DWORD)(158 - 128 * thin_) << 16;
      const V3 nn = Unit(out + face * (ahead * 0.3f));
      const float u = best->u, v = best->v;
      made_.push_back(Corner(r.a - side * 0.25f - less, u, v, nn, root));
      made_.push_back(Corner(r.b + side * 0.25f - less, u + 0.012f, v, nn, root));
      made_.push_back(Corner(tip - less, u + 0.006f, v + 0.03f, nn, end_));
    }
    to.insert(to.end(), made_.begin(), made_.end());
  };
  auto cover = [&](const Rim& r, float round_, V3 n, V3 less, std::vector<PieceCorner>& to) {
    static const float kRow[4] = { 0, 0.50f, 0.86f, 1 };
    static const DWORD kIn[4] = { 0xFF0000, 0xC00000, 0x580000, 0x1C0000 };
    auto put = [&](const V3& e, int row) {
      const float f = kRow[row], turn = atan2f(Dot3(e - heart, faceY), Dot3(e - heart, faceX)),
                  jag = row == 1 || row == 2 ? sinf(turn * 3 + 1.3f) * 0.5f + sinf(turn * 7 + 0.4f) * 0.5f : 0;
      const V3 flat = heart + (e - heart) * f, d = flat - heart;
      to.push_back(Corner(flat + face * (ring * (round_ * (1 - f * f) + 0.055f * jag)) - less, Dot3(d, faceX), Dot3(d, faceY),
                          Unit(n + (e - heart) * (f * 0.35f / ring)), 0x99000000 | kIn[row] | (DWORD)(ring * 255 / 60) << 8));
    };
    for (int row = 0; row < 3; row++) {
      if (row) {
        put(r.a, row);
        put(r.b, row);
        put(r.b, row + 1);
      }
      put(r.a, row);
      put(r.b, row + 1);
      put(r.a, row + 1);
    }
  };
  for (Piece& p : made)
    for (PieceCorner& c : p.corners) {
      const V3 to = pull(V3{ c.at[0], c.at[1], c.at[2] } + middle, 1.03f, 12) - middle;
      memcpy(c.at, &to, 12);
    }
  {
    Piece* most = &made[0];
    for (Piece& p : made)
      if (p.corners.size() > most->corners.size()) most = &p;
    tufts(most->corners, middle, -1, 1.03f);
    for (int k = 0; k < 40; k++) cover(rimOf(k, 1.03f), std::min(3.0f / ring, 0.3f), face * -1, middle, most->corners);
  }
  if (IsTest())
    Log("TEST cut: %d edges on the rim, ring %.1f cm, plane moved %.1f cm, %d corners of the limb stay with the body", edges, ring, front, (int)stays.size());
  const V3 away = Unit(middle - mouth);
  const ULONGLONG now = GetTickCount64();
  const zCTexture* const lidSkin = made[0].skin;
  const int lidKey = (g_keys + 1) % 60000 + 1, lidOrder = made[0].order;
  Throw(npc, made, middle, mouth, move, share, person && Leg(node) ? 0.45f : 1.0f);
  // the stump
  Wound w{};
  w.kind = STUMP;
  w.bone = node;
  const V3 out = Unit(Back(bones[nodeAt], away)), side = Unit(Cross3({ 0.3f, 1, 0.2f }, out));
  V3 outStays = out, sideStays = side;
  const V3 deep = heart - face * (ring * 0.55f), seen = Back(bones[nodeAt], deep - joint);
  // It belongs to what stays: with the bone of the limb it would wander off as soon as the neck bends, and pull the stump into a point
  cut.hollow = seen;
  if (carries >= 0) {
    const Bone& b = bones[carries];
    cut.stays = model->nodeList[carries];
    cut.hollow = Back(b, deep - V3{ b.m[0][3], b.m[1][3], b.m[2][3] });
  }
  // what of the rest hangs on the limb with a part of its weight would be pulled along: it goes to the same bone, at the place where it is now
  if (carries >= 0)
    for (size_t i = 0; i < skin.size(); i++)
      if (skin[i].mesh && !in[i])
        for (int k = 0; k < skin[i].count; k++) {
          const int offset = skin[i].first + k * 17, b = skin[i].mesh->vertWeightStream[offset + 16];
          if (b < model->nodeList.GetNum() && Under(model->nodeList[b], node)) {
            const Bone& to = bones[carries];
            cut.loose.push_back({ skin[i].mesh, offset, Back(to, thin[i].at - V3{ to.m[0][3], to.m[1][3], to.m[2][3] }) });
          }
        }
  memcpy(w.at, &seen, 12);
  if (cut.stays)
    for (int i = 0; i < model->nodeList.GetNum(); i++)
      if (model->nodeList[i] == cut.stays) {
        w.bone = cut.stays;
        memcpy(w.at, &cut.hollow, 12);
        const V3 o2 = Unit(Back(bones[i], away)), s2 = Unit(Cross3({ 0.3f, 1, 0.2f }, o2));
        outStays = o2;
        sideStays = s2;
      }

  memcpy(w.out, &outStays, 12);
  memcpy(w.along, &sideStays, 12);
  for (size_t i = 0; i < skin.size(); i++)
    if (skin[i].mesh && !in[i] && ragged[i] != 0)
      for (int k = 0; k < skin[i].count; k++) {
        const int offset = skin[i].first + k * 17, b = skin[i].mesh->vertWeightStream[offset + 16];
        if (b >= (int)bones.size()) continue;
        const V3 by = Back(bones[b], face * toPlane(i));
        w.dents.push_back({ skin[i].mesh, offset, { by.x, by.y, by.z } });
      }
  w.size = ring;
  w.seed = Chance() * 0.95f;
  w.left = w.goal = 1;
  w.born = now;
  body.wounds.push_back(std::move(w));
  Spill(body.dry, mouth, away, move);
  if (IsTest()) Log("TEST cut off %s: %d of %d corners, %d pieces, ring %.1f", node->protoNode->nodeName.ToChar(), count, all, (int)made.size(), ring);
  // what lies between the limb and the bone that carries the stump keeps the pose of this moment. Bent later on, the neck would slip out of its end
  if (cut.stays)
    for (zCModelNodeInst* p = node->parentNode; p && p != cut.stays; p = p->parentNode) {
      if (!Under(p, cut.stays)) {
        cut.stiff.clear();
        break;
      }
      cut.stiff.push_back({ p, p->trafo });
    }
  // A neck without a head does not go on bending as if it had one: its end would turn to the sky
  for (zCModelNodeInst* p = cut.stays; p; p = p->parentNode) {
    const char* name = p->protoNode ? p->protoNode->nodeName.ToChar() : "";
    if (!strstr(name, "NECK")) break;
    cut.neck.push_back({ p, p->trafo });
  }
  if (IsTest())
    Log("TEST stump: carried by %s, %d bones of the neck are kept", cut.stays && cut.stays->protoNode ? cut.stays->protoNode->nodeName.ToChar() : "nothing",
        (int)cut.neck.size());
  if (carries >= 0) {
    const Bone& to = bones[carries];
    for (PieceCorner& c : stays) {
      const V3 at = pull({ c.at[0], c.at[1], c.at[2] }, 1, 12);
      memcpy(c.at, &at, 12);
    }
    tufts(stays, {}, 1, 1);
    for (int k = 0; k < 40; k++) cover(rimOf(k, 1), -std::min(3.0f / ring, 0.3f), face, {}, stays);
    for (PieceCorner c : stays) {
      const V3 at = Back(to, V3{ c.at[0], c.at[1], c.at[2] } - V3{ to.m[0][3], to.m[1][3], to.m[2][3] }), nn = Unit(Back(to, V3{ c.n[0], c.n[1], c.n[2] }));
      memcpy(c.at, &at, 12);
      memcpy(c.n, &nn, 12);
      cut.lid.push_back(c);
    }
    cut.key = lidKey;
    cut.order = lidOrder;
    cut.lidName = Post_Is11() && lidSkin ? (const void*)lidSkin : (const void*)(size_t)lidKey;
  }
  body.cuts.push_back(std::move(cut));
  return true;
}
// ---------------------------------------------------------------- people
// The head of a person is no part of the skin: it is a mesh of its own that hangs on a bone. Its pictures are frames as well
static const int kHead = 1000;
static zCTexture* FrameOf(zCTexture* t, const zCModelTexAniState& s) {
  if (t)
    for (int k = 0; k < s.numNodeTex && k < 4 && s.nodeTexList; k++)
      if (s.nodeTexList[k] == t) {
        for (int c = 0; c < 2; c++)
          for (int i = s.actAniFrames[c][k]; i > 0 && i < 100000 && t->nextAni[c]; i--) t = t->nextAni[c];
        break;
      }
  return t;
}
static zCProgMeshProto* HeadOf(zCModel* model, int& node, zCMorphMesh** morph = nullptr) {
  for (int i = 0; i < model->nodeList.GetNum(); i++) {
    zCModelNodeInst* const n = model->nodeList[i];
    if (!n->nodeVisual || !strstr(NameOfNode(n), "HEAD")) continue;
    node = i;
    if (zCMorphMesh* const m = zDYNAMIC_CAST<zCMorphMesh>(n->nodeVisual)) {
      if (morph) *morph = m;
      return m->morphMesh;
    }
    if (zCProgMeshProto* const m = zDYNAMIC_CAST<zCProgMeshProto>(n->nodeVisual)) return m;
  }
  return nullptr;
}
static zCTexture* HeadSkin(zCModel* model, int part) {
  int node = 0;
  zCMorphMesh* morph = nullptr;
  zCProgMeshProto* const mesh = HeadOf(model, node, &morph);
  if (!mesh || part >= mesh->numSubMeshes || !mesh->subMeshList[part].material) return nullptr;
  zCTexture* const t = mesh->subMeshList[part].material->texture;
  return morph ? FrameOf(t, morph->texAniState) : t;
}
// the edge of a hole in a mesh, in 40 directions: how far it is from the middle, and how high
struct Hole {
  V3 mid{}, face{}, x{}, y{};
  float at[40], up[40], wide = 0;
};
static Hole HoleOf(const std::vector<V3>& edge, V3 face) {
  Hole h;
  h.face = face;
  for (const V3& e : edge) h.mid = h.mid + e * (1.0f / edge.size());
  h.x = Unit(Cross3(fabsf(face.y) < 0.8f ? V3{ 0, 1, 0 } : V3{ 1, 0, 0 }, face));
  h.y = Cross3(face, h.x);
  for (int k = 0; k < 40; k++) {
    float far_ = 0, up = 0, weight = 0;
    for (const V3& e : edge) {
      const V3 d = e - h.mid;
      const float px = Dot3(d, h.x), py = Dot3(d, h.y);
      float turn = fabsf(atan2f(py, px) - (k * 6.2831853f / 40 - 3.14159265f));
      turn = std::min(turn, 6.2831853f - turn);
      const float w = expf(-turn * turn * 22) + 1e-5f;
      far_ += sqrtf(px * px + py * py) * w;
      up += Dot3(d, face) * w;
      weight += w;
    }
    h.at[k] = far_ / weight;
    h.up[k] = up / weight;
    h.wide += h.at[k] / 40;
  }
  return h;
}
// It is closed with what is inside of a neck: a dark rim, muscle, and a little hollow or round (see cover in Sever). way: 1 = seen from where the head was, -1 = from below
static void Close(const Hole& h, float way, V3 less, std::vector<PieceCorner>& to) {
  static const float kRow[4] = { 0, 0.50f, 0.86f, 1 };
  static const DWORD kIn[4] = { 0xFF0000, 0xC00000, 0x580000, 0x1C0000 };
  auto put = [&](int k, int row) {
    k %= 40;
    const float f = kRow[row], a = k * 6.2831853f / 40 - 3.14159265f, jag = row == 1 || row == 2 ? sinf(a * 3 + 1.3f) * 0.5f + sinf(a * 7 + 0.4f) * 0.5f : 0;
    const V3 out = h.x * cosf(a) + h.y * sinf(a), d = out * (h.at[k] * f);
    const V3 at = h.mid + d + h.face * (h.up[k] * f + h.wide * (way * -0.22f * (1 - f * f) + 0.055f * jag));
    to.push_back(Corner(at - less, h.at[k] * f * cosf(a), h.at[k] * f * sinf(a), Unit(h.face * way + out * (f * 0.35f)),
                        0x99000000 | kIn[row] | (DWORD)(std::min(h.wide, 59.0f) * 255 / 60) << 8));
  };
  for (int k = 0; k < 40; k++)
    for (int row = 0; row < 3; row++) {
      if (row) {
        put(k, row);
        put(k + 1, row);
        put(k + 1, row + 1);
      }
      put(k, row);
      put(k + 1, row + 1);
      put(k, row + 1);
    }
}
// Where a mesh is open: edges with only one triangle, those that hang together as one
static std::vector<std::vector<V3>> HolesIn(const std::vector<V3>& at, const std::vector<int>& triangles) {
  std::map<std::pair<int, int>, int> edges;
  for (size_t t = 0; t + 2 < triangles.size(); t += 3)
    for (int c = 0; c < 3; c++) {
      const int a = triangles[t + c], b = triangles[t + (c + 1) % 3];
      if (a != b) edges[{ std::min(a, b), std::max(a, b) }]++;
    }
  std::unordered_map<int, int> up;
  auto top = [&](int a) {
    while (up.count(a) && up[a] != a) a = up[a];
    return a;
  };
  for (const auto& e : edges)
    if (e.second == 1) {
      for (int a : { e.first.first, e.first.second })
        if (!up.count(a)) up[a] = a;
      up[top(e.first.first)] = top(e.first.second);
    }
  std::map<int, std::vector<V3>> all;
  for (const auto& u : up) all[top(u.first)].push_back(at[u.first]);
  std::vector<std::vector<V3>> out;
  for (auto& a : all)
    if (a.second.size() >= 5) out.push_back(std::move(a.second));
  return out;
}
static void TrianglesOf(zCProgMeshProto* mesh, int first, std::vector<int>& to) {
  const int points = mesh->posList.GetNum();
  for (int s = 0; s < mesh->numSubMeshes; s++) {
    auto& sub = mesh->subMeshList[s];
    for (int t = 0; t < sub.triList.GetNum(); t++) {
      int k[3];
      bool good = true;
      for (int c = 0; c < 3; c++) {
        const int w = sub.triList[t].wedge[c];
        k[c] = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : points;
        good &= k[c] < points;
      }
      if (good)
        for (int i : k) to.push_back(first + i);
    }
  }
}
static V3 MiddleOf(const std::vector<V3>& all) {
  V3 m{};
  for (const V3& a : all) m = m + a * (1.0f / all.size());
  return m;
}
static bool Behead(oCNpc* npc, Body& body, zCModel* model, const std::vector<Skin>& thin, const std::vector<Bone>& bones, V3 move, float share) {
  const std::vector<Skin> skin = Fattened(model, thin);
  int at = -1;
  zCProgMeshProto* const mesh = HeadOf(model, at);
  if (!mesh || mesh->posList.GetNum() < 12 || !model->nodeList[at]->parentNode) {
    if (IsTest()) {
      Log("TEST person: no head, %d corners", mesh ? mesh->posList.GetNum() : -1);
      for (int i = 0; i < model->nodeList.GetNum(); i++)
        if (zCVisual* const v = model->nodeList[i]->nodeVisual)
          Log("TEST person: %s has a %s %s", NameOfNode(model->nodeList[i]), v->_GetClassDef() ? v->_GetClassDef()->className.ToChar() : "?",
              zSTRING(v->GetVisualName()).ToChar());
    }
    return false;
  }
  zCModelNodeInst *const node = model->nodeList[at], *const stays = node->parentNode;
  for (const Cut& c : body.cuts)
    if (Under(node, c.node)) return false;
  int neck = 0;
  for (int i = 0; i < model->nodeList.GetNum(); i++)
    if (model->nodeList[i] == stays) neck = i;
  auto joint = [&](int i) { return V3{ bones[i].m[0][3], bones[i].m[1][3], bones[i].m[2][3] }; };
  std::vector<V3> points;
  // the head of somebody fat is larger as a whole
  const float large = std::clamp(1 + model->fatness * 0.02f, 0.8f, 1.3f);
  for (int v = 0; v < mesh->posList.GetNum(); v++) points.push_back(Go(bones[at], V3{ mesh->posList[v][0], mesh->posList[v][1], mesh->posList[v][2] } * large));
  const V3 middle = MiddleOf(points), up = Unit(middle - joint(neck));
  std::vector<int> triangles;
  TrianglesOf(mesh, 0, triangles);
  // the lowest hole of the head is its neck. Without one its lowest corners are taken
  std::vector<V3> edge;
  float low = 1e9f;
  for (auto& h : HolesIn(points, triangles))
    if (const float z = Dot3(MiddleOf(h) - middle, up); z < low && z < 0) {
      low = z;
      edge = h;
    }
  if (edge.empty()) {
    float least = 1e9f;
    for (const V3& p : points) least = std::min(least, Dot3(p, up));
    for (float more = 2; more < 9 && edge.size() < 6; more += 1) {
      edge.clear();
      for (const V3& p : points)
        if (Dot3(p, up) < least + more) edge.push_back(p);
    }
    if (IsTest()) Log("TEST person: a head without a hole, %d corners below", (int)edge.size());
    if (edge.size() < 3) return false;
  }
  const Hole above = HoleOf(edge, up);
  if (above.wide > 14 || above.wide < 2) {
    if (IsTest()) Log("TEST person: the neck is %.1f cm wide", above.wide);
    return false;
  }
  // the hole of the body right below it. A collar may have none: then it is closed where the head was
  std::vector<V3> all;
  std::vector<int> corners;
  for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) {
    zCMeshSoftSkin* const s = model->meshSoftSkinList[m];
    if (!s || all.size() >= skin.size() || skin[all.size()].mesh != s) continue;
    const size_t first = all.size();
    for (int v = 0; v < s->posList.GetNum() && first + v < skin.size(); v++) all.push_back(skin[first + v].at);
    TrianglesOf(s, (int)first, corners);
  }
  Hole below = above;
  float near_ = 16;
  bool own = false;
  for (int k : corners)
    if (k >= (int)all.size()) {
      if (IsTest()) Log("TEST person: the skin does not fit");
      return false;
    }
  for (auto& h : HolesIn(all, corners)) {
    const V3 d = MiddleOf(h) - above.mid;
    const float far_ = sqrtf(Dot3(d, d));
    if (far_ >= near_) continue;
    const Hole now = HoleOf(h, up);
    if (now.wide < 14 && now.wide > 2) {
      near_ = far_;
      below = now;
      own = true;
    }
  }
  if (!own) {
    below.mid = below.mid + up * -0.5f;
    for (float& f : below.at) f *= 0.96f;
  }
  std::vector<Piece> made;
  for (int s = 0; s < mesh->numSubMeshes; s++) {
    auto& sub = mesh->subMeshList[s];
    Piece p{};
    p.npc = npc;
    p.order = kHead + s;
    p.skin = HeadSkin(model, s);
    // the teeth are a small picture with holes. The mouth is shut
    if (IsTest())
      Log("TEST person: part %d of the head: %d triangles, %s", s, sub.triList.GetNum(), p.skin ? zSTRING(p.skin->GetObjectName()).ToChar() : "no picture");
    if (p.skin && p.skin->hasAlpha && sub.triList.GetNum() * 4 < (int)triangles.size() / 3) continue;
    for (int t = 0; t < sub.triList.GetNum(); t++)
      for (int c = 0; c < 3; c++) {
        const int w = sub.triList[t].wedge[c];
        if (w >= sub.wedgeList.GetNum() || sub.wedgeList[w].position >= (int)points.size()) {
          p.corners.resize(p.corners.size() / 3 * 3);
          break;
        }
        const auto& e = sub.wedgeList[w];
        const V3 to = points[e.position];
        const DWORD wet = (DWORD)(158 * std::clamp(1 - fabsf(Dot3(to - above.mid, up)) / 4.0f, 0.0f, 1.0f)) << 16;
        p.corners.push_back(Corner(to - middle, e.texUV[0], e.texUV[1], Unit(Turn(bones[at], { e.normal[0], e.normal[1], e.normal[2] })), 0x99000000 | wet));
      }
    if (!p.corners.empty()) made.push_back(std::move(p));
  }
  if (made.empty()) {
    if (IsTest()) Log("TEST person: a head without triangles");
    return false;
  }
  {
    Piece* most = &made[0];
    for (Piece& p : made)
      if (p.corners.size() > most->corners.size()) most = &p;
    Close(above, -1, middle, most->corners);
  }
  const ULONGLONG now = GetTickCount64();
  Cut cut{};
  cut.node = node;
  cut.stays = stays;
  const Bone& to = bones[neck];
  cut.hollow = Back(to, below.mid - up * (below.wide * 0.8f) - joint(neck));
  cut.key = ++g_keys % 60000 + 1;
  cut.order = 0;  // a number of its own: it wears the picture of the body, and the head another one
  {
    zCTexture* const worn = Post_Is11() ? SkinAt(model, 0) : nullptr;
    cut.lidName = worn ? (const void*)worn : (const void*)(size_t)cut.key;
  }
  Close(below, 1, joint(neck), cut.lid);
  for (PieceCorner& c : cut.lid) {
    const V3 p = Back(to, { c.at[0], c.at[1], c.at[2] }), n = Unit(Back(to, { c.n[0], c.n[1], c.n[2] }));
    memcpy(c.at, &p, 12);
    memcpy(c.n, &n, 12);
  }
  for (zCModelNodeInst* p = stays; p && strstr(NameOfNode(p), "NECK"); p = p->parentNode) cut.neck.push_back({ p, p->trafo });
  g_mouth = below.mid;
  Throw(npc, made, middle, above.mid, move, share, 0.85f);
  Wound w{};
  w.kind = STUMP;
  w.bone = stays;
  const V3 deep = Back(to, below.mid - up * (below.wide * 0.55f) - joint(neck)), out = Unit(Back(to, up)), side = Unit(Cross3({ 0.3f, 1, 0.2f }, out));
  memcpy(w.at, &deep, 12);
  memcpy(w.out, &out, 12);
  memcpy(w.along, &side, 12);
  w.size = below.wide;
  w.seed = Chance() * 0.95f;
  w.left = w.goal = 1;
  w.born = now;
  body.wounds.push_back(std::move(w));
  Spill(body.dry, below.mid, up, move);
  if (IsTest())
    Log("TEST cut off %s: head %.1f cm wide, body %.1f (%s), %.1f cm apart, %d pieces, %d corners", NameOfNode(node), above.wide, below.wide,
        own ? "a hole of its own" : "no hole", sqrtf(Dot3(below.mid - above.mid, below.mid - above.mid)), (int)made.size(), (int)points.size());
  body.cuts.push_back(std::move(cut));
  return true;
}
// The limb whose joint is closest to the blade. If that one cannot be cut, because a robe hangs on it, the next one
static const char* g_limbWanted = nullptr;  // for tests
static bool SeverPerson(oCNpc* npc, Body& body, zCModel* model, const std::vector<Skin>& skin, const std::vector<Bone>& bones, V3 hitAt, V3 move, float share) {
  std::vector<std::pair<float, int>> ways;
  for (int i = 0; i < model->nodeList.GetNum(); i++) {
    const char* const name = NameOfNode(model->nodeList[i]);
    float easy = 0;
    if (strstr(name, "HEAD")) easy = 0.7f;
    for (const char* part : { "UPPERARM", "FOREARM", "THIGH", "CALF" })
      if (strstr(name, part)) easy = 1;
    if (strstr(name, "ZS_") || easy == 0 || (g_limbWanted && !strstr(name, g_limbWanted))) continue;
    const V3 d = V3{ bones[i].m[0][3], bones[i].m[1][3], bones[i].m[2][3] } - hitAt;
    const float far_ = sqrtf(Dot3(d, d)) * easy;
    if (far_ < 60 || g_limbWanted) ways.push_back({ far_, i });
  }
  std::sort(ways.begin(), ways.end());
  if (IsTest()) {
    std::string all;
    for (const auto& w : ways) all += std::string(" ") + NameOfNode(model->nodeList[w.second]) + " " + std::to_string((int)w.first);
    Log("TEST person: fatness %.2f, scale %.2f %.2f %.2f, ways%s", model->fatness, model->modelScaleOn ? model->modelScale[0] : 1.0f,
        model->modelScaleOn ? model->modelScale[1] : 1.0f, model->modelScaleOn ? model->modelScale[2] : 1.0f, all.c_str());
    if (ways.empty())
      for (int i = 0; i < model->nodeList.GetNum(); i++)
        Log("TEST person: bone %s%s", NameOfNode(model->nodeList[i]), model->nodeList[i]->nodeVisual ? " with a visual" : "");
  }
  for (size_t k = 0; k < ways.size() && k < 3; k++)
    if (strstr(NameOfNode(model->nodeList[ways[k].second]), "HEAD") ? Behead(npc, body, model, skin, bones, move, share)
                                                                    : Sever(npc, body, model, skin, bones, ways[k].second, hitAt, move, share))
      return true;
  return false;
}
void Wounds_TestLimb(const char* name) { g_limbWanted = name; }
static bool Exists(const oCNpc* npc) {
  if (npc == oCNpc::player) return npc != nullptr;
  if (!npc || !ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return false;
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++)
    if (l->GetData() == npc) return true;
  return false;
}
static zCModelNodeInst* NodeWith(zCModel* model, const char* part);
static V3 JointOf(oCNpc* npc, zCModel* model, zCModelNodeInst* n);
// once in each picture: they fly, turn and come to rest
const std::vector<PieceNow>& Wounds_Pieces() {
  static std::vector<PieceNow> all;
  all.clear();
  if (g_woundWorld != Scene_Known()) g_pieces.clear();
  const ULONGLONG now = GetTickCount64();
  const float dt = std::min((now - g_pieceTime) / 1000.0f, 0.05f);
  g_pieceTime = now;
  for (size_t i = 0; i < g_pieces.size();) {
    Piece& p = g_pieces[i];
    if (now - p.born > 240000) {
      g_pieces.erase(g_pieces.begin() + i);
      continue;
    }
    i++;
    if (!p.rests && dt > 0) {
      // not through the legs of the player
      for (int who = 0; who < 2; who++) {
        if (who ? !p.struck || now - p.born > 1500 : !oCNpc::player) continue;
        const V3 stands = who ? p.by : V3{ oCNpc::player->GetPositionWorld()[0], oCNpc::player->GetPositionWorld()[1], oCNpc::player->GetPositionWorld()[2] };
        const float me[3] = { stands.x, stands.y, stands.z };
        V3 d{ p.at.x - me[0], 0, p.at.z - me[2] };
        const float l = sqrtf(Dot3(d, d)), room = 40 + std::max(p.thick, p.far_ * 0.8f);
        if (l < room && fabsf(p.at.y - me[1]) < 130) {
          d = l > 1 ? d * (1 / l) : V3{ 1, 0, 0 };
          if (now - p.born < 400) {
            const V3 b = Unit(V3{ p.home.x - me[0], 0, p.home.z - me[2] });
            V3 s{ b.z, 0, -b.x };
            d = Dot3(s, d) + 0.001f * Dot3(s, p.v) >= 0 ? s : s * -1;
          }
          p.at = p.at + d * std::min(room - l, 650 * dt);
          const float in = Dot3(p.v, d);
          if (in < 60) p.v = p.v + d * (60 - in);
        }
      }
      // and not through the body that it comes from
      if (p.body && now - p.born < 1500)
        for (const V3& o : p.own) {
          V3 d{ p.at.x - o.x, 0, p.at.z - o.z };
          const float l = sqrtf(Dot3(d, d)), room = 26 + std::max(p.thick, p.far_ * 0.7f);
          if (l >= room || fabsf(p.at.y - o.y) > 90) continue;
          // to the side that it flies to, not back over the neck
          V3 line = Unit(V3{ p.own[0].x - p.own[1].x, 0, p.own[0].z - p.own[1].z }), s{ line.z, 0, -line.x };
          if (Dot3(s, p.v) < 0) s = s * -1;
          d = Unit((l > 1 ? d * (1 / l) : s) + s);
          p.at = p.at + d * std::min(room - l, 420 * dt);
          const float in = Dot3(p.v, d);
          if (in < 90) p.v = p.v + d * (90 - in);
        }
      p.v.y -= 980 * dt;
      p.angle += p.spin * dt;
      const V3 step = p.v * dt;
      V3 at, n;
      if (Trace(p.at, step + Unit(step) * p.thick, at, n)) {
        p.at = at + n * p.thick;
        const float in = Dot3(p.v, n);
        p.v = (p.v - n * in) * 0.6f - n * (in * 0.28f);
        p.spin *= 0.55f;
        if (n.y > 0.4f && Dot3(p.v, p.v) < 45 * 45) p.rests = true;
      } else p.at = p.at + step;
      if (now - p.born > 12000) p.rests = true;
    }
    const float s = sinf(p.angle), c = cosf(p.angle);
    auto turn = [&](const float* f) {
      const V3 v{ f[0], f[1], f[2] };
      return v * c + Cross3(p.axis, v) * s + p.axis * (Dot3(p.axis, v) * (1 - c));
    };
    // not through the arms that have just struck: the hands stay for some pictures where the neck was
    if (p.round > 0 && p.who && !p.rests && now - p.born < 700 && Exists(p.who) && p.who->GetModel()) {
      float left = -99;
      for (int again = 0; again < 3; again++) {
        left = -99;
        for (const char* side : { "R", "L" }) {
          const std::string s_(side);
          zCModelNodeInst *const w = NodeWith(p.who->GetModel(), (s_ + " HAND").c_str()), *const e = NodeWith(p.who->GetModel(), (s_ + " FOREARM").c_str());
          if (!w || !e) continue;
          // the fist is longer than its joint
          const V3 hand = JointOf(p.who, p.who->GetModel(), w), elbow = JointOf(p.who, p.who->GetModel(), e), fist = hand + Unit(hand - elbow) * 8,
                   a_ = p.at + turn(&p.low.x), b_ = p.at + turn(&p.tip.x);
          V3 on, off;
          const float in_ = p.round + 6 - Nearest(a_, b_, fist, elbow, on, off);
          left = std::max(left, in_);
          if (in_ <= 0) continue;
          V3 d = on - off;
          // away from the arm and never back towards him
          const zVEC3 me = p.who->GetPositionWorld();
          const V3 out = Unit(V3{ p.at.x - me[0], 0, p.at.z - me[2] });
          d = Dot3(d, d) > 1 ? Unit(d) : Unit(V3{ p.v.x, 0, p.v.z });
          if (Dot3(d, out) < 0) d = Unit(d - out * Dot3(d, out) + out * 0.2f);
          p.at = p.at + d * in_;
          if (const float v_ = Dot3(p.v, d); v_ < 0) p.v = p.v - d * v_;
        }
        if (left <= 0) break;
      }
      static const int kTell[5] = { 0, 50, 120, 220, 400 };
      if (IsTest() && p.told < 5 && now - p.born >= (ULONGLONG)kTell[p.told]) {
        Log("TEST fist: %.1f cm inside the flying head after %d ms", left, (int)(now - p.born));
        p.told++;
      }
    }
    p.now = p.corners;
    for (PieceCorner& k : p.now) {
      const V3 at = p.at + turn(k.at), n = turn(k.n);
      memcpy(k.at, &at, 12);
      memcpy(k.n, &n, 12);
    }
    if (Post_Is11() && !p.skin && p.npc) p.skin = SkinAt(p.npc->GetModel(), p.order);
    all.push_back({ Post_Is11() && p.skin ? (const void*)p.skin : (const void*)(size_t)p.key, p.now.data(), (int)p.now.size() });
  }
  for (const Lid& l : g_lids) all.push_back({ l.name, l.now.data(), (int)l.now.size() });
  return all;
}

// A picture of the game as it lies in its files: a head of nine numbers, then the smallest size first
std::string Game_PictureName(const void* picture) {
  const zSTRING s = ((zCTexture*)picture)->GetObjectName();
  return s.ToChar() ? s.ToChar() : "";
}
bool Game_Picture(const char* name, std::vector<unsigned char>& all) {
  all.clear();
  if (!zoptions || !zfactory) return false;
  const zSTRING folder = zoptions->GetDirString(zTOptionPaths::DIR_COMPILED_TEXTURES);
  char path[300];
  sprintf_s(path, "%s%s-C.TEX", folder.ToChar() ? folder.ToChar() : "", name);
  zFILE* file = zfactory->CreateZFile(zSTRING(path));
  if (!file) return false;
  if (file->Exists() && !file->Open(false)) {
    const long size = file->Size();
    if (size > 36 && size < 4000000) {
      all.resize(size);
      if (file->Read(all.data(), size) != size) all.clear();
    }
    file->Close();
  }
  delete file;
  if (all.size() < 36 || memcmp(all.data(), "ZTEX", 4)) all.clear();
  if (all.empty()) Log("the picture %s is not in this game", path);
  return !all.empty();
}

// ---------------------------------------------------------------- crystals of ice
// Broken slabs of ice that stick in the split of a frozen wound and hold it open, more than half of each in the body. slit: along the split, in the world
static void Freeze(Wound& w, const std::vector<Skin>& skin, const std::vector<Bone>& bones, int bone, V3 at, V3 out, V3 slit, int slabs, float scale) {
  const Bone& k = bones[bone];
  const V3 over = Cross3(out, slit);
  const float half = std::clamp(w.size * 0.42f, 5.0f, 17.0f);
  for (int i = 0; i < slabs && w.crystals.size() < 5; i++) {
    const int n = (int)w.crystals.size();
    // one after the other along the split, the largest in the middle
    static const float kPlace[] = { 0.06f, -0.42f, 0.46f, -0.70f, 0.24f };
    float along = kPlace[n] * half, across = n == 1 ? 2.2f : (Chance() - 0.5f) * 1.2f, sunk = 0;
    // The skin is not flat: the foot goes to where the skin is, and back to the middle where there is none any more
    for (int tries = 0; tries < 3; tries++) {
      float sum = 1 / (9 + along * along), high = 0, beyond = -1;
      for (const Skin& s : skin) {
        if (Dot3(s.out, out) < 0.15f) continue;
        const V3 d = s.at - at;
        const float x = Dot3(d, slit), y = Dot3(d, over), z = Dot3(d, out), r2 = (x - along) * (x - along) + (y - across) * (y - across);
        if (r2 > 900 || fabsf(z) > 14) continue;
        const float share = 1 / (9 + r2);
        sum += share;
        high += share * z;
        beyond = std::max(beyond, along < 0 ? along - x : x - along);
      }
      sunk = std::clamp(high / sum, -5.0f, 1.0f);
      if (beyond >= 1) break;
      along *= 0.5f;
    }
    const float large = (n ? 7.0f + 4.0f * Chance() : 11.0f + 3.0f * Chance()) * std::clamp(scale, 0.6f, 1.4f) * (0.75f + 0.45f * w.heavy);
    Crystal c{};
    c.bone = bone;
    const V3 foot = at + out * ((n == 1 ? -0.4f : -1.7f) + sunk) + slit * along + over * across - V3{ k.m[0][3], k.m[1][3], k.m[2][3] };
    c.roots.push_back({ bone, 1, Back(k, foot), {} });
    // most lean the way that the blow has driven them in, each at its own angle
    static const float kLean[] = { 0.25f, -0.55f, 0.75f, -0.30f, 0.50f };
    c.way = Unit(Back(k, Unit(out + slit * (kLean[n] + 0.25f * Chance()) + over * ((n % 2 ? 0.45f : -0.35f) * (0.5f + Chance())))));
    c.slit = Unit(Back(k, slit));
    c.length = large;
    c.thick = large * (0.30f + 0.08f * Chance());
    c.seed = Chance();
    c.born = GetTickCount64() + (ULONGLONG)(Chance() * 160);
    w.crystals.push_back(std::move(c));
  }
}
// Worn blocks with a broken top, wider along the split than across it. Once in each picture, from the bones as they are now
const std::vector<PieceCorner>& Wounds_Crystals() {
  static std::vector<PieceCorner> all;
  all.clear();
  bool any = false;
  for (const auto& b : g_bodies)
    for (const Wound& w : b.second.wounds) any |= !w.crystals.empty();
  if (!any || g_woundWorld != Scene_Known() || !ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return all;
  const ULONGLONG now = GetTickCount64();
  static std::vector<Bone> bones;
  float shade0[3], shade1[3];
  Scene_Light(shade0, shade1);
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
    oCNpc* npc = l->GetData();
    const auto it = npc ? g_bodies.find(npc) : g_bodies.end();
    // only who has just been drawn
    if (it == g_bodies.end() || now - it->second.seen > 120 || all.size() > 30000) continue;
    const Body& body = it->second;
    zCModel* model = npc->GetModel();
    if (!model || model != body.model) continue;
    bones.clear();
    // ice in the shadow is as dark as the body that it sticks in
    const zCOLOR own = npc->lightColorStat;
    const float bright = (own.r * 0.3f + own.g * 0.59f + own.b * 0.11f) / 255,
                open = std::max(shade1[0] * 0.3f + shade1[1] * 0.59f + shade1[2] * 0.11f, 0.05f),  // at night nothing on a body may be lighter than its frost
        dim = 1 - std::clamp(bright / open, 0.45f, 1.0f) * (0.50f + 0.50f * std::clamp((open - 0.30f) / 0.45f, 0.0f, 1.0f));
    static float told = -1;
    if (fabsf(told - open) > 0.2f) {
      told = open;
      Log("ice: light of the body %.2f, of the world %.2f, dimmed by %.2f", bright, open, dim);
    }
    for (const Wound& w : body.wounds) {
      if (w.crystals.empty()) continue;
      const float left = w.left * (w.kind == FROST ? std::clamp((150 - (now - w.born) / 1000.0f) / 50, 0.0f, 1.0f) : 1);
      if (bones.empty())
        for (int i = 0; i < model->nodeList.GetNum(); i++) bones.push_back(BoneOf(npc, model, model->nodeList[i]));
      for (const Crystal& c : w.crystals) {
        if (now <= c.born || c.bone >= (int)bones.size()) continue;
        bool gone = false;
        for (const Cut& cut : body.cuts) gone |= Under(model->nodeList[c.bone], cut.node);
        if (gone) continue;
        const float t = std::min((now - c.born) / 220.0f, 1.0f), grown = (1 - (1 - t) * (1 - t)) * std::min(left * 1.6f, 1.0f);
        if (grown < 0.05f) continue;
        V3 root{};
        for (const Root& r : c.roots)
          if (r.bone < (int)bones.size()) root = root + Go(bones[r.bone], r.at) * r.weight;
        const V3 way = Unit(Turn(bones[c.bone], c.way)), slit = Turn(bones[c.bone], c.slit), side = Unit(slit - way * Dot3(slit, way)), up = Cross3(way, side);
        if (c.shaft) {
          if (left < 0.35f) continue;
          const DWORD set = 0x99FF0000 | (DWORD)(dim * 255);
          auto put = [&](float x, float y, float z, V3 n, float u) { all.push_back(Corner(root + side * x + up * y + way * z, u, z, n, set)); };
          auto quad = [&](float x1, float y1, float x2, float y2, float z1, float z2, V3 n, float u) {
            put(x1, y1, z1, n, u);
            put(x2, y2, z1, n, u);
            put(x1, y1, z2, n, u);
            put(x1, y1, z2, n, u);
            put(x2, y2, z1, n, u);
            put(x2, y2, z2, n, u);
          };
          const float h = c.thick, l = c.length;
          quad(-h, -h, h, -h, -5, l, up * -1, 0.1f);
          quad(h, -h, h, h, -5, l, side, 0.3f);
          quad(h, h, -h, h, -5, l, up, 0.5f);
          quad(-h, h, -h, -h, -5, l, side * -1, 0.7f);
          quad(-2.4f, 0, 2.4f, 0, l - 9, l - 1, up, 2);
          quad(0, -2.4f, 0, 2.4f, l - 9, l - 1, side, 2);
          continue;
        }
        // three rings: in the body, where it breaks, and a small one on top. The top is not level
        const float length = c.length * grown, thick = c.thick, below = length * 0.50f;
        const int sides = 5;
        V3 at[3][5], n[3][5];
        for (int i = 0; i < sides; i++) {
          const float a = i * 6.2832f / sides + c.seed * 3, wild = 0.80f + 0.36f * (0.5f + 0.5f * sinf(c.seed * 90 + i * 2.4f)),
                      high = 0.5f + 0.5f * sinf(a + c.seed * 40);
          const V3 o = side * (cosf(a) * 1.45f) + up * (sinf(a) * 0.80f);
          at[0][i] = root - way * below + o * (thick * wild * 0.80f);
          at[1][i] = root + way * (length * (0.24f + 0.18f * high)) + o * (thick * wild);
          at[2][i] = root + way * (length * (0.33f + 0.18f * high)) + o * (thick * wild * 0.62f);
          const V3 flat_ = Unit(side * (cosf(a) * 0.80f) + up * (sinf(a) * 1.45f));
          n[0][i] = flat_;
          n[1][i] = Unit(flat_ * 0.85f + way * 0.5f);
          n[2][i] = Unit(way + flat_ * 0.35f);
        }
        V3 top{};
        for (const V3& v : at[2]) top = top + v * (1.0f / sides);
        // it has broken off to a blunt edge, not flat
        top = top + way * (thick * (0.55f + 0.3f * c.seed)) + side * (thick * (c.seed - 0.5f) * 0.9f);
        const DWORD set = 0x99000000 | (DWORD)(c.seed * 255) << 16 | (DWORD)(dim * 255);
        auto put = [&](V3 v, V3 normal, float around) {
          const V3 d = v - root;
          all.push_back(Corner(v, around, Dot3(d, way), normal, set));
        };
        for (int i = 0; i < sides; i++) {
          const int j = (i + 1) % sides;
          // broad broken planes, with only a little of the round light. around: the number of the side, and how far along it
          const float a = i + 0.001f, b = i + 0.999f;
          for (int r = 0; r < 2; r++) {
            V3 plane = Unit(Cross3(at[r][j] - at[r][i], at[r + 1][i] - at[r][i]));
            if (Dot3(plane, n[r][i]) < 0) plane = plane * -1;
            auto mix = [&](const V3& soft) { return Unit(plane * 0.40f + soft * 0.60f); };
            put(at[r][i], mix(n[r][i]), a);
            put(at[r + 1][i], mix(n[r + 1][i]), a);
            put(at[r][j], mix(n[r][j]), b);
            put(at[r][j], mix(n[r][j]), b);
            put(at[r + 1][i], mix(n[r + 1][i]), a);
            put(at[r + 1][j], mix(n[r + 1][j]), b);
          }
          V3 cap = Unit(Cross3(at[2][j] - at[2][i], top - at[2][i]));
          if (Dot3(cap, way) < 0) cap = cap * -1;
          put(at[2][i], Unit(cap * 0.4f + n[2][i] * 0.6f), a);
          put(top, Unit(cap * 0.4f + way * 0.6f), a + 0.5f);
          put(at[2][j], Unit(cap * 0.4f + n[2][j] * 0.6f), b);
        }
      }
    }
  }
  return all;
}

// where the last blow has hit, and what it has hit
static V3 g_hitAt{}, g_hitOut{};
static int g_hitStuff = -1;
// tests that are compared with each other always hit the same place
static bool g_exact = false;
// share: how much of the whole life this blow took
struct HurtTime {
  LARGE_INTEGER t;
  HurtTime() { QueryPerformanceCounter(&t); }
  ~HurtTime() {
    if (!IsTest()) return;
    LARGE_INTEGER n, hz;
    QueryPerformanceCounter(&n);
    QueryPerformanceFrequency(&hz);
    Log("TEST hurt took %.2f ms", (n.QuadPart - t.QuadPart) * 1000.0 / hz.QuadPart);
  }
};
// The game counts a blow when a certain picture of the animation is over, and by then the blade may be far beyond the body. So the last pictures are
// searched for the moment in which it was closest to the skin. That one gives the place, the way and the pose that is shown while the blow holds
static oCNpc* g_striker = nullptr;
static Touch* g_strike = nullptr;
static std::vector<std::pair<zCModelNodeInst*, zMAT4>> g_strikePose;
static oCNpc* g_struckWho = nullptr;
static V3 g_drawnOff{};  // how far from its real place the one who is hit is drawn, see Apart
static void Meet(const std::vector<Skin>& skin) {
  g_strikePose.clear();
  const auto it = g_swings.find(g_striker);
  if (!g_strike || it == g_swings.end() || it->second.past.empty()) return;
  // an old pose is drawn where he stands now, so the blade that belongs to it is moved along
  std::vector<Past> past = it->second.past;
  const zMAT4& root = g_striker->trafoObjToWorld;
  for (Past& p : past)
    for (V3* v : { &p.hand, &p.tip }) {
      const float d[3] = { v->x - p.root[0][3], v->y - p.root[1][3], v->z - p.root[2][3] };
      float in[3];
      for (int c = 0; c < 3; c++) in[c] = p.root[0][c] * d[0] + p.root[1][c] * d[1] + p.root[2][c] * d[2];
      float to[3];
      for (int r = 0; r < 3; r++) to[r] = root[r][0] * in[0] + root[r][1] * in[1] + root[r][2] * in[2] + root[r][3];
      *v = V3{ to[0], to[1], to[2] } - g_drawnOff;
    }
  const double now = Marks_Time();
  const V3 last = g_strike->a, lastTip = g_strike->b;
  float best = 1e12f, bestT = 0;
  int at = -1;
  const int count = (int)past.size();
  auto near_ = [&](const Touch& t) {
    float d = 1e12f;
    for (const Skin& s : skin)
      if (s.mesh && s.bone >= 0) {
        const V3 v = s.at - OnLine(t, s.at);
        d = std::min(d, Dot3(v, v));
      }
    return sqrtf(d);
  };
  const float late = near_(*g_strike);
  for (int i = count - 1; i >= 0; i--) {
    if (now - past[i].at > 0.10 && i < count - 2) break;
    const V3 h1 = i + 1 < count ? past[i + 1].hand : last, t1 = i + 1 < count ? past[i + 1].tip : lastTip;
    for (int k = 0; k < 4; k++) {
      const float f = k / 4.0f;
      Touch t{ past[i].hand + (h1 - past[i].hand) * f, past[i].tip + (t1 - past[i].tip) * f, {} };
      const float d = near_(t);
      if (d < best - 0.3f) {
        best = d;
        at = i;
        bestT = f;
        *g_strike = { t.a, t.b, g_strike->move };
      }
    }
  }
  if (at < 0 || best > late - 2) {
    *g_strike = { last, lastTip, g_strike->move };
    if (IsTest()) Log("TEST meet: now is the best, %.0f cm", late);
    return;
  }
  const V3 h1 = at + 1 < count ? past[at + 1].tip : lastTip, way = h1 - past[at].tip;
  if (Dot3(way, way) > 9) g_strike->move = Unit(way);
  g_strikePose = past[at].pose;
  if (at + 1 < count && past[at + 1].pose.size() == g_strikePose.size())
    for (size_t n = 0; n < g_strikePose.size(); n++)
      for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) g_strikePose[n].second[r][c] += (past[at + 1].pose[n].second[r][c] - g_strikePose[n].second[r][c]) * bestT;
  if (IsTest())
    Log("TEST meet: %.0f ms ago the blade was %.0f cm from the skin, now it is %.0f, way %.2f %.2f %.2f", (now - past[at].at) * 1000, best, late,
        g_strike->move.x, g_strike->move.y, g_strike->move.z);
}
static void MakeRoom(Body& body) {
  while (body.wounds.size() > kMost) {
    // the smallest one makes room, never the newest: the marks of a long fight stay
    size_t old = 0;
    float least = 1e9f;
    for (size_t k = 0; k + 1 < body.wounds.size(); k++) {
      const Wound& o = body.wounds[k];
      const float much = o.kind == STUMP ? 1e8f : o.size * (0.2f + o.heavy) * o.left;
      if (much < least) {
        least = much;
        old = k;
      }
    }
    body.wounds.erase(body.wounds.begin() + old);
  }
}
static void Hurt(oCNpc* npc, int kind, V3 from, float share, float high, const Touch* touch = nullptr, bool deadly = false) {
  HurtTime time_;
  zCModel* model = npc->GetModel();
  if (!model) return;
  static std::vector<Skin> skin;
  static std::vector<Bone> bones;
  skin.clear();
  SkinOf(npc, model, skin, bones);
  if (skin.empty()) return;
  const zTBBox3D& b = npc->bbox3D;
  const V3 size{ b.maxs[0] - b.mins[0], b.maxs[1] - b.mins[1], b.maxs[2] - b.mins[2] };
  const float scale = std::clamp(std::max({ size.x, size.y, size.z }) / 180, 0.45f, 2.2f);
  const V3 source = from;
  // the height of the blade, or by chance
  if (touch) {
    from = OnLine(*touch, { (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 });
    high = std::clamp((from.y - b.mins[1]) / std::max(size.y, 1.0f), 0.15f, 0.92f);
  }
  if (high < 0) high = 0.45f + 0.45f * Chance();
  const float wild = g_exact ? 0 : 0.35f;
  const V3 aim{ (b.mins[0] + b.maxs[0]) / 2 + (Chance() - 0.5f) * size.x * wild, b.mins[1] + size.y * high,
                (b.mins[2] + b.maxs[2]) / 2 + (Chance() - 0.5f) * size.z * wild };
  from.y = aim.y + std::clamp(from.y - aim.y, -60.0f, 60.0f);
  const V3 way = Unit(aim - from);
  const Skin* hit = nullptr;
  float best = 1e9f;
  // spells go for the body, not for the mouth
  std::vector<char> heads(bones.size(), 0);
  if (kind == BURN || kind == FROST || kind == SHOCK || kind == PIERCE)
    for (size_t i = 0; i < heads.size(); i++) {
      const char* name = model->nodeList[(int)i]->protoNode ? model->nodeList[(int)i]->protoNode->nodeName.ToChar() : nullptr;
      if (name)
        for (const char* part : { "HEAD", "JAW", "MOUTH", "NECK", "TONGUE", "MAUL", "KIEFER", "SCHNABEL", "ZUNGE", "KOPF", "PONYTAIL" })
          heads[i] |= strstr(name, part) != nullptr;
    }
  const V3 trunk{ (b.mins[0] + b.maxs[0]) / 2, b.mins[1] + (b.maxs[1] - b.mins[1]) * 0.66f, (b.mins[2] + b.maxs[2]) / 2 };
  for (const Skin& s : skin) {
    if (s.bone < 0) continue;
    const V3 to = s.at - from;
    const float along = Dot3(to, way);
    const V3 off = to - way * along;
    // what flies is aimed at the trunk, not at the snout that is in front of it
    const V3 in = s.at - trunk;
    const float score = sqrtf(Dot3(off, off)) + along * 0.35f + sqrtf(Dot3(in, in)) * 0.40f + (1 + Dot3(s.out, way)) * 110 + (heads[s.bone] ? 90 : 0);
    if (score >= best) continue;
    // what is behind a leg or below the head cannot be hit from there
    int before = 0;
    for (const Skin& o : skin) {
      const V3 d = o.at - s.at;
      const float a = Dot3(d, way);
      if (a > -22 * scale) continue;
      const V3 r = d - way * a;
      if (Dot3(r, r) < 81 * scale * scale) before++;
    }
    const float hidden = score + std::min(before, 4) * 18.0f;
    if (hidden < best) {
      best = hidden;
      hit = &s;
    }
  }
  if (touch && touch == g_strike) Meet(skin);
  // The place where the blade is now, on the side that it comes from. The game counts some blows that go past: they land where the blade points
  const Skin* const aimed = hit;
  if (touch) {
    best = 1e9f;
    // The blade swings in a plane, and it meets the side that it comes from first: from above the back, from the left the left side
    const V3 mid{ (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 }, plane = Cross3(touch->b - touch->a, touch->move);
    const bool swings = Dot3(plane, plane) > 100;
    const V3 facing = Unit(V3{ mid.x - source.x, 0, mid.z - source.z });
    const V3 n = swings ? Unit(plane) : V3{};
    for (const Skin& s : skin) {
      if (s.bone < 0) continue;
      const V3 d = s.at - OnLine(*touch, s.at);
      // and rather the side that faces the one who strikes
      const V3 blade = touch->b - touch->a;
      const float part = Dot3(s.at - touch->a, blade) / std::max(Dot3(blade, blade), 1.0f);
      const float score = std::max(0.6f - part, 0.0f) * 40 + Dot3(s.at - mid, facing) * 0.20f + sqrtf(Dot3(d, d)) * (swings ? 1.5f : 1) +
                          fabsf(Dot3(s.at - touch->b, n)) * 0.35f + Dot3(s.at - mid, touch->move) * 0.30f +
                          (Dot3(s.out, Unit(s.at - source)) > 0.25f ? 30 : 0) + (Dot3(s.out, touch->move) > 0.3f ? 15 : 0);
      if (score < best) {
        best = score;
        hit = &s;
      }
    }
  }
  if (!hit) return;
  if (touch) {
    const V3 d = hit->at - OnLine(*touch, hit->at);
    if (Dot3(d, d) > 150 * 150) {
      touch = nullptr;
      if (aimed) hit = aimed;
    }
  }
  // between the corners: they are far apart
  Skin place = *hit;
  if (touch) {
    V3 d = OnLine(*touch, hit->at) - hit->at;
    d = d - hit->out * Dot3(d, hit->out);
    const float l = sqrtf(Dot3(d, d)), most = 9 * scale;
    place.at = hit->at + d * (l > most ? most / l : 1) * 0.6f;
  }
  hit = &place;
  if (g_woundWorld != Scene_Known()) {
    g_woundWorld = Scene_Known();
    g_bodies.clear();
  }
  Body& body = g_bodies[npc];
  if (!touch && IsTest()) Log("TEST place: no blade near, height %.2f", high);
  g_hitAt = hit->at;
  g_hitOut = hit->out;
  if (body.model != model) {
    body.wounds.clear();
    body.cuts.clear();
  }
  body.model = model;
  body.instance = npc->GetInstance();
  body.life = npc->GetAttribute(0);
  if (deadly) body.died = GetTickCount64();
  if (body.wounds.empty()) {
    const zSTRING name = model->GetVisualName();
    const char* n = name.ToChar();
    body.dry = false;
    for (const char* part : { "GOLEM", "GOL_", "SKE", "GHOST", "GEIST" }) body.dry |= n && strstr(n, part);
  }
  g_hitStuff = StuffOf(npc);
  const float wide[] = { 20, 5, 22, 21, 25, 21, 30, 10 };
  // armour takes some of a blow: 1 = the heaviest. A head has none
  body.person = 0;
  float iron = 0;
  if (npc->IsHuman()) {
    oCItem* const armour = npc->GetEquippedArmor();
    iron = armour ? std::clamp((armour->protection[oEDamageIndex_Edge] - 25) / 75.0f, 0.0f, 1.0f) : 0;
    body.person = 1 + iron * 0.98f;
    const char* part = model->nodeList[hit->bone]->protoNode ? model->nodeList[hit->bone]->protoNode->nodeName.ToChar() : nullptr;
    if (part && strstr(part, "HEAD")) iron = 0;
    if (iron > 0.45f) g_hitStuff = STUFF_IRON;
  }
  // a scratch stays a scratch, and a blow that takes all of the life opens the body
  const float strong = 0.30f + 1.25f * powf(std::clamp(share, 0.0f, 1.0f), 0.6f);
  Wound w{};
  w.kind = kind;
  w.bone = model->nodeList[hit->bone];
  w.size = wide[kind] * scale * (kind == BURN || kind == FROST ? 0.65f + 0.35f * strong : strong);
  // a blade opens a hand of skin, not the whole way round
  if (kind == SLASH) w.size = std::min(w.size, (9 + 5 * std::clamp(share * 2, 0.0f, 1.0f)) * scale);
  w.seed = Chance() * 0.95f;
  w.heavy = std::clamp(share * 1.6f * (kind == BURN || kind == SHOCK || kind == FROST ? 1 : 1 - (kind == BLUNT ? 0.2f : 0.5f) * iron), 0.0f, 1.0f);
  w.born = GetTickCount64();
  const Bone& bone = bones[hit->bone];
  // How thick the body is all along the wound, not only where it was hit: a cut that begins at the shoulder may run over the neck
  float thick = 60;
  {
    std::vector<const Skin*> around;
    const float wide2 = std::max(w.size * 0.9f, 8 * scale) * std::max(w.size * 0.9f, 8 * scale);
    for (const Skin& s : skin) {
      const V3 d = s.at - hit->at;
      if (Dot3(s.out, hit->out) > 0.4f && Dot3(d, d) < wide2 && Dot3(d, hit->out) < 5 * scale) around.push_back(&s);
    }
    std::vector<float> all;
    const size_t step = around.size() / 24 + 1;
    auto through = [&](V3 from) {
      float t = 60;
      for (const Skin& s : skin) {
        if (Dot3(s.out, hit->out) > -0.2f) continue;
        const V3 d = s.at - from;
        const float in = -Dot3(d, hit->out);
        if (in < 2 || in > t) continue;
        const V3 r = d + hit->out * in;
        if (Dot3(r, r) < 64 * scale * scale) t = in;
      }
      return t;
    };
    all.push_back(through(hit->at));
    for (size_t i = 0; i < around.size(); i += step) all.push_back(through(around[i]->at));
    std::sort(all.begin(), all.end());
    thick = all[all.size() / (kind == BLUNT ? 2 : 4)];
  }
  const char* const name = w.bone->protoNode ? w.bone->protoNode->nodeName.ToChar() : nullptr;
  const bool head = name && (strstr(name, "HEAD") || (npc->IsHuman() && strstr(name, "NECK")));
  const float stout = std::clamp((thick / scale - 14) / 16, 0.0f, 1.0f);
  w.cap = std::clamp(thick * (kind == BLUNT ? (npc->IsHuman() ? 0.13f + 0.14f * stout : 0.26f + 0.10f * stout) : 0.18f + 0.24f * stout), 1.2f,
                     kind == BLUNT ? (npc->IsHuman() ? 7.0f : 9.0f) : 10.0f);
  if (head) w.cap = std::min(w.cap, (npc->IsHuman() ? 2.2f : 3.5f) * scale);
  // on a neck or an arm a cut is short and narrow as well. slim: also later, when more blows widen it
  auto slim = [&](const Wound& a) { return (a.kind == SLASH || a.kind == CLAW) && a.cap < 3.2f * scale; };
  if (slim(w)) {
    w.heavy = std::min(w.heavy, 0.38f);
    w.size = std::min(w.size, 11 * scale);
  }
  // blows at the same place tear it open. So close to an old wound of the same kind there is no new one
  Wound* open = nullptr;
  float closest2 = (kind == SLASH ? 270 : 100) * scale * scale;
  if (kind == SLASH || kind == BLUNT || kind == CLAW)
    for (Wound& old : body.wounds)
      if (old.kind == kind) {
        const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
        if (Dot3(off, off) < closest2) {
          closest2 = Dot3(off, off);
          open = &old;
        }
      }
  if (kind != BURN && kind != FROST && kind != SHOCK)
    for (Wound& old : body.wounds) {
      if (old.kind == BURN || old.kind == FROST || old.kind == SHOCK || old.kind == STUMP) continue;
      const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
      if (&old == open) {
        old.heavy = std::min(old.heavy + w.heavy * 0.75f, 1.0f);
        old.size = std::min(old.size * 1.10f, old.kind == SLASH ? 15 * scale : wide[old.kind] * scale * 1.6f);
        old.left = old.goal = std::max(old.left, 0.9f);
        if (slim(old)) {
          old.heavy = std::min(old.heavy, 0.45f);
          old.size = std::min(old.size, 13 * scale);
        }
      } else if (Dot3(off, off) < old.size * old.size * 0.8f) {
        old.heavy = std::min(old.heavy + w.heavy * 0.35f, 1.0f);
        old.size = std::min(old.size * 1.12f, old.kind == SLASH ? 15 * scale : wide[old.kind] * scale * 1.6f);
        if (slim(old)) {
          old.heavy = std::min(old.heavy, 0.45f);
          old.size = std::min(old.size, 13 * scale);
        }
      }
    }
  // a blade goes from one side down to the other
  const V3 side = Unit(Cross3({ 0, 1, 0 }, hit->out));
  const float lean = (Chance() - 0.5f) * 1.9f;
  const V3 up = Cross3(hit->out, side);
  V3 along = side * cosf(lean) + up * sinf(lean);
  // a cut runs where the way of the blade meets the skin
  if (touch && Dot3(touch->move, touch->move) > 0.5f) {
    const V3 cut2 = Cross3(Cross3(touch->b - touch->a, touch->move), hit->out);
    if (Dot3(cut2, cut2) > 1) along = Unit(cut2);
  }
  // and a shaft leaves its own length
  if (touch && kind == BLUNT) {
    V3 shaft = touch->b - touch->a;
    shaft = shaft - hit->out * Dot3(shaft, hit->out);
    if (Dot3(shaft, shaft) > 25) along = Unit(shaft);
  }
  // Fire and frost that go on make their wound larger, not new ones: there are at most three of a kind, and then the closest one takes it
  if (kind == BURN || kind == FROST) {
    Wound* near_ = nullptr;
    float closest = 1e12f;
    int same = 0;
    for (Wound& old : body.wounds)
      if (old.kind == kind) {
        same++;
        const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
        if (Dot3(off, off) < closest) {
          closest = Dot3(off, off);
          near_ = &old;
        }
      }
    if (near_ && (same >= 3 || closest < near_->size * near_->size * 1.2f)) {
      near_->size = std::min(near_->size * 1.08f, wide[kind] * scale * 1.5f);
      near_->heavy = std::min(near_->heavy + w.heavy * 0.6f, 1.0f);
      if (kind == FROST && near_->heavy >= 0.14f && (near_->crystals.empty() || near_->crystals.size() < 2 + (size_t)(near_->heavy * 3))) {
        const auto old = std::find_if(bones.begin(), bones.end(), [&](const Bone& b2) { return model->nodeList[(int)(&b2 - bones.data())] == near_->bone; });
        if (old != bones.end())
          Freeze(*near_, skin, bones, (int)(old - bones.begin()), Go(*old, { near_->at[0], near_->at[1], near_->at[2] }),
                 Unit(Turn(*old, { near_->out[0], near_->out[1], near_->out[2] })), Unit(Turn(*old, { near_->along[0], near_->along[1], near_->along[2] })), 1,
                 scale);
      }
      // it is as cold as in the beginning, but its ice does not grow again
      if (kind == FROST) near_->born = w.born - 3000;
      else near_->born = w.born;
      return;
    }
  }
  const V3 at = Back(bone, hit->at - V3{ bone.m[0][3], bone.m[1][3], bone.m[2][3] }), out = Unit(Back(bone, hit->out)), cut = Unit(Back(bone, along));
  memcpy(w.at, &at, 12);
  memcpy(w.out, &out, 12);
  memcpy(w.along, &cut, 12);
  // only a club moves the whole side of a body, a blade opens it: see Pit in Round.cpp
  const float reach = std::max(w.size * 1.5f, 14 * scale),
              deep = body.dry ? 0
                              : std::min(kind == BLUNT ? w.size * 0.28f * (0.15f + 0.85f * w.heavy) : 0.5f + 0.4f * w.heavy, std::min(4.0f, w.cap * 0.4f)) *
                                    (open ? 0.25f : 1.0f);
  if (kind == PIERCE && !body.dry) {
    Crystal c{};
    c.bone = hit->bone;
    c.shaft = true;
    c.length = 30 + 8 * Chance();
    c.thick = 0.55f;
    c.seed = 1;
    c.born = w.born;
    const V3 flown = touch ? Unit(touch->a - touch->b) : Unit(source - hit->at);
    c.way = Unit(Back(bone, Unit(flown + hit->out * 0.25f)));
    c.slit = Unit(Back(bone, along));
    c.roots.push_back({ hit->bone, 1, Back(bone, hit->at - V3{ bone.m[0][3], bone.m[1][3], bone.m[2][3] }), {} });
    w.crystals.push_back(std::move(c));
  }
  if (kind == FROST && w.heavy >= 0.14f) Freeze(w, skin, bones, hit->bone, hit->at, hit->out, along, 2 + (int)(2.4f * w.heavy), scale);
  if (kind != BURN && kind != SHOCK && !body.dry) {
    for (const Skin& s : skin) {
      if (!s.mesh) continue;
      const V3 d = s.at - hit->at;
      const float r = Dot3(d, d) / (reach * reach);
      // what is far in front of it is a hand or an arm
      if (r >= 1 || Dot3(s.out, hit->out) < 0 || Dot3(d, hit->out) > 5 * scale) continue;
      const V3 push = hit->out * (-deep * (1 - r) * (1 - r));
      for (int i = 0; i < s.count; i++) {
        const int offset = s.first + i * 17;
        const int k = s.mesh->vertWeightStream[offset + 16];
        if (k >= (int)bones.size()) continue;
        const V3 by = Back(bones[k], push);
        w.dents.push_back({ s.mesh, offset, { by.x, by.y, by.z } });
      }
    }
  }
  if (IsTest())
    Log("TEST wound %s on %s: size %.1f, %d corners pushed, %.0f %.0f %.0f, box %.0f..%.0f %.0f..%.0f %.0f..%.0f, dry %d", kNames[kind],
        w.bone->protoNode ? w.bone->protoNode->nodeName.ToChar() : "?", w.size, (int)w.dents.size(), hit->at.x, hit->at.y, hit->at.z, b.mins[0], b.maxs[0],
        b.mins[1], b.maxs[1], b.mins[2], b.maxs[2], body.dry);
  if (IsTest() && touch) {
    const V3 d = hit->at - OnLine(*touch, hit->at);
    Log("TEST place: %.0f cm from the blade, at %.0f %.0f %.0f, height %.2f of the body, %.0f cm to the side that the blow came from, across %.2f %.2f %.2f",
        sqrtf(Dot3(d, d)), hit->at.x, hit->at.y, hit->at.z, (hit->at.y - b.mins[1]) / std::max(size.y, 1.0f),
        -Dot3(hit->at - V3{ (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 }, touch->move), along.x, along.y, along.z);
  }
  // the oldest one makes room
  // the last blow of a blade takes a limb with it, if it was heavy enough. Then that is the wound, and there is no second one
  if (IsTest() && deadly) Log("TEST deadly: kind %d, share %.2f, hit bone %d", (int)kind, share, hit->bone);
  // a person only if he really dies of it. Most are beaten to the ground, and get up again
  const V3 swept = touch ? touch->move : Unit(hit->at - from);
  if (deadly && kind == SLASH && share > 0.12f &&
      (npc->IsHuman() ? g_dies && SeverPerson(npc, body, model, skin, bones, hit->at, swept, share)
                      : Sever(npc, body, model, skin, bones, hit->bone, hit->at, swept, share))) {
    g_hitAt = g_mouth;
    g_severed = true;
    if (zCModelNodeInst* const stays = body.cuts.back().stays) {
      const Bone b = BoneOf(npc, model, stays);
      g_struck = { stays, Back(b, g_mouth - V3{ b.m[0][3], b.m[1][3], b.m[2][3] }) };
    }
    return;
  }
  const bool flesh = kind != BURN && kind != FROST && kind != SHOCK && !body.dry;
  // also a small wound of a strong animal must be seen on the ground
  const float bleeds = std::max(share, kind == BLUNT ? 0.22f : 0.40f);
  if (flesh) Bleed(hit->at + hit->out * 2, hit->out, touch ? touch->move : V3{}, bleeds, (int)((kind == BLUNT ? 0 : 2) + (kind == BLUNT ? 45 : 95) * bleeds));
  {
    const Wound& o = open ? *open : w;
    g_struck = { o.bone, { o.at[0], o.at[1], o.at[2] } };
    if (open) g_hitAt = Go(BoneOf(npc, model, o.bone), g_struck.at);
  }
  if (open) open->dents.insert(open->dents.end(), w.dents.begin(), w.dents.begin() + (open->dents.size() < 200 ? w.dents.size() : 0));
  else body.wounds.push_back(std::move(w));
  MakeRoom(body);
}
void Wounds_Test(oCNpc* npc, int kind, const float from[3], float high, float share) {
  char v[16] = {};
  // on a sheet the wounds are some seconds old at once
  g_exact = share >= 0;
  if (share >= 0) {
    Hurt(npc, kind, { from[0], from[1], from[2] }, share, high);
    for (Wound& w : g_bodies[npc].wounds) {
      w.born = GetTickCount64() - 2000;
      for (Crystal& c : w.crystals) c.born = w.born;
    }
    return;
  }
  share = GetEnvironmentVariableA("ZVISUALS_SHARE", v, sizeof(v)) > 0 ? (float)atof(v) : 0.45f;
  if (kind == 24) {
    // a blade that comes straight down
    const zVEC3 p = npc->GetPositionWorld();
    const V3 f{ from[0], from[1], from[2] }, way = Unit(V3{ p[0] - f.x, 0, p[2] - f.z });
    Touch t;
    t.a = V3{ p[0], p[1] + 10, p[2] } - way * 110;
    t.b = t.a + way * 90;
    t.move = { 0, -1, 0 };
    Hurt(npc, SLASH, f, share, -1, &t, false);
    return;
  }
  Hurt(npc, kind % 10, { from[0], from[1], from[2] }, share, high, nullptr, kind >= 10);
}

// the kind of a spell, by the name that its effects have in the scripts
static int SpellKind(int spell) {
  static std::unordered_map<int, int> known;
  const auto it = known.find(spell);
  if (it != known.end()) return it->second;
  int kind = BURN;
  zCPar_Symbol* names = zCParser::GetParser()->GetSymbol(zSTRING("SPELLFXINSTANCENAMES"));
  if (names && spell >= 0 && spell < (int)names->ele) {
    zSTRING name;
    names->GetValue(name, spell);
    std::string text = name.ToChar() ? name.ToChar() : "";
    for (char& c : text) c = (char)toupper(c);
    for (const char* part : { "ICE", "FROST", "FREEZ", "WATER", "GEYSER", "COLD" })
      if (text.find(part) != std::string::npos) kind = FROST;
    for (const char* part : { "LIGHTN", "THUNDER", "CHAIN", "ZAP", "BELIAR", "STORM" })
      if (text.find(part) != std::string::npos && kind != FROST) kind = SHOCK;
    if (text.find("FIST") != std::string::npos || text.find("WIND") != std::string::npos) kind = BLUNT;
    if (IsTest()) Log("TEST spell %d %s: %s", spell, text.c_str(), kNames[kind]);
  }
  return known[spell] = kind;
}

// ---------------------------------------------------------------- bodies that answer
// A blow bends two bodies: whoever is hit gives way in neck, head and back, and whoever strikes leans so far that the blade is really where the wound is.
// Only the bones of the picture are turned, after the animation has set them. Before the next one they are as they were
struct Bow {
  oCNpc* npc;
  bool strikes;
  double since;
  V3 axis, way;
  float turn;
  V3 aim;
  bool told;
  double freed = 0;
  std::vector<std::pair<zCModelNodeInst*, zMAT4>> pose;
  V3 armAxis{};
  float arm = 0;
  oCNpc* by = nullptr;
  V3 pin{}, slip{};
  V3 dipAxis{};
  float dip = 0;
  bool lock = false;
  V3 pin0{};
  float roll = 0, last = 0.12f;
  mutable V3 held{};
  float face = 9;
  mutable float heldTurn = 0;
  float turned = 0;
};
// Two blades that meet stay together for a tenth of a second: the one that strikes slides down to the guard of the other one, pushes him back and glances off
struct Lock {
  oCNpc *def, *att;
  double since;
  V3 at, guard, way, back;
  int stage;
  bool player, heavy;
  int shown;
  bool lit = false;
};
static std::vector<Lock> g_locks;
static constexpr float kLock = 0.12f;
static float Eased(float k) {
  k = std::clamp(k, 0.0f, 1.0f);
  return k * k * (3 - 2 * k);
}
static V3 LockBack(const Lock& l, float t) { return l.back * (5 * Eased((t - 0.04f) / 0.09f)); }
static V3 LockAt(const Lock& l, float t) {
  t = std::min(t, kLock);
  return l.at + l.guard * (t < 0.05f ? t / 0.05f * 5 : 5 + (t - 0.05f) / 0.07f * 8) + l.way * (1.5f * Eased(t / 0.05f)) + LockBack(l, t);
}
static const Lock* LockOf(const oCNpc* npc) {
  for (const Lock& l : g_locks)
    if (l.def == npc || l.att == npc) return &l;
  return nullptr;
}
static std::vector<Bow> g_bows;
static V3 PinnedFrom(const Bow& b, const zCVob* vob) {
  const V3 d = b.pin - V3{ vob->trafoObjToWorld[0][3], vob->trafoObjToWorld[1][3], vob->trafoObjToWorld[2][3] };
  const float l = sqrtf(Dot3(d, d));
  // farther than one can reach: he has been put somewhere else
  return l < 60 ? d : l < 220 ? d * (60 / l) : V3{};
}
// The game moves whoever strikes on with the next picture, by a hand, and only his blade would stay. All of him stays, and comes after within 0.12 s
static V3 SlipOf(const zCVob* vob) {
  for (const Bow& b : g_bows)
    if (b.strikes && (const zCVob*)b.npc == vob) {
      if (!b.freed) {
        // while the world is drawn he stands at his pin already, and there would be nothing left of it
        const V3 d = PinnedFrom(b, vob);
        if (!g_moved) b.held = d;
        return d;
      }
      const float k = std::clamp(1 - (float)(Marks_Time() - b.freed) / b.last, 0.0f, 1.0f);
      return b.slip * (k * k * (3 - 2 * k));
    }
  return {};
}
// The game also turns him, in Gothic II at once to the next enemy. As long as his blade is in this one he looks where he looked
static float FaceOf(const zCVob* vob) { return atan2f(vob->trafoObjToWorld[0][2], vob->trafoObjToWorld[2][2]); }
static float TurnOf(const zCVob* vob) {
  for (const Bow& b : g_bows)
    if (b.strikes && (const zCVob*)b.npc == vob && b.face < 8) {
      if (b.freed) {
        const float k = std::clamp(1 - (float)(Marks_Time() - b.freed) / b.last, 0.0f, 1.0f);
        return b.turned * (k * k * (3 - 2 * k));
      }
      float d = b.face - FaceOf(vob);
      d -= 6.2831853f * floorf(d / 6.2831853f + 0.5f);
      if (fabsf(d) < 0.002f) d = 0;
      if (!g_moved) b.heldTurn = d;
      return d;
    }
  return 0;
}
static bool Bowed(const oCNpc* npc) {
  for (const Bow& b : g_bows)
    if (b.npc == npc && b.strikes) return true;
  return false;
}
struct Bent {
  zCModelNodeInst* node;
  zMAT4 was;
};
static std::unordered_map<zCModel*, std::vector<Bent>> g_bent;
static zCModelNodeInst* NodeWith(zCModel* model, const char* part) {
  for (int i = 0; i < model->nodeList.GetNum(); i++) {
    zCModelNodeInst* n = model->nodeList[i];
    const char* name = n && n->protoNode ? n->protoNode->nodeName.ToChar() : nullptr;
    if (name && strstr(name, part)) return n;
  }
  return nullptr;
}
static V3 JointOf(oCNpc* npc, zCModel* model, zCModelNodeInst* n) {
  const Bone b = BoneOf(npc, model, n);
  return { b.m[0][3], b.m[1][3], b.m[2][3] };
}
static void TurnNode(oCNpc* npc, zCModel* model, zCModelNodeInst* n, V3 axis, float angle) {
  if (!n || !n->parentNode || fabsf(angle) < 0.002f) return;
  const V3 a = Unit(Back(BoneOf(npc, model, n->parentNode), axis));
  const float c = cosf(angle), s = sinf(angle), k = 1 - c;
  const float r[3][3] = { { c + a.x * a.x * k, a.x * a.y * k - a.z * s, a.x * a.z * k + a.y * s },
                          { a.y * a.x * k + a.z * s, c + a.y * a.y * k, a.y * a.z * k - a.x * s },
                          { a.z * a.x * k - a.y * s, a.z * a.y * k + a.x * s, c + a.z * a.z * k } };
  std::vector<Bent>& bent = g_bent[model];
  if (std::none_of(bent.begin(), bent.end(), [&](const Bent& b) { return b.node == n; })) bent.push_back({ n, n->trafo });
  const zMAT4 m = n->trafo;
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) n->trafo[i][j] = r[i][0] * m[0][j] + r[i][1] * m[1][j] + r[i][2] * m[2][j];
}
static void Straighten(zCModel* model) {
  const auto it = g_bent.find(model);
  if (it == g_bent.end()) return;
  for (const Bent& b : it->second)
    for (int i = 0; i < model->nodeList.GetNum(); i++)
      if (model->nodeList[i] == b.node) b.node->trafo = b.was;
  g_bent.erase(it);
}
// how far the back may turn towards the wound: a little, and more only if the blade is still far away
static float Reach(V3 u, V3 v) {
  const V3 d = v - u;
  return sqrtf(Dot3(d, d)) > 16 ? 0.36f : 0.21f;
}
static void Bow_Add(oCNpc* npc, oCNpc* by, const Touch& touch, V3 at, float much, bool gives = true) {
  if (g_set.shake <= 0) return;
  if (g_bows.size() > 24) g_bows.erase(g_bows.begin());
  const double now = Marks_Time();
  if (npc && much > 0) {
    // As long as the blade is in him he keeps the pose in which it met him. The game changes it at once, and he would jump out of the blade
    g_bows.erase(std::remove_if(g_bows.begin(), g_bows.end(), [&](const Bow& b) { return b.npc == npc && !b.strikes; }), g_bows.end());
    Bow b{ npc, false, now, {}, touch.move, gives ? much : 0, at, false };
    b.by = by;
    if (zCModel* m = by ? npc->GetModel() : nullptr)
      for (int i = 0; i < m->nodeList.GetNum(); i++)
        if (m->nodeList[i]) b.pose.push_back({ m->nodeList[i], m->nodeList[i]->trafo });
    g_bows.push_back(std::move(b));
  }
  if (!by || !by->GetModel()) return;
  zCModel* model = by->GetModel();
  zCModelNodeInst* back = NodeWith(model, "SPINE1");
  if (!back) return;
  const V3 p = JointOf(by, model, back), u = OnLine(touch, at) - p, v = at - p, x = Cross3(u, v);
  const float lu = sqrtf(Dot3(u, u)), lv = sqrtf(Dot3(v, v)), l = sqrtf(Dot3(x, x));
  if (lu < 5 || lv < 5) return;
  // one swing that goes through two bodies stays where it met the first
  g_bows.erase(std::remove_if(g_bows.begin(), g_bows.end(), [&](const Bow& b) { return b.npc == by && b.strikes; }), g_bows.end());
  // when no earlier picture was better, or none is known, he holds what he does now
  if (g_strikePose.empty() && by->GetModel()) {
    zCModel* const m = by->GetModel();
    for (int i = 0; i < m->nodeList.GetNum(); i++)
      if (m->nodeList[i]) g_strikePose.push_back({ m->nodeList[i], m->nodeList[i]->trafo });
  }
  g_bows.push_back({ by,
                     true,
                     now,
                     l > 1 ? x * (1 / l) : V3{ 0, 1, 0 },
                     {},
                     l > 1 ? std::min(acosf(std::clamp(Dot3(u, v) / (lu * lv), -1.0f, 1.0f)), Reach(u, v)) : 0,
                     at,
                     false,
                     0,
                     g_strikePose });
  g_bows.back().face = FaceOf(by);
  g_bows.back().pin = { by->trafoObjToWorld[0][3], by->trafoObjToWorld[1][3], by->trafoObjToWorld[2][3] };
}
// Whoever strikes runs on, and would stand in the middle of the one who was hit. That one is drawn a little farther away until there is room again
struct Apart {
  oCNpc* npc;
  double since, then;
  V3 off;
  oCNpc* from;
  V3 pin{};
  bool pinned = false;
  V3 asked{ 1e9f, 0, 0 };
  float lower = 0;
  V3 tip{};
  float thick = 0;
  bool told = false;
  zCModelNodeInst* woundBone = nullptr;
  V3 woundAt{};
};
static bool Holds(oCNpc* by) {
  for (const Bow& b : g_bows)
    if (b.npc == by && b.strikes && !b.freed && Marks_Time() - b.since < 0.40) return true;
  return false;
}
// An animal that fights the player runs into him, and the game lets both stand in one place. As long as it does it keeps a little away in the picture
static bool Pressing(oCNpc* npc) {
  if (g_set.shake <= 0 || !oCNpc::player || npc == oCNpc::player || npc->IsHuman() || npc->GetAttribute(0) <= 0 || !npc->GetWeaponMode()) return false;
  const zVEC3 d = npc->GetPositionWorld() - oCNpc::player->GetPositionWorld();
  return d[0] * d[0] + d[2] * d[2] < 300.0f * 300.0f && fabsf(d[1]) < 150;
}
static std::vector<Apart> g_aparts;
static void LiesOff(oCNpc* npc, V3& off, bool& moved) {
  for (const Apart& a : g_aparts)
    if (a.npc == npc) {
      off = a.off;
      moved = true;
    }
}
bool Wounds_Apart(int i, const void*& who, float off[3], float& turn) {
  turn = 0;
  if (const int j = i - (int)g_aparts.size(); j >= 0) {
    if (j >= (int)g_bows.size()) return false;
    const V3 s = g_bows[j].strikes ? SlipOf(g_bows[j].npc) : V3{};
    if (g_bows[j].strikes) turn = TurnOf(g_bows[j].npc);
    who = g_bows[j].npc;
    off[0] = s.x;
    off[1] = s.y;
    off[2] = s.z;
    return true;
  }
  who = g_aparts[i].npc;
  off[0] = g_aparts[i].off.x;
  off[1] = g_aparts[i].off.y;
  off[2] = g_aparts[i].off.z;
  return true;
}
static bool Close(oCNpc* npc) {
  if (!oCNpc::player) return false;
  const zVEC3 d = npc->GetPositionWorld() - oCNpc::player->GetPositionWorld();
  return d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 1500.0f * 1500.0f;
}
// how far he has to go so that his head, neck and shoulders are not inside of the other one. The joint of a head is not its nose
static V3 Room(oCNpc* npc, zCModel* model, oCNpc* from, bool blow) {
  const zVEC3 me = from->GetPositionWorld(), it = npc->GetPositionWorld();
  const V3 way = Unit(V3{ it[0] - me[0], 0, it[2] - me[2] });
  static const char* const kPart[] = { "HEAD", "NECK", "SPINE1" };
  const bool person = npc->IsHuman();
  const float want[3] = { person ? 58.0f : blow ? 92.0f : 82.0f, person ? 55.0f : 76.0f, person ? 55.0f : blow ? 72.0f : 64.0f };
  float need = 0;
  for (int i = 0; i < 3; i++)
    if (zCModelNodeInst* n = NodeWith(model, kPart[i])) {
      const V3 h = JointOf(npc, model, n);
      const float x = h.x - me[0], z = h.z - me[2], along = x * way.x + z * way.z;
      need = std::max(need, want[i] - (along > 0 ? sqrtf(x * x + z * z) : along));
    }
  return way * std::clamp(need, 0.0f, blow ? 95.0f : 80.0f);
}
// Two animals that go for the player stand in each other, the game does not mind. Each gives way to the side, seen from the player
static V3 Beside(oCNpc* npc) {
  const double now = Marks_Time();
  const zVEC3 p = npc->GetPositionWorld(), f = npc->GetAtVectorWorld(), hero = oCNpc::player->GetPositionWorld();
  const V3 line = Unit(V3{ p[0] - hero[0], 0, p[2] - hero[2] }), side{ line.z, 0, -line.x };
  struct Ball {
    V3 at;
    float r;
  };
  auto balls = [](oCNpc* n, V3 off, Ball* to) {
    const zVEC3 c = n->GetPositionWorld(), f = n->GetAtVectorWorld();
    to[0] = { V3{ c[0] + f[0] * 45, c[1], c[2] + f[2] * 45 } + off, 28 };
    to[1] = { V3{ c[0] - f[0] * 45, c[1], c[2] - f[2] * 45 } + off, 24 };
    zCModel* const m = n->GetModel();
    zCModelNodeInst* const h = m ? NodeWith(m, "HEAD") : nullptr;
    if (!h) return 2;
    to[2] = { JointOf(n, m, h) + off, 16 };
    return 3;
  };
  Ball mine[3], his[3];
  V3 own{};
  for (const Apart& o : g_aparts)
    if (o.npc == npc) own = o.off;
  const int mines = balls(npc, {}, mine);
  float push = 0, back = 0, left = 0;
  for (const Apart& o : g_aparts) {
    if (o.npc == npc || now - o.then > 0.1 || !Pressing(o.npc)) continue;
    const zVEC3 q = o.npc->GetPositionWorld();
    const V3 d{ p[0] - q[0] - o.off.x, 0, p[2] - q[2] - o.off.z };
    if (Dot3(d, d) > 280 * 280) continue;
    const int hiss = balls(o.npc, o.off, his);
    float in = 0;
    for (int i = 0; i < mines; i++)
      for (int j = 0; j < hiss; j++) {
        const V3 e = mine[i].at - his[j].at;
        if ((i > 1 || j > 1) && fabsf(e.y) > 60) continue;
        in = std::max(in, mine[i].r + his[j].r - sqrtf(e.x * e.x + e.z * e.z));
        left = std::max(left, mine[i].r + his[j].r - sqrtf((e.x + own.x) * (e.x + own.x) + (e.z + own.z) * (e.z + own.z)));
      }
    if (in <= 0) continue;
    // both must choose opposite sides, also when they stand in one place
    const bool held = Holds(o.from) && o.pinned;
    const float s = Dot3(d, side), way = fabsf(s) > 2 ? (s < 0 ? -1.0f : 1.0f) : npc < o.npc ? -1.0f : 1.0f, can = held ? 24.0f : 14.0f;
    push += way * std::min(in, can);
    // where the side is not enough one of them stays behind
    if (in > (held ? can : can * 2) && (held || npc < o.npc)) back = std::max(back, in - can * (held ? 1 : 2));
  }
  V3 to = side * std::clamp(push, -24.0f, 24.0f) + line * std::min(back, 40.0f);
  // the player leans far forward in a blow: his legs and his chest are not where he stands
  if (zCModel* const m = mines > 2 ? oCNpc::player->GetModel() : nullptr) {
    static const struct {
      const char* part;
      float r;
    } kHis[] = { { "SPINE1", 24 }, { "L THIGH", 16 }, { "R THIGH", 16 }, { "L CALF", 13 }, { "R CALF", 13 } };
    V3 away{};
    float most = 0;
    for (const auto& k : kHis)
      if (zCModelNodeInst* n = NodeWith(m, k.part)) {
        const V3 e = mine[2].at + to - JointOf(oCNpc::player, m, n);
        const float l = sqrtf(e.x * e.x + e.z * e.z), in = k.r + 18 - l;
        if (fabsf(e.y) < 45 && in > most) {
          most = in;
          away = Dot3(e, line) > 0 && l > 2 ? V3{ e.x / l, 0, e.z / l } : line;
        }
      }
    to = to + away * std::min(most, 40.0f);
  }
  if (IsTest() && left > 5) {
    static int told = 0;
    if (++told % 20 == 0) Log("TEST beside: %.0f cm of overlap are left, has %.0f %.0f, wants %.0f %.0f more", left, own.x, own.z, to.x, to.z);
  }
  return to;
}
static void Apart_Step(oCNpc* npc, zCModel* model) {
  const double now = Marks_Time();
  // the dead stay where they fell: back again, a body would slide over the ground
  g_aparts.erase(std::remove_if(g_aparts.begin(), g_aparts.end(),
                                [&](const Apart& a) {
                                  return !(a.npc == npc && (npc->GetAttribute(0) <= 0 || Pressing(npc))) && now - a.then < 1 &&
                                         (now - a.since > 2.5 || (now - a.since > 0.4 && Dot3(a.off, a.off) < 1));
                                }),
                 g_aparts.end());
  for (Apart& a : g_aparts) {
    if (a.npc != npc || a.then == now) continue;
    const float dt = std::min((float)(now - a.then), 0.05f);
    a.then = now;
    V3 want{};
    const bool dead = npc->GetAttribute(0) <= 0;
    // whoever struck is known to be there as long as his weapon is followed
    const auto by = g_swings.find(a.from);
    const bool there = a.from == oCNpc::player || (by != g_swings.end() && now - by->second.then < 0.2);
    // while the blade is in it nothing moves
    if (Holds(a.from)) continue;
    // the height comes back also when the rest stays: nobody lies in the air
    if (!dead) a.off.y *= std::max(1 - dt * 9, 0.0f);
    if (dead && now - a.since > 0.5) continue;
    const bool blow = there && now - a.since < 1.8, press = Pressing(npc);
    if (blow || press) { want = Room(npc, model, blow ? a.from : (oCNpc*)oCNpc::player, blow); }
    if (press) want = want + Beside(npc);
    V3 step = (want - a.off) * std::min(dt * (Dot3(want, want) > Dot3(a.off, a.off) ? (blow ? 24.0f : 18.0f) : 8.0f), 1.0f);
    // after a blow he may have to go back by more than a metre: not faster than an animal runs
    if (const float l = sqrtf(Dot3(step, step)), most = 400 * dt; l > most && Dot3(want, want) < Dot3(a.off, a.off)) step = step * (most / l);
    // and just after it both ways slowly: he would slide into the one who has just struck
    if (const float l = sqrtf(Dot3(step, step)), most = 150 * dt; l > most && now - a.since < 0.7) step = step * (most / l);
    a.off = a.off + step;
    if (a.thick > 0 && now - a.since < 0.6 && Exists(a.from) && a.from->GetModel())
      if (zCModelNodeInst* const head = NodeWith(model, "HEAD")) {
        const Bone b = BoneOf(npc, model, head);
        const V3 h = V3{ b.m[0][3], b.m[1][3], b.m[2][3] } + a.off, t = Go(b, a.tip) + a.off;
        for (const char* side : { "R", "L" }) {
          const std::string s(side);
          zCModelNodeInst *const w = NodeWith(a.from->GetModel(), (s + " HAND").c_str()), *const e = NodeWith(a.from->GetModel(), (s + " FOREARM").c_str());
          if (!w || !e) continue;
          V3 on, off;
          if (IsTest() && !a.told) {
            V3 p, q;
            Log("TEST cheek: %s %.1f cm inside the living head", side,
                a.thick + 6 - Nearest(h, t, JointOf(a.from, a.from->GetModel(), w), JointOf(a.from, a.from->GetModel(), e), p, q));
            if (side[0] == 0x4C) a.told = true;
          }
          const float in = a.thick + 6 - Nearest(h, t, JointOf(a.from, a.from->GetModel(), w), JointOf(a.from, a.from->GetModel(), e), on, off);
          if (in <= 0) continue;
          const zVEC3 me = a.from->GetPositionWorld(), it = npc->GetPositionWorld();
          const V3 out = Unit(V3{ it[0] - me[0], 0, it[2] - me[2] }), d{ on.x - off.x, 0, on.z - off.z };
          a.off = a.off + Unit(out + (Dot3(d, d) > 1 ? Unit(d) : V3{})) * std::min(in, 350 * dt);
        }
      }
  }
}
static void Bow_Apply(oCNpc* npc, zCModel* model);
// What the back and the arms could not reach, the other one comes towards the blade. Only along the ground
// Hands that hold a long blade end inside the head of the one who is hit. He turns it aside, and the wound goes with it
// Head and forearms are taken as rounded sticks: from the joint of the head to the end of the muzzle, from the hand to the elbow

static bool MuzzleOf(oCNpc* npc, zCModel* model, zCModelNodeInst* head, V3& tip, float& thick) {
  static std::vector<Skin> skin;
  static std::vector<Bone> bones;
  skin.clear();
  SkinOf(npc, model, skin, bones);
  const V3 h = JointOf(npc, model, head);
  float far_ = 0;
  auto on = [&](const Skin& s) { return s.mesh && s.bone >= 0 && s.bone < model->nodeList.GetNum() && Under(model->nodeList[s.bone], head); };
  for (const Skin& s : skin)
    if (on(s)) {
      const V3 d = s.at - h;
      if (Dot3(d, d) > far_) {
        far_ = Dot3(d, d);
        tip = s.at;
      }
    }
  if (far_ < 25) return false;
  static std::vector<float> all;
  all.clear();
  const V3 l = tip - h;
  for (const Skin& s : skin)
    if (on(s)) {
      const V3 d = s.at - (h + l * std::clamp(Dot3(s.at - h, l) / Dot3(l, l), 0.0f, 1.0f));
      all.push_back(sqrtf(Dot3(d, d)));
    }
  // nine of ten corners are inside
  std::nth_element(all.begin(), all.begin() + all.size() * 9 / 10, all.end());
  thick = std::clamp(all[all.size() * 9 / 10], 5.0f, 22.0f);
  // the end is round as well
  tip = tip - Unit(l) * std::min(thick, sqrtf(far_) * 0.4f);
  return true;
}
// Hands that hold a long blade end inside the head of the one who is hit. He turns it aside, and what that does not give he goes back along the blade.
// A head that was cut off cannot turn, it goes back with the body
static void Aside(oCNpc* npc, oCNpc* by) {
  zCModel *const model = npc->GetModel(), *const his = by->GetModel();
  if (!model || !his || npc->IsHuman()) return;
  zCModelNodeInst *const head = NodeWith(model, "HEAD"), *const neck = NodeWith(model, "NECK");
  Apart* own = nullptr;
  for (Apart& a : g_aparts)
    if (a.npc == npc) own = &a;
  if (!head || !own) return;
  V3 tip{};
  float thick = 0;
  if (!MuzzleOf(npc, model, head, tip, thick)) return;
  own->tip = Back(BoneOf(npc, model, head), tip - JointOf(npc, model, head));
  own->thick = g_severed ? 0 : thick;
  const V3 h = JointOf(npc, model, head) + own->off;
  tip = tip + own->off;
  V3 arm[2][2];
  int arms = 0;
  for (const char* side : { "R", "L" }) {
    const std::string s(side);
    zCModelNodeInst *const w = NodeWith(his, (s + " HAND").c_str()), *const e = NodeWith(his, (s + " FOREARM").c_str());
    if (w && e) {
      arm[arms][0] = JointOf(by, his, w);
      arm[arms++][1] = JointOf(by, his, e);
    }
  }
  // the neck counts as well, as long as the head is on it
  const bool necked = !g_severed && neck && neck != head;
  const V3 low = necked ? JointOf(npc, model, neck) + own->off : h;
  auto inside = [&](V3 a, V3 b, V3 more) {
    float in = -1e9f;
    for (int i = 0; i < arms; i++) {
      in = std::max(in, thick + 6 - Between(a, b, arm[i][0], arm[i][1]));
      if (necked) in = std::max(in, 15 - Between(low + (a - low) * 0.35f + more, a, arm[i][0], arm[i][1]));
    }
    return in;
  };
  const float was = inside(h, tip, {});
  float turn = 0, slid = 0, left = was;
  if (was > 0 && !g_severed && neck && neck != head && Under(head, neck)) {
    const V3 n = JointOf(npc, model, neck) + own->off;
    auto turned = [&](V3 p, float a) {
      const V3 d = p - n;
      return n + V3{ d.x * cosf(a) + d.z * sinf(a), d.y, d.z * cosf(a) - d.x * sinf(a) };
    };
    float least = was;
    for (int i = -5; i <= 5; i++) {
      const float a = i * 0.0873f, cost = std::max(inside(turned(h, a), turned(tip, a), {}), 0.0f) + fabsf(a) * 5;
      if (cost < least - 0.3f) {
        least = cost;
        turn = a;
      }
    }
    if (turn != 0) {
      TurnNode(npc, model, neck, { 0, 1, 0 }, turn);
      for (Bow& b : g_bows)
        if (b.npc == npc && !b.strikes)
          for (auto& p : b.pose)
            if (p.first == neck) p.second = neck->trafo;
      tip = turned(tip, turn);
      if (g_struck.bone) {
        g_hitAt = Go(BoneOf(npc, model, g_struck.bone), g_struck.at) + own->off;
        for (Bow& b : g_bows)
          if (b.npc == by && b.strikes) b.aim = g_hitAt;
      }
    }
  }
  const V3 now = JointOf(npc, model, head) + own->off;
  left = inside(now, tip, {});
  Touch t;
  if (left > 1 && BladeOf(by, g_hitAt, t)) {
    const V3 l = t.b - t.a, way = Unit(V3{ l.x, 0, l.z });
    const float part = Dot3(way, l) / std::max(Dot3(l, l), 1.0f), at = Dot3(g_hitAt - t.a, l) / std::max(Dot3(l, l), 1.0f), most = g_severed ? 45.0f : 32.0f;
    // the wound has to stay on the blade
    while (left > 1 && slid < most && at + (slid + 3) * part < 0.96f) {
      slid += 3;
      left = inside(now + way * slid, tip + way * slid, way * (slid * 0.65f));
    }
    if (slid > 0) {
      own->off = own->off + way * slid;
      g_hitAt = g_hitAt + way * slid;
      for (Bow& b : g_bows)
        if (b.npc == by && b.strikes) b.aim = g_hitAt;
    }
  }
  if (IsTest())
    Log("TEST hands: %s, %.1f cm inside the head, now %.1f, turned by %.0f degrees, %.0f cm back", g_severed ? "cut off" : "whole", was, left, turn * 57.3f,
        slid);
}
// Beyond the wound the blade would lie in the air above the back. Its point sinks, by 12 degrees at most, until it lies on the skin
static bool Dip(oCNpc* npc, oCNpc* by) {
  zCModel* const model = npc->GetModel();
  Bow* bow = nullptr;
  for (Bow& b : g_bows)
    if (b.npc == by && b.strikes) bow = &b;
  Touch t;
  if (!model || !bow || !BladeOf(by, g_hitAt, t)) return false;
  V3 off{};
  for (const Apart& a : g_aparts)
    if (a.npc == npc) off = a.off;
  const V3 on = OnLine(t, g_hitAt), rest = t.b - on;
  const float l = sqrtf(Dot3(rest, rest));
  if (l < 25 || fabsf(rest.y) > l * 0.7f) return false;
  static std::vector<Skin> skin;
  static std::vector<Bone> bones;
  skin.clear();
  SkinOf(npc, model, skin, bones);
  float dip = 1;
  bool any = false;
  for (float part : { 0.55f, 0.75f, 0.95f }) {
    const V3 q = on + rest * part;
    float top = -1e9f;
    for (const Skin& s : skin)
      if (s.mesh) {
        const V3 p = s.at + off, d = p - q;
        if (d.x * d.x + d.z * d.z < 14 * 14 && d.y < 8) top = std::max(top, p.y);
      }
    // nothing is below this part, the blade has left the body
    if (top < q.y - 45) continue;
    any = true;
    dip = std::min(dip, atan2f(std::max(q.y - top - 2, 0.0f), l * part));
  }
  if (!any || dip < 0.02f) return false;
  const V3 x = Cross3(rest, { 0, -1, 0 });
  bow->dipAxis = Unit(x);
  bow->dip = std::min(dip, 0.45f);
  if (IsTest()) Log("TEST dip: the point sinks by %.0f degrees", bow->dip * 57.3f);
  return true;
}
static bool Meet_Halfway(oCNpc* npc, oCNpc* by) {
  Touch t;
  if (!BladeOf(by, g_hitAt, t)) return false;
  V3 d = OnLine(t, g_hitAt) - g_hitAt;
  if (Dot3(d, d) < 4) return false;
  // to the side only: towards the one who strikes, he would stand in him again
  {
    const zVEC3 p = by->GetPositionWorld();
    const V3 line = Unit(V3{ g_hitAt.x - p[0], 0, g_hitAt.z - p[2] });
    d.y = 0;
    const float in = Dot3(d, line);
    d = d - line * (in < 0 ? in : 0.0f);
  }
  const float l = sqrtf(Dot3(d, d));
  if (l < 2) return false;
  // whoever had room enough is not in the list yet, and may go farther
  if (std::none_of(g_aparts.begin(), g_aparts.end(), [&](const Apart& a) { return a.npc == npc; })) {
    Apart a{};
    a.npc = npc;
    a.since = a.then = Marks_Time();
    a.from = by;
    g_aparts.push_back(a);
  }
  float gone = 0;
  for (const Apart& a : g_aparts)
    if (a.npc == npc) gone = sqrtf(Dot3(a.off, a.off));
  d = d * (std::min(l, gone < 15 ? 32.0f : 12.0f) / l);
  for (Apart& a : g_aparts)
    if (a.npc == npc) {
      a.off = a.off + d;
      g_hitAt = g_hitAt + d;
      for (Bow& b : g_bows)
        if (b.npc == by && b.strikes) b.aim = g_hitAt;
      return true;
    }
  return false;
}
// towards a pose that was kept. back: 1 = all of it
static void KeepPose(zCModel* model, const std::vector<std::pair<zCModelNodeInst*, zMAT4>>& pose, float back) {
  std::vector<Bent>& bent = g_bent[model];
  for (const auto& p : pose) {
    bool there = false;
    for (int i = 0; i < model->nodeList.GetNum() && !there; i++) there = model->nodeList[i] == p.first;
    if (!there) continue;
    zMAT4& m = p.first->trafo;
    bent.push_back({ p.first, m });
    V3 c[3];
    for (int j = 0; j < 3; j++) c[j] = V3{ m[0][j], m[1][j], m[2][j] } * (1 - back) + V3{ p.second[0][j], p.second[1][j], p.second[2][j] } * back;
    // between two turns lies one that is square as well
    c[0] = Unit(c[0]);
    c[1] = Unit(c[1] - c[0] * Dot3(c[0], c[1]));
    c[2] = Unit(c[2] - c[0] * Dot3(c[0], c[2]) - c[1] * Dot3(c[1], c[2]));
    for (int j = 0; j < 3; j++) {
      m[0][j] = c[j].x;
      m[1][j] = c[j].y;
      m[2][j] = c[j].z;
    }
    for (int r = 0; r < 3; r++) m[r][3] += (p.second[r][3] - m[r][3]) * back;
  }
}
static void Bow_Apply(oCNpc* npc, zCModel* model) {
  const double now = Marks_Time();
  g_bows.erase(std::remove_if(g_bows.begin(), g_bows.end(), [&](const Bow& b) { return now - b.since > 0.40 && (!b.freed || now - b.freed > b.last); }),
               g_bows.end());
  // whoever is hit himself while his blade is in somebody else keeps the pose of his blow until it is free
  const bool busy = std::any_of(g_bows.begin(), g_bows.end(), [&](const Bow& b) { return b.npc == npc && b.strikes && (!b.freed || now - b.freed < 0.12); });
  for (Bow& b : g_bows) {
    if (b.npc != npc) continue;
    if (busy && !b.strikes) {
      static double told = 0;
      if (IsTest() && now - told > 0.5) {
        told = now;
        Log("TEST busy: he is hit while he strikes");
      }
      continue;
    }
    const float t = (float)(now - b.since), much = std::min(g_set.shake, 1.0f);
    if (b.strikes) {
      // the blade goes on a little after the contact: as long as the blow holds, the back follows the place where it is now
      Touch blade;
      zCModelNodeInst* const back_ = NodeWith(model, "SPINE1");
      const Lock* const lock = b.lock ? LockOf(npc) : nullptr;
      if (lock && !b.freed) {
        b.aim = LockAt(*lock, t);
        b.pin = b.pin0 + (lock->def == npc ? LockBack(*lock, t) : V3{});
      }
      if (!b.freed && (b.lock ? t > kLock : t > 0.05f && Impact_Pace(npc) > 0.5f)) {
        b.slip = b.held;
        b.turned = b.heldTurn;
        b.freed = now;
        // he comes after no faster than a step: a metre in a second at the most
        b.last = std::clamp(1.5f * sqrtf(Dot3(b.slip, b.slip)) / 100, 0.12f, 0.45f);
        b.last = std::max(b.last, std::min(fabsf(b.turned) / 7, 0.45f));
        if (IsTest()) Log("TEST freed: %.0f cm behind, comes after in %.2f s, turned by %.0f degrees", sqrtf(Dot3(b.slip, b.slip)), b.last, b.turned * 57.3f);
      }
      // at once, see DamageHit_h: the picture in which the blade is too far is never drawn
      const float hold = b.freed ? std::clamp(1 - (float)(now - b.freed) / 0.12f, 0.0f, 1.0f) : 1, back = hold * hold * (3 - 2 * hold);
      if (!b.pose.empty() && back > 0) KeepPose(model, b.pose, back);
      if (!b.freed && (b.lock || t > 0.04f) && back_ && BladeOf(npc, b.aim, blade)) {
        const V3 p = JointOf(npc, model, back_), u = OnLine(blade, b.aim) - p, v = b.aim - p, x = Cross3(u, v);
        const float lu = sqrtf(Dot3(u, u)), lv = sqrtf(Dot3(v, v)), l = sqrtf(Dot3(x, x));
        if (lu > 5 && lv > 5 && l > 1) {
          b.axis = x * (1 / l);
          b.turn = std::min(acosf(std::clamp(Dot3(u, v) / (lu * lv), -1.0f, 1.0f)), Reach(u, v));
        }
      }
      const float k = hold;
      // the wrist lets the point sink, before the arms bring the blade to the wound
      TurnNode(npc, model, NodeWith(model, "R HAND"), b.dipAxis,
               b.dip * (b.lock ? Eased((t - kLock + 0.01f) / 0.07f) * (1 - Eased((t - 0.25f) / 0.14f)) : k * k * (3 - 2 * k)) * much);
      if (b.roll != 0 && BladeOf(npc, b.aim, blade)) TurnNode(npc, model, NodeWith(model, "R HAND"), blade.b - blade.a, b.roll * k * k * (3 - 2 * k));
      TurnNode(npc, model, NodeWith(model, "SPINE1"), b.axis, b.turn * k * k * (3 - 2 * k) * much);
      // and the arms do the rest, both about the same axis, so that the hands stay together
      zCModelNodeInst *const right = NodeWith(model, "R UPPERARM"), *const left = NodeWith(model, "L UPPERARM");
      if (right && !b.freed && BladeOf(npc, b.aim, blade)) {
        const V3 p = JointOf(npc, model, right), u = OnLine(blade, b.aim) - p, v = b.aim - p, x = Cross3(u, v);
        const float lu = sqrtf(Dot3(u, u)), lv = sqrtf(Dot3(v, v)), l = sqrtf(Dot3(x, x));
        b.arm = 0;
        if (lu > 25 && lv > 25 && l > 1) {
          b.armAxis = x * (1 / l);
          b.arm = std::min(acosf(std::clamp(Dot3(u, v) / (lu * lv), -1.0f, 1.0f)), b.lock ? 0.60f : 0.42f);
        }
      }
      if (b.arm > 0)
        for (zCModelNodeInst* arm : { right, left }) TurnNode(npc, model, arm, b.armAxis, b.arm * k * k * (3 - 2 * k) * much);
      if (IsTest() && !b.told && t >= 0.045f) {
        b.told = true;
        Touch at;
        if (BladeOf(npc, b.aim, at)) {
          const V3 d = OnLine(at, b.aim) - b.aim;
          Log("TEST lean: %.0f degrees, the blade is %.0f cm from the wound", b.turn * 57.3f, sqrtf(Dot3(d, d)));
        }
      }
      continue;
    }
    if (!b.pose.empty()) {
      if (!b.freed && !Holds(b.by)) {
        b.freed = now;
        b.last = 0.38f;
      }
      const float hold = b.freed ? std::clamp(1 - (float)(now - b.freed) / 0.12f, 0.0f, 1.0f) : 1;
      if (hold > 0) KeepPose(model, b.pose, hold * hold * (3 - 2 * hold));
    }
    if (b.turn <= 0) continue;
    // as long as the blade is in him head and neck give only a little, or the wound would slide off it. The rest comes when it is free
    const float out_ = (float)(now - b.freed);
    const float k = b.pose.empty() ? (t < 0.05f ? t / 0.05f : std::clamp(1 - (t - 0.05f) / 0.30f, 0.0f, 1.0f))
                    : !b.freed     ? std::min(t / 0.05f, 1.0f) * 0.4f
                    : out_ < 0.06f ? 0.4f + out_ * 10
                                   : std::clamp(1 - (out_ - 0.06f) / 0.30f, 0.0f, 1.0f),
                f = k * k * (3 - 2 * k) * b.turn * much;
    zCModelNodeInst *const neck = NodeWith(model, "NECK"), *const head = NodeWith(model, "HEAD"),
                           *const back = NodeWith(model, "SPINE1") ? NodeWith(model, "SPINE1") : NodeWith(model, "SPINE");
    const V3 way = b.way;
    auto give = [&](zCModelNodeInst* n, V3 to, float angle) {
      if (!n) return;
      const V3 x = Cross3(to, way);
      const float l = sqrtf(Dot3(x, x));
      if (l > 0.15f) TurnNode(npc, model, n, x * (1 / l), angle * std::min(l * 1.3f, 1.0f));
    };
    const V3 up = head ? JointOf(npc, model, head) : V3{};
    if (back && head) give(back, Unit(up - JointOf(npc, model, back)), 0.15f * f);
    if (neck && head && neck != head) give(neck, Unit(up - JointOf(npc, model, neck)), 0.27f * f);
    if (head) {
      const V3 from = neck && neck != head ? JointOf(npc, model, neck) : npc->GetPositionWorld()[1] < up.y ? up - V3{ 0, 20, 0 } : up;
      give(head, Unit(up - from), 0.24f * f);
    }
  }
}
// The game lets the dead stand for a third of a second before they fall. The legs give way at once: the chest sinks, the feet stay where they are.
// Only what the fall of the game has not done yet is added, so that one goes over into the other
struct Sag {
  oCNpc* npc;
  double since;
  float chest;
  bool four, told;
};
static std::vector<Sag> g_sags;
static zCModelNodeInst* ChestOf(zCModel* model) {
  for (const char* part : { "NECK", "SPINE1", "SPINE" })
    if (zCModelNodeInst* n = NodeWith(model, part)) return n;
  return nullptr;
}
static void Sag_Add(oCNpc* npc) {
  zCModel* const model = npc->GetModel();
  zCModelNodeInst* const chest = model ? ChestOf(model) : nullptr;
  if (g_set.shake <= 0 || !chest) return;
  g_sags.erase(std::remove_if(g_sags.begin(), g_sags.end(), [&](const Sag& s) { return s.npc == npc || Marks_Time() - s.since > 1.5; }), g_sags.end());
  zCModelNodeInst *const l = NodeWith(model, "L HAND"), *const r = NodeWith(model, "R HAND"), *const foot = NodeWith(model, "L FOOT");
  // who stands on his hands has four legs: they hang not much higher than the feet
  const bool four = !npc->IsHuman() && l && r && foot && std::min(JointOf(npc, model, l).y, JointOf(npc, model, r).y) - JointOf(npc, model, foot).y < 25;
  g_sags.push_back({ npc, Marks_Time(), JointOf(npc, model, chest).y, four, false });
}
// two bones that bring the end of a leg back to where it was
struct Limb {
  zCModelNodeInst *upper, *lower, *end;
  V3 at;
  V3 col[3];
};
static bool LimbOf(oCNpc* npc, zCModel* model, const char* a, const char* b, const char* c, Limb& l) {
  l.upper = NodeWith(model, a);
  l.lower = NodeWith(model, b);
  l.end = NodeWith(model, c);
  if (!l.upper || !l.lower || !l.end || !Under(l.lower, l.upper) || !Under(l.end, l.lower)) return false;
  const Bone e = BoneOf(npc, model, l.end);
  l.at = { e.m[0][3], e.m[1][3], e.m[2][3] };
  for (int j = 0; j < 3; j++) l.col[j] = Unit(V3{ e.m[0][j], e.m[1][j], e.m[2][j] });
  return true;
}
static void LimbBack(oCNpc* npc, zCModel* model, const Limb& l, V3 bends) {
  const V3 s = JointOf(npc, model, l.upper), e = JointOf(npc, model, l.lower), h = JointOf(npc, model, l.end), u = s - e, v = h - e, w = l.at - s;
  const float a = sqrtf(Dot3(u, u)), b = sqrtf(Dot3(v, v));
  if (a < 3 || b < 3) return;
  const float d = std::clamp(sqrtf(Dot3(w, w)), fabsf(a - b) + 1, a + b - 0.3f);
  V3 x = Cross3(u, v);
  if (sqrtf(Dot3(x, x)) < 0.05f * a * b) x = Cross3(u, bends);
  if (Dot3(x, x) < 0.001f) return;
  TurnNode(npc, model, l.lower, Unit(x),
           acosf(std::clamp((a * a + b * b - d * d) / (2 * a * b), -1.0f, 1.0f)) - acosf(std::clamp(Dot3(u, v) / (a * b), -1.0f, 1.0f)));
  const V3 now = JointOf(npc, model, l.end) - s, y = Cross3(now, w);
  const float ln = sqrtf(Dot3(now, now)), lw = sqrtf(Dot3(w, w)), ly = sqrtf(Dot3(y, y));
  if (ln > 1 && lw > 1 && ly > 0.01f) TurnNode(npc, model, l.upper, y * (1 / ly), acosf(std::clamp(Dot3(now, w) / (ln * lw), -1.0f, 1.0f)));
  // the paw stays flat on the ground
  TurnNode(npc, model, l.end, { 0, 1, 0 }, 0.0021f);
  const Bone p = BoneOf(npc, model, l.end->parentNode);
  for (int j = 0; j < 3; j++) {
    const V3 c = Unit(Back(p, l.col[j]));
    l.end->trafo[0][j] = c.x;
    l.end->trafo[1][j] = c.y;
    l.end->trafo[2][j] = c.z;
  }
}
static void Sag_Apply(oCNpc* npc, zCModel* model) {
  const double now = Marks_Time();
  for (Sag& g : g_sags) {
    if (g.npc != npc || npc->GetAttribute(0) > 0) continue;
    const float t = (float)(now - g.since), k = std::clamp((t - 0.12f) / 0.23f, 0.0f, 1.0f), o = std::clamp((1.4f - t) / 0.5f, 0.0f, 1.0f);
    zCModelNodeInst *const chest = ChestOf(model), *const spine = NodeWith(model, "SPINE");
    if (!chest || !spine || k <= 0 || o <= 0) continue;
    const V3 c = JointOf(npc, model, chest);
    const float more = 12 * k * k * (3 - 2 * k) * o * o * (3 - 2 * o) - std::max(g.chest - c.y, 0.0f);
    if (more < 0.3f) continue;
    const V3 at = Unit(V3{ npc->trafoObjToWorld[0][2], 0, npc->trafoObjToWorld[2][2] });
    Limb limb[2];
    const bool four =
        g.four && LimbOf(npc, model, "L UPPERARM", "L FOREARM", "L HAND", limb[0]) && LimbOf(npc, model, "R UPPERARM", "R FOREARM", "R HAND", limb[1]);
    if (four) {
      const V3 p = JointOf(npc, model, spine), arm = c - p, x = Cross3(arm, { 0, -1, 0 });
      const float l = sqrtf(arm.x * arm.x + arm.z * arm.z);
      if (l < 15 || Dot3(x, x) < 1) continue;
      TurnNode(npc, model, spine, Unit(x), std::min(more / l, 0.35f));
      for (const Limb& i : limb) LimbBack(npc, model, i, at);
    } else {
      if (!LimbOf(npc, model, "L THIGH", "L CALF", "L FOOT", limb[0]) || !LimbOf(npc, model, "R THIGH", "R CALF", "R FOOT", limb[1])) continue;
      zCModelNodeInst* root = spine;
      while (root->parentNode) root = root->parentNode;
      std::vector<Bent>& bent = g_bent[model];
      if (std::none_of(bent.begin(), bent.end(), [&](const Bent& b) { return b.node == root; })) bent.push_back({ root, root->trafo });
      root->trafo[1][3] -= more / (model->modelScaleOn ? std::max(model->modelScale[1], 0.1f) : 1.0f);
      for (const Limb& i : limb) LimbBack(npc, model, i, at * -1);
    }
    if (IsTest() && !g.told && t > 0.33f) {
      g.told = true;
      const V3 e = JointOf(npc, model, limb[0].end) - limb[0].at;
      Log("TEST sag: %s, chest %.0f cm lower at %.2f s, %.0f of it from the game, the foot is %.1f cm from its place", four ? "four legs" : "two legs",
          g.chest - JointOf(npc, model, chest).y, t, g.chest - c.y, sqrtf(Dot3(e, e)));
    }
  }
}
// While a blow holds somebody, its animations get only a small part of the time of this picture. Everybody else keeps the whole one
void __fastcall Advance_h(zCModel*, void*);
static auto Hook_Advance = Union::CreateHook((void*)At(0x00562CD0, 0x0057CA90), &Advance_h, Union::HookType::Hook_Detours);
void __fastcall Advance_h(zCModel* model, void* edx) {
  if (!g_bent.empty()) Straighten(model);
  if (model->homeVob && oCNpc::player && ((zCVob*)model->homeVob)->GetVobType() == zVOB_TYPE_NSC) {
    oCNpc* const one = (oCNpc*)model->homeVob;
    if (Pressing(one) && g_aparts.size() < 24 && std::none_of(g_aparts.begin(), g_aparts.end(), [&](const Apart& a) { return a.npc == one; })) {
      const double t = Marks_Time();
      g_aparts.push_back({ one, t - 10, t, {}, oCNpc::player });
    }
  }
  struct After {
    zCModel* m;
    ~After() {
      if (!g_aparts.empty() && m->homeVob)
        for (const Apart& a : g_aparts)
          if ((zCVob*)a.npc == m->homeVob) {
            Apart_Step((oCNpc*)m->homeVob, m);
            break;
          }
      if (!g_bows.empty() && m->homeVob)
        for (const Bow& b : g_bows)
          if ((zCVob*)b.npc == m->homeVob) {
            Bow_Apply((oCNpc*)m->homeVob, m);
            break;
          }
      if (!g_sags.empty() && m->homeVob)
        for (const Sag& s : g_sags)
          if ((zCVob*)s.npc == m->homeVob) {
            Sag_Apply((oCNpc*)m->homeVob, m);
            break;
          }
    }
  } after{ model };
  const float pace = model->homeVob && ztimer ? Impact_Pace(model->homeVob) : 1;
  if (pace >= 0.999f) {
    Hook_Advance(model, edx);
    return;
  }
  const float whole = ztimer->frameTimeFloat;
  ztimer->frameTimeFloat = whole * pace;
#if !defined(__G1)
  const float seconds = ztimer->frameTimeFloatSecs;
  ztimer->frameTimeFloatSecs = seconds * pace;
#endif
  Hook_Advance(model, edx);
  ztimer->frameTimeFloat = whole;
#if !defined(__G1)
  ztimer->frameTimeFloatSecs = seconds;
#endif
}

// Our drops fly from where the blade went through. The cloud of the game would hang over the middle of the back at the same time
void __fastcall BloodStart_h(oCNpc*, void*, oCNpc::oSDamageDescriptor&);
static auto Hook_BloodStart = Union::CreateHook((void*)At(0x00739A20, 0x0066EE40), &BloodStart_h, Union::HookType::Hook_Detours);
void __fastcall BloodStart_h(oCNpc* npc, void* edx, oCNpc::oSDamageDescriptor& d) {
  int& mode = *(int*)At(0x0085862C, 0x008B0404);
  const int own = mode;
  const bool ours =
      g_set.wounds > 0 && g_set.impact > 0 && g_set.marks > 0 && d.pNpcAttacker && !(d.nSpellID > 0 && d.nSpellID < 1000) && npc && StuffOf(npc) == STUFF_FLESH;
  if (ours) mode = 0;
  Hook_BloodStart(npc, edx, d);
  if (ours) mode = own;
}

void __fastcall DamageHit_h(oCNpc*, void*, oCNpc::oSDamageDescriptor&);
static auto Hook_DamageHit = Union::CreateHook((void*)At(0x00731410, 0x00666610), &DamageHit_h, Union::HookType::Hook_Detours);
void __fastcall DamageHit_h(oCNpc* npc, void* edx, oCNpc::oSDamageDescriptor& d) {
  const int before = npc->GetAttribute(0);
  Hook_DamageHit(npc, edx, d);
  if ((g_set.wounds <= 0 && g_set.impact <= 0 && g_set.shake <= 0) || !npc->homeWorld || !ogame || npc->homeWorld != ogame->GetGameWorld()) return;
  const float lost = std::max((float)(before - npc->GetAttribute(0)), std::min(d.fDamageEffective, (float)before));
  if (lost <= 0) return;
  // the largest part of the damage says what it was
  int kind = -1;
  unsigned long most = 0;
  for (int i = 0; i < oEDamageIndex_MAX; i++)
    if (d.aryDamageEffective[i] > most) {
      most = d.aryDamageEffective[i];
      kind = i;
    }
  if (kind < 0)
    for (int i : { oEDamageIndex_Edge, oEDamageIndex_Point, oEDamageIndex_Blunt, oEDamageIndex_Fire, oEDamageIndex_Magic })
      if (kind < 0 && d.enuModeDamage & 1u << i) kind = i;
  // a sword may count as a point for the game: how the attacker fights says more
  const int mode = d.pNpcAttacker ? d.pNpcAttacker->GetWeaponMode() : 0;
  const bool melee = d.pNpcAttacker && mode < 5 && !(d.nSpellID > 0 && d.nSpellID < 1000) && kind != oEDamageIndex_Fire && kind != oEDamageIndex_Magic &&
                     kind != oEDamageIndex_Fly && kind != oEDamageIndex_Fall && kind != oEDamageIndex_Barrier;
  const bool beast = d.pNpcAttacker && !d.pItemWeapon && d.pNpcAttacker->IsMonster();
  int wound;
  switch (kind) {
    case oEDamageIndex_Fall:
    case oEDamageIndex_Barrier: return;
    case oEDamageIndex_Fire:
    case oEDamageIndex_Magic:
    case oEDamageIndex_Fly: wound = d.nSpellID > 0 && d.nSpellID < 1000 ? SpellKind((int)d.nSpellID) : kind == oEDamageIndex_Fly ? BLUNT : BURN; break;
    case oEDamageIndex_Point: wound = PIERCE; break;
    case oEDamageIndex_Edge: wound = beast ? CLAW : SLASH; break;
    default: wound = beast ? CLAW : BLUNT;
  }
  if (melee) {
    oCItem* const weapon = d.pNpcAttacker->GetWeapon();
    wound = beast                                                                                                           ? CLAW
            : !weapon                                                                                                       ? BLUNT
            : weapon->damageTypes & oEDamageType_Blunt && !(weapon->damageTypes & (oEDamageType_Edge | oEDamageType_Point)) ? BLUNT
                                                                                                                            : SLASH;
  }
  zCVob* who = d.pNpcAttacker ? d.pNpcAttacker : d.pVobAttacker;
  const zVEC3 p = who && who != npc ? who->GetPositionWorld() : npc->GetPositionWorld() + zVEC3(Chance() - 0.5f, 0.2f, Chance() - 0.5f) * 200;
  const float share = std::clamp(lost / std::max(npc->GetAttribute(1), 1), 0.0f, 1.0f);
  // where the blade is in this moment, and which way it goes. Arrows are where they have hit
  Touch touch;
  bool near_ = false;
  const zVEC3 mid = npc->GetPositionWorld();
  if (d.pNpcAttacker && wound != PIERCE && !(d.nSpellID > 0 && d.nSpellID < 1000)) {
    near_ = BladeOf(d.pNpcAttacker, { mid[0], mid[1], mid[2] }, touch);
    const auto s = g_swings.find(d.pNpcAttacker);
    if (near_ && s != g_swings.end() && GetTickCount64() - s->second.time < 200) {
      // The way that the tip goes, measured over the last pictures. Only one that hardly moves is guessed: from above
      const float fast = sqrtf(Dot3(s->second.v, s->second.v));
      touch.move = fast > 300 ? Unit(s->second.v) : fast > 60 ? Unit(Unit(s->second.v) * 0.5f + V3{ 0, -1, 0 }) : V3{ 0, -1, 0 };
      if (IsTest()) Log("TEST way: the tip moves with %.0f cm/s, %.2f %.2f %.2f", fast, touch.move.x, touch.move.y, touch.move.z);
    }
  } else if (wound == PIERCE && d.pVobAttacker && d.pVobAttacker != d.pNpcAttacker) {
    const zVEC3 a = d.pVobAttacker->GetPositionWorld(), w = d.pVobAttacker->GetAtVectorWorld();
    touch.a = { a[0], a[1], a[2] };
    touch.b = touch.a + V3{ w[0], w[1], w[2] } * 40;
    near_ = true;
  }
  const bool deadly = npc->GetAttribute(0) <= 0 && before > 0;
  if (IsTest() && near_)
    Log("TEST touch: blade %.0f %.0f %.0f to %.0f %.0f %.0f, moves %.2f %.2f %.2f, share %.2f, deadly %d", touch.a.x, touch.a.y, touch.a.z, touch.b.x,
        touch.b.y, touch.b.z, touch.move.x, touch.move.y, touch.move.z, share, deadly);
  if (IsTest()) Log("TEST hit: %.0f of %d, kind %d, spell %d, weapon mode %d: %s", lost, before, kind, (int)d.nSpellID, mode, kNames[wound]);
  const bool player = d.pNpcAttacker && d.pNpcAttacker == oCNpc::player, onPlayer = npc == oCNpc::player;
  g_hitStuff = -1;
  g_strikePose.clear();
  g_striker = melee && !beast ? d.pNpcAttacker : nullptr;
  g_strike = g_striker && near_ ? &touch : nullptr;
  // first the two get room, then the place of the wound is looked for
  if (melee && !beast && g_set.shake > 0 && (player || Close(npc)) && npc->GetModel()) {
    const double t = Marks_Time();
    auto it = std::find_if(g_aparts.begin(), g_aparts.end(), [&](const Apart& a) { return a.npc == npc; });
    if (it == g_aparts.end()) {
      if (g_aparts.size() >= 24) g_aparts.erase(g_aparts.begin());
      g_aparts.push_back({ npc, t, t, {}, d.pNpcAttacker });
      it = g_aparts.end() - 1;
    }
    const V3 more = Room(npc, npc->GetModel(), d.pNpcAttacker, true) - it->off;
    const float l = sqrtf(Dot3(more, more));
    if (l > 1) it->off = it->off + more * (std::min(l, 55.0f) / l);
    if (IsTest()) {
      const V3 w = Room(npc, npc->GetModel(), d.pNpcAttacker, true);
      Log("TEST room: wants %.0f cm, has %.0f", sqrtf(Dot3(w, w)), sqrtf(Dot3(it->off, it->off)));
    }
  }
  g_whoCuts = melee ? d.pNpcAttacker : nullptr;
  if (g_bleedKnown = g_whoCuts != nullptr; g_bleedKnown) {
    const zVEC3 p_ = g_whoCuts->GetPositionWorld();
    g_bleedFrom = { p_[0], p_[1], p_[2] };
  }
  g_drawnOff = {};
  for (const Apart& a : g_aparts)
    if (a.npc == npc) g_drawnOff = a.off;
  if (near_) {
    touch.a = touch.a - g_drawnOff;
    touch.b = touch.b - g_drawnOff;
  }
  // The game decides it in its next step, with a function that asks its scripts and changes nothing but two marks in the blow
  g_dies = deadly && npc != oCNpc::player && !npc->IsUnconscious();
  if (g_dies && npc->IsHuman()) {
    npc->OnDamage_Condition(d);
    g_dies = !d.bIsUnconscious;
    if (IsTest()) Log("TEST person: %s %s", zSTRING(npc->GetInstanceName()).ToChar(), g_dies ? "dies" : "falls down and lives");
    static const bool always = IsTest() && GetEnvironmentVariableA("ZVISUALS_DIES", nullptr, 0) > 0;
    if (always) g_dies = true;
  }
  g_struck = {};
  g_severed = false;
  const size_t lying = g_pieces.size();
  if (g_set.wounds > 0) Hurt(npc, wound, { p[0], p[1] + 40, p[2] }, share, -1, near_ ? &touch : nullptr, deadly);
  g_strike = nullptr;
  g_struckWho = npc;
  if (g_hitStuff < 0) {
    g_hitStuff = StuffOf(npc);
    g_hitAt = { mid[0], mid[1], mid[2] };
    g_hitOut = Unit(V3{ p[0] - mid[0], 20, p[2] - mid[2] });
  }
  g_hitAt = g_hitAt + g_drawnOff;
  if (deadly) Sag_Add(npc);
  if (near_) {
    touch.a = touch.a + g_drawnOff;
    touch.b = touch.b + g_drawnOff;
  }
  if (wound == BURN || wound == FROST || wound == SHOCK) {
    // where it stands gets some of it as well. What flies there has said so already
    const V3 way = Unit(g_hitAt - V3{ p[0], p[1] + 40, p[2] });
    if (d.nSpellID > 0 && d.nSpellID < 1000) Impact_Spell(&g_hitAt.x, &way.x, wound, 0.55f + 0.6f * share);
    if (onPlayer) Impact_Blow(&g_hitAt.x, &g_hitOut.x, &touch.move.x, wound, -1, share, false, true, deadly, npc);
  } else {
    Impact_Blow(&g_hitAt.x, &g_hitOut.x, &touch.move.x, wound, g_hitStuff, share, player && melee, onPlayer, deadly, npc, melee ? d.pNpcAttacker : nullptr);
    if (melee && !beast && g_set.shake > 0 && (player || Close(npc))) {
      const double now_ = Marks_Time();
      bool there = false;
      for (Apart& a : g_aparts)
        if (a.npc == npc) {
          a.since = now_;
          a.from = d.pNpcAttacker;
          there = true;
        }
      if (g_aparts.size() >= 24) g_aparts.erase(g_aparts.begin());
      if (!there) g_aparts.push_back({ npc, now_, now_, {}, d.pNpcAttacker });
    }
    if (melee && near_) {
      const bool still = g_hitStuff == STUFF_FLESH || g_hitStuff == STUFF_IRON || g_hitStuff == STUFF_BONE;
      Bow_Add(still ? npc : nullptr, beast ? nullptr : d.pNpcAttacker, touch, g_hitAt, share > 0.14f ? 1.0f : 0.55f, !deadly);
      // this picture is still to be drawn: the pose of the contact goes into it, not only into the next one
      if (!beast && Bowed(d.pNpcAttacker))
        if (zCModel* m = d.pNpcAttacker->GetModel()) {
          Straighten(m);
          Bow_Apply(d.pNpcAttacker, m);
          if (still) {
            const V3 was = g_hitAt;
            Aside(npc, d.pNpcAttacker);
            if (Dot3(g_hitAt - was, g_hitAt - was) > 1) {
              Straighten(m);
              Bow_Apply(d.pNpcAttacker, m);
            }
          }
          if (still && !g_severed && Dip(npc, d.pNpcAttacker)) {
            Straighten(m);
            Bow_Apply(d.pNpcAttacker, m);
          }
          // what is still missing to the wound he comes nearer, before this picture is drawn
          if (still)
            for (Bow& w : g_bows)
              if (w.npc == d.pNpcAttacker && w.strikes)
                if (Touch t; BladeOf(w.npc, g_hitAt, t)) {
                  V3 o = g_hitAt - OnLine(t, g_hitAt);
                  const float far_ = sqrtf(Dot3(o, o));
                  if (far_ > 2) {
                    o = o * (std::min(far_, 22.0f) / far_);
                    o.y = std::clamp(o.y, -8.0f, 8.0f);
                    w.pin = w.pin + o;
                    if (IsTest()) Log("TEST nearer: %.0f cm were missing", far_);
                  }
                }
          Meet_Halfway(npc, d.pNpcAttacker);
          // what was cut off begins where the body is drawn, and not where the game has it
          if (g_severed)
            for (const Apart& a : g_aparts)
              if (a.npc == npc)
                for (size_t i = std::min(lying, g_pieces.size() - 1); i < g_pieces.size(); i++) {
                  Piece& p = g_pieces[i];
                  p.at = p.at + a.off;
                  p.home = p.home + a.off;
                  for (V3& o : p.own) o = o + a.off;
                }
          for (Apart& a : g_aparts)
            if (a.npc == npc) {
              const zVEC3 p_ = npc->GetPositionWorld();
              a.pin = V3{ p_[0], p_[1], p_[2] } + a.off;
              a.pinned = true;
              const bool his = g_struckWho == npc && g_struck.bone;
              a.woundBone = his ? g_struck.bone : nullptr;
              if (his) a.woundAt = g_struck.at;
            }
          if (IsTest()) {
            Touch t;
            if (BladeOf(d.pNpcAttacker, g_hitAt, t)) {
              const V3 o = OnLine(t, g_hitAt) - g_hitAt;
              {
                V3 off{};
                for (const Apart& a : g_aparts)
                  if (a.npc == npc) off = a.off;
                ProbeTake(npc, d.pNpcAttacker, off);
              }
              Log("TEST contact: in the first picture the blade is %.0f cm from the wound", sqrtf(Dot3(o, o)));
            }
          }
        }
    }
    if (melee && wound == SLASH && (g_hitStuff == STUFF_FLESH || g_hitStuff == STUFF_IRON)) {
      const auto s = g_swings.find(d.pNpcAttacker);
      if (s != g_swings.end()) {
        s->second.bloody = std::min(s->second.bloody + 0.35f + share, 1.0f);
        s->second.cut = Marks_Time();
        s->second.cast = false;
        s->second.peak = 0;
        s->second.trails = 0;
      }
    }
  }
}

// a parry: the sparks come from where the two blades are closest
// The game draws a pale fan of large triangles behind each weapon. A blade needs no light behind it
// one that is not fed is not drawn: GD3D11 does not ask the game to draw it. Arrows keep theirs
static bool NearBlade(zCPolyStrip* strip, const zVEC3& at) {
  if (!g_set.shader || !strip->material || !strip->material->texture) return false;
  const char* name = strip->material->texture->GetObjectName().ToChar();
  if (!name || !strstr(name, "WEAPONTRAIL")) return false;
  const double now = Marks_Time();
  for (const auto& e : g_swings) {
    const V3 d = e.second.hand - V3{ at[0], at[1], at[2] };
    if (now - e.second.then < 0.5 && Dot3(d, d) < 260 * 260) return true;
  }
  return false;
}
void __fastcall Strip2_h(zCPolyStrip*, void*, zVEC3 const&, zVEC3 const&);
static auto Hook_Strip2 = Union::CreateHook((void*)At(0x0059C460, 0x005BE2B0), &Strip2_h, Union::HookType::Hook_Detours);
void __fastcall Strip2_h(zCPolyStrip* strip, void* edx, zVEC3 const& a, zVEC3 const& b) {
  if (!NearBlade(strip, a)) Hook_Strip2(strip, edx, a, b);
}
void __fastcall StripSmart_h(zCPolyStrip*, void*, zVEC3 const&, zVEC3 const&);
static auto Hook_StripSmart = Union::CreateHook((void*)At(0x0059C680, 0x005BE500), &StripSmart_h, Union::HookType::Hook_Detours);
void __fastcall StripSmart_h(zCPolyStrip* strip, void* edx, zVEC3 const& a, zVEC3 const& b) {
  if (!NearBlade(strip, a)) Hook_StripSmart(strip, edx, a, b);
}
void __fastcall Parade_h(oCAniCtrl_Human*, void*, oCNpc*);
static auto Hook_Parade = Union::CreateHook((void*)At(0x00628580, 0x006B16F0), &Parade_h, Union::HookType::Hook_Detours);
void __fastcall Parade_h(oCAniCtrl_Human* control, void* edx, oCNpc* other) {
  Hook_Parade(control, edx, other);
  if (!g_set.parry || (g_set.impact <= 0 && g_set.shake <= 0)) return;
  oCNpc* npc = control ? control->npc : nullptr;
  if (!npc || !other || !ogame || npc->homeWorld != ogame->GetGameWorld()) return;
  // the game asks this of the one who strikes. npc is from here on the one who parries
  {
    oCAniCtrl_Human* const his = other->GetAnictrl();
    const bool one = control->IsParadeRunning() != nullptr, two = his && his->IsParadeRunning();
    if (IsTest()) Log("TEST parry: %s called, parries himself %d, the other one %d", npc == oCNpc::player ? "the hero" : "somebody", one, two);
    if (two || !one) std::swap(npc, other);
  }
  const zVEC3 a = npc->GetPositionWorld(), b = other->GetPositionWorld();
  Touch mine, theirs;
  V3 at{ (a[0] + b[0]) / 2, (a[1] + b[1]) / 2 + 45, (a[2] + b[2]) / 2 };
  if (npc->GetWeapon() && other->GetWeapon() && BladeOf(npc, {}, mine) && BladeOf(other, {}, theirs)) {
    float best = 1e9f;
    for (int i = 0; i <= 10; i++) {
      const V3 p = mine.a + (mine.b - mine.a) * (i / 10.0f), q = OnLine(theirs, p), d = p - q;
      if (Dot3(d, d) < best) {
        best = Dot3(d, d);
        at = (p + q) * 0.5f;
      }
    }
  }
  const auto s = g_swings.find(other);
  // the way of the swing, but always on toward him who parries: the blade may just have been on its way up
  V3 way = s != g_swings.end() ? Unit(s->second.tip - s->second.before + V3{ 0, 0.01f, 0 }) : V3{};
  way.y = std::clamp(way.y, -0.7f, 0.1f);
  {
    const V3 on = Unit(V3{ a[0] - b[0], 0, a[2] - b[2] });
    way = Unit(way - on * std::min(Dot3(way, on), 0.0f) + on * 0.8f + V3{ 0, 0.01f, 0 });
  }
  Lock l{ npc,
          other,
          Marks_Time(),
          at,
          {},
          way,
          Unit(V3{ a[0] - b[0], 0, a[2] - b[2] }),
          0,
          npc == oCNpc::player || other == oCNpc::player,
          npc->GetWeaponMode() == 4 || other->GetWeaponMode() == 4,
          0 };
  const bool steel = npc->GetWeapon() && other->GetWeapon() && npc->GetModel() && other->GetModel();
  if (steel && g_set.shake > 0 && Close(npc)) {
    // on the lower third of the blade that parries
    const V3 along = Unit(mine.b - mine.a), low = mine.a + along * std::min(30.0f, sqrtf(Dot3(mine.b - mine.a, mine.b - mine.a)) * 0.5f);
    l.at = low * 0.55f + OnLine(theirs, low) * 0.45f;
    l.guard = along * -1;
    g_locks.erase(
        std::remove_if(g_locks.begin(), g_locks.end(), [&](const Lock& o) { return o.def == npc || o.att == npc || o.def == other || o.att == other; }),
        g_locks.end());
    g_locks.push_back(l);
    for (oCNpc* one : { npc, other }) {
      zCModel* const m = one->GetModel();
      Straighten(m);
      g_bows.erase(std::remove_if(g_bows.begin(), g_bows.end(), [&](const Bow& o) { return o.npc == one; }), g_bows.end());
      Bow n{ one, true, l.since, { 0, 1, 0 }, {}, 0, l.at, true };
      for (int i = 0; i < m->nodeList.GetNum(); i++)
        if (m->nodeList[i]) n.pose.push_back({ m->nodeList[i], m->nodeList[i]->trafo });
      n.face = FaceOf(one);
      n.pin = n.pin0 = { one->trafoObjToWorld[0][3], one->trafoObjToWorld[1][3], one->trafoObjToWorld[2][3] };
      n.lock = true;
      n.arm = 0;
      if (one == other) {
        const V3 blade = Unit(theirs.b - theirs.a), x = Cross3(blade, way * -1);
        if (Dot3(x, x) > 0.02f) {
          n.dipAxis = Unit(x);
          n.dip = 0.32f;
        }
      }
      g_bows.push_back(std::move(n));
      Bow_Apply(one, m);
      // a blade that would be seen on its edge is turned in the hand until one sees steel
      if (const float thin = WideOf(one); thin < 3.5f) {
        float best = thin, roll = 0;
        for (float r : { 0.38f, -0.38f }) {
          g_bows.back().roll = r;
          Straighten(m);
          Bow_Apply(one, m);
          if (const float w_ = WideOf(one); w_ > best) {
            best = w_;
            roll = r;
          }
        }
        g_bows.back().roll = roll;
        Straighten(m);
        Bow_Apply(one, m);
        if (IsTest()) Log("TEST edge: %s, %.1f px wide, turned by %.0f degrees %.1f px", one == npc ? "who parries" : "who strikes", thin, roll * 57.3f, best);
      }
      // what back and arms cannot reach he comes nearer
      Touch t;
      for (int k = 0; k < 5 && BladeOf(one, l.at, t); k++) {
        V3 d = l.at - OnLine(t, l.at);
        const float far_ = sqrtf(Dot3(d, d)), most = one == other ? 40.0f : 14.0f;
        if (far_ < 0.4f) break;
        d = d * (std::min(far_, most) / far_);
        d.y = std::clamp(d.y, -7.0f, 7.0f);
        Bow& mineBow = g_bows.back();
        mineBow.pin0 = mineBow.pin0 + d;
        // he leans and steps half a metre at the most
        {
          const V3 root{ one->trafoObjToWorld[0][3], one->trafoObjToWorld[1][3], one->trafoObjToWorld[2][3] }, all = mineBow.pin0 - root;
          if (const float l_ = sqrtf(Dot3(all, all)); l_ > 55) mineBow.pin0 = root + all * (55 / l_);
        }
        mineBow.pin = mineBow.pin0;
        Straighten(m);
        Bow_Apply(one, m);
      }
    }
  }
  // where they really cross now: there is the spark, and from there they rub
  if (steel && !g_locks.empty() && g_locks.back().def == npc && BladeOf(npc, l.at, mine) && BladeOf(other, l.at, theirs)) {
    V3 on, off;
    for (int again = 0; again < 3 && Nearest(mine.a, mine.b, theirs.a, theirs.b, on, off) > 0.5f; again++) {
      V3 step = on - off;
      const float far_ = sqrtf(Dot3(step, step));
      step = step * (std::min(far_, 14.0f) / far_);
      step.y = std::clamp(step.y, -5.0f, 5.0f);
      for (Bow& b_ : g_bows)
        if (b_.npc == other && b_.lock) {
          b_.pin0 = b_.pin0 + step;
          b_.pin = b_.pin + step;
        }
      if (!BladeOf(other, l.at, theirs)) break;
    }
    const float gap_ = Nearest(mine.a, mine.b, theirs.a, theirs.b, on, off);
    if (IsTest()) {
      const V3 s_ = SlipOf(other);
      Log("TEST parry: set up with a gap of %.1f cm, he was pulled by %.0f cm", gap_, sqrtf(Dot3(s_, s_)));
    }
    l.at = (on + off) * 0.5f;
    g_locks.back().at = l.at;
  }
  Impact_Parry(-1, &l.at.x, &way.x, l.player, l.heavy, npc, other);
  if (g_locks.empty() || g_locks.back().def != npc || g_locks.back().since != l.since) {
    Impact_Parry(0, &l.at.x, &way.x, l.player, l.heavy, npc, other);
    Impact_Parry(1, &l.at.x, &way.x, l.player, l.heavy, npc, other);
  }
  {
    const float feet[3] = { a[0], a[1] - 60, a[2] }, push[3] = { a[0] - b[0], 0, a[2] - b[2] };
    Impact_Heels(feet, push);
  }
}
// once in each picture, before the world is drawn
static void Lock_Step() {
  const double now = Marks_Time();
  // as long as a blow holds, the blade stays in the wound: what the arms cannot do his whole body does, slowly
  static double then = 0;
  const float dt = (float)std::clamp(now - then, 0.0, 0.04);
  then = now;
  for (Bow& b : g_bows)
    if (b.strikes && !b.lock && !b.freed && Exists(b.npc))
      if (Touch t; BladeOf(b.npc, b.aim, t)) {
        V3 d = b.aim - OnLine(t, b.aim);
        const float far_ = sqrtf(Dot3(d, d));
        if (far_ < 1.5f || far_ > 40) continue;
        d = d * (std::min(far_ - 1, 160 * dt) / far_);
        d.y = std::clamp(d.y, -60 * dt, 60 * dt);
        b.pin = b.pin + d;
      }
  for (size_t i = 0; i < g_locks.size();) {
    Lock& l = g_locks[i];
    const float t = (float)(now - l.since);
    if (t > 0.5f || !Exists(l.def) || !Exists(l.att)) {
      g_locks.erase(g_locks.begin() + i);
      continue;
    }
    i++;
    Touch d, a;
    if (!BladeOf(l.def, l.at, d) || !BladeOf(l.att, l.at, a)) continue;
    // they do not come apart while they rub: what is left between them the one who strikes makes up
    if (t < kLock)
      for (int again = 0; again < (l.lit ? 2 : 6); again++) {
        V3 on, off;
        if (Nearest(d.a, d.b, a.a, a.b, on, off) < 0.5f) break;
        V3 step = on - off;
        const float far_ = sqrtf(Dot3(step, step));
        // no faster than one can lean
        {
          const float most = l.lit ? 60 * dt : 14;
          step = step * (std::min(far_, most) / far_);
          step.y = std::clamp(step.y, -most * 0.5f, most * 0.5f);
        }
        for (Bow& b : g_bows)
          if (b.npc == l.att && b.lock) {
            b.pin0 = b.pin0 + step;
            b.pin = b.pin + step;
          }
        if (!BladeOf(l.att, l.at, a)) break;
      }
    if (IsTest() && t < 0.30f)
      for (oCNpc* one : { l.att, l.def }) {
        const V3 s = SlipOf(one);
        const float* e = Impact_Eye();
        Log("TEST stands %.3f s: %s at %.1f %.1f %.1f, the game has him %.1f %.1f %.1f off, the eye %.1f %.1f %.1f", t, one == l.att ? "striker" : "defender",
            one->trafoObjToWorld[0][3] + s.x, one->trafoObjToWorld[1][3] + s.y, one->trafoObjToWorld[2][3] + s.z, s.x, s.y, s.z, e[0], e[1], e[2]);
      }
    // who strikes cannot come nearer than half a metre: the rest the other one does, once
    if (V3 on, off; !l.lit && Nearest(d.a, d.b, a.a, a.b, on, off) > 0.5f) {
      V3 step = off - on;
      const float far_ = sqrtf(Dot3(step, step));
      step = step * (std::min(far_, 25.0f) / far_);
      step.y = std::clamp(step.y, -8.0f, 8.0f);
      for (Bow& b : g_bows)
        if (b.npc == l.def && b.lock) {
          b.pin0 = b.pin0 + step;
          b.pin = b.pin + step;
        }
      if (IsTest()) Log("TEST parry: who parries comes %.0f cm nearer", sqrtf(Dot3(step, step)));
      BladeOf(l.def, l.at, d);
    }
    V3 at = LockAt(l, t);
    if (V3 on, off; t < kLock + 0.02f && Nearest(d.a, d.b, a.a, a.b, on, off) < 6) at = (on + off) * 0.5f;
    // the first spark is where they cross in the picture
    if (!l.lit) {
      l.lit = true;
      l.at = at;
      Impact_Parry(0, &at.x, &l.way.x, l.player, l.heavy, l.def, l.att);
    }
    if (l.stage == 0 && t >= 0.03f) {
      l.stage = 1;
      Impact_Parry(1, &at.x, &l.way.x, l.player, l.heavy, l.def, l.att);
    }
    if (l.stage == 1 && t >= kLock) {
      l.stage = 2;
      Impact_Parry(2, &at.x, &l.way.x, l.player, l.heavy, l.def, l.att);
    }
    // where they have rubbed both edges stay warm for a moment
    if (g_set.impact > 0 && t > 0.02f && t < 0.40f)
      for (const Touch* b : { &d, &a }) {
        const V3 way = Unit(b->b - b->a), half = way * 4, on = b == &d ? b->a + way * 8 : OnLine(*b, t < kLock ? at : b->a + (b->b - b->a) * 0.5f);
        const float k = (1 - Eased((t - 0.10f) / 0.30f)) * 0.55f;
        Impact_Line(&on.x, &half.x, 0.7f, 1.3f * k, 0.55f * k, 0.16f * k);
      }
    static const float kTell[5] = { 0, 0.05f, 0.115f, 0.22f, 0.35f };
    if (IsTest() && l.shown < 5 && t >= kTell[l.shown]) {
      l.shown++;
      V3 on, off;
      const float gap = Nearest(d.a, d.b, a.a, a.b, on, off), cross = acosf(std::min(fabsf(Dot3(Unit(d.b - d.a), Unit(a.b - a.a))), 1.0f)) * 57.3f;
      float hand = 1e9f;
      for (int w = 0; w < 2; w++) {
        oCNpc* const n = w ? l.att : l.def;
        const Touch& b = w ? d : a;
        for (const char* part : { "R HAND", "L HAND" })
          if (zCModelNodeInst* h = NodeWith(n->GetModel(), part)) {
            const V3 j = JointOf(n, n->GetModel(), h), e = j - OnLine(b, j);
            hand = std::min(hand, sqrtf(Dot3(e, e)));
          }
      }
      float face_ = 0;
      if (zCModelNodeInst* const h = NodeWith(l.def->GetModel(), "HEAD")) {
        const V3 j = JointOf(l.def, l.def->GetModel(), h), e = j - OnLine(a, j);
        face_ = sqrtf(Dot3(e, e));
      }
      Log("TEST lock %.3f s: head to the blade %.0f cm, gap %.1f cm, crossing %.0f degrees, %.0f cm from the guard end, hand to the other blade %.0f cm", t,
          face_, gap, cross, sqrtf(Dot3(on - d.a, on - d.a)), hand);
    }
  }
}
// an arrow that meets the world
void __fastcall ArrowMeets_h(oCAIArrow*, void*, const zCCollisionReport&);
static auto Hook_ArrowMeets = Union::CreateHook((void*)At(0x006195E0, 0x006A1530), &ArrowMeets_h, Union::HookType::Hook_Detours);
void __fastcall ArrowMeets_h(oCAIArrow* ai, void* edx, const zCCollisionReport& r) {
  static double last = 0;
  static V3 lastAt{};
  const V3 at{ r.m_oContactPoint[0], r.m_oContactPoint[1], r.m_oContactPoint[2] }, n = Unit({ r.m_oCollNormal0[0], r.m_oCollNormal0[1], r.m_oCollNormal0[2] }),
                                                                                   off = at - lastAt;
  const double now = Marks_Time();
  if (g_set.impact > 0 && ogame && (now - last > 0.3 || Dot3(off, off) > 2500)) {
    last = now;
    lastAt = at;
    SceneHit h;
    for (float side : { 1.0f, -1.0f }) {
      const V3 from = at + n * (25 * side), way = n * (-50 * side);
      if (!Scene_Trace(&from.x, &way.x, h, true, false)) continue;
      if (h.land == LAND_WATER) Waves_Splash(h.at[0], h.at[2], h.at[1], 0.6f);
      else Impact_Clash(h, &way.x, false, false);
      break;
    }
  }
  Hook_ArrowMeets(ai, edx, r);
}

// what is changed in the meshes while one body is drawn
struct Undo {
  unsigned char *at, was[17];
};
static std::vector<Undo> g_undo;
static void Keep(unsigned char* p) {
  Undo u{ p };
  memcpy(u.was, p, 17);
  g_undo.push_back(u);
}
static oCNpc* g_drawn = nullptr;
// out: three rows for each of 8 wounds (see PS_Body). person: 0 = a beast, 1 = a person, up to 2 with armour. Returns how many wounds
int Wounds_Begin(zCVob* vob, const Place& place, float (*out)[4], bool* dry, float* person) {
  if (g_bodies.empty() || g_set.wounds <= 0) return 0;
  if (g_woundWorld != Scene_Known()) {
    g_woundWorld = Scene_Known();
    g_bodies.clear();
    return 0;
  }
  const auto it = g_bodies.find((oCNpc*)vob);
  if (it == g_bodies.end()) return 0;
  oCNpc* npc = it->first;
  Body& body = it->second;
  zCModel* model = npc->GetModel();
  // somebody else at the same address, or other clothes
  if (npc->GetInstance() != body.instance || model != body.model) {
    g_bodies.erase(it);
    return 0;
  }
  g_drawn = npc;
  const ULONGLONG now = GetTickCount64();
  const int life = npc->GetAttribute(0), whole = std::max(npc->GetAttribute(1), 1);
  // healing closes the wounds as far as it goes: half of what is missing back, half of each wound gone
  if (body.life >= 0 && life > body.life) {
    const float part = std::clamp((float)(life - body.life) / std::max(whole - body.life, 1), 0.0f, 1.0f);
    for (Wound& w : body.wounds) w.goal *= 1 - part;
    if (body.life <= 0) body.cuts.clear();
  }
  body.life = life;
  if (life >= whole)
    for (Wound& w : body.wounds) w.goal = 0;
  const float passed = std::min((now - body.seen) / 1000.0f, 0.1f);
  body.seen = now;
  for (Wound& w : body.wounds)
    if (w.left > w.goal) w.left = std::max(w.goal, w.left - passed * 0.08f);
  *dry = body.dry;
  *person = body.person;
  // what is cut off: all of it sits at the joint, and closes the stump
  auto cutOff = [&] {
    for (const Cut& c : body.cuts) {
      int node = -1;
      for (int k = 0; k < model->nodeList.GetNum(); k++)
        if (model->nodeList[k] == (c.stays ? c.stays : c.node)) node = k;
      if (node < 0) continue;
      if (c.stays)
        for (const Loose& k : c.loose) {
          bool there = false;
          for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) there |= model->meshSoftSkinList[m] == k.skin;
          if (!there || !k.skin->vertWeightStream) continue;
          unsigned char* p = k.skin->vertWeightStream + k.offset;
          Keep(p);
          memcpy(p + 4, &k.at, 12);
          p[16] = (unsigned char)node;
        }
      for (const CutCorner& k : c.corners) {
        bool there = false;
        for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) there |= model->meshSoftSkinList[m] == k.skin;
        if (!there || !k.skin->vertWeightStream) continue;
        for (int i = 0; i < k.count; i++) {
          unsigned char* p = k.skin->vertWeightStream + k.offset + i * 17;
          Keep(p);
          const float w = i ? 0.0f : 1.0f;
          // a little inside of the body: what is left is hollow, not a cone that sticks out
          const V3 zero = c.hollow;
          memcpy(p, &w, 4);
          memcpy(p + 4, &zero, 12);
          p[16] = (unsigned char)node;
        }
      }
    }
  };
  if (IsTest()) {
    static int told = 0;
    if (told++ % 60 == 0 && told < 900)
      Log("TEST body: life %d of %d, healed %.2f, %d wounds", npc->GetAttribute(0), npc->GetAttribute(1), body.wounds.empty() ? 0.0f : body.wounds[0].left,
          (int)body.wounds.size());
  }
  // the stump of a limb and the wounds of a save come here without Hurt, and Post_Body has room for kMost
  MakeRoom(body);
  int count = 0;
  const float strong = std::min(g_set.wounds, 1.5f);
  for (size_t i = 0; i < body.wounds.size();) {
    Wound& w = body.wounds[i];
    const float age = (now - w.born) / 1000.0f;
    // ice thaws
    const float left = w.left * (w.kind == FROST ? std::clamp((150 - age) / 50, 0.0f, 1.0f) : 1);
    int node = -1;
    for (int k = 0; k < model->nodeList.GetNum(); k++)
      if (model->nodeList[k] == w.bone) node = k;
    if (left <= 0.01f || node < 0) {
      body.wounds.erase(body.wounds.begin() + i);
      continue;
    }
    const Bone bone = BoneOf(npc, model, w.bone);
    const V3 at = Go(bone, { w.at[0], w.at[1], w.at[2] }) - V3{ place.world[0][3], place.world[1][3], place.world[2][3] },
             up = Unit(Turn(bone, { w.out[0], w.out[1], w.out[2] })), along = Unit(Turn(bone, { w.along[0], w.along[1], w.along[2] }));
    float(*o)[4] = out + count * 3;
    const V3* const from[3] = { &at, &up, &along };
    for (int r = 0; r < 3; r++)
      for (int c = 0; c < 3; c++) o[r][c] = from[r]->x * place.world[0][c] + from[r]->y * place.world[1][c] + from[r]->z * place.world[2][c];
    o[0][3] = w.kind + w.seed;
    out[30 + count / 4][count % 4] = w.cap;
    o[1][3] = std::min(age, 600.0f) + 1000 * floorf(w.heavy * std::min(left * 1.2f, 1.0f) * 100);
    // a cut opens along the way of the blade, not everywhere at once
    const float opened = w.kind == SLASH ? std::clamp(age / 0.07f, 0.12f, 1.0f) : 1;
    if (opened < 1) {
      const float back = w.size * (1 - opened) * 0.85f;
      for (int c = 0; c < 3; c++) o[0][c] -= o[2][c] * back;
    }
    o[2][3] = std::max(w.size * left * opened * (0.7f + 0.3f * strong), 0.5f);
    // the blow goes through the body as a wave: far in, back, and then it stays a little lower
    const float shaken = w.kind == FROST ? std::min(age * 4, 1.0f) : 1 + (w.kind == BLUNT ? 1.9f : 5.0f) * expf(-age * 6.5f) * cosf(age * 27);
    for (const Dent& d : w.dents) {
      bool there = false;
      for (int k = 0; k < model->meshSoftSkinList.GetNum(); k++) there |= model->meshSoftSkinList[k] == d.skin;
      if (!there || !d.skin->vertWeightStream) continue;
      unsigned char* p = d.skin->vertWeightStream + d.offset;
      Keep(p);
      p += 4;
      V3 v;
      memcpy(&v, p, 12);
      v = v + V3{ d.by[0], d.by[1], d.by[2] } * (left * strong * shaken);
      memcpy(p, &v, 12);
    }
    count++;
    i++;
  }
  cutOff();
  return count;
}
static void LidNames(const void* vob) {
  const auto it = g_bodies.find((oCNpc*)vob);
  if (it != g_bodies.end())
    for (const Cut& c : it->second.cuts)
      if (c.key && !Post_Knows((const void*)(size_t)c.key)) Post_NameBody((const void*)(size_t)c.key, c.order, SkinAt(((oCNpc*)vob)->GetModel(), c.order));
}
void Wounds_Names(const void* vob) {
  LidNames(vob);
  for (const Piece& p : g_pieces)
    if (p.npc == vob && !Post_Knows((const void*)(size_t)p.key)) Post_NameBody((const void*)(size_t)p.key, p.order, SkinAt(p.npc->GetModel(), p.order));
}
// GD3D11 draws bodies from its own copy of their corners, so a limb that was cut off would stay there. But it asks for the bones each time: the bone of the
// limb, and with it all that hangs on it, shrinks to a point inside of the stump while the world is drawn. Not to nothing, a normal needs a direction
void Wounds_Unfold() {
  for (auto f = g_folded.rbegin(); f != g_folded.rend(); ++f) f->first->trafo = f->second;
  g_folded.clear();
}
// The game lays flat, bright red pictures of blood below everybody who is hit. With our own blood on the ground they would lie on top of each other
static void OwnBloodOnly() {
  static oCNpc::oEBloodMode was = oCNpc::oEBloodMode_None;
  oCNpc::oEBloodMode& mode = oCNpc::modeBlood;
  if (g_set.marks > 0 && g_set.wounds > 0) {
    if (mode > oCNpc::oEBloodMode_Particles) {
      was = mode;
      mode = oCNpc::oEBloodMode_Particles;
    }
  } else if (was != oCNpc::oEBloodMode_None) {
    if (mode == oCNpc::oEBloodMode_Particles) mode = was;
    was = oCNpc::oEBloodMode_None;
  }
}
// for tests: where blade, skin and wound are in the pose that is drawn. The bones are asked again, nothing is taken from the moment of the blow
static void ProbeTake(oCNpc* npc, oCNpc* by, V3 off) {
  if (!npc->GetModel()) return;
  g_probe.npc = npc;
  g_probe.by = by;
  g_probe.left = 4;
  g_probe.at = g_hitAt;
  std::vector<Skin> skin;
  std::vector<Bone> bones;
  SkinOf(npc, npc->GetModel(), skin, bones);
  g_probe.skin.clear();
  for (const Skin& s : skin) g_probe.skin.push_back(s.at + off);
  Touch t;
  BladeOf(by, g_hitAt, t);
  g_probe.a = t.a;
  g_probe.b = t.b;
  const zVEC3 p = npc->GetPositionWorld(), q = by->GetPositionWorld();
  g_probe.root = V3{ p[0], p[1], p[2] } + off;
  g_probe.hand = { q[0], q[1], q[2] };
  float near_ = 1e9f;
  for (const V3& s : g_probe.skin) {
    const V3 d = s - OnLine(t, s);
    near_ = std::min(near_, Dot3(d, d));
  }
  Log("TEST at the blow: the nearest skin is %.0f cm from the blade, offset %.0f %.0f %.0f", sqrtf(near_), off.x, off.y, off.z);
}
static void ProbeNow() {
  if (g_probe.left <= 0) return;
  const int picture = 4 - g_probe.left--;
  oCNpc *npc = nullptr, *by = nullptr;
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
    if (l->GetData() == g_probe.npc) npc = l->GetData();
    if (l->GetData() == g_probe.by) by = l->GetData();
  }
  if (!npc || !by || !npc->GetModel()) return;
  static std::vector<Skin> skin;
  static std::vector<Bone> bones;
  skin.clear();
  SkinOf(npc, npc->GetModel(), skin, bones);
  Touch t;
  if (skin.empty() || !BladeOf(by, g_probe.at, t)) return;
  float near_ = 1e9f;
  V3 s_{}, b_{};
  for (const Apart& a : g_aparts)
    if (a.npc == npc)
      for (Skin& s : skin) s.at = s.at + a.off;
  for (const Skin& s : skin)
    if (s.mesh) {
      const V3 o = OnLine(t, s.at), d = s.at - o;
      if (Dot3(d, d) < near_) {
        near_ = Dot3(d, d);
        s_ = s.at;
        b_ = o;
      }
    }
  V3 wound{};
  bool known = false;
  for (int i = 0; i < npc->GetModel()->nodeList.GetNum(); i++)
    if (g_struck.bone && npc->GetModel()->nodeList[i] == g_struck.bone) {
      known = true;
      wound = Go(BoneOf(npc, npc->GetModel(), g_struck.bone), g_struck.at);
    }
  for (const Apart& a : g_aparts)
    if (a.npc == npc) wound = wound + a.off;
  const V3 on = OnLine(t, wound);
  if (known)
    Log("TEST wound %d: %.1f cm from the blade, %.1f flat, %.1f up", picture, sqrtf(Dot3(on - wound, on - wound)),
        sqrtf((on.x - wound.x) * (on.x - wound.x) + (on.z - wound.z) * (on.z - wound.z)), on.y - wound.y);
  static const bool dots = GetEnvironmentVariableA("ZVISUALS_DOTS", nullptr, 0) > 0;
  if (dots) {
    Impact_Dot(&s_.x, 0, 3, 0);
    Impact_Dot(&b_.x, 3, 3, 3);
    // the outline of the skin as it is worked out here
    for (size_t i = 0; i < skin.size(); i += 2)
      if (skin[i].mesh) Impact_Dot(&skin[i].at.x, 0.1f, 0.5f, 1.2f);
  }
  {
    V3 mean{};
    float most = 0;
    const size_t m = std::min(skin.size(), g_probe.skin.size());
    for (size_t i = 0; i < m; i++) {
      const V3 d = skin[i].at - g_probe.skin[i];
      mean = mean + d;
      most = std::max(most, Dot3(d, d));
    }
    if (m) mean = mean * (1.0f / m);
    const zVEC3 p = npc->GetPositionWorld(), q = by->GetPositionWorld();
    const V3 r = V3{ p[0], p[1], p[2] } - g_probe.root, h = V3{ q[0], q[1], q[2] } + SlipOf(by) - g_probe.hand, a = t.a - g_probe.a, b = t.b - g_probe.b;
    Log("TEST moved %d: victim %.0f %.0f %.0f (skin %.0f %.0f %.0f, most %.0f), striker %.0f %.0f %.0f, hilt %.0f %.0f %.0f, tip %.0f %.0f %.0f", picture, r.x,
        r.y, r.z, mean.x, mean.y, mean.z, sqrtf(most), h.x, h.y, h.z, a.x, a.y, a.z, b.x, b.y, b.z);
  }
  {
    const V3 rest = t.b - on;
    float above = 1e9f;
    const V3 q = on + rest * 0.95f;
    for (const Skin& s : skin)
      if (s.mesh) {
        const V3 d = s.at - q;
        if (d.x * d.x + d.z * d.z < 14 * 14) above = std::min(above, q.y - s.at.y);
      }
    Log("TEST tip %d: %.0f cm of blade beyond the wound, its point %.0f cm over the skin%s", picture, sqrtf(Dot3(rest, rest)), above > 1e8f ? 0 : above,
        above > 1e8f ? " (nothing below it)" : "");
  }
  {
    int many = 0;
    for (const Bow& b : g_bows)
      if (b.npc == by) {
        many++;
        Log("TEST bow %d: %s, %.3f s old, freed %.3f s ago, pose of %d nodes, bent %d, life %d, mode %d", picture, b.strikes ? "strikes" : "hit",
            (float)(Marks_Time() - b.since), b.freed ? (float)(Marks_Time() - b.freed) : -1.0f, (int)b.pose.size(),
            g_bent.count(by->GetModel()) ? (int)g_bent[by->GetModel()].size() : 0, by->attribute[0], by->GetWeaponMode());
      }
    if (!many) Log("TEST bow %d: none", picture);
    zCModel* const m_ = by->GetModel();
    for (int i = 0; i < m_->numActiveAnis && i < 6; i++)
      if (m_->aniChannels[i] && m_->aniChannels[i]->protoAni)
        Log("TEST bow %d: plays %s at %.1f", picture, m_->aniChannels[i]->protoAni->aniName.ToChar(), m_->aniChannels[i]->actFrame);
  }
  Log("TEST drawn %d: blade to the nearest skin %.0f cm flat, %.0f cm up; to the wound %.0f flat, %.0f up; the wound is %.0f flat, %.0f up from where the blow was",
      picture, sqrtf((s_.x - b_.x) * (s_.x - b_.x) + (s_.z - b_.z) * (s_.z - b_.z)), b_.y - s_.y,
      sqrtf((on.x - wound.x) * (on.x - wound.x) + (on.z - wound.z) * (on.z - wound.z)), on.y - wound.y,
      sqrtf((g_probe.at.x - wound.x) * (g_probe.at.x - wound.x) + (g_probe.at.z - wound.z) * (g_probe.at.z - wound.z)), wound.y - g_probe.at.y);
}
// After a blow the game may still move the one who was hit before the picture is drawn, by half a metre. As long as the blade is in him he is drawn where it met him
static void HoldInPlace() {
  if (std::none_of(g_aparts.begin(), g_aparts.end(), [](const Apart& a) { return a.pinned; }) || !ogame || !ogame->GetGameWorld() ||
      !ogame->GetGameWorld()->voblist_npcs)
    return;
  for (Apart& a : g_aparts) {
    if (!a.pinned) continue;
    if (!Holds(a.from)) {
      a.pinned = false;
      continue;
    }
    int guard = 0;
    for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++)
      if (l->GetData() == a.npc) {
        const zVEC3 p = a.npc->GetPositionWorld();
        const V3 d = a.pin - V3{ p[0], p[1], p[2] };
        if (Dot3(d, d) < 220 * 220) a.off = d;
        else {
          a.pinned = false;
          break;
        }
        // his flinch goes on under the blade: he is moved so that the wound stays at it
        zCModel* const model = a.npc->GetModel();
        Touch t;
        if (IsTest() && a.woundBone && a.npc != g_struckWho) {
          static double told = 0;
          if (Marks_Time() - told > 0.3) {
            told = Marks_Time();
            Log("TEST hold: somebody else was hit meanwhile");
          }
        }
        if (model && a.woundBone)
          for (int i = 0; i < model->nodeList.GetNum(); i++)
            if (model->nodeList[i] == a.woundBone) {
              const V3 wound = Go(BoneOf(a.npc, model, a.woundBone), a.woundAt) + a.off;
              if (!BladeOf(a.from, wound, t)) break;
              V3 c = OnLine(t, wound) - wound;
              c.y = std::clamp(c.y, -7.0f, 7.0f);
              // a head that is thrown back goes faster than 8 cm in a picture
              if (const float l = sqrtf(Dot3(c, c)); l > 0.1f) {
                if (IsTest() && l > 8) Log("TEST follow: the wound was %.0f cm away from the blade", l);
                a.off = a.off + c * (std::min(l, 30.0f) / l);
              }
              break;
            }
        break;
      }
  }
}
// The dead stay where the blow has put them, half a metre from where the game has them. The ground there may be lower or higher, and once their animation has
// ended the game does not ask for their bones any more: so this is done for each picture
static void Settle() {
  static double last = 0;
  const double now = Marks_Time();
  const float dt = (float)std::clamp(now - last, 0.0, 0.05);
  last = now;
  for (Apart& a : g_aparts) {
    if (a.off.x == 0 && a.off.y == 0 && a.off.z == 0) continue;
    if (!Exists(a.npc) || a.npc->GetAttribute(0) > 0 || (Holds(a.from) && a.pinned)) continue;
    const zVEC3 p = a.npc->GetPositionWorld();
    const V3 there{ p[0] + a.off.x, p[1], p[2] + a.off.z }, d = there - a.asked;
    if (Dot3(d, d) > 4) {
      SceneHit here, h;
      const float from[3] = { p[0], p[1] + 60, p[2] }, to[3] = { there.x, there.y + 60, there.z }, down[3] = { 0, -400, 0 };
      a.asked = there;
      a.lower = Scene_Trace(from, down, here, true) && Scene_Trace(to, down, h, true) ? std::clamp(h.at[1] - here.at[1], -90.0f, 60.0f) : 0;
    }
    a.off.y += (a.lower - a.off.y) * std::min(dt * 9, 1.0f);
  }
}
void Wounds_Fold() {
  OwnBloodOnly();
  Wounds_Unfold();
  HoldInPlace();
  Settle();
  Lock_Step();
  if (IsTest() && ogame && ogame->GetGameWorld() && ogame->GetGameWorld()->voblist_npcs) ProbeNow();
  g_lids.clear();
  if (g_set.wounds <= 0) return;
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return;
  if (std::none_of(g_bodies.begin(), g_bodies.end(), [](const auto& b) { return !b.second.cuts.empty(); })) return;
  // by the list of the world: a body that is known here may have been deleted
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
    oCNpc* const npc = l->GetData();
    const auto it = npc ? g_bodies.find(npc) : g_bodies.end();
    if (it == g_bodies.end() || it->second.cuts.empty()) continue;
    zCModel* const model = npc->GetModel();
    if (!model || model != it->second.model) continue;
    V3 off{};
    for (const Apart& a : g_aparts)
      if (a.npc == npc) off = a.off;
    for (const Cut& c : it->second.cuts)
      for (const auto& s : c.neck)
        for (int i = 0; i < model->nodeList.GetNum(); i++)
          if (model->nodeList[i] == s.first) {
            g_folded.push_back({ s.first, s.first->trafo });
            s.first->trafo = s.second;
          }
    for (const Cut& c : it->second.cuts)
      for (const auto& s : c.stiff)
        for (int i = 0; i < model->nodeList.GetNum(); i++)
          if (model->nodeList[i] == s.first) {
            g_folded.push_back({ s.first, s.first->trafo });
            s.first->trafo = s.second;
          }
    for (const Cut& c : it->second.cuts) {
      if (c.lid.empty() || !c.stays) continue;
      const Bone b = BoneOf(npc, model, c.stays);
      Lid l{ c.lidName, c.lid };
      if (Post_Is11() && (size_t)c.lidName <= 0xFFFF)
        if (const zCTexture* const worn = SkinAt(model, c.order)) l.name = worn;
      for (PieceCorner& k : l.now) {
        const V3 at = Go(b, { k.at[0], k.at[1], k.at[2] }) + off, nn = Unit(Turn(b, { k.n[0], k.n[1], k.n[2] }));
        memcpy(k.at, &at, 12);
        memcpy(k.n, &nn, 12);
      }
      g_lids.push_back(std::move(l));
    }
    for (const Cut& c : it->second.cuts)
      for (int i = 0; i < model->nodeList.GetNum(); i++) {
        if (model->nodeList[i] != c.node) continue;
        // with Direct3D 9 the skin is gone already. A head, or what a hand holds, still hangs there
        bool hangs = Post_Is11();
        for (int k = 0; k < model->nodeList.GetNum() && !hangs; k++) hangs = model->nodeList[k]->nodeVisual && Under(model->nodeList[k], c.node);
        if (!hangs) continue;
        zMAT4& m = c.node->trafo;
        // the place is known from the bone that carries it, and is wanted from the one before the limb
        V3 to = c.hollow;
        if (c.stays && c.node->parentNode) {
          Bone b = BoneOf(npc, model, c.stays);
          // down again over the bones that are stiff
          for (auto s = c.stiff.rbegin(); s != c.stiff.rend(); ++s) {
            Bone x;
            for (int r = 0; r < 3; r++)
              for (int k = 0; k < 4; k++)
                x.m[r][k] = b.m[r][0] * s->second[0][k] + b.m[r][1] * s->second[1][k] + b.m[r][2] * s->second[2][k] + (k == 3 ? b.m[r][3] : 0);
            b = x;
          }
          if (c.stiff.empty()) b = BoneOf(npc, model, c.node->parentNode);
          to = Back(b, Go(BoneOf(npc, model, c.stays), c.hollow) - V3{ b.m[0][3], b.m[1][3], b.m[2][3] });
        }
        g_folded.push_back({ c.node, m });
        for (int r = 0; r < 3; r++) {
          m[r][3] = c.stays && c.node->parentNode ? (&to.x)[r] : m[r][3] + m[r][0] * c.hollow.x + m[r][1] * c.hollow.y + m[r][2] * c.hollow.z;
          for (int j = 0; j < 3; j++) m[r][j] *= 0.001f;
        }
      }
  }
}
void Wounds_End() {
  // backwards: two wounds may have moved the same corner
  for (auto u = g_undo.rbegin(); u != g_undo.rend(); ++u) memcpy(u->at, u->was, 17);
  g_undo.clear();
  // now the pictures of this body are known
  if (g_drawn) LidNames(g_drawn);
  if (g_drawn)
    for (const Piece& p : g_pieces)
      if (p.npc == g_drawn) {
        if (!Post_Knows((const void*)(size_t)p.key)) Post_NameBody((const void*)(size_t)p.key, p.order, SkinAt(p.npc->GetModel(), p.order));
      }
  g_drawn = nullptr;
}

// ---------------------------------------------------------------- in a save
// Bones and meshes are named by their numbers in the model: the same creature has them in the same order after a load
struct Waiting {
  std::string who, looks, data;
  float at[3];
  int life;
};
static std::vector<Waiting> g_waiting;
static std::string NameOf(const zSTRING& s) {
  const char* c = const_cast<zSTRING&>(s).ToChar();
  return c ? c : "";
}
static int NodeAt(zCModel* m, const zCModelNodeInst* n) {
  for (int i = 0; n && i < m->nodeList.GetNum(); i++)
    if (m->nodeList[i] == n) return i;
  return -1;
}
static int MeshAt(zCModel* m, const zCMeshSoftSkin* s) {
  for (int i = 0; i < m->meshSoftSkinList.GetNum(); i++)
    if (m->meshSoftSkinList[i] == s) return i;
  return -1;
}
static unsigned AgeOf(ULONGLONG born) {
  const ULONGLONG now = GetTickCount64();
  return now > born ? (unsigned)std::min(now - born, (ULONGLONG)86400000) : 0;
}
static ULONGLONG BornOf(unsigned age) {
  const ULONGLONG now = GetTickCount64();
  return now > age ? now - age : 1;
}
struct SavedWound {
  int kind, bone;
  float at[3], out[3], along[3], size, seed, heavy, cap, left, goal;
  unsigned age;
};
struct SavedDentOf {
  int mesh, offset;
  float by[3];
};
struct SavedCrystal {
  int bone;
  V3 way, slit;
  float length, thick, seed;
  unsigned age;
  int shaft;
};
struct SavedBone {
  int node;
  float m[4][4];
};
struct SavedLoose {
  int mesh, offset;
  V3 at;
};
struct SavedCorner {
  int mesh, offset, count;
};
struct SavedPiece {
  int order;
  V3 low, tip, home, at, v, axis;
  float round, far_, spin, angle, thick;
  int rests;
  unsigned age;
};

static std::string PackBody(oCNpc* npc, zCModel* model, const Body& body) {
  Pack to;
  std::vector<int> meshes;
  for (int i = 0; i < model->meshSoftSkinList.GetNum(); i++) meshes.push_back(model->meshSoftSkinList[i] ? model->meshSoftSkinList[i]->posList.GetNum() : 0);
  to.Put(model->nodeList.GetNum());
  to.All(meshes);
  to.Put(body.dry);
  to.Put(body.person);
  to.Put(body.life);
  V3 off{};
  if (npc->GetAttribute(0) <= 0)
    for (const Apart& a : g_aparts)
      if (a.npc == npc) off = a.off;
  to.Put(off);
  auto bones = [&](const std::vector<std::pair<zCModelNodeInst*, zMAT4>>& from) {
    std::vector<SavedBone> all;
    for (const auto& b : from) {
      SavedBone s{ NodeAt(model, b.first) };
      memcpy(s.m, &b.second, sizeof(s.m));
      all.push_back(s);
    }
    to.All(all);
  };
  to.Put((unsigned)body.wounds.size());
  for (const Wound& w : body.wounds) {
    SavedWound s{ w.kind, NodeAt(model, w.bone) };
    memcpy(s.at, w.at, 12);
    memcpy(s.out, w.out, 12);
    memcpy(s.along, w.along, 12);
    s.size = w.size;
    s.seed = w.seed;
    s.heavy = w.heavy;
    s.cap = w.cap;
    s.left = w.left;
    s.goal = w.goal;
    s.age = AgeOf(w.born);
    to.Put(s);
    std::vector<SavedDentOf> dents;
    for (const Dent& d : w.dents) dents.push_back({ MeshAt(model, d.skin), d.offset, { d.by[0], d.by[1], d.by[2] } });
    to.All(dents);
    to.Put((unsigned)w.crystals.size());
    for (const Crystal& c : w.crystals) {
      to.Put(SavedCrystal{ c.bone, c.way, c.slit, c.length, c.thick, c.seed, AgeOf(c.born), c.shaft });
      to.All(c.roots);
    }
  }
  to.Put((unsigned)body.cuts.size());
  for (const Cut& c : body.cuts) {
    to.Put(NodeAt(model, c.node));
    to.Put(NodeAt(model, c.stays));
    to.Put(c.hollow);
    to.Put(c.order);
    bones(c.stiff);
    bones(c.neck);
    to.All(c.lid);
    std::vector<SavedLoose> loose;
    for (const Loose& l : c.loose) loose.push_back({ MeshAt(model, l.skin), l.offset, l.at });
    std::vector<SavedCorner> corners;
    for (const CutCorner& k : c.corners) corners.push_back({ MeshAt(model, k.skin), k.offset, k.count });
    to.All(loose);
    to.All(corners);
  }
  unsigned count = 0;
  for (const Piece& p : g_pieces) count += p.npc == npc;
  to.Put(count);
  for (const Piece& p : g_pieces)
    if (p.npc == npc) {
      to.Put(SavedPiece{ p.order, p.low, p.tip, p.home, p.at, p.v, p.axis, p.round, p.far_, p.spin, p.angle, p.thick, p.rests, AgeOf(p.born) });
      to.All(p.corners);
    }
  return to.d;
}
static bool UnpackBody(oCNpc* npc, zCModel* model, const std::string& data) {
  Unpack from(data);
  const int nodes = from.Get<int>();
  const std::vector<int> meshes = from.All<int>();
  if (!from.good || nodes != model->nodeList.GetNum() || (int)meshes.size() != model->meshSoftSkinList.GetNum()) return false;
  for (int i = 0; i < (int)meshes.size(); i++)
    if (meshes[i] != (model->meshSoftSkinList[i] ? model->meshSoftSkinList[i]->posList.GetNum() : 0)) return false;
  auto node = [&](int i) { return i >= 0 && i < nodes ? model->nodeList[i] : nullptr; };
  auto mesh = [&](int i) { return i >= 0 && i < (int)meshes.size() ? model->meshSoftSkinList[i] : nullptr; };
  auto bones = [&](std::vector<std::pair<zCModelNodeInst*, zMAT4>>& to) {
    for (const SavedBone& s : from.All<SavedBone>())
      if (zCModelNodeInst* n = node(s.node)) {
        zMAT4 m;
        memcpy(&m, s.m, sizeof(s.m));
        to.push_back({ n, m });
      }
  };
  // the picture that the part with this number wears
  Body body;
  body.model = model;
  body.instance = npc->GetInstance();
  body.dry = from.Get<bool>();
  body.person = from.Get<float>();
  body.life = from.Get<int>();
  const V3 off = from.Get<V3>();
  const unsigned wounds = from.Get<unsigned>();
  for (unsigned i = 0; i < wounds && from.good; i++) {
    const SavedWound s = from.Get<SavedWound>();
    Wound w{};
    w.kind = s.kind;
    w.bone = node(s.bone);
    memcpy(w.at, s.at, 12);
    memcpy(w.out, s.out, 12);
    memcpy(w.along, s.along, 12);
    w.size = s.size;
    w.seed = s.seed;
    w.heavy = s.heavy;
    w.cap = s.cap;
    w.left = s.left;
    w.goal = s.goal;
    w.born = BornOf(s.age);
    for (const SavedDentOf& d : from.All<SavedDentOf>())
      if (zCMeshSoftSkin* m = mesh(d.mesh)) w.dents.push_back({ m, d.offset, { d.by[0], d.by[1], d.by[2] } });
    const unsigned crystals = from.Get<unsigned>();
    for (unsigned k = 0; k < crystals && from.good; k++) {
      const SavedCrystal c = from.Get<SavedCrystal>();
      Crystal to{ from.All<Root>(), c.bone, c.way, c.slit, c.length, c.thick, c.seed, BornOf(c.age), c.shaft != 0 };
      bool there = to.bone >= 0 && to.bone < nodes;
      for (const Root& r : to.roots) there &= r.bone >= 0 && r.bone < nodes;
      if (there) w.crystals.push_back(std::move(to));
    }
    if (w.bone) body.wounds.push_back(std::move(w));
  }
  const unsigned cuts = from.Get<unsigned>();
  for (unsigned i = 0; i < cuts && from.good; i++) {
    Cut c{};
    c.node = node(from.Get<int>());
    c.stays = node(from.Get<int>());
    c.hollow = from.Get<V3>();
    c.order = from.Get<int>();
    bones(c.stiff);
    bones(c.neck);
    c.lid = from.All<PieceCorner>();
    for (const SavedLoose& l : from.All<SavedLoose>())
      if (zCMeshSoftSkin* m = mesh(l.mesh)) c.loose.push_back({ m, l.offset, l.at });
    for (const SavedCorner& k : from.All<SavedCorner>())
      if (zCMeshSoftSkin* m = mesh(k.mesh)) c.corners.push_back({ m, k.offset, k.count });
    c.key = ++g_keys % 60000 + 1;
    zCTexture* const worn = Post_Is11() ? SkinAt(model, c.order) : nullptr;
    c.lidName = worn ? (const void*)worn : (const void*)(size_t)c.key;
    if (c.node) body.cuts.push_back(std::move(c));
  }
  std::vector<Piece> pieces;
  const unsigned count = from.Get<unsigned>();
  for (unsigned i = 0; i < count && from.good; i++) {
    const SavedPiece s = from.Get<SavedPiece>();
    Piece p{};
    p.npc = npc;
    p.order = s.order;
    p.key = ++g_keys % 60000 + 1;
    p.skin = SkinAt(model, s.order);
    p.corners = from.All<PieceCorner>();
    p.low = s.low;
    p.tip = s.tip;
    p.home = s.home;
    p.at = s.at;
    p.v = s.v;
    p.axis = s.axis;
    p.round = s.round;
    p.far_ = s.far_;
    p.spin = s.spin;
    p.angle = s.angle;
    p.thick = s.thick;
    p.rests = s.rests != 0;
    p.born = BornOf(s.age);
    p.told = 9;
    pieces.push_back(std::move(p));
  }
  if (!from.good) return false;
  g_bodies[npc] = std::move(body);
  for (Piece& p : pieces) g_pieces.push_back(std::move(p));
  // drawn where the blow had put him
  if (npc->GetAttribute(0) <= 0 && Dot3(off, off) > 0.01f && g_aparts.size() < 24) {
    const double t = Marks_Time();
    g_aparts.push_back({ npc, t - 10, t, off, nullptr });
  }
  return true;
}
void Wounds_Keep(Pack& to) {
  std::vector<Waiting> all = g_waiting;
  int guard = 0;
  if (g_woundWorld == Scene_Known())
    for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
      oCNpc* const npc = l->GetData();
      const auto it = npc ? g_bodies.find(npc) : g_bodies.end();
      if (it == g_bodies.end() || (it->second.wounds.empty() && it->second.cuts.empty())) continue;
      zCModel* const model = npc->GetModel();
      if (!model || model != it->second.model || npc->GetInstance() != it->second.instance) continue;
      const zVEC3 p = npc->GetPositionWorld();
      all.push_back(
          { NameOf(npc->GetInstanceName()), NameOf(model->GetVisualName()), PackBody(npc, model, it->second), { p[0], p[1], p[2] }, npc->GetAttribute(0) });
    }
  to.Put((unsigned)all.size());
  for (const Waiting& w : all) {
    to.Text(w.who);
    to.Text(w.looks);
    to.Text(w.data);
    for (float f : w.at) to.Put(f);
    to.Put(w.life);
  }
}
void Wounds_Restore(Unpack& from) {
  g_woundWorld = Scene_Known();
  const unsigned count = from.Get<unsigned>();
  for (unsigned i = 0; i < count && from.good; i++) {
    Waiting w;
    w.who = from.Text();
    w.looks = from.Text();
    w.data = from.Text();
    for (float& f : w.at) f = from.Get<float>();
    w.life = from.Get<int>();
    if (from.good) g_waiting.push_back(std::move(w));
  }
}
// The game brings those who are far away into the world only when the player comes near
void Wounds_Seat() {
  static ULONGLONG last = 0;
  const ULONGLONG now = GetTickCount64();
  if (g_waiting.empty() || now - last < 250) return;
  last = now;
  for (size_t i = 0; i < g_waiting.size();) {
    const Waiting& w = g_waiting[i];
    oCNpc* best = nullptr;
    // the dead lie where they were. The living may have taken some steps
    float near_ = w.life <= 0 ? 150.0f : 600.0f;
    int guard = 0;
    for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
      oCNpc* const npc = l->GetData();
      if (!npc || g_bodies.count(npc) || (npc->GetAttribute(0) <= 0) != (w.life <= 0)) continue;
      const zVEC3 p = npc->GetPositionWorld();
      const V3 d{ p[0] - w.at[0], p[1] - w.at[1], p[2] - w.at[2] };
      const float far_ = sqrtf(Dot3(d, d));
      if (far_ >= near_ || !npc->GetModel() || NameOf(npc->GetInstanceName()) != w.who) continue;
      near_ = far_;
      best = npc;
    }
    if (!best) {
      i++;
      continue;
    }
    const bool good = NameOf(best->GetModel()->GetVisualName()) == w.looks && UnpackBody(best, best->GetModel(), w.data);
    if (IsTest())
      Log("TEST wounds of %s are %s: %d wounds, %d cuts, %.0f cm from where he was", w.who.c_str(), good ? "back" : "LOST",
          good ? (int)g_bodies[best].wounds.size() : 0, good ? (int)g_bodies[best].cuts.size() : 0, near_);
    g_waiting.erase(g_waiting.begin() + i);
  }
}
// everybody who is known here is gone, or somebody else
void Wounds_Clear() {
  Wounds_Unfold();
  g_bodies.clear();
  g_waiting.clear();
  g_fallen.clear();
  g_drops.clear();
  g_pieces.clear();
  g_lids.clear();
  g_swings.clear();
  g_aparts.clear();
  g_bows.clear();
  g_locks.clear();
  g_sags.clear();
  g_bent.clear();
  g_strikePose.clear();
  g_struck = {};
  g_struckWho = nullptr;
  g_striker = nullptr;
  g_whoCuts = nullptr;
  g_strike = nullptr;
  g_drawn = nullptr;
  g_probe = {};
  g_severed = false;
}

}  // namespace ENGINE
