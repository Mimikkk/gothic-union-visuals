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

enum { SLASH, PIERCE, BLUNT, BURN, FROST, CLAW, SHOCK };
static const char* const kNames[] = { "slash", "pierce", "blunt", "burn", "frost", "claw", "shock" };
static const size_t kMost = 8;

struct Dent { zCMeshSoftSkin* skin; int offset; float by[3]; };
struct Wound {
  int kind;
  zCModelNodeInst* bone;
  // in the space of the bone: place, out of the skin, along the cut
  float at[3], out[3], along[3];
  float size, seed;
  ULONGLONG born;
  std::vector<Dent> dents;
};
struct Body { std::vector<Wound> wounds; int instance = 0; bool dry = false; ULONGLONG healed = 0; zCModel* model = nullptr; };
static std::unordered_map<oCNpc*, Body> g_bodies;
static unsigned g_woundWorld = 0;

struct V3 { float x, y, z; };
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
static void Hurt(oCNpc* npc, int kind, V3 from, float heavy, float high) {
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
  if (!hit) return;
  if (g_woundWorld != Scene_Known()) { g_woundWorld = Scene_Known(); g_bodies.clear(); }
  Body& body = g_bodies[npc];
  if (body.model != model) body.wounds.clear();
  body.model = model;
  body.instance = npc->GetInstance();
  body.healed = 0;
  if (body.wounds.empty()) {
    const zSTRING name = model->GetVisualName();
    const char* n = name.ToChar();
    body.dry = false;
    for (const char* part : { "GOLEM", "GOL_", "SKE", "GHOST", "GEIST" }) body.dry |= n && strstr(n, part);
  }
  const float wide[] = { 13, 4.5f, 12, 19, 30, 15, 13 };
  Wound w{};
  w.kind = kind;
  w.bone = model->nodeList[hit->bone];
  w.size = wide[kind] * scale * (0.7f + 0.6f * heavy);
  w.seed = Chance() * 0.95f;
  w.born = GetTickCount64();
  const Bone& bone = bones[hit->bone];
  // fire that goes on burning makes its wound larger, not new ones
  if (kind == BURN || kind == FROST) for (Wound& old : body.wounds) if (old.kind == kind) {
    const V3 off = Go(BoneOf(npc, model, old.bone), { old.at[0], old.at[1], old.at[2] }) - hit->at;
    if (Dot3(off, off) < old.size * old.size * 0.5f) { old.size = std::min(old.size * 1.12f, wide[kind] * scale * 2); old.born = w.born; return; }
  }
  // a blade goes from one side down to the other
  const V3 side = Unit(Cross3({ 0, 1, 0 }, hit->out));
  const float lean = (Chance() - 0.5f) * 1.9f;
  const V3 up = Cross3(hit->out, side), along = side * cosf(lean) + up * sinf(lean);
  const V3 at = Back(bone, hit->at - V3{ bone.m[0][3], bone.m[1][3], bone.m[2][3] }), out = Unit(Back(bone, hit->out)), cut = Unit(Back(bone, along));
  memcpy(w.at, &at, 12); memcpy(w.out, &out, 12); memcpy(w.along, &cut, 12);
  if (kind != BURN && kind != FROST && kind != SHOCK && !body.dry) {
    const float reach = std::max(w.size * 1.25f, 11 * scale), deep = (kind == BLUNT ? 0.34f : 0.26f) * w.size;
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
  // the oldest one makes room
  if (body.wounds.size() >= kMost) body.wounds.erase(body.wounds.begin());
  body.wounds.push_back(std::move(w));
}
void Wounds_Test(oCNpc* npc, int kind, const float from[3], float high) { Hurt(npc, kind, { from[0], from[1], from[2] }, 0.8f, high); }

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
  const bool beast = d.pNpcAttacker && !d.pItemWeapon && d.pNpcAttacker->IsMonster();
  int wound;
  switch (kind) {
    case oEDamageIndex_Fall: case oEDamageIndex_Barrier: return;
    case oEDamageIndex_Fire: case oEDamageIndex_Magic: case oEDamageIndex_Fly: wound = d.nSpellID > 0 && d.nSpellID < 1000 ? SpellKind((int)d.nSpellID) : kind == oEDamageIndex_Fly ? BLUNT : BURN; break;
    case oEDamageIndex_Point: wound = PIERCE; break;
    case oEDamageIndex_Edge: wound = beast ? CLAW : SLASH; break;
    default: wound = beast ? CLAW : BLUNT;
  }
  zCVob* who = d.pNpcAttacker ? d.pNpcAttacker : d.pVobAttacker;
  const zVEC3 p = who && who != npc ? who->GetPositionWorld() : npc->GetPositionWorld() + zVEC3(Chance() - 0.5f, 0.2f, Chance() - 0.5f) * 200;
  const float heavy = std::clamp(lost / std::max(npc->GetAttribute(1), 1) * 2.2f, 0.0f, 1.0f);
  if (IsTest()) Log("TEST hit: %.0f of %d, kind %d, spell %d, fields %x", lost, before, kind, (int)d.nSpellID, (int)d.dwFieldsValid);
  // cold and fire take more than one place
  const int times = wound == FROST ? 3 : wound == BURN ? 2 : 1;
  for (int i = 0; i < times; i++) Hurt(npc, wound, { p[0], p[1] + 40, p[2] }, heavy, -1);
}

// what is changed in the meshes while one body is drawn
static std::vector<std::pair<unsigned char*, V3>> g_undo;
// out: three numbers for each wound (see PS_Body). Returns how many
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
  const ULONGLONG now = GetTickCount64();
  if (npc->GetAttribute(0) < npc->GetAttribute(1)) body.healed = 0;
  else if (!body.healed) body.healed = now;
  // whoever is well again loses the wounds in a few seconds
  const float heal = body.healed ? 1 - (now - body.healed) / 6000.0f : 1;
  if (heal <= 0) { g_bodies.erase(it); return 0; }
  *dry = body.dry;
  if (IsTest()) { static int told = 0; if (told++ % 60 == 0 && told < 900) Log("TEST body: life %d of %d, healed %.2f, %d wounds", npc->GetAttribute(0), npc->GetAttribute(1), heal, (int)body.wounds.size()); }
  int count = 0;
  const float strong = std::min(g_set.wounds, 1.5f);
  for (size_t i = 0; i < body.wounds.size();) {
    Wound& w = body.wounds[i];
    const float age = (now - w.born) / 1000.0f;
    // ice thaws
    const float left = heal * (w.kind == FROST ? std::clamp((50 - age) / 20, 0.0f, 1.0f) : 1);
    int node = -1;
    for (int k = 0; k < model->nodeList.GetNum(); k++) if (model->nodeList[k] == w.bone) node = k;
    if (left <= 0 || node < 0) { body.wounds.erase(body.wounds.begin() + i); continue; }
    const Bone bone = BoneOf(npc, model, w.bone);
    const V3 at = Go(bone, { w.at[0], w.at[1], w.at[2] }) - V3{ place.world[0][3], place.world[1][3], place.world[2][3] }, up = Unit(Turn(bone, { w.out[0], w.out[1], w.out[2] })), along = Unit(Turn(bone, { w.along[0], w.along[1], w.along[2] }));
    float (*o)[4] = out + count * 3;
    const V3* const from[3] = { &at, &up, &along };
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) o[r][c] = from[r]->x * place.world[0][c] + from[r]->y * place.world[1][c] + from[r]->z * place.world[2][c];
    o[0][3] = w.kind + w.seed;
    o[1][3] = std::min(age, 600.0f);
    o[2][3] = std::max(w.size * left * (0.7f + 0.3f * strong), 0.5f);
    for (const Dent& d : w.dents) {
      bool there = false;
      for (int k = 0; k < model->meshSoftSkinList.GetNum(); k++) there |= model->meshSoftSkinList[k] == d.skin;
      if (!there || !d.skin->vertWeightStream) continue;
      unsigned char* p = d.skin->vertWeightStream + d.offset + 4;
      V3 v;
      memcpy(&v, p, 12);
      g_undo.push_back({ p, v });
      v = v + V3{ d.by[0], d.by[1], d.by[2] } * (left * strong);
      memcpy(p, &v, 12);
    }
    count++;
    i++;
  }
  return count;
}
void Wounds_End() {
  // backwards: two wounds may have moved the same corner
  for (auto u = g_undo.rbegin(); u != g_undo.rend(); ++u) memcpy(u->first, &u->second, 12);
  g_undo.clear();
}

} // namespace ENGINE
