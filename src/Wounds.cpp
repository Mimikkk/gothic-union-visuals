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
struct Crystal { std::vector<Root> roots; int bone; V3 way, slit; float length, thick, seed; bool large; ULONGLONG born; };
struct Wound {
  int kind;
  zCModelNodeInst* bone;
  // in the space of the bone: place, out of the skin, along the cut
  float at[3], out[3], along[3];
  float size, seed;
  // 0 = a scratch, 1 = the body is open. Blows at the same place add up
  float heavy = 0;
  // what healing has left of it, and where that is going
  float left = 1, goal = 1;
  ULONGLONG born;
  std::vector<Dent> dents;
  std::vector<Crystal> crystals;
};
// a limb that is gone: its corners all sit at the joint
struct CutCorner { zCMeshSoftSkin* skin; int offset, count; };
struct Cut { zCModelNodeInst* node; std::vector<CutCorner> corners; };
struct Body { std::vector<Wound> wounds; std::vector<Cut> cuts; int instance = 0, life = -1; bool dry = false; ULONGLONG seen = 0; zCModel* model = nullptr; };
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
    g_drops.push_back({ at, (out * 0.7f + move * 0.7f + any * 0.65f) * fast, (0.5f + 1.7f * Chance() * Chance()) * (0.7f + 0.6f * share), on, n, false, now });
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
      if (high < 0) { d.at = d.at - d.n * high; d.lies = true; d.size *= 1.8f + 2.6f * Chance(); }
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

// ---------------------------------------------------------------- crystals of ice
// Blocks of ice that have split the skin: a large one in the middle, others beside it along the cut. deep, reach: the dent of this wound
static void Freeze(Wound& w, const std::vector<Skin>& skin, const std::vector<Bone>& bones, const Skin& hit, int groups, float scale, float deep, float reach) {
  std::vector<const Skin*> near_;
  for (const Skin& s : skin) { const V3 d = s.at - hit.at; if (s.bone >= 0 && Dot3(d, d) < w.size * w.size * 1.2f && Dot3(s.out, hit.out) > 0.1f) near_.push_back(&s); }
  if (near_.empty()) return;
  const ULONGLONG now = GetTickCount64();
  std::vector<V3> taken;
  for (int g = 0; g < groups && w.crystals.size() < 36; g++) {
    // of some places the one that is furthest from the others
    const Skin* chosen = nullptr;
    float widest = -1;
    for (int k = 0; k < 7; k++) {
      const Skin* s = near_[std::min<size_t>((size_t)(Chance() * near_.size()), near_.size() - 1)];
      float gap = 1e9f;
      for (const V3& t : taken) gap = std::min(gap, Dot3(s->at - t, s->at - t));
      if (gap > widest) { widest = gap; chosen = s; }
    }
    const Skin& a = *chosen;
    taken.push_back(a.at);
    const Skin* b = nullptr;
    float best = 1e12f;
    for (const Skin* s : near_) { const V3 d = s->at - a.at; const float l = Dot3(d, d) * (0.4f + Chance()); if (s != &a && s->mesh == a.mesh && l > 0.5f && l < best) { best = l; b = s; } }
    const float part = b ? Chance() : 0;
    std::vector<Root> roots;
    auto add = [&](const Skin& s, float much) {
      const V3 d = s.at - hit.at;
      const float r = Dot3(d, d) / (reach * reach);
      const V3 push = r < 1 && s.mesh && Dot3(s.out, hit.out) >= 0 ? hit.out * (-deep * (1 - r) * (1 - r)) : V3{};
      if (!s.mesh) { const Bone& k = bones[s.bone]; roots.push_back({ s.bone, much, Back(k, s.at - V3{ k.m[0][3], k.m[1][3], k.m[2][3] }), {} }); return; }
      for (int i = 0; i < s.count; i++) {
        const unsigned char* p = s.mesh->vertWeightStream + s.first + i * 17;
        Root one{ p[16], 0, {}, {} };
        memcpy(&one.weight, p, 4); memcpy(&one.at, p + 4, 12);
        if (one.bone >= (int)bones.size()) continue;
        one.weight *= much; one.by = Back(bones[one.bone], push);
        roots.push_back(one);
      }
    };
    add(a, 1 - part);
    if (b) add(*b, part);
    const V3 out = Unit(b ? a.out * (1 - part) + b->out * part : a.out);
    const V3 side = Unit(Cross3(fabsf(out.y) < 0.9f ? V3{ 0, 1, 0 } : V3{ 1, 0, 0 }, out)), up = Cross3(out, side);
    const float large = (7.5f + 4.5f * Chance()) * std::clamp(scale, 0.6f, 1.6f), wide = large * (0.38f + 0.12f * Chance());
    const int count = 4 + (int)(Chance() * 2);
    const float cut = Chance() * 6.28f;
    const V3 slit = side * cosf(cut) + up * sinf(cut);
    for (int i = 0; i < count; i++) {
      const float turn = cut + (i % 2 ? 0 : 3.14f) + (Chance() - 0.5f) * 0.8f;
      const float lean = i ? 0.35f + 0.45f * Chance() : 0.25f * Chance(), aside = i ? wide * (0.75f + 0.45f * ((i - 1) / 2) + 0.3f * Chance()) : 0;
      Crystal c{ roots, a.bone };
      // each has its own foot, beside the middle
      for (Root& r : c.roots) r.at = r.at + Back(bones[r.bone], (side * cosf(turn) + up * sinf(turn)) * aside);
      c.way = Unit(Back(bones[a.bone], Unit(out + (side * cosf(turn) + up * sinf(turn)) * lean)));
      c.length = i ? large * (0.42f + 0.30f * Chance()) : large;
      c.thick = i ? c.length * (0.42f + 0.16f * Chance()) : wide;
      c.slit = Unit(Back(bones[a.bone], slit));
      c.seed = Chance(); c.large = !i; c.born = now + (ULONGLONG)(Chance() * 260);
      w.crystals.push_back(std::move(c));
    }
  }
}
// Six sides and a point, each side flat. Once in each picture, from the bones as they are now
const std::vector<PieceCorner>& Wounds_Crystals() {
  static std::vector<PieceCorner> all;
  all.clear();
  bool any = false;
  for (const auto& b : g_bodies) for (const Wound& w : b.second.wounds) any |= !w.crystals.empty();
  if (!any || g_woundWorld != Scene_Known() || !ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return all;
  const ULONGLONG now = GetTickCount64();
  static std::vector<Bone> bones;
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
    for (const Wound& w : body.wounds) {
      if (w.crystals.empty()) continue;
      const float left = w.left * std::clamp((50 - (now - w.born) / 1000.0f) / 20, 0.0f, 1.0f);
      if (bones.empty()) for (int i = 0; i < model->nodeList.GetNum(); i++) bones.push_back(BoneOf(npc, model, model->nodeList[i]));
      for (const Crystal& c : w.crystals) {
        if (now <= c.born || c.bone >= (int)bones.size()) continue;
        bool gone = false;
        for (const Cut& cut : body.cuts) gone |= Under(model->nodeList[c.bone], cut.node);
        if (gone) continue;
        // it shoots out, a little too far, and settles
        const float t = std::min((now - c.born) / 380.0f, 1.0f), grown = (1 + 2.2f * powf(t - 1, 3) + 1.2f * (t - 1) * (t - 1)) * std::min(left * 1.6f, 1.0f);
        if (grown < 0.05f) continue;
        V3 root{};
        for (const Root& r : c.roots) if (r.bone < (int)bones.size()) root = root + Go(bones[r.bone], r.at + r.by * (left * std::min(g_set.wounds, 1.5f))) * r.weight;
        const V3 way = Unit(Turn(bones[c.bone], c.way)), side = Unit(Cross3(fabsf(way.y) < 0.9f ? V3{ 0, 1, 0 } : V3{ 1, 0, 0 }, way)), up = Cross3(way, side);
        const float length = c.length * grown, thick = c.thick * (0.35f + 0.65f * grown);
        const V3 foot = root - way * (length * 0.16f + 0.25f);
        V3 low[6], high[6];
        for (int i = 0; i < 6; i++) {
          const float a = (i + c.seed) * 1.0472f, wide = thick * (0.80f + 0.36f * (0.5f + 0.5f * sinf(c.seed * 90 + i * 2.4f))), top = 0.50f + 0.28f * (0.5f + 0.5f * sinf(c.seed * 50 + i * 1.9f));
          const V3 o = side * cosf(a) + up * sinf(a);
          low[i] = foot + o * wide; high[i] = foot + way * (length * top) + o * (wide * 0.74f);
        }
        const V3 tip = foot + way * length + (side * (c.seed - 0.5f) + up * (0.5f - fabsf(c.seed * 2 - 1))) * (thick * 1.1f);
        const DWORD set = 0x99000000 | (DWORD)(c.seed * 255) << 16 | (body.dry ? 0xFF00 : 0);
        for (int i = 0; i < 6; i++) {
          const int j = (i + 1) % 6;
          const V3 n = Unit(Cross3(low[j] - low[i], high[i] - low[i])), m = Unit(Cross3(high[j] - high[i], tip - high[i]));
          all.push_back(Corner(low[i], 0, 0, n, set)); all.push_back(Corner(high[i], 0, 0.7f, n, set)); all.push_back(Corner(low[j], 1, 0, n, set));
          all.push_back(Corner(low[j], 1, 0, n, set)); all.push_back(Corner(high[i], 0, 0.7f, n, set)); all.push_back(Corner(high[j], 1, 0.7f, n, set));
          all.push_back(Corner(high[i], 0, 0.7f, m, set)); all.push_back(Corner(tip, 0.5f, 1, m, set)); all.push_back(Corner(high[j], 1, 0.7f, m, set));
        }
      }
    }
  }
  return all;
}

// share: how much of the whole life this blow took
static void Hurt(oCNpc* npc, int kind, V3 from, float share, float high, const Touch* touch = nullptr, bool deadly = false) {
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
  const V3 aim{ (b.mins[0] + b.maxs[0]) / 2 + (Chance() - 0.5f) * size.x * 0.35f, b.mins[1] + size.y * high, (b.mins[2] + b.maxs[2]) / 2 + (Chance() - 0.5f) * size.z * 0.35f };
  from.y = aim.y + std::clamp(from.y - aim.y, -60.0f, 60.0f);
  const V3 way = Unit(aim - from);
  const Skin* hit = nullptr;
  float best = 1e9f;
  for (const Skin& s : skin) {
    if (s.bone < 0) continue;
    const V3 to = s.at - from;
    const float along = Dot3(to, way);
    const V3 off = to - way * along;
    const float score = sqrtf(Dot3(off, off)) + along * 0.5f + (Dot3(s.out, way) > -0.1f ? 40 : 0);
    if (score < best) { best = score; hit = &s; }
  }
  // The place where the blade is now, on the side that it comes from. The game counts some blows that go past: they land where the blade points
  const Skin* const aimed = hit;
  if (touch) {
    best = 1e9f;
    // The blade swings in a plane, and it meets the side that it comes from first: from above the back, from the left the left side
    const V3 mid{ (b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2 }, plane = Cross3(touch->b - touch->a, touch->move);
    const bool swings = Dot3(plane, plane) > 100;
    const V3 n = swings ? Unit(plane) : V3{};
    for (const Skin& s : skin) {
      if (s.bone < 0) continue;
      const V3 d = s.at - OnLine(*touch, s.at);
      const float score = sqrtf(Dot3(d, d)) * (swings ? 0.22f : 1) + fabsf(Dot3(s.at - touch->b, n)) * 0.8f + Dot3(s.at - mid, touch->move) * 0.9f + (Dot3(s.out, Unit(s.at - source)) > 0.25f ? 30 : 0) + (Dot3(s.out, touch->move) > 0.3f ? 15 : 0);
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
  const float wide[] = { 14, 5, 13, 19, 26, 15, 13, 10 };
  // a scratch stays a scratch, and a blow that takes all of the life opens the body
  const float strong = 0.30f + 1.25f * powf(std::clamp(share, 0.0f, 1.0f), 0.6f);
  Wound w{};
  w.kind = kind;
  w.bone = model->nodeList[hit->bone];
  w.size = wide[kind] * scale * (kind == BURN || kind == FROST ? 0.65f + 0.35f * strong : strong);
  w.seed = Chance() * 0.95f;
  w.heavy = std::clamp(share * 1.6f, 0.0f, 1.0f);
  w.born = GetTickCount64();
  const Bone& bone = bones[hit->bone];
  // fire that goes on burning makes its wound larger, not new ones
  if (kind == BURN || kind == FROST) for (Wound& old : body.wounds) if (old.kind == kind) {
    const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
    if (Dot3(off, off) < old.size * old.size * 0.5f) {
      old.size = std::min(old.size * 1.12f, wide[kind] * scale * 2); old.born = w.born;
      if (kind == FROST) Freeze(old, skin, bones, *hit, 1, scale, 0, 1);
      return;
    }
  }
  // blows at the same place tear it open
  if (kind != BURN && kind != FROST && kind != SHOCK) for (Wound& old : body.wounds) {
    if (old.kind == BURN || old.kind == FROST || old.kind == SHOCK || old.kind == STUMP) continue;
    const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
    if (Dot3(off, off) < old.size * old.size * 0.8f) { old.heavy = std::min(old.heavy + w.heavy * 0.7f, 1.0f); old.size = std::min(old.size * 1.12f, wide[old.kind] * scale * 1.6f); }
  }
  // a blade goes from one side down to the other
  const V3 side = Unit(Cross3({ 0, 1, 0 }, hit->out));
  const float lean = (Chance() - 0.5f) * 1.9f;
  const V3 up = Cross3(hit->out, side);
  V3 along = side * cosf(lean) + up * sinf(lean);
  // a cut runs where the way of the blade meets the skin
  if (touch && Dot3(touch->move, touch->move) > 0.5f) { const V3 cut2 = Cross3(Cross3(touch->b - touch->a, touch->move), hit->out); if (Dot3(cut2, cut2) > 1) along = Unit(cut2); }
  const V3 at = Back(bone, hit->at - V3{ bone.m[0][3], bone.m[1][3], bone.m[2][3] }), out = Unit(Back(bone, hit->out)), cut = Unit(Back(bone, along));
  memcpy(w.at, &at, 12); memcpy(w.out, &out, 12); memcpy(w.along, &cut, 12);
  // ice presses the skin in where it grows
  const float reach = kind == FROST ? w.size * 1.15f : std::max(w.size * 1.6f, 15 * scale), deep = body.dry ? 0 : (kind == FROST ? 0.12f : (kind == BLUNT ? 0.30f : 0.14f) * (0.25f + 0.75f * w.heavy)) * w.size;
  if (kind == FROST) Freeze(w, skin, bones, *hit, 3 + (int)(3 * share), scale, deep, reach);
  if (kind != BURN && kind != SHOCK && !body.dry) {
    for (const Skin& s : skin) {
      if (!s.mesh) continue;
      const V3 d = s.at - hit->at;
      const float r = Dot3(d, d) / (reach * reach);
      if (r >= 1 || Dot3(s.out, hit->out) < 0) continue;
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
  body.wounds.push_back(std::move(w));
  // the last blow of a blade takes a limb with it, if it was heavy enough
  if (deadly && kind == SLASH && !npc->IsHuman() && share > 0.12f) Sever(npc, body, model, skin, bones, hit->bone, hit->at, touch ? touch->move : Unit(hit->at - from), share);
  while (body.wounds.size() > kMost) {
    size_t old = 0;
    while (old + 1 < body.wounds.size() && body.wounds[old].kind == STUMP) old++;
    body.wounds.erase(body.wounds.begin() + old);
  }
}
void Wounds_Test(oCNpc* npc, int kind, const float from[3], float high) {
  char v[16] = {};
  const float share = GetEnvironmentVariableA("ZVISUALS_SHARE", v, sizeof(v)) > 0 ? (float)atof(v) : 0.45f;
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
    }
  }
  else if (wound == PIERCE && d.pVobAttacker && d.pVobAttacker != d.pNpcAttacker) {
    const zVEC3 a = d.pVobAttacker->GetPositionWorld(), w = d.pVobAttacker->GetAtVectorWorld();
    touch.a = { a[0], a[1], a[2] }; touch.b = touch.a + V3{ w[0], w[1], w[2] } * 40; near_ = true;
  }
  const bool deadly = npc->GetAttribute(0) <= 0 && before > 0;
  if (IsTest() && near_) Log("TEST touch: blade %.0f %.0f %.0f to %.0f %.0f %.0f, moves %.2f %.2f %.2f, share %.2f, deadly %d", touch.a.x, touch.a.y, touch.a.z, touch.b.x, touch.b.y, touch.b.z, touch.move.x, touch.move.y, touch.move.z, share, deadly);
  if (IsTest()) Log("TEST hit: %.0f of %d, kind %d, spell %d, weapon mode %d: %s", lost, before, kind, (int)d.nSpellID, mode, kNames[wound]);
  // cold and fire take more than one place
  const int times = wound == FROST ? 3 : wound == BURN ? 2 : 1;
  for (int i = 0; i < times; i++) Hurt(npc, wound, { p[0], p[1] + 40, p[2] }, share, -1, near_ ? &touch : nullptr, deadly);
}

// what is changed in the meshes while one body is drawn
struct Undo { unsigned char* at, was[17]; };
static std::vector<Undo> g_undo;
static void Keep(unsigned char* p) { Undo u{ p }; memcpy(u.was, p, 17); g_undo.push_back(u); }
static oCNpc* g_drawn = nullptr;
// out: three rows for each of 8 wounds, then 20 places of crystals with their thickness, and 20 directions of the cuts below them (see PS_Body). Returns how many wounds
int Wounds_Begin(zCVob* vob, const Place& place, float (*out)[4], bool* dry) {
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
  for (Wound& w : body.wounds) if (w.left > w.goal) w.left = std::max(w.goal, w.left - passed * 0.45f);
  *dry = body.dry;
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
  int count = 0, ices = 0;
  const float strong = std::min(g_set.wounds, 1.5f);
  for (size_t i = 0; i < body.wounds.size();) {
    Wound& w = body.wounds[i];
    const float age = (now - w.born) / 1000.0f;
    // ice thaws
    const float left = w.left * (w.kind == FROST ? std::clamp((50 - age) / 20, 0.0f, 1.0f) : 1);
    int node = -1;
    for (int k = 0; k < model->nodeList.GetNum(); k++) if (model->nodeList[k] == w.bone) node = k;
    if (left <= 0.01f || node < 0) { body.wounds.erase(body.wounds.begin() + i); continue; }
    const Bone bone = BoneOf(npc, model, w.bone);
    const V3 at = Go(bone, { w.at[0], w.at[1], w.at[2] }) - V3{ place.world[0][3], place.world[1][3], place.world[2][3] }, up = Unit(Turn(bone, { w.out[0], w.out[1], w.out[2] })), along = Unit(Turn(bone, { w.along[0], w.along[1], w.along[2] }));
    float (*o)[4] = out + count * 3;
    const V3* const from[3] = { &at, &up, &along };
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) o[r][c] = from[r]->x * place.world[0][c] + from[r]->y * place.world[1][c] + from[r]->z * place.world[2][c];
    o[0][3] = w.kind + w.seed;
    o[1][3] = std::min(age, 600.0f) + 1000 * floorf(w.heavy * std::min(left * 1.2f, 1.0f) * 100);
    o[2][3] = std::max(w.size * left * (0.7f + 0.3f * strong), 0.5f);
    // the blow goes through the body as a wave: far in, back, and then it stays a little lower
    const float shaken = w.kind == FROST ? std::min(age * 4, 1.0f) : 1 + 1.9f * expf(-age * 6.5f) * cosf(age * 27);
    // the skin is torn where a large crystal comes out of it: PS_Body gets these places
    if (!w.crystals.empty()) {
      static std::vector<Bone> bones;
      bones.clear();
      for (int k = 0; k < model->nodeList.GetNum(); k++) bones.push_back(BoneOf(npc, model, model->nodeList[k]));
      for (const Crystal& c : w.crystals) {
        if (!c.large || ices >= 20 || now <= c.born) continue;
        V3 root{};
        for (const Root& r : c.roots) if (r.bone < (int)bones.size()) root = root + Go(bones[r.bone], r.at + r.by * (left * strong)) * r.weight;
        root = root - V3{ place.world[0][3], place.world[1][3], place.world[2][3] };
        for (int k = 0; k < 3; k++) out[24 + ices][k] = root.x * place.world[0][k] + root.y * place.world[1][k] + root.z * place.world[2][k];
        const V3 slit = Unit(Turn(bones[c.bone], c.slit));
        for (int k = 0; k < 3; k++) out[44 + ices][k] = slit.x * place.world[0][k] + slit.y * place.world[1][k] + slit.z * place.world[2][k];
        out[24 + ices++][3] = c.thick * std::min((now - c.born) / 300.0f, 1.0f) * std::min(left * 1.6f, 1.0f);
      }
    }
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
void Wounds_End() {
  // backwards: two wounds may have moved the same corner
  for (auto u = g_undo.rbegin(); u != g_undo.rend(); ++u) memcpy(u->at, u->was, 17);
  g_undo.clear();
  // now the pictures of this body are known
  if (g_drawn) for (const Piece& p : g_pieces) if (p.npc == g_drawn) { if (!Post_Knows((const void*)(size_t)p.key)) Post_NameBody((const void*)(size_t)p.key, p.order); }
  g_drawn = nullptr;
}

} // namespace ENGINE
