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
#include <unordered_map>
#include "Scene.h"

namespace ENGINE {

enum { SLASH, PIERCE, BLUNT, BURN, FROST, CLAW, SHOCK, STUMP };
static const char* const kNames[] = { "slash", "pierce", "blunt", "burn", "frost", "claw", "shock", "stump" };
static const size_t kMost = 8;

struct V3 { float x, y, z; };
struct Dent { zCMeshSoftSkin* skin; int offset; float by[3]; };
// A crystal of ice stands between two corners of the skin and goes with them. by: how far the dent below it is pushed in
struct Root { int bone; float weight; V3 at, by; };
struct Crystal { std::vector<Root> roots; int bone; V3 way, slit; float length, thick, seed; ULONGLONG born; bool shaft = false; };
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
struct CutCorner { zCMeshSoftSkin* skin; int offset, count; };
struct Cut { zCModelNodeInst* node; std::vector<CutCorner> corners; };
struct Body { std::vector<Wound> wounds; std::vector<Cut> cuts; int instance = 0, life = -1; bool dry = false; float person = 0; ULONGLONG seen = 0; zCModel* model = nullptr; };
static std::unordered_map<oCNpc*, Body> g_bodies;
static unsigned g_woundWorld = 0;

static V3 operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
static V3 operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static V3 operator*(V3 a, float f) { return { a.x * f, a.y * f, a.z * f }; }
static float Dot3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 Cross3(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static V3 Unit(V3 a) { const float l = sqrtf(Dot3(a, a)); return l > 1e-5f ? a * (1 / l) : V3{ 0, 1, 0 }; }
static float Chance() { static unsigned n = GetTickCount(); n = n * 1664525u + 1013904223u; return (n >> 8) / 16777216.0f; }

// bone to world
struct Bone { float m[3][4]; };
static V3 Go(const Bone& b, V3 p) { return { b.m[0][0] * p.x + b.m[0][1] * p.y + b.m[0][2] * p.z + b.m[0][3], b.m[1][0] * p.x + b.m[1][1] * p.y + b.m[1][2] * p.z + b.m[1][3], b.m[2][0] * p.x + b.m[2][1] * p.y + b.m[2][2] * p.z + b.m[2][3] }; }
static V3 Turn(const Bone& b, V3 p) { return { b.m[0][0] * p.x + b.m[0][1] * p.y + b.m[0][2] * p.z, b.m[1][0] * p.x + b.m[1][1] * p.y + b.m[1][2] * p.z, b.m[2][0] * p.x + b.m[2][1] * p.y + b.m[2][2] * p.z }; }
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
static Bone BoneOf(zCVob* vob, zCModel* model, zCModelNodeInst* node) {
  const zMAT4 inner = model->GetTrafoNodeToModel(node);
  const zMAT4& outer = vob->trafoObjToWorld;
  const zVEC3 large = model->modelScaleOn ? model->modelScale : zVEC3(1, 1, 1);
  Bone b;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) b.m[r][c] = outer[r][0] * inner[0][c] * large[0] + outer[r][1] * inner[1][c] * large[1] + outer[r][2] * inner[2][c] * large[2];
    b.m[r][3] += outer[r][3];
  }
  return b;
}

// a corner of the skin as it is now. first: where its weights begin, count: how many
struct Skin { V3 at, out; int bone; zCMeshSoftSkin* mesh; int first, count; };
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
        for (int c = 0; c < 3; c++) { const int w = sub.triList[t].wedge[c]; const int p = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : points; good &= p < points; k[c] = first + p; }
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
      if (count < 0 || count > 32) { all.resize(first); break; }
      Skin k{ {}, {}, -1, mesh, (int)(at - mesh->vertWeightStream), count };
      float most = -1;
      for (int i = 0; i < count; i++, at += 17) {
        float w; V3 p;
        memcpy(&w, at, 4);
        memcpy(&p, at + 4, 12);
        const int bone = at[16];
        if (bone >= nodes) continue;
        k.at = k.at + Go(bones[bone], p) * w;
        if (w > most) { most = w; k.bone = bone; }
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
    for (int v = 0; v < mesh->posList.GetNum(); v++) all.push_back({ Go(bones[i], { mesh->posList[v][0], mesh->posList[v][1], mesh->posList[v][2] }), {}, i, nullptr, 0, 0 });
    normals(mesh, first);
  }
  const zTBBox3D& b = npc->bbox3D;
  const V3 mid{ (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 };
  for (Skin& s : all) { s.out = Unit(s.out); if (Dot3(s.out, s.at - mid) < 0) s.out = s.out * -1; }
}

static bool IsTest() { static const bool t = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0; return t; }

// from: where the blow comes from. heavy: 0 = a scratch, 1 = deadly. high: height on the body, 0 to 1, below 0 = by chance
// what strikes: a blade from the hand to its tip, a mouth or a claw. move: where to
struct Touch { V3 a{}, b{}, move{}; };
static V3 OnLine(const Touch& t, V3 p) { const V3 l = t.b - t.a; return t.a + l * std::clamp(Dot3(p - t.a, l) / std::max(Dot3(l, l), 0.01f), 0.0f, 1.0f); }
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
    for (int i = 0; i < 3; i++) for (float e : { box.mins[i], box.maxs[i] }) if (fabsf(e) > fabsf(most)) { most = e; axis = i; }
    (&tip.x)[axis] = most;
    t.a = Go(b, tip * 0.2f); t.b = Go(b, tip);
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
    if (Dot3(d, d) < best) { best = Dot3(d, d); t.a = at; t.b = at + Unit(d) * 25; }
  }
  return best < 1e12f;
}
// where the blades were a moment ago: that says which way they go
struct Swing { V3 tip, before; ULONGLONG time; };
static std::unordered_map<oCNpc*, Swing> g_swings;
void Wounds_Track(zCVob* vob) {
  if (g_set.wounds <= 0) return;
  oCNpc* npc = (oCNpc*)vob;
  if (!npc->GetWeapon()) return;
  Touch t;
  if (!BladeOf(npc, {}, t)) return;
  if (g_swings.size() > 64) g_swings.clear();
  Swing& s = g_swings[npc];
  s.before = s.tip;
  s.tip = t.b;
  s.time = GetTickCount64();
  static const bool told = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_WOUND", v, sizeof(v)) > 0 && atoi(v) == 22; }();
  if (told && npc != oCNpc::player) {
    const zVEC3 p = npc->GetPositionWorld(), r = npc->GetRightVectorWorld(), f = npc->GetAtVectorWorld();
    const V3 d = t.b - V3{ p[0], p[1], p[2] };
    char anis[120] = {};
    zCModel* m = npc->GetModel();
    for (int i = 0; i < m->numActiveAnis && i < 6; i++) if (m->aniChannels[i] && m->aniChannels[i]->protoAni) sprintf_s(anis + strlen(anis), sizeof(anis) - strlen(anis), " %.30s@%.1f", m->aniChannels[i]->protoAni->aniName.ToChar(), m->aniChannels[i]->actFrame);
    if (strstr(anis, "ATTACK")) Log("TEST tip: right %.0f up %.0f ahead %.0f,%s", d.x * r[0] + d.y * r[1] + d.z * r[2], d.y, d.x * f[0] + d.y * f[1] + d.z * f[2], anis);
  }
}

// ---------------------------------------------------------------- blood that flies and stays on the ground
struct Drop3 { V3 at, v; float size; V3 on, n; bool lies; ULONGLONG born; };
static std::vector<Drop3> g_drops;
static bool Trace(V3 from, V3 way, V3& at, V3& n) {
  zCWorld* world = ogame ? ogame->GetGameWorld() : nullptr;
  if (!world || !world->TraceRayNearestHit(zVEC3(from.x, from.y, from.z), zVEC3(way.x, way.y, way.z), (zCVob*)nullptr, zTRACERAY_VOB_IGNORE | zTRACERAY_STAT_POLY | zTRACERAY_POLY_NORMAL | zTRACERAY_POLY_IGNORE_TRANSP)) return false;
  const auto& r = world->traceRayReport;
  at = { r.foundIntersection[0], r.foundIntersection[1], r.foundIntersection[2] };
  n = Unit({ r.foundPolyNormal[0], r.foundPolyNormal[1], r.foundPolyNormal[2] });
  if (Dot3(n, way) > 0) n = n * -1;
  return true;
}
static void Bleed(V3 at, V3 out, V3 move, float share, int count) {
  V3 on, n;
  if (!Trace(at + V3{ 0, 20, 0 }, { 0, -900, 0 }, on, n) || n.y < 0.3f) return;
  const ULONGLONG now = GetTickCount64();
  for (int i = 0; i < count; i++) {
    const V3 any{ Chance() * 2 - 1, Chance() * 1.6f - 0.4f, Chance() * 2 - 1 };
    const float fast = (70 + 230 * Chance()) * (0.55f + 0.75f * share);
    g_drops.push_back({ at, (out * 0.7f + move * 0.7f + any * 0.65f) * fast, (0.35f + 1.0f * Chance() * Chance()) * (0.7f + 0.6f * share), on, n, false, now });
  }
  if (g_drops.size() > 700) g_drops.erase(g_drops.begin(), g_drops.begin() + (g_drops.size() - 700));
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
    if (age > 100) { g_drops.erase(g_drops.begin() + i); continue; }
    if (!d.lies) {
      d.v.y -= 980 * dt;
      d.at = d.at + d.v * dt;
      const float high = Dot3(d.at - d.on, d.n);
      if (high < 0) { d.at = d.at - d.n * high; d.lies = true; d.size *= 2.6f + 3.6f * Chance(); }
      else if (age > 4) { g_drops.erase(g_drops.begin() + i); continue; }
    }
    all.push_back({ { d.at.x, d.at.y, d.at.z }, { d.n.x, d.n.y, d.n.z }, { d.v.x, d.v.y, d.v.z }, d.size, age, d.lies });
    i++;
  }
  return all;
}

// ---------------------------------------------------------------- limbs that are cut off
struct Piece { oCNpc* npc; int key, order; std::vector<PieceCorner> corners, now; V3 at, v, axis; float spin, angle, thick; bool rests; ULONGLONG born; };
static std::vector<Piece> g_pieces;
static ULONGLONG g_pieceTime = 0;
static PieceCorner Corner(V3 at, float u, float v, V3 n, DWORD set) { return { { at.x, at.y, at.z }, u, v, { n.x, n.y, n.z }, set }; }
static bool Under(zCModelNodeInst* n, zCModelNodeInst* top) { for (int guard = 0; n && guard < 100; n = n->parentNode, guard++) if (n == top) return true; return false; }
static bool Sever(oCNpc* npc, Body& body, zCModel* model, const std::vector<Skin>& skin, const std::vector<Bone>& bones, int hitBone, V3 hitAt, V3 move, float share) {
  auto limb = [](zCModelNodeInst* n) {
    const char* name = n && n->protoNode ? n->protoNode->nodeName.ToChar() : nullptr;
    if (!name) return false;
    for (const char* part : { "HEAD", "ARM", "HAND", "THIGH", "CALF", "FOOT", "LEG", "TAIL", "WING", "TOE", "FINGER", "JAW" }) if (strstr(name, part)) return true;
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
      if (Dot3(d, d) < best) { best = Dot3(d, d); node = n; }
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
  for (const Cut& c : body.cuts) if (Under(node, c.node)) return false;
  int nodeAt = 0;
  for (int i = 0; i < model->nodeList.GetNum(); i++) if (model->nodeList[i] == node) nodeAt = i;
  const V3 joint{ bones[nodeAt].m[0][3], bones[nodeAt].m[1][3], bones[nodeAt].m[2][3] };
  Cut cut{ node };
  V3 middle{};
  int count = 0;
  for (size_t i = 0; i < skin.size(); i++) if (in[i]) { cut.corners.push_back({ skin[i].mesh, skin[i].first, skin[i].count }); middle = middle + skin[i].at; count++; }
  middle = middle * (1.0f / count);
  // the piece itself, and how wide the place is where it was
  static int keys = 0;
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
      p.npc = npc; p.order = order;
      for (int t = 0; t < sub.triList.GetNum(); t++) {
        size_t k[3];
        int inside = 0;
        bool good = true;
        for (int c = 0; c < 3; c++) {
          const int w = sub.triList[t].wedge[c], at = w < sub.wedgeList.GetNum() ? sub.wedgeList[w].position : 1 << 30;
          good &= at < mesh->posList.GetNum() && first + at < skin.size();
          if (good) { k[c] = first + at; inside += in[k[c]]; }
        }
        if (!good || !inside) continue;
        for (int c = 0; c < 3; c++) {
          const auto& w = sub.wedgeList[sub.triList[t].wedge[c]];
          const Skin& at = skin[k[c]];
          if (!in[k[c]]) { const V3 d = at.at - joint; ring += sqrtf(Dot3(d, d)); rings++; }
          p.corners.push_back(Corner((in[k[c]] ? at.at : joint) - middle, w.texUV[0], w.texUV[1], in[k[c]] ? at.out : Unit(joint - middle), in[k[c]] ? 0x99000000 : 0x99FF0000));
        }
      }
      if (!p.corners.empty()) made.push_back(std::move(p));
    }
    first += mesh->posList.GetNum();
  }
  if (made.empty() || !rings) return false;
  ring = std::clamp(ring / rings, 4.0f, 45.0f);
  const V3 away = Unit(middle - joint), v = (away * 0.7f + move * 0.9f + V3{ 0, 0.9f, 0 }) * (150 + 130 * share), axis = Unit({ Chance() - 0.5f, Chance() - 0.5f, Chance() - 0.5f });
  const float spin = 4 + 7 * Chance();
  float thick = 1e9f;
  zTBBox3D box;
  for (int i = 0; i < 3; i++) { box.mins[i] = 1e9f; box.maxs[i] = -1e9f; }
  for (const Piece& p : made) for (const PieceCorner& c : p.corners) for (int i = 0; i < 3; i++) { box.mins[i] = std::min(box.mins[i], c.at[i]); box.maxs[i] = std::max(box.maxs[i], c.at[i]); }
  for (int i = 0; i < 3; i++) thick = std::min(thick, (box.maxs[i] - box.mins[i]) * 0.40f);
  const ULONGLONG now = GetTickCount64();
  for (Piece& p : made) {
    p.key = ++keys % 60000 + 1; p.at = middle; p.v = v; p.axis = axis; p.spin = spin; p.thick = std::max(thick, 2.0f); p.born = now;
    g_pieces.push_back(std::move(p));
  }
  if (g_pieces.size() > 24) g_pieces.erase(g_pieces.begin(), g_pieces.begin() + (g_pieces.size() - 24));
  // the stump
  Wound w{};
  w.kind = STUMP;
  w.bone = node;
  const V3 out = Unit(Back(bones[nodeAt], away)), side = Unit(Cross3({ 0.3f, 1, 0.2f }, out));
  memcpy(w.out, &out, 12); memcpy(w.along, &side, 12);
  w.size = ring; w.seed = Chance() * 0.95f; w.left = w.goal = 1; w.born = now;
  body.wounds.push_back(std::move(w));
  Bleed(joint, away, move, 1, body.dry ? 0 : 70);
  if (IsTest()) Log("TEST cut off %s: %d of %d corners, %d pieces, ring %.1f", node->protoNode->nodeName.ToChar(), count, all, (int)made.size(), ring);
  body.cuts.push_back(std::move(cut));
  return true;
}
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
    if (now - p.born > 240000) { g_pieces.erase(g_pieces.begin() + i); continue; }
    i++;
    if (!p.rests && dt > 0) {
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
      }
      else p.at = p.at + step;
      if (now - p.born > 12000) p.rests = true;
    }
    const float s = sinf(p.angle), c = cosf(p.angle);
    auto turn = [&](const float* f) { const V3 v{ f[0], f[1], f[2] }; return v * c + Cross3(p.axis, v) * s + p.axis * (Dot3(p.axis, v) * (1 - c)); };
    p.now = p.corners;
    for (PieceCorner& k : p.now) { const V3 at = p.at + turn(k.at), n = turn(k.n); memcpy(k.at, &at, 12); memcpy(k.n, &n, 12); }
    all.push_back({ (const void*)(size_t)p.key, p.now.data(), (int)p.now.size() });
  }
  return all;
}

// A picture of the game as it lies in its files: a head of nine numbers, then the smallest size first
std::string Game_PictureName(const void* picture) { const zSTRING s = ((zCTexture*)picture)->GetObjectName(); return s.ToChar() ? s.ToChar() : ""; }
bool Game_Picture(const char* name, std::vector<unsigned char>& all) {
  all.clear();
  if (!zoptions || !zfactory) return false;
  const zSTRING folder = zoptions->GetDirString(zTOptionPaths::DIR_COMPILED_TEXTURES);
  char path[300];
  sprintf_s(path, "%s%s-C.TEX", folder.ToChar() ? folder.ToChar() : "", name);
  zFILE* file = zfactory->CreateZFile(zSTRING(path));
  if (!file) return false;
  if (file->Exists() && !file->Open(false)) { const long size = file->Size(); if (size > 36 && size < 4000000) { all.resize(size); if (file->Read(all.data(), size) != size) all.clear(); } file->Close(); }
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
        sum += share; high += share * z;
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
    c.length = large; c.thick = large * (0.30f + 0.08f * Chance()); c.seed = Chance();
    c.born = GetTickCount64() + (ULONGLONG)(Chance() * 160);
    w.crystals.push_back(std::move(c));
  }
}
// Worn blocks with a broken top, wider along the split than across it. Once in each picture, from the bones as they are now
const std::vector<PieceCorner>& Wounds_Crystals() {
  static std::vector<PieceCorner> all;
  all.clear();
  bool any = false;
  for (const auto& b : g_bodies) for (const Wound& w : b.second.wounds) any |= !w.crystals.empty();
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
    const float bright = (own.r * 0.3f + own.g * 0.59f + own.b * 0.11f) / 255, open = std::max(shade1[0] * 0.3f + shade1[1] * 0.59f + shade1[2] * 0.11f, 0.05f),       // at night nothing on a body may be lighter than its frost
      dim = 1 - std::clamp(bright / open, 0.45f, 1.0f) * (0.50f + 0.50f * std::clamp((open - 0.30f) / 0.45f, 0.0f, 1.0f));
    static float told = -1;
    if (fabsf(told - open) > 0.2f) { told = open; Log("ice: light of the body %.2f, of the world %.2f, dimmed by %.2f", bright, open, dim); }
    for (const Wound& w : body.wounds) {
      if (w.crystals.empty()) continue;
      const float left = w.left * (w.kind == FROST ? std::clamp((150 - (now - w.born) / 1000.0f) / 50, 0.0f, 1.0f) : 1);
      if (bones.empty()) for (int i = 0; i < model->nodeList.GetNum(); i++) bones.push_back(BoneOf(npc, model, model->nodeList[i]));
      for (const Crystal& c : w.crystals) {
        if (now <= c.born || c.bone >= (int)bones.size()) continue;
        bool gone = false;
        for (const Cut& cut : body.cuts) gone |= Under(model->nodeList[c.bone], cut.node);
        if (gone) continue;
        const float t = std::min((now - c.born) / 220.0f, 1.0f), grown = (1 - (1 - t) * (1 - t)) * std::min(left * 1.6f, 1.0f);
        if (grown < 0.05f) continue;
        V3 root{};
        for (const Root& r : c.roots) if (r.bone < (int)bones.size()) root = root + Go(bones[r.bone], r.at) * r.weight;
        const V3 way = Unit(Turn(bones[c.bone], c.way)), slit = Turn(bones[c.bone], c.slit), side = Unit(slit - way * Dot3(slit, way)), up = Cross3(way, side);
        if (c.shaft) {
          if (left < 0.35f) continue;
          const DWORD set = 0x99FF0000 | (DWORD)(dim * 255);
          auto put = [&](float x, float y, float z, V3 n, float u) { all.push_back(Corner(root + side * x + up * y + way * z, u, z, n, set)); };
          auto quad = [&](float x1, float y1, float x2, float y2, float z1, float z2, V3 n, float u) { put(x1, y1, z1, n, u); put(x2, y2, z1, n, u); put(x1, y1, z2, n, u); put(x1, y1, z2, n, u); put(x2, y2, z1, n, u); put(x2, y2, z2, n, u); };
          const float h = c.thick, l = c.length;
          quad(-h, -h, h, -h, -5, l, up * -1, 0.1f); quad(h, -h, h, h, -5, l, side, 0.3f); quad(h, h, -h, h, -5, l, up, 0.5f); quad(-h, h, -h, -h, -5, l, side * -1, 0.7f);
          quad(-2.4f, 0, 2.4f, 0, l - 9, l - 1, up, 2); quad(0, -2.4f, 0, 2.4f, l - 9, l - 1, side, 2);
          continue;
        }
        // three rings: in the body, where it breaks, and a small one on top. The top is not level
        const float length = c.length * grown, thick = c.thick, below = length * 0.50f;
        const int sides = 5;
        V3 at[3][5], n[3][5];
        for (int i = 0; i < sides; i++) {
          const float a = i * 6.2832f / sides + c.seed * 3, wild = 0.80f + 0.36f * (0.5f + 0.5f * sinf(c.seed * 90 + i * 2.4f)), high = 0.5f + 0.5f * sinf(a + c.seed * 40);
          const V3 o = side * (cosf(a) * 1.45f) + up * (sinf(a) * 0.80f);
          at[0][i] = root - way * below + o * (thick * wild * 0.80f);
          at[1][i] = root + way * (length * (0.24f + 0.18f * high)) + o * (thick * wild);
          at[2][i] = root + way * (length * (0.33f + 0.18f * high)) + o * (thick * wild * 0.62f);
          const V3 flat_ = Unit(side * (cosf(a) * 0.80f) + up * (sinf(a) * 1.45f));
          n[0][i] = flat_; n[1][i] = Unit(flat_ * 0.85f + way * 0.5f); n[2][i] = Unit(way + flat_ * 0.35f);
        }
        V3 top{};
        for (const V3& v : at[2]) top = top + v * (1.0f / sides);
        // it has broken off to a blunt edge, not flat
        top = top + way * (thick * (0.55f + 0.3f * c.seed)) + side * (thick * (c.seed - 0.5f) * 0.9f);
        const DWORD set = 0x99000000 | (DWORD)(c.seed * 255) << 16 | (DWORD)(dim * 255);
        auto put = [&](V3 v, V3 normal, float around) { const V3 d = v - root; all.push_back(Corner(v, around, Dot3(d, way), normal, set)); };
        for (int i = 0; i < sides; i++) {
          const int j = (i + 1) % sides;
          // broad broken planes, with only a little of the round light. around: the number of the side, and how far along it
          const float a = i + 0.001f, b = i + 0.999f;
          for (int r = 0; r < 2; r++) {
            V3 plane = Unit(Cross3(at[r][j] - at[r][i], at[r + 1][i] - at[r][i]));
            if (Dot3(plane, n[r][i]) < 0) plane = plane * -1;
            auto mix = [&](const V3& soft) { return Unit(plane * 0.40f + soft * 0.60f); };
            put(at[r][i], mix(n[r][i]), a); put(at[r + 1][i], mix(n[r + 1][i]), a); put(at[r][j], mix(n[r][j]), b);
            put(at[r][j], mix(n[r][j]), b); put(at[r + 1][i], mix(n[r + 1][i]), a); put(at[r + 1][j], mix(n[r + 1][j]), b);
          }
          V3 cap = Unit(Cross3(at[2][j] - at[2][i], top - at[2][i]));
          if (Dot3(cap, way) < 0) cap = cap * -1;
          put(at[2][i], Unit(cap * 0.4f + n[2][i] * 0.6f), a); put(top, Unit(cap * 0.4f + way * 0.6f), a + 0.5f); put(at[2][j], Unit(cap * 0.4f + n[2][j] * 0.6f), b);
        }
      }
    }
  }
  return all;
}

// tests that are compared with each other always hit the same place
static bool g_exact = false;
// share: how much of the whole life this blow took
struct HurtTime { LARGE_INTEGER t; HurtTime() { QueryPerformanceCounter(&t); } ~HurtTime() { if (!IsTest()) return; LARGE_INTEGER n, hz; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&hz); Log("TEST hurt took %.2f ms", (n.QuadPart - t.QuadPart) * 1000.0 / hz.QuadPart); } };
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
  if (touch) { from = OnLine(*touch, { (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 }); high = std::clamp((from.y - b.mins[1]) / std::max(size.y, 1.0f), 0.15f, 0.92f); }
  if (high < 0) high = 0.45f + 0.45f * Chance();
  const float wild = g_exact ? 0 : 0.35f;
  const V3 aim{ (b.mins[0] + b.maxs[0]) / 2 + (Chance() - 0.5f) * size.x * wild, b.mins[1] + size.y * high, (b.mins[2] + b.maxs[2]) / 2 + (Chance() - 0.5f) * size.z * wild };
  from.y = aim.y + std::clamp(from.y - aim.y, -60.0f, 60.0f);
  const V3 way = Unit(aim - from);
  const Skin* hit = nullptr;
  float best = 1e9f;
  // spells go for the body, not for the mouth
  std::vector<char> heads(bones.size(), 0);
  if (kind == BURN || kind == FROST || kind == SHOCK || kind == PIERCE) for (size_t i = 0; i < heads.size(); i++) {
    const char* name = model->nodeList[(int)i]->protoNode ? model->nodeList[(int)i]->protoNode->nodeName.ToChar() : nullptr;
    if (name) for (const char* part : { "HEAD", "JAW", "MOUTH", "NECK", "TONGUE", "MAUL", "KIEFER", "SCHNABEL", "ZUNGE", "KOPF", "PONYTAIL" }) heads[i] |= strstr(name, part) != nullptr;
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
    for (const Skin& o : skin) { const V3 d = o.at - s.at; const float a = Dot3(d, way); if (a > -22 * scale) continue; const V3 r = d - way * a; if (Dot3(r, r) < 81 * scale * scale) before++; }
    const float hidden = score + std::min(before, 4) * 18.0f;
    if (hidden < best) { best = hidden; hit = &s; }
  }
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
      const float score = Dot3(s.at - mid, facing) * 0.45f + sqrtf(Dot3(d, d)) * (swings ? 0.22f : 1) + fabsf(Dot3(s.at - touch->b, n)) * 0.8f + Dot3(s.at - mid, touch->move) * 0.9f + (Dot3(s.out, Unit(s.at - source)) > 0.25f ? 30 : 0) + (Dot3(s.out, touch->move) > 0.3f ? 15 : 0);
      if (score < best) { best = score; hit = &s; }
    }
  }
  if (!hit) return;
  if (touch) { const V3 d = hit->at - OnLine(*touch, hit->at); if (Dot3(d, d) > 150 * 150) { touch = nullptr; if (aimed) hit = aimed; } }
  // between the corners: they are far apart
  Skin place = *hit;
  if (touch) { V3 d = OnLine(*touch, hit->at) - hit->at; d = d - hit->out * Dot3(d, hit->out); const float l = sqrtf(Dot3(d, d)), most = 9 * scale; place.at = hit->at + d * (l > most ? most / l : 1) * 0.6f; }
  hit = &place;
  if (g_woundWorld != Scene_Known()) { g_woundWorld = Scene_Known(); g_bodies.clear(); }
  Body& body = g_bodies[npc];
  if (!touch && IsTest()) Log("TEST place: no blade near, height %.2f", high);
  if (body.model != model) { body.wounds.clear(); body.cuts.clear(); }
  body.model = model;
  body.instance = npc->GetInstance();
  body.life = npc->GetAttribute(0);
  if (body.wounds.empty()) {
    const zSTRING name = model->GetVisualName();
    const char* n = name.ToChar();
    body.dry = false;
    for (const char* part : { "GOLEM", "GOL_", "SKE", "GHOST", "GEIST" }) body.dry |= n && strstr(n, part);
  }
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
  }
  // a scratch stays a scratch, and a blow that takes all of the life opens the body
  const float strong = 0.30f + 1.25f * powf(std::clamp(share, 0.0f, 1.0f), 0.6f);
  Wound w{};
  w.kind = kind;
  w.bone = model->nodeList[hit->bone];
  w.size = wide[kind] * scale * (kind == BURN || kind == FROST ? 0.65f + 0.35f * strong : strong);
  w.seed = Chance() * 0.95f;
  w.heavy = std::clamp(share * 1.6f * (kind == BURN || kind == SHOCK || kind == FROST ? 1 : 1 - (kind == BLUNT ? 0.2f : 0.5f) * iron), 0.0f, 1.0f);
  w.born = GetTickCount64();
  const Bone& bone = bones[hit->bone];
  // How thick the body is all along the wound, not only where it was hit: a cut that begins at the shoulder may run over the neck
  float thick = 60;
  {
    std::vector<const Skin*> around;
    const float wide2 = std::max(w.size * 0.9f, 8 * scale) * std::max(w.size * 0.9f, 8 * scale);
    for (const Skin& s : skin) { const V3 d = s.at - hit->at; if (Dot3(s.out, hit->out) > 0.4f && Dot3(d, d) < wide2 && Dot3(d, hit->out) < 5 * scale) around.push_back(&s); }
    std::vector<float> all;
    const size_t step = around.size() / 24 + 1;
    auto through = [&](V3 from) {
      float t = 60;
      for (const Skin& s : skin) { if (Dot3(s.out, hit->out) > -0.2f) continue; const V3 d = s.at - from; const float in = -Dot3(d, hit->out); if (in < 2 || in > t) continue; const V3 r = d + hit->out * in; if (Dot3(r, r) < 64 * scale * scale) t = in; }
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
  w.cap = std::clamp(thick * (kind == BLUNT ? (npc->IsHuman() ? 0.13f + 0.14f * stout : 0.26f + 0.10f * stout) : 0.18f + 0.24f * stout), 1.2f, kind == BLUNT ? (npc->IsHuman() ? 7.0f : 9.0f) : 10.0f);
  if (head) w.cap = std::min(w.cap, (npc->IsHuman() ? 2.2f : 3.5f) * scale);
  // on a neck or an arm a cut is short and narrow as well. slim: also later, when more blows widen it
  auto slim = [&](const Wound& a) { return (a.kind == SLASH || a.kind == CLAW) && a.cap < 3.2f * scale; };
  if (slim(w)) { w.heavy = std::min(w.heavy, 0.38f); w.size = std::min(w.size, 11 * scale); }
  // blows at the same place tear it open. So close to an old wound of the same kind there is no new one
  Wound* open = nullptr;
  float closest2 = 100 * scale * scale;
  if (kind == SLASH || kind == BLUNT || kind == CLAW) for (Wound& old : body.wounds) if (old.kind == kind) {
    const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
    if (Dot3(off, off) < closest2) { closest2 = Dot3(off, off); open = &old; }
  }
  if (kind != BURN && kind != FROST && kind != SHOCK) for (Wound& old : body.wounds) {
    if (old.kind == BURN || old.kind == FROST || old.kind == SHOCK || old.kind == STUMP) continue;
    const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
    if (&old == open) { old.heavy = std::min(old.heavy + w.heavy * 0.75f, 1.0f); old.size = std::min(old.size * 1.10f, wide[old.kind] * scale * 1.6f); old.left = old.goal = std::max(old.left, 0.9f); if (slim(old)) { old.heavy = std::min(old.heavy, 0.45f); old.size = std::min(old.size, 13 * scale); } }
    else if (Dot3(off, off) < old.size * old.size * 0.8f) { old.heavy = std::min(old.heavy + w.heavy * 0.35f, 1.0f); old.size = std::min(old.size * 1.12f, wide[old.kind] * scale * 1.6f); if (slim(old)) { old.heavy = std::min(old.heavy, 0.45f); old.size = std::min(old.size, 13 * scale); } }
  }
  // a blade goes from one side down to the other
  const V3 side = Unit(Cross3({ 0, 1, 0 }, hit->out));
  const float lean = (Chance() - 0.5f) * 1.9f;
  const V3 up = Cross3(hit->out, side);
  V3 along = side * cosf(lean) + up * sinf(lean);
  // a cut runs where the way of the blade meets the skin
  if (touch && Dot3(touch->move, touch->move) > 0.5f) { const V3 cut2 = Cross3(Cross3(touch->b - touch->a, touch->move), hit->out); if (Dot3(cut2, cut2) > 1) along = Unit(cut2); }
  // and a shaft leaves its own length
  if (touch && kind == BLUNT) { V3 shaft = touch->b - touch->a; shaft = shaft - hit->out * Dot3(shaft, hit->out); if (Dot3(shaft, shaft) > 25) along = Unit(shaft); }
  // Fire and frost that go on make their wound larger, not new ones: there are at most three of a kind, and then the closest one takes it
  if (kind == BURN || kind == FROST) {
    Wound* near_ = nullptr;
    float closest = 1e12f;
    int same = 0;
    for (Wound& old : body.wounds) if (old.kind == kind) {
      same++;
      const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
      if (Dot3(off, off) < closest) { closest = Dot3(off, off); near_ = &old; }
    }
    if (near_ && (same >= 3 || closest < near_->size * near_->size * 1.2f)) {
      near_->size = std::min(near_->size * 1.08f, wide[kind] * scale * 1.5f);
      near_->heavy = std::min(near_->heavy + w.heavy * 0.6f, 1.0f);
      if (kind == FROST && near_->heavy >= 0.14f && (near_->crystals.empty() || near_->crystals.size() < 2 + (size_t)(near_->heavy * 3))) {
        const auto old = std::find_if(bones.begin(), bones.end(), [&](const Bone& b2) { return model->nodeList[(int)(&b2 - bones.data())] == near_->bone; });
        if (old != bones.end()) Freeze(*near_, skin, bones, (int)(old - bones.begin()), Go(*old, { near_->at[0], near_->at[1], near_->at[2] }), Unit(Turn(*old, { near_->out[0], near_->out[1], near_->out[2] })), Unit(Turn(*old, { near_->along[0], near_->along[1], near_->along[2] })), 1, scale);
      }
      // it is as cold as in the beginning, but its ice does not grow again
      if (kind == FROST) near_->born = w.born - 3000; else near_->born = w.born;
      return;
    }
  }
  const V3 at = Back(bone, hit->at - V3{ bone.m[0][3], bone.m[1][3], bone.m[2][3] }), out = Unit(Back(bone, hit->out)), cut = Unit(Back(bone, along));
  memcpy(w.at, &at, 12); memcpy(w.out, &out, 12); memcpy(w.along, &cut, 12);
  // only a club moves the whole side of a body, a blade opens it: see Pit in Round.cpp
  const float reach = std::max(w.size * 1.5f, 14 * scale), deep = body.dry ? 0 : std::min(kind == BLUNT ? w.size * 0.28f * (0.15f + 0.85f * w.heavy) : 0.5f + 0.4f * w.heavy, std::min(4.0f, w.cap * 0.4f)) * (open ? 0.25f : 1.0f);
  if (kind == PIERCE && !body.dry) {
    Crystal c{};
    c.bone = hit->bone; c.shaft = true; c.length = 30 + 8 * Chance(); c.thick = 0.55f; c.seed = 1; c.born = w.born;
    const V3 flown = touch ? Unit(touch->a - touch->b) : Unit(source - hit->at);
    c.way = Unit(Back(bone, Unit(flown + hit->out * 0.25f))); c.slit = Unit(Back(bone, along));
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
  if (IsTest()) Log("TEST wound %s on %s: size %.1f, %d corners pushed, %.0f %.0f %.0f, box %.0f..%.0f %.0f..%.0f %.0f..%.0f, dry %d", kNames[kind], w.bone->protoNode ? w.bone->protoNode->nodeName.ToChar() : "?", w.size, (int)w.dents.size(), hit->at.x, hit->at.y, hit->at.z, b.mins[0], b.maxs[0], b.mins[1], b.maxs[1], b.mins[2], b.maxs[2], body.dry);
  if (IsTest() && touch) { const V3 d = hit->at - OnLine(*touch, hit->at); Log("TEST place: %.0f cm from the blade, at %.0f %.0f %.0f, height %.2f of the body, %.0f cm to the side that the blow came from, across %.2f %.2f %.2f", sqrtf(Dot3(d, d)), hit->at.x, hit->at.y, hit->at.z, (hit->at.y - b.mins[1]) / std::max(size.y, 1.0f), -Dot3(hit->at - V3{ (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 }, touch->move), along.x, along.y, along.z); }
  // the oldest one makes room
  const bool flesh = kind != BURN && kind != FROST && kind != SHOCK && !body.dry;
  if (flesh) Bleed(hit->at + hit->out * 2, hit->out, touch ? touch->move : V3{}, share, (int)((kind == BLUNT ? 0 : 2) + (kind == BLUNT ? 45 : 95) * share));
  if (open) open->dents.insert(open->dents.end(), w.dents.begin(), w.dents.begin() + (open->dents.size() < 200 ? w.dents.size() : 0));
  else body.wounds.push_back(std::move(w));
  // the last blow of a blade takes a limb with it, if it was heavy enough
  if (deadly && kind == SLASH && !npc->IsHuman() && share > 0.12f) Sever(npc, body, model, skin, bones, hit->bone, hit->at, touch ? touch->move : Unit(hit->at - from), share);
  while (body.wounds.size() > kMost) {
    // the smallest one makes room, never the newest: the marks of a long fight stay
    size_t old = 0;
    float least = 1e9f;
    for (size_t k = 0; k + 1 < body.wounds.size(); k++) { const Wound& o = body.wounds[k]; const float much = o.kind == STUMP ? 1e8f : o.size * (0.2f + o.heavy) * o.left; if (much < least) { least = much; old = k; } }
    body.wounds.erase(body.wounds.begin() + old);
  }
}
void Wounds_Test(oCNpc* npc, int kind, const float from[3], float high, float share) {
  char v[16] = {};
  // on a sheet the wounds are some seconds old at once
  g_exact = share >= 0;
  if (share >= 0) { Hurt(npc, kind, { from[0], from[1], from[2] }, share, high); for (Wound& w : g_bodies[npc].wounds) { w.born = GetTickCount64() - 2000; for (Crystal& c : w.crystals) c.born = w.born; } return; }
  share = GetEnvironmentVariableA("ZVISUALS_SHARE", v, sizeof(v)) > 0 ? (float)atof(v) : 0.45f;
  if (kind == 24) {
    // a blade that comes straight down
    const zVEC3 p = npc->GetPositionWorld();
    const V3 f{ from[0], from[1], from[2] }, way = Unit(V3{ p[0] - f.x, 0, p[2] - f.z });
    Touch t;
    t.a = V3{ p[0], p[1] + 10, p[2] } - way * 110; t.b = t.a + way * 90; t.move = { 0, -1, 0 };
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
    for (const char* part : { "ICE", "FROST", "FREEZ", "WATER", "GEYSER", "COLD" }) if (text.find(part) != std::string::npos) kind = FROST;
    for (const char* part : { "LIGHTN", "THUNDER", "CHAIN", "ZAP", "BELIAR", "STORM" }) if (text.find(part) != std::string::npos && kind != FROST) kind = SHOCK;
    if (text.find("FIST") != std::string::npos || text.find("WIND") != std::string::npos) kind = BLUNT;
    if (IsTest()) Log("TEST spell %d %s: %s", spell, text.c_str(), kNames[kind]);
  }
  return known[spell] = kind;
}

void __fastcall DamageHit_h(oCNpc*, void*, oCNpc::oSDamageDescriptor&);
static auto Hook_DamageHit = Union::CreateHook((void*)At(0x00731410, 0x00666610), &DamageHit_h, Union::HookType::Hook_Detours);
void __fastcall DamageHit_h(oCNpc* npc, void* edx, oCNpc::oSDamageDescriptor& d) {
  const int before = npc->GetAttribute(0);
  Hook_DamageHit(npc, edx, d);
  if (g_set.wounds <= 0 || !npc->homeWorld || !ogame || npc->homeWorld != ogame->GetGameWorld()) return;
  const float lost = std::max((float)(before - npc->GetAttribute(0)), std::min(d.fDamageEffective, (float)before));
  if (lost <= 0) return;
  // the largest part of the damage says what it was
  int kind = -1;
  unsigned long most = 0;
  for (int i = 0; i < oEDamageIndex_MAX; i++) if (d.aryDamageEffective[i] > most) { most = d.aryDamageEffective[i]; kind = i; }
  if (kind < 0) for (int i : { oEDamageIndex_Edge, oEDamageIndex_Point, oEDamageIndex_Blunt, oEDamageIndex_Fire, oEDamageIndex_Magic }) if (kind < 0 && d.enuModeDamage & 1u << i) kind = i;
  // a sword may count as a point for the game: how the attacker fights says more
  const int mode = d.pNpcAttacker ? d.pNpcAttacker->GetWeaponMode() : 0;
  const bool melee = d.pNpcAttacker && mode < 5 && !(d.nSpellID > 0 && d.nSpellID < 1000) && kind != oEDamageIndex_Fire && kind != oEDamageIndex_Magic && kind != oEDamageIndex_Fly && kind != oEDamageIndex_Fall && kind != oEDamageIndex_Barrier;
  const bool beast = d.pNpcAttacker && !d.pItemWeapon && d.pNpcAttacker->IsMonster();
  int wound;
  switch (kind) {
    case oEDamageIndex_Fall: case oEDamageIndex_Barrier: return;
    case oEDamageIndex_Fire: case oEDamageIndex_Magic: case oEDamageIndex_Fly: wound = d.nSpellID > 0 && d.nSpellID < 1000 ? SpellKind((int)d.nSpellID) : kind == oEDamageIndex_Fly ? BLUNT : BURN; break;
    case oEDamageIndex_Point: wound = PIERCE; break;
    case oEDamageIndex_Edge: wound = beast ? CLAW : SLASH; break;
    default: wound = beast ? CLAW : BLUNT;
  }
  if (melee) {
    oCItem* const weapon = d.pNpcAttacker->GetWeapon();
    wound = beast ? CLAW : !weapon ? BLUNT : weapon->damageTypes & oEDamageType_Blunt && !(weapon->damageTypes & (oEDamageType_Edge | oEDamageType_Point)) ? BLUNT : SLASH;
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
      touch.move = touch.b - s->second.tip;
      if (Dot3(touch.move, touch.move) < 4) touch.move = s->second.tip - s->second.before;
      touch.move = Dot3(touch.move, touch.move) > 1 ? Unit(touch.move) : V3{};
      // A swing to the front comes from above, also where its picture is a little late
      bool aside = false;
      if (zCModel* m = d.pNpcAttacker->GetModel()) for (int i = 0; i < m->numActiveAnis && i < 6; i++) if (m->aniChannels[i] && m->aniChannels[i]->protoAni) { const char* a = m->aniChannels[i]->protoAni->aniName.ToChar(); aside |= a && (strstr(a, "ATTACKL") || strstr(a, "ATTACKR") || strstr(a, "ATTACKRUN")); }
      if (!aside && !beast) touch.move = Unit(touch.move * 0.35f + V3{ 0, -1, 0 });
    }
  }
  else if (wound == PIERCE && d.pVobAttacker && d.pVobAttacker != d.pNpcAttacker) {
    const zVEC3 a = d.pVobAttacker->GetPositionWorld(), w = d.pVobAttacker->GetAtVectorWorld();
    touch.a = { a[0], a[1], a[2] }; touch.b = touch.a + V3{ w[0], w[1], w[2] } * 40; near_ = true;
  }
  const bool deadly = npc->GetAttribute(0) <= 0 && before > 0;
  if (IsTest() && near_) Log("TEST touch: blade %.0f %.0f %.0f to %.0f %.0f %.0f, moves %.2f %.2f %.2f, share %.2f, deadly %d", touch.a.x, touch.a.y, touch.a.z, touch.b.x, touch.b.y, touch.b.z, touch.move.x, touch.move.y, touch.move.z, share, deadly);
  if (IsTest()) Log("TEST hit: %.0f of %d, kind %d, spell %d, weapon mode %d: %s", lost, before, kind, (int)d.nSpellID, mode, kNames[wound]);
  Hurt(npc, wound, { p[0], p[1] + 40, p[2] }, share, -1, near_ ? &touch : nullptr, deadly);
}

// what is changed in the meshes while one body is drawn
struct Undo { unsigned char* at, was[17]; };
static std::vector<Undo> g_undo;
static void Keep(unsigned char* p) { Undo u{ p }; memcpy(u.was, p, 17); g_undo.push_back(u); }
static oCNpc* g_drawn = nullptr;
// out: three rows for each of 8 wounds (see PS_Body). person: 0 = a beast, 1 = a person, up to 2 with armour. Returns how many wounds
int Wounds_Begin(zCVob* vob, const Place& place, float (*out)[4], bool* dry, float* person) {
  if (g_bodies.empty() || g_set.wounds <= 0) return 0;
  if (g_woundWorld != Scene_Known()) { g_woundWorld = Scene_Known(); g_bodies.clear(); return 0; }
  const auto it = g_bodies.find((oCNpc*)vob);
  if (it == g_bodies.end()) return 0;
  oCNpc* npc = it->first;
  Body& body = it->second;
  zCModel* model = npc->GetModel();
  // somebody else at the same address, or other clothes
  if (npc->GetInstance() != body.instance || model != body.model) { g_bodies.erase(it); return 0; }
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
  if (life >= whole) for (Wound& w : body.wounds) w.goal = 0;
  const float passed = std::min((now - body.seen) / 1000.0f, 0.1f);
  body.seen = now;
  for (Wound& w : body.wounds) if (w.left > w.goal) w.left = std::max(w.goal, w.left - passed * 0.08f);
  *dry = body.dry;
  *person = body.person;
  // what is cut off: all of it sits at the joint, and closes the stump
  auto cutOff = [&] { for (const Cut& c : body.cuts) {
    int node = -1;
    for (int k = 0; k < model->nodeList.GetNum(); k++) if (model->nodeList[k] == c.node) node = k;
    if (node < 0) continue;
    for (const CutCorner& k : c.corners) {
      bool there = false;
      for (int m = 0; m < model->meshSoftSkinList.GetNum(); m++) there |= model->meshSoftSkinList[m] == k.skin;
      if (!there || !k.skin->vertWeightStream) continue;
      for (int i = 0; i < k.count; i++) {
        unsigned char* p = k.skin->vertWeightStream + k.offset + i * 17;
        Keep(p);
        const float w = i ? 0.0f : 1.0f;
        const V3 zero{};
        memcpy(p, &w, 4); memcpy(p + 4, &zero, 12); p[16] = (unsigned char)node;
      }
    }
  } };
  if (IsTest()) { static int told = 0; if (told++ % 60 == 0 && told < 900) Log("TEST body: life %d of %d, healed %.2f, %d wounds", npc->GetAttribute(0), npc->GetAttribute(1), body.wounds.empty() ? 0.0f : body.wounds[0].left, (int)body.wounds.size()); }
  int count = 0;
  const float strong = std::min(g_set.wounds, 1.5f);
  for (size_t i = 0; i < body.wounds.size();) {
    Wound& w = body.wounds[i];
    const float age = (now - w.born) / 1000.0f;
    // ice thaws
    const float left = w.left * (w.kind == FROST ? std::clamp((150 - age) / 50, 0.0f, 1.0f) : 1);
    int node = -1;
    for (int k = 0; k < model->nodeList.GetNum(); k++) if (model->nodeList[k] == w.bone) node = k;
    if (left <= 0.01f || node < 0) { body.wounds.erase(body.wounds.begin() + i); continue; }
    const Bone bone = BoneOf(npc, model, w.bone);
    const V3 at = Go(bone, { w.at[0], w.at[1], w.at[2] }) - V3{ place.world[0][3], place.world[1][3], place.world[2][3] }, up = Unit(Turn(bone, { w.out[0], w.out[1], w.out[2] })), along = Unit(Turn(bone, { w.along[0], w.along[1], w.along[2] }));
    float (*o)[4] = out + count * 3;
    const V3* const from[3] = { &at, &up, &along };
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) o[r][c] = from[r]->x * place.world[0][c] + from[r]->y * place.world[1][c] + from[r]->z * place.world[2][c];
    o[0][3] = w.kind + w.seed;
    out[30 + count / 4][count % 4] = w.cap;
    o[1][3] = std::min(age, 600.0f) + 1000 * floorf(w.heavy * std::min(left * 1.2f, 1.0f) * 100);
    o[2][3] = std::max(w.size * left * (0.7f + 0.3f * strong), 0.5f);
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
void Wounds_Names(const void* vob) { for (const Piece& p : g_pieces) if (p.npc == vob && !Post_Knows((const void*)(size_t)p.key)) Post_NameBody((const void*)(size_t)p.key, p.order); }
void Wounds_End() {
  // backwards: two wounds may have moved the same corner
  for (auto u = g_undo.rbegin(); u != g_undo.rend(); ++u) memcpy(u->at, u->was, 17);
  g_undo.clear();
  // now the pictures of this body are known
  if (g_drawn) for (const Piece& p : g_pieces) if (p.npc == g_drawn) { if (!Post_Knows((const void*)(size_t)p.key)) Post_NameBody((const void*)(size_t)p.key, p.order); }
  g_drawn = nullptr;
}

} // namespace ENGINE
