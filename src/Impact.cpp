// See Impact.h. Everything here lives for a second or two and is worked out for each picture. What stays is in Marks.cpp

#include <Windows.h>
#include <map>
#include <Union/Hook.h>
#include <ZenGin/zGothicAPI.h>
#include <functional>
#include <unordered_map>
#include "Shapes.h"
#include "Scene.h"
#include "Visuals.h"
#include "Marks.h"
#include "Traces.h"
#include "Impact.h"
#include "Life.h"
#include "Dents.h"

namespace ENGINE {

// SPARK: glows, falls and jumps. EMBER: glows and rises. GLINT: glitter. CHIP: a splinter. LEAFLET: a piece of grass. DUST: a soft cloud
enum { SPARK, EMBER, GLINT, CHIP, LEAFLET, DUST, SPRAY, ROPE };
struct Bit {
  int kind;
  P3 at, v, color;
  float size, life, age, floor, own, light;
  bool rests;
};
struct Flash {
  P3 at, color;
  float radius, life, age;
};
static std::vector<Bit> g_bits;
static std::vector<Flash> g_flashes;
struct Glint {
  P3 at;
  double since;
  float size;
  P3 way;
};
static std::vector<Glint> g_glints;
static std::vector<GlowBit> g_dots;
static float g_eyeNow[3];
const float* Impact_Eye() { return g_eyeNow; }
static unsigned g_bitWorld = 0;
static double g_bitTime = 0;
static float Any() {
  static unsigned n = GetTickCount() | 1;
  n = n * 1664525u + 1013904223u;
  return (n >> 8) / 16777216.0f;
}
static P3 Around() { return { Any() * 2 - 1, Any() * 2 - 1, Any() * 2 - 1 }; }
static P3 From(const float* f) { return { f[0], f[1], f[2] }; }
static bool Testing() {
  static const bool t = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
  return t;
}

static void Add(const Bit& b) {
  if (g_bits.size() < 900) g_bits.push_back(b);
}
static float FloorBelow(P3 at) {
  SceneHit h;
  const float from[3] = { at.x, at.y + 10, at.z }, way[3] = { 0, -600, 0 };
  return Scene_Trace(from, way, h) ? h.at[1] : at.y - 600;
}
// way: the middle of the direction, wild: how far they leave it
static void Burst(int kind, P3 at, P3 way, float wild, float fast, int count, float size, float life, P3 color, float floor, float light = 1) {
  count = (int)(count * std::min(g_set.impact, 1.5f) + Any());
  for (int i = 0; i < count; i++) {
    const P3 v = (way + Around() * wild) * (fast * (0.35f + 0.9f * Any()));
    Add({ kind, at + Around() * (kind == DUST ? size * 0.4f : 2.0f), v, color * (0.75f + 0.5f * Any()), size * (0.6f + 0.8f * Any()),
          life * (0.55f + 0.75f * Any()), 0, floor, Any(), light, false });
  }
}
static void Shine(P3 at, P3 color, float radius, float life) {
  if (g_flashes.size() < 12) g_flashes.push_back({ at, color * std::min(g_set.impact, 1.5f), radius, life, 0 });
}

// ---------------------------------------------------------------- the camera and the time
static double g_stopUntil = 0;
static bool g_stopped = false;
static const float kSlow = 0.08f, kLast = 0.55f, kEase = 0.12f;
static double g_slowFrom = 0;
static float g_slowLong = 0;
// the time stops, then it eases back
static void Stop(float seconds) {
  if (g_set.shake > 0) g_stopUntil = std::max(g_stopUntil, Marks_Time() + std::min(seconds * g_set.shake, 0.13f));
}
// A blow holds only the two who fight, and the world goes on around them: grass, fire, and whoever else is there
struct Held {
  const void* npc;
  double until;
};
static std::vector<Held> g_held;
static void Hold(const void* npc, float seconds) {
  if (!npc || g_set.shake <= 0) return;
  const double until = Marks_Time() + std::min(seconds * g_set.shake, 0.13f);
  for (Held& h : g_held)
    if (h.npc == npc) {
      h.until = std::max(h.until, until);
      return;
    }
  if (g_held.size() < 16) g_held.push_back({ npc, until });
}
float Impact_Pace(const void* npc) {
  if (g_held.empty()) return 1;
  const double now = Marks_Time();
  g_held.erase(std::remove_if(g_held.begin(), g_held.end(), [&](const Held& h) { return now > h.until + kEase; }), g_held.end());
  for (const Held& h : g_held)
    if (h.npc == npc) {
      if (now < h.until) return kSlow;
      const float k = (float)(now - h.until) / kEase;
      return kSlow + (1 - kSlow) * k * (2 - k);
    }
  return 1;
}
// How fast the world goes now. The game sets the factor of its timer anew in each picture, so it is multiplied only while the timer works out how long the
// picture was, see ResetTimer_h
static float WorldPace(double now) {
  if (now < g_stopUntil) return kSlow;
  if (g_slowFrom > 0 && now >= g_slowFrom && now < g_slowFrom + g_slowLong) return kLast;
  const bool slow = g_slowFrom > g_stopUntil;
  const double end = slow ? g_slowFrom + g_slowLong : g_stopUntil;
  if (end <= 0 || now < end || now > end + kEase) return 1;
  const float from = slow ? kLast : kSlow, k = (float)(now - end) / kEase;
  return from + (1 - from) * k * (2 - k);
}
void __fastcall ResetTimer_h(zCTimer*, void*);
static auto Hook_ResetTimer = Union::CreateHook((void*)At(0x005CE550, 0x005F96B0), &ResetTimer_h, Union::HookType::Hook_Detours);
void __fastcall ResetTimer_h(zCTimer* timer, void* edx) {
  if (timer == ztimer) Marks_Tick();
  const float pace = timer == ztimer && g_set.shake > 0 ? WorldPace(Marks_Time()) : 1;
  g_stopped = pace < 0.999f;
  if (!g_stopped) {
    Hook_ResetTimer(timer, edx);
    return;
  }
  const float was = timer->factorMotion;
  timer->factorMotion = was * pace;
  Hook_ResetTimer(timer, edx);
  timer->factorMotion = was;
  // whole milliseconds: none at all is not a time that the game expects
  if (timer->frameTime < 1) timer->frameTime = 1;
  static const bool test = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
  static int told = 0;
  if (test && told++ < 90) Log("TEST pace: %.2f, the game goes %.1f ms", pace, timer->frameTimeFloat);
}
// whoever is hit trembles along the blow. Only its picture, never its place
struct Shiver {
  const void* who;
  P3 way;
  double since;
  float much;
};
static std::vector<Shiver> g_shivers;
// Whoever is hit gives way: pushed along the blow, tilted, trembling, and back again. Only what is drawn moves
bool Impact_Shift(int i, const void*& who, float off[3], float axis[3], float& tilt) {
  if (g_set.shake <= 0) return false;
  const double now = Marks_Time();
  if (i == 0) g_shivers.erase(std::remove_if(g_shivers.begin(), g_shivers.end(), [&](const Shiver& s) { return now - s.since > 0.24; }), g_shivers.end());
  if (i >= (int)g_shivers.size()) return false;
  const Shiver& s = g_shivers[i];
  const float t = (float)(now - s.since), much = s.much * std::min(g_set.shake, 1.0f), out = t < 0.04f ? t / 0.04f : std::max(1 - (t - 0.04f) / 0.18f, 0.0f),
              push = out * out * (3 - 2 * out);
  const float k = push * 3.1f * much + std::max(1 - t / 0.14f, 0.0f) * cosf(t * 28 * 6.283f) * 0.45f * much;
  const P3 way = UnitP(P3{ s.way.x, s.way.y * 0.15f, s.way.z });
  who = s.who;
  off[0] = way.x * k;
  off[1] = way.y * k * 0.3f;
  off[2] = way.z * k;
  axis[0] = way.z;
  axis[1] = 0;
  axis[2] = -way.x;
  tilt = push * 0.040f * much;
  return true;
}
// does anybody else still want to fight the player?
static bool LastEnemy(const void* victim) {
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs || !oCNpc::player) return false;
  const zVEC3 me = oCNpc::player->GetPositionWorld();
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
    oCNpc* const n = l->GetData();
    if (!n || n == victim || n == oCNpc::player || !n->homeWorld || n->GetAttribute(0) <= 0 || n->enemy != oCNpc::player) continue;
    const zVEC3 d = n->GetPositionWorld() - me;
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 1800.0f * 1800.0f) return false;
  }
  return true;
}
static float NearCamera(P3 at) {
  if (!ogame || !ogame->GetCameraVob()) return 1e9f;
  const zVEC3 c = ogame->GetCameraVob()->GetPositionWorld();
  return LongP(at - P3{ c[0], c[1], c[2] });
}
void Impact_Frame() {
  const double now = Marks_Time();
  const float dt = (float)std::clamp(now - g_bitTime, 0.0, 0.05);
  g_bitTime = now;
  if (g_bitWorld != Scene_Known()) {
    g_bitWorld = Scene_Known();
    g_bits.clear();
    g_flashes.clear();
  }
  Fire_Frame(dt);
  // a spring that comes to rest within a quarter of a second
  for (Flash& f : g_flashes) f.age += dt;
  g_flashes.erase(std::remove_if(g_flashes.begin(), g_flashes.end(), [](const Flash& f) { return f.age >= f.life; }), g_flashes.end());
  // while the time stands still, sparks do so as well: they belong to the blow
  const float slow = g_stopped ? dt * 0.25f : dt;
  for (Bit& b : g_bits) {
    // blood does not wait: it shows that the blade went through
    const float step = b.kind == SPRAY || b.kind == ROPE || b.kind == DUST ? (g_stopped ? dt * 0.8f : dt) : slow;
    b.age += step;
    if (b.rests) continue;
    const float heavy = b.kind == SPRAY || b.kind == ROPE ? 1050.0f
                        : b.kind == SPARK                 ? 620.0f
                        : b.kind == CHIP                  ? 940.0f
                        : b.kind == LEAFLET               ? 230.0f
                        : b.kind == EMBER                 ? -70.0f
                        : b.kind == GLINT                 ? 120.0f
                                                          : -14.0f;
    const float drag = b.kind == SPRAY || b.kind == ROPE ? 0.7f
                       : b.kind == SPARK                 ? 1.2f
                       : b.kind == CHIP                  ? 0.4f
                       : b.kind == LEAFLET               ? 3.2f
                       : b.kind == EMBER                 ? 2.2f
                       : b.kind == GLINT                 ? 2.0f
                                                         : 3.4f;
    b.v.y -= heavy * step;
    b.v = b.v * std::max(1 - drag * step, 0.0f);
    if (b.kind == EMBER || b.kind == LEAFLET) {
      b.v.x += sinf(b.age * 9 + b.own * 40) * 260 * step;
      b.v.z += cosf(b.age * 7 + b.own * 60) * 260 * step;
    }
    b.at = b.at + b.v * step;
    if (b.at.y < b.floor + 0.6f && b.kind != DUST && b.kind != EMBER) {
      b.at.y = b.floor + 0.6f;
      if (b.kind == SPRAY || b.kind == ROPE) {
        b.age = b.life;
        continue;
      }
      if (b.kind == LEAFLET || (b.kind == CHIP && fabsf(b.v.y) < 60)) {
        b.rests = true;
        b.v = {};
        b.life = std::max(b.life, b.age + 2.5f);
      } else {
        b.v.y = -b.v.y * (b.kind == SPARK ? 0.42f : 0.30f);
        b.v.x *= 0.6f;
        b.v.z *= 0.6f;
      }
    }
  }
  g_bits.erase(std::remove_if(g_bits.begin(), g_bits.end(), [](const Bit& b) { return b.age >= b.life; }), g_bits.end());
}
static float g_rainHere = 0;
float Impact_Rain() { return g_rainHere; }

// ---------------------------------------------------------------- what happens
static const P3 kSteel{ 1.0f, 0.70f, 0.32f }, kFlame{ 1.0f, 0.42f, 0.10f }, kIce{ 0.55f, 0.80f, 1.0f }, kBolt{ 0.55f, 0.65f, 1.0f };
static double g_lastBlow = 0;
double Impact_LastBlow() { return g_lastBlow; }
void Impact_Blow(const float at_[3], const float out_[3], const float move_[3], int kind, int stuff, float share, bool byPlayer, bool onPlayer, bool deadly,
                 const void* who, const void* by) {
  g_lastBlow = Marks_Time();
  const P3 at = From(at_), out = From(out_), move = From(move_);
  Life_Scare(at_, 1300);
  // three weights: a graze, a good hit, the last one
  const int weight = deadly ? 2 : share > 0.14f || kind == HIT_BLUNT ? 1 : 0;
  if (byPlayer || onPlayer) {
    static const float kStops[3] = { 0.045f, 0.070f, 0.110f };
    const float stop = kStops[weight] * (onPlayer ? 0.7f : 1.0f);
    Hold(who, stop);
    Hold(by, stop);
    // after the last one of a fight the world goes on slowly for a moment
    if (deadly && byPlayer && LastEnemy(who)) {
      g_slowFrom = Marks_Time() + stop * std::min(g_set.shake, 1.0f);
      g_slowLong = 0.30f;
    }
  }
  // others who fight are held as well, a little shorter, and the camera stays calm
  else if (who && by && NearCamera(at) < 1500) {
    static const float kStops[3] = { 0.020f, 0.045f, 0.066f };
    Hold(who, kStops[weight]);
    Hold(by, kStops[weight]);
  }
  if (who) {
    if (g_shivers.size() > 20) g_shivers.erase(g_shivers.begin());
    g_shivers.push_back({ who, UnitP(LongP(move) > 0.1f ? move : out * -1), Marks_Time(), weight == 0 ? 0.7f : weight == 1 ? 1.9f : 2.4f });
  }
  if (g_set.impact <= 0) return;
  const float floor = FloorBelow(at);
  const P3 away = UnitP(out * 0.8f + move * 0.7f);
  if (stuff == STUFF_FLESH || stuff == STUFF_IRON) {
    // a fine red mist where it opens, thrown the way the blade goes
    // a fan of drops in the plane of the swing: it tells where the blade came from and where it went
    if (g_set.wounds > 0 && stuff == STUFF_FLESH && (kind != HIT_BLUNT || share > 0.12f)) {
      const P3 way = UnitP(LongP(move) > 0.1f ? move : away), side = UnitP(out - way * DotP(out, way)), off = CrossP(way, side);
      const int count = (weight == 0 ? (byPlayer ? 10 : 6) : weight == 1 ? 12 : 18) / (kind == HIT_BLUNT ? 2 : 1);
      for (int i = 0; i < count; i++) {
        const float a = -0.25f + 1.25f * (i + Any() * 0.8f) / count, fast = (300 + 400 * Any()) * (0.75f + 0.35f * weight);
        const P3 v = (way * cosf(a) + side * sinf(a) + off * ((Any() - 0.5f) * 0.22f) + P3{ 0, 0.22f, 0 }) * fast;
        Add({ SPRAY,
              at + out * 2 + UnitP(v) * (4 + 15 * Any()),
              v,
              { 0.235f + 0.07f * Any(), 0.018f, 0.015f },
              0.36f + 0.42f * Any() * Any(),
              0.9f,
              0,
              floor,
              Any(),
              1,
              false });
      }
      // torn ropes of it, on the side where the blade comes out: these are what one sees from where the player stands
      const int ropes = (weight == 0 ? (byPlayer ? 6 : 3) : weight == 1 ? 9 : 12) / (kind == HIT_BLUNT ? 2 : 1);
      // Behind his own back the player would see nothing of it: every third one flies out at the side where the blade leaves
      P3 besides{};
      if (byPlayer && ogame && ogame->GetCameraVob()) {
        const zVEC3 r = ogame->GetCameraVob()->GetRightVectorWorld();
        const P3 right{ r[0], 0, r[2] };
        besides = right * (DotP(way, right) < 0 ? -0.7f : 0.7f);
      }
      for (int i = 0; i < ropes; i++) {
        const float a = -0.18f + 0.85f * (i + Any() * 0.9f) / ropes, fast = (300 + 260 * Any()) * (0.8f + 0.25f * weight);
        const P3 v = (way * cosf(a) + side * sinf(a) + off * ((Any() - 0.5f) * 0.30f) + P3{ 0, 0.16f, 0 } + (i % 3 == 1 ? besides : P3{})) * fast;
        Add({ ROPE,
              at + out * 3 + way * (6 + 12 * Any()),
              v,
              { 0.170f + 0.06f * Any(), 0.014f, 0.012f },
              0.80f + 0.55f * Any() * Any(),
              0.16f + 0.10f * Any(),
              0,
              floor,
              Any(),
              1,
              false });
      }
    }
    // The player looks at his own back. So some of it flies past his outline, to the side of the screen that is closer
    if (byPlayer && stuff == STUFF_FLESH && ogame && ogame->GetCameraVob() && oCNpc::player) {
      const zVEC3 r = ogame->GetCameraVob()->GetRightVectorWorld(), me = oCNpc::player->GetPositionWorld(), eye = ogame->GetCameraVob()->GetPositionWorld();
      const P3 right = UnitP(P3{ r[0], 0, r[2] }), line = UnitP(P3{ at.x - eye[0], 0, at.z - eye[2] }), off_ = { at.x - me[0], 0, at.z - me[2] };
      // only if he really stands before it
      const float aside = DotP(off_, right), before = DotP(off_, line);
      if (before > 0 && fabsf(aside) < 60) {
        const float left = fabsf(aside) > 6 ? (aside < 0 ? -1.0f : 1.0f) : DotP(move, right) < 0 ? -1.0f : 1.0f, start = std::max(46 - fabsf(aside), 0.0f);
        P3 from = at + right * (left * start);
        // at the height of his chest: lower down his own legs and the grass hide it
        from.y = std::clamp(from.y, me[1] + 5, me[1] + 45);
        const int more = weight == 0 ? 8 : weight == 1 ? 9 : 11;
        for (int i = 0; i < more; i++) {
          const float up_ = tanf(-0.17f + 0.87f * (i + Any() * 0.8f) / more), fast = 420 + 330 * Any();
          Add({ ROPE,
                from + P3{ 0, 14 * (Any() - 0.3f), 0 },
                UnitP(right * left + P3{ 0, up_, 0 } + line * (0.35f * (Any() - 0.5f))) * fast,
                { 0.33f + 0.10f * Any(), 0.024f, 0.017f },
                1.1f + 0.7f * Any(),
                0.16f + 0.05f * Any(),
                0,
                floor,
                Any(),
                1,
                false });
        }
      }
    }
    // a mist only where something is crushed, a blade cuts clean
    if (kind == HIT_BLUNT && share > 0.25f)
      Burst(DUST, at + out * 3, away, 0.35f, 110, weight ? 4 : 2, 5 + 5 * share, 0.30f, { 0.085f, 0.004f, 0.004f }, floor);
    // whoever takes a heavy blow slides back over the ground
    if (weight && who && who != (const void*)oCNpc::player) {
      const zVEC3 p = ((oCNpc*)who)->GetPositionWorld();
      const float here[3] = { p[0], p[1], p[2] }, to[3] = { move.x, 0, move.z };
      if (LongP(P3{ move.x, 0, move.z }) > 0.2f) Impact_Heels(here, to);
    }
    if (stuff == STUFF_IRON && g_set.parry) {
      Burst(SPARK, at + out * 2, away, 0.8f, 260, 9, 0.28f, 0.35f, kSteel, floor);
      Shine(at + out * 12, kSteel * 1.4f, 150, 0.09f);
    }
  } else if (stuff == STUFF_BONE) {
    Burst(CHIP, at, away, 0.7f, 190, 12, 1.3f, 1.6f, { 0.55f, 0.50f, 0.40f }, floor);
    Burst(DUST, at, away, 0.5f, 50, 3, 7, 0.6f, { 0.30f, 0.28f, 0.24f }, floor);
  } else if (stuff == STUFF_STONE) {
    Burst(CHIP, at, away, 0.7f, 230, 16, 1.7f, 2.0f, { 0.33f, 0.31f, 0.28f }, floor);
    Burst(DUST, at, away, 0.5f, 60, 4, 11, 0.9f, { 0.27f, 0.25f, 0.22f }, floor);
    if (g_set.parry) {
      Burst(SPARK, at, away, 0.8f, 330, 14, 0.30f, 0.45f, kSteel, floor);
      Shine(at + out * 15, kSteel * 1.6f, 200, 0.10f);
    }
  } else if (stuff == STUFF_ICE) {
    Burst(CHIP, at, away, 0.8f, 230, 18, 1.8f, 2.0f, { 0.62f, 0.78f, 0.92f }, floor);
    Burst(GLINT, at, away, 0.8f, 160, 12, 0.35f, 0.7f, kIce, floor);
  } else if (stuff == STUFF_FIRE) {
    Burst(EMBER, at, away, 0.8f, 190, 20, 0.5f, 1.1f, kFlame, floor);
    Shine(at + out * 15, kFlame * 2, 260, 0.2f);
  }
}
void Impact_Line(const float at[3], const float half[3], float wide, float r, float g, float b) {
  if (g_dots.size() < 4000) g_dots.push_back({ { at[0], at[1], at[2] }, wide, { half[0], half[1], half[2] }, 0, { r, g, b, 0 } });
}
void Impact_Parry(int stage, const float at_[3], const float way_[3], bool, bool heavy, const void* who, const void* by) {
  const P3 at = From(at_), way = From(way_), warm{ 1.0f, 0.74f, 0.42f };
  if (stage < 0) {
    Life_Scare(at_, 1600);
    if (Testing()) g_lastBlow = Marks_Time();
    if (NearCamera(at) < 1500) {
      Hold(who, heavy ? 0.09f : 0.06f);
      Hold(by, heavy ? 0.09f : 0.06f);
    }
    if (Testing()) Log("TEST parry at %.0f %.0f %.0f", at.x, at.y, at.z);
  }
  if (stage < 0 || g_set.impact <= 0) return;
  const float floor = FloorBelow(at);
  if (stage == 0) {
    // one white point where steel bites steel, and nothing has flown far yet
    g_glints.push_back({ at, Marks_Time(), 5.0f, UnitP(way) });
    Burst(SPARK, at, { 0, 0.3f, 0 }, 1.0f, 90, 8, 0.26f, 0.10f, kSteel * 1.5f, floor);
    Shine(at, warm * (Post_Is11() ? 0.55f : 0.65f) * 0.75f, 240, 0.14f);
  } else if (stage == 1) {
    // a jet along the swing
    Burst(SPARK, at, UnitP(way + P3{ 0, 0.10f, 0 }), 0.30f, 520, 16, 0.30f, 0.36f, kSteel * 1.25f, floor);
    Shine(at, warm * (Post_Is11() ? 0.40f : 0.65f) * 0.55f, 220, 0.12f);
  } else {
    Burst(SPARK, at, UnitP(way + P3{ 0, 0.5f, 0 }), 0.45f, 330, 9, 0.30f, 0.45f, P3{ 1.5f, 0.85f, 0.35f }, floor);
    Shine(at, warm * (Post_Is11() ? 0.40f : 0.65f) * 0.40f, 200, 0.10f);
  }
}
void Impact_Clash(const SceneHit& hit, const float move_[3], bool thing, bool player) {
  const P3 at = From(hit.at), n = From(hit.n), move = From(move_);
  P3 along = move - n * DotP(move, n);
  along = UnitP(LongP(along) > 0.05f ? along : CrossP(n, { 0.3f, 0.2f, 1 }));
  const P3 back = UnitP(n + along * 0.8f), color{ hit.color[0], hit.color[1], hit.color[2] };
  Life_Scare(hit.at, 1000);
  const bool stone = !thing && (hit.land == LAND_ROCK || hit.land == LAND_HOUSE || hit.land == LAND_EARTH), wood = thing || hit.land == LAND_WOOD;
  if (g_set.marks > 0 && !thing && (stone || wood)) {
    Mark m{ MARK_NICK, { at.x, at.y, at.z }, { n.x, n.y, n.z }, { along.x, along.y, along.z }, 1.5f, 9 + 9 * Any(), 6, 1, 240 };
    Marks_Add(m);
  }
  if (!thing && !wood && n.y > 0.55f && !hit.inside && (hit.land != LAND_ROCK && hit.land != LAND_HOUSE)) {
    const P3 flat = UnitP(P3{ along.x, 0, along.z } + P3{ 0.001f, 0, 0 });
    Dents_Add({ DENT_FURROW, { at.x + flat.x * 14, at.y, at.z + flat.z * 14 }, { flat.x, flat.z }, 22, 40 + 8 * Any(), 4.0f, 4.0f, 240 });
    if (player) Stop(0.030f);
  }
  if (g_set.impact <= 0) return;
  const float floor = FloorBelow(at + n * 8);
  if (stone) {
    if (g_set.parry) {
      Burst(SPARK, at + n, back, 0.55f, 420, 20, 0.30f, 0.50f, kSteel, floor);
      Shine(at + n * 12, kSteel * 2, 240, 0.10f);
    }
    Burst(CHIP, at + n, n, 0.8f, 150, 5, 0.9f, 1.4f, color * 0.8f, floor, hit.light);
    Burst(DUST, at + n * 3, n, 0.4f, 35, 2, 7, 0.7f, color * 0.55f, floor, hit.light);
  } else if (wood) {
    Burst(CHIP, at + n, back, 0.7f, 210, 11, 1.4f, 1.8f, { 0.42f, 0.30f, 0.17f }, floor, hit.light);
    Burst(DUST, at + n * 3, n, 0.4f, 30, 2, 6, 0.6f, { 0.25f, 0.20f, 0.14f }, floor, hit.light);
  } else {
    Burst(CHIP, at + n, back + P3{ 0, 0.6f, 0 }, 0.6f, 190, 9, 1.0f, 1.5f, color * 0.55f, floor, hit.light);
    if (hit.grassy) Burst(LEAFLET, at + n * 6, back + P3{ 0, 0.8f, 0 }, 0.7f, 190, 10, 2.6f, 2.2f, { 0.20f, 0.29f, 0.09f }, floor, hit.light);
    Burst(DUST, at + n * 5, n, 0.5f, 45, 3, 9, 0.8f, color * 0.5f, floor, hit.light);
  }
  if (Testing()) Log("TEST clash: land %d, thing %d at %.0f %.0f %.0f", hit.land, thing, at.x, at.y, at.z);
}
void Impact_Mow(const SceneHit& ground, const float tip[3], const float move_[3]) {
  const P3 move = From(move_), g = From(ground.at);
  // a blade that went through flames carries them for half a second, and lights three tufts at most
  static double burns = 0;
  static int left = 0;
  const double now = Marks_Time();
  if (tip[1] < g.y + 85 && Fire_Drag(tip)) {
    if (now > burns) left = 3;
    burns = now + 0.5;
  }
  if (now < burns) {
    if (g_set.impact > 0) Burst(EMBER, From(tip), UnitP(move + P3{ 0, 0.35f, 0 }), 0.35f, 380, 7, 0.55f, 1.2f, kFlame, g.y);
    const float ahead[3] = { tip[0] + move.x * 30, g.y, tip[2] + move.z * 30 };
    if (left > 0 && tip[1] < g.y + 60 && Fire_Light(ahead)) left--;
    return;
  }
  const float at[3] = { g.x + move.x * 25, g.y, g.z + move.z * 25 };
  Marks_Press(at, 85, 0.75f);
  if (g_set.impact > 0 && tip[1] < g.y + 48)
    Burst(LEAFLET, { tip[0], std::max(tip[1], g.y + 12), tip[2] }, UnitP(move * 0.8f + P3{ 0, 0.55f, 0 }), 0.5f, 210, 2, 2.6f, 2.0f, { 0.20f, 0.29f, 0.09f },
          g.y, ground.light);
}
void Impact_Fall(const float at_[3], float size, float, float) {
  SceneHit h;
  const float from[3] = { at_[0], at_[1] + 40, at_[2] }, down[3] = { 0, -300, 0 };
  if (!Scene_Trace(from, down, h, true) || h.land == LAND_WATER) return;
  Marks_Press(h.at, size * 1.5f, 0.55f);

  if (g_set.impact <= 0 || h.land == LAND_HOUSE || h.land == LAND_WOOD) return;
  const P3 color{ h.color[0], h.color[1], h.color[2] };
  for (int i = 0; i < 10; i++) {
    const float a = i * 0.628f + Any() * 0.4f;
    Burst(DUST, From(h.at) + P3{ cosf(a) * size * 0.5f, 6, sinf(a) * size * 0.5f }, { cosf(a), 0.35f, sinf(a) }, 0.25f, 85, 1, 11 + size * 0.10f, 1.1f,
          color * (h.grassy ? 0.30f : 0.50f), h.at[1], h.light);
  }
}

// lightning that jumps over the ground from blade to blade
struct Arcs {
  P3 at, n;
  double since;
  float reach, turn;
};
static std::vector<Arcs> g_arcs;
// ground that is frozen: Grass.cpp makes the grass there white and still
struct Cold {
  P3 at;
  double since;
  float reach;
};
static std::vector<Cold> g_colds;
static const float kFrozen = 50;
struct SavedCold {
  P3 at;
  float age, reach;
};
void Impact_Keep(Pack& to) {
  std::vector<SavedCold> all;
  for (const Cold& c : g_colds) all.push_back({ c.at, (float)(Marks_Time() - c.since), c.reach });
  to.All(all);
}
void Impact_Restore(Unpack& from) {
  for (const SavedCold& c : from.All<SavedCold>())
    if (g_colds.size() < 12) g_colds.push_back({ c.at, Marks_Time() - c.age, c.reach });
}
void Impact_Clear() {
  g_bits.clear();
  g_flashes.clear();
  g_glints.clear();
  g_held.clear();
  g_shivers.clear();
  g_arcs.clear();
  g_colds.clear();
}
void Impact_Cold(float (*out)[4], int most) {
  const double now = Marks_Time();
  g_colds.erase(std::remove_if(g_colds.begin(), g_colds.end(), [&](const Cold& c) { return now - c.since > kFrozen; }), g_colds.end());
  for (int i = 0; i < most; i++) {
    if (i >= (int)g_colds.size() || g_set.marks <= 0) {
      out[i][0] = out[i][1] = 0;
      out[i][2] = 1;
      out[i][3] = 0;
      continue;
    }
    const Cold& c = g_colds[g_colds.size() - 1 - i];
    const float age = (float)(now - c.since), grown = 1 - (1 - std::min(age / 0.6f, 1.0f)) * (1 - std::min(age / 0.6f, 1.0f)),
                thaw = std::clamp((kFrozen - age) / 15, 0.0f, 1.0f);
    out[i][0] = c.at.x;
    out[i][1] = c.at.z;
    out[i][2] = std::max(c.reach * grown * (0.35f + 0.65f * thaw), 1.0f);
    out[i][3] = std::min(thaw * 1.6f, 1.0f);
  }
}
void Impact_Spell(const float at_[3], const float way_[3], int kind, float power) {
  static P3 lastAt{};
  static double last = -1;
  static int lastKind = -1;
  P3 at = From(at_);
  const double now = Marks_Time();
  if (kind == lastKind && now - last < 0.28 && LongP(at - lastAt) < 170) return;
  last = now;
  lastAt = at;
  lastKind = kind;
  Life_Scare(at_, 2400);
  const P3 way = LongP(From(way_)) > 0.01f ? UnitP(From(way_)) : P3{ 0, -1, 0 };
  // what did it hit? If nothing is in front of it, it was somebody: then the ground below gets it
  SceneHit h;
  const P3 before = at - way * 70, ahead = way * 190;
  bool there = Scene_Trace(&before.x, &ahead.x, h, true);
  float share = 1;
  if (!there) {
    const float down[3] = { 0, -260, 0 };
    there = Scene_Trace(&at.x, down, h, true);
    share = there ? std::clamp(1.15f - (at.y - h.at[1]) / 300, 0.35f, 0.9f) : 0;
  }
  if (there && h.land != LAND_WATER) {
    SceneHit over;
    const float from[3] = { h.at[0], h.at[1] + 160, h.at[2] }, down[3] = { 0, -157, 0 };
    if (Scene_Trace(from, down, over, true) && over.land == LAND_WATER) h = over;
  }
  const P3 n = there ? From(h.n) : way * -1, on = there ? From(h.at) : at;
  if (share >= 1) at = on;
  const float floor = FloorBelow(at + n * 10), d = NearCamera(at);
  if (Testing())
    Log("TEST spell hits: kind %d power %.1f land %d share %.2f at %.0f %.0f %.0f, %.0f away", kind, power, there ? h.land : -1, share, on.x, on.y, on.z, d);
  if (there && h.land == LAND_WATER) {
    Waves_Splash(on.x, on.z, on.y, 1.6f * power);
    there = false;
  }
  const float size = power * (0.55f + 0.45f * share);
  const bool ground = there && n.y > 0.55f, soft = ground && (h.grassy || h.land == LAND_MEADOW || h.land == LAND_FOREST || h.land == LAND_SAND ||
                                                              h.land == LAND_EARTH || h.land == LAND_SWAMP || h.land == LAND_SNOW);
  const float turn = Any() * 6.283f;
  // fire and ice meet: steam, and nothing of the two stays
  if (there) {
    const bool melts = kind == HIT_BURN && Marks_Near(MARK_RIME, &on.x, 150, nullptr, true) > 0, drowns = kind == HIT_FROST && Fire_Out(&on.x, 190 * size);
    if (melts || drowns) {
      for (int i = 0; i < 16; i++) {
        const float a = i * 0.39f;
        Burst(DUST, on + P3{ cosf(a) * 60 * Any(), 8, sinf(a) * 60 * Any() }, { cosf(a) * 0.3f, 1, sinf(a) * 0.3f }, 0.25f, 120, 1, 20, 2.6f,
              { 0.42f, 0.43f, 0.44f }, on.y, h.light);
      }
      if (Testing()) Log("TEST steam");
    }
  }
  if (there && g_set.marks > 0 && share > 0.3f) {
    P3 along = way - n * DotP(way, n);
    along = UnitP(LongP(along) > 0.1f ? along : CrossP(n, { Any() + 0.1f, 0.1f, Any() }));
    auto put = [&](P3 to, int what, float wide, float long_, float strong, float life) {
      Mark m{ what, { to.x, to.y, to.z }, { n.x, n.y, n.z }, { along.x, along.y, along.z }, wide, long_, h.grassy ? 46.0f : 26.0f, strong, life };
      Marks_Add(m);
    };
    // on the ground the soot belongs to the fire, see Dents.cpp
    if (kind == HIT_BURN && !(ground && g_set.dents > 0)) put(on, MARK_SCORCH, 78 * size, 92 * size, 0.55f + 0.45f * share, 210);
    else if (kind == HIT_FROST) put(on, MARK_RIME, 105 * size, 115 * size, 0.6f + 0.4f * share, 36);
    else if (kind == HIT_SHOCK) {
      if (ground) {
        if (g_arcs.size() > 5) g_arcs.erase(g_arcs.begin());
        g_arcs.push_back({ on, n, Marks_Time(), 150 * size, turn });
      }
      put(on, MARK_BOLT, 95 * size, 95 * size, 0.6f + 0.4f * share, 150);
      // blood leads it on
      float pool[3];
      if (ground && Marks_Near(MARK_POOL, &on.x, 280, pool, false)) {
        put({ pool[0], pool[1], pool[2] }, MARK_BOLT, 70, 70, 0.9f, 3);
        Burst(SPARK, { pool[0], pool[1] + 4, pool[2] }, { 0, 1, 0 }, 1.0f, 260, 14, 0.28f, 0.4f, kBolt, pool[1]);
      }
    }
  }
  if (ground && g_set.dents > 0 && share > 0.3f) {
    const float along[2] = { sinf(turn), cosf(turn) };
    auto dent = [&](int what, float wide, float rise, float press, float life) {
      Dents_Add({ what, { on.x, on.y, on.z }, { along[0], along[1] }, wide, wide * (0.9f + 0.2f * Any()), rise, press, life });
    };
    if (kind == HIT_BURN) {
      // in a meadow it is the grass that shows the fire
      if (soft) dent(DENT_CRATER, (h.grassy ? 60 : 180) * size, (h.grassy ? 7 : 21) * size, 0, 600);
      Fire_Char(&on.x, (h.grassy ? 125 : 95) * size, soft ? 1.0f : 0.8f);
      if (h.grassy) Fire_Start(&on.x, 105 * size);
    } else if (kind == HIT_FORCE && soft && [&] {
                 std::vector<Torn> torn;
                 Fire_Blow(&on.x, 300 * size, torn);
                 for (const Torn& t : torn) {
                   Burst(EMBER, From(t.at), From(t.way), 0.35f, 420, 3, 0.55f, 1.3f, kFlame, on.y);
                   if (Any() < 0.35f) Burst(DUST, From(t.at), From(t.way), 0.4f, 210, 1, 11, 0.8f, { 0.10f, 0.095f, 0.09f }, on.y, h.light);
                 }
                 if (Testing()) Log("TEST fire: %d flames blown outwards", (int)torn.size());
                 return false;
               }()) {
    } else if (kind == HIT_FORCE && soft) dent(DENT_RING, 290 * size, 3.2f, 2.6f, 300);
    else if (kind == HIT_ARCANE && soft) dent(DENT_CRATER, 120 * size, 12 * size, 0, 400);
    else if (kind == HIT_SHOCK && soft) { dent(DENT_CRATER, 46 * size, 5 * size, 0, 300); }
    // lightning runs on through the ground: burnt arms that bend and get thin
    if (kind == HIT_SHOCK) {
      Fire_Char(&on.x, 30 * size, 0.95f, false);
      const int arms = 3 + (Any() < 0.5f);
      for (int a = 0; a < arms; a++) {
        float way_to = turn + a * 6.2832f / arms + (Any() - 0.5f) * 0.8f;
        const float long_ = (55 + 50 * Any()) * size;
        P3 p = on;
        for (float gone = 0; gone < long_; gone += 9) {
          way_to += (Any() - 0.5f) * 0.7f;
          p = p + P3{ cosf(way_to) * 9, 0, sinf(way_to) * 9 };
          Fire_Char(&p.x, 20, 1.15f - 0.45f * gone / long_, false);
        }
      }
    }
  }
  if (there && h.grassy) Marks_Press(&on.x, (kind == HIT_FORCE ? 420.0f : 240.0f) * power, kind == HIT_FORCE ? 1.1f : 0.8f);
  if (g_set.impact <= 0) return;
  const P3 up = UnitP(n + P3{ 0, 0.4f, 0 }), color = there ? P3{ h.color[0], h.color[1], h.color[2] } : P3{ 0.3f, 0.27f, 0.22f },
           earth = P3{ 0.30f, 0.24f, 0.17f } * 0.5f + color * 0.4f;
  const float light = there ? h.light : 1;
  // clods of earth, thrown high
  auto clods = [&](int count, float fast) {
    if (soft) Burst(CHIP, on + n * 6, UnitP(n + P3{ 0, 0.9f, 0 }), 0.75f, fast, count, 3.4f, 2.6f, earth * 0.62f, on.y, light);
  };
  if (kind == HIT_BURN) {
    Burst(SPARK, at + n * 4, up, 0.85f, 400 * power, 20, 0.45f, 0.75f, kFlame, floor);
    Burst(EMBER, at + n * 8, up, 0.9f, 170 * power, 26, 0.55f, 1.9f, kFlame, floor);
    Burst(DUST, at + n * 14, up, 0.55f, 95, 10, 20 * power, 1.9f, { 0.055f, 0.050f, 0.048f }, floor, light);
    if (ground)
      for (int i = 0; i < 9; i++) {
        const float a = i * 0.70f + turn;
        Burst(DUST, on + P3{ cosf(a) * 45, 8, sinf(a) * 45 }, { cosf(a), 0.45f, sinf(a) }, 0.2f, 170, 1, 14, 1.2f, earth * 0.42f, on.y, light);
      }
    clods(20, 330 * power);
    Shine(at + n * 30, kFlame * 2.4f, 600 * power, 0.42f);
  } else if (kind == HIT_FROST) {
    if (ground) {
      if (g_colds.size() > 11) g_colds.erase(g_colds.begin());
      g_colds.push_back({ on, Marks_Time(), 200 * size });
    }
    // cold is heavy: a low mist crawls outwards
    Burst(GLINT, at + n * 6, up, 0.95f, 200, 26, 0.35f, 1.0f, kIce, floor);
    for (int i = 0; i < 26; i++) {
      const float a = i * 0.483f + turn, r = 15 + 35 * Any();
      Burst(DUST, on + P3{ cosf(a) * r, 5 + 5 * Any(), sinf(a) * r }, { cosf(a), 0.05f, sinf(a) }, 0.12f, 190 * power * (0.5f + 0.8f * Any()), 1, 8, 1.9f,
            { 0.20f, 0.22f, 0.235f }, on.y, light * 0.8f);
    }
    if (h.grassy) Burst(LEAFLET, on + n * 10, up, 1.0f, 180, 12, 2.2f, 2.0f, { 0.48f, 0.53f, 0.50f }, floor, light);
    Shine(at + n * 25, kIce * 0.9f, 380 * power, 0.26f);
  } else if (kind == HIT_SHOCK) {
    Burst(SPARK, at + n * 4, up, 1.0f, 520 * power, 32, 0.32f, 0.42f, kBolt, floor);
    Burst(DUST, at + n * 10, up, 0.5f, 60, 5, 13, 1.3f, { 0.14f, 0.13f, 0.125f }, floor, light);
    Shine(at + n * 45, kBolt * 3.4f, 720 * power, 0.22f);
  } else {
    // wind and force: a front of dust runs outwards, tears grass and earth along, no light
    for (int i = 0; i < 30; i++) {
      const float a = i * 0.2094f + Any() * 0.12f, lit = i & 1 ? 0.78f : 0.60f;
      Burst(DUST, on + P3{ cosf(a) * 45, 10 + 8 * Any(), sinf(a) * 45 }, { cosf(a), 0.16f, sinf(a) }, 0.10f, 820 * power, 1, 15, 1.1f,
            (color * 0.45f + P3{ 0.36f, 0.31f, 0.24f } * 0.55f) * lit, on.y, light);
    }
    if (h.grassy) Burst(LEAFLET, on + n * 12, up, 1.0f, 420, 34, 2.8f, 2.6f, { 0.20f, 0.29f, 0.09f }, floor, light);
    clods(kind == HIT_FORCE ? 16 : 10, 300);
    if (kind == HIT_ARCANE) {
      Burst(GLINT, at + n * 6, up, 1.0f, 240, 26, 0.4f, 1.0f, { 0.65f, 0.75f, 1.0f }, floor);
      Shine(at + n * 25, P3{ 0.65f, 0.75f, 1.0f } * 1.8f, 480 * power, 0.28f);
    }
  }
}
// smoke of the grass, white when it rains
void Impact_Smoke(const float at[3], float heat, float rain) {
  if (g_set.impact <= 0) return;
  const float c = 0.075f + 0.045f * Any() + 0.22f * rain;
  Burst(DUST, { at[0], at[1] + 22 + 25 * Any(), at[2] }, UnitP({ 0.45f, 1.0f, 0.28f }), 0.18f, 105 + 60 * heat, 1, 12 + 8 * Any(), 2.6f,
        { c, c * 0.97f, c * 0.93f }, at[1]);
  if (Any() < 0.5f) Burst(EMBER, { at[0], at[1] + 15, at[2] }, { 0.4f, 1, 0.25f }, 0.5f, 110, 1, 0.42f, 1.8f, kFlame, at[1]);
}
// the feet of whoever stops a heavy blow slide back a little
void Impact_Heels(const float at_[3], const float way_[3]) {
  if (g_set.dents <= 0) return;
  Dents_Wear(at_, 0.40f, 24);
  const P3 way = UnitP(P3{ way_[0], 0, way_[2] }), side{ way.z, 0, -way.x };
  for (float s : { -1.0f, 1.0f }) {
    // no two are alike: a pair of straight ones looks like planks
    const P3 p = From(at_) + side * ((13 + 6 * Any()) * s) + way * (6 + 18 * Any()), slid = UnitP(way + side * (0.5f * (Any() - 0.5f)));
    SceneHit h;
    const float from[3] = { p.x, p.y + 60, p.z }, down[3] = { 0, -260, 0 };
    if (!Scene_Trace(from, down, h) || h.n[1] < 0.6f ||
        !(h.grassy || h.land == LAND_SAND || h.land == LAND_EARTH || h.land == LAND_FOREST || h.land == LAND_MEADOW || h.land == LAND_SNOW))
      continue;
    Dents_Add({ DENT_FURROW, { h.at[0], h.at[1], h.at[2] }, { slid.x, slid.z }, 9, 17 + 11 * Any(), 1.0f, 1.2f, 240 });
    if (g_set.impact > 0) {
      Burst(DUST, From(h.at) + way * 14 + P3{ 0, 5, 0 }, way + P3{ 0, 0.4f, 0 }, 0.3f, 90, 3, 8, 0.9f, P3{ h.color[0], h.color[1], h.color[2] } * 0.5f, h.at[1],
            h.light);
      Burst(CHIP, From(h.at) + way * 10, way + P3{ 0, 0.9f, 0 }, 0.5f, 150, 4, 1.3f, 1.4f, P3{ 0.16f, 0.13f, 0.09f }, h.at[1], h.light);
    }
  }
}

// whoever has stepped into blood leaves it on the ground for some more steps
void Impact_Step(const Step& s) {
  if (s.soft > 0.1f) {
    const float l = sqrtf(s.way[0] * s.way[0] + s.way[1] * s.way[1]);
    if (l > 0.01f)
      Dents_Add({ DENT_FOOT,
                  { s.at[0], s.at[1], s.at[2] },
                  { s.way[0] / l, s.way[1] / l },
                  s.size * 0.62f,
                  s.size * 1.25f,
                  0.8f + 0.9f * s.soft,
                  1.0f + 1.6f * s.soft,
                  90 });
  }
  if (g_set.marks <= 0) return;
  static std::unordered_map<const void*, float> soles;
  if (soles.size() > 200) soles.clear();
  float fresh = 0;
  if (Marks_Bloody(s.at, &fresh)) {
    float& on = soles[s.who];
    on = std::max(on, fresh);
  }
  const auto it = soles.find(s.who);
  if (it == soles.end()) return;
  if (it->second < 0.12f) {
    soles.erase(it);
    return;
  }
  const P3 n = From(s.n), ahead = UnitP(P3{ s.way[0], 0, s.way[1] } - n * (s.way[0] * n.x + s.way[1] * n.z));
  Mark m{ MARK_FOOT, { s.at[0], s.at[1], s.at[2] }, { n.x, n.y, n.z }, { ahead.x, ahead.y, ahead.z }, s.size * 0.46f, s.size, 6, it->second, 160 };
  Marks_Add(m);
  it->second *= 0.80f;
}

// ---------------------------------------------------------------- pictures
static void Quad4(std::vector<ClutterPoint>& to, P3 at, P3 x, P3 y, float strong, int kind, float own, P3 c, float light, float floor = -1e9f) {
  static const float k[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
  for (auto& e : k) {
    const P3 p = at + x * (e[0] * 2 - 1) + y * (e[1] * 2 - 1);
    to.push_back({ p.x, p.y, p.z, floor > -1e8f ? Pack4(std::clamp((p.y - floor) / 200 + 0.5f, 0.0f, 1.0f), 0, 0.5f, strong) : Pack4(0.5f, 1, 0.5f, strong),
                   Pack4(e[0], e[1], kind / 255.0f, own), Pack4(c.x, c.y, c.z, light) });
  }
}
void Impact_Shapes(const Place& place, std::vector<ClutterPoint>& solid, std::vector<ClutterPoint>& veil) {
  g_rainHere = place.clouds[1] * place.rain[3];
  if (Testing()) {
    static size_t told = 0;
    if (g_bits.size() != told && (told == 0 || g_bits.empty()))
      Log("TEST particles: %d, lights %d, impact %.2f", (int)g_bits.size(), (int)g_flashes.size(), g_set.impact);
    told = g_bits.size();
  }
  const P3 right{ place.world[0][0], place.world[1][0], place.world[2][0] }, up{ place.world[0][1], place.world[1][1], place.world[2][1] };
  const P3 eye{ place.world[0][3], place.world[1][3], place.world[2][3] };
  for (int i = 0; i < 3; i++) g_eyeNow[i] = place.world[i][3];
  for (const Bit& b : g_bits) {
    const float t = b.age / b.life;
    if (b.kind == DUST) {
      const float r = b.size * (0.55f + 1.7f * sqrtf(t));
      Quad4(veil, b.at, right * r, up * r, powf(1 - t, 1.4f) * std::min(b.age * 14, 1.0f) * 0.85f, PUFF, b.own, b.color, b.light, b.floor);
    } else if (b.kind == SPRAY || b.kind == ROPE) {
      const bool rope = b.kind == ROPE;
      const float fast = LongP(b.v),
                  half = rope ? (b.color.x > 0.3f ? 15 + 9 * b.own : 9 + 11 * b.own) * std::min(b.age * 26, 1.0f) + 2
                              : std::clamp(fast * 0.006f, b.size * 1.05f, 2.3f),
                  nearEye = std::clamp((LongP(b.at - eye) - 50) / 100, 0.0f, 1.0f), s = b.size * std::min((b.life - b.age) * (rope ? 16 : 8), 1.0f) * nearEye;
      if (nearEye <= 0) continue;
      // without GD3D11 the light on them is stronger
      const float tone = Post_Is11() ? 1.0f : 0.60f;
      const P3 y = UnitP(b.v), x = UnitP(CrossP(y, fabsf(y.y) > 0.9f ? P3{ 1, 0, 0 } : P3{ 0, 1, 0 })), z = CrossP(x, y);
      P3 ring[3];
      for (int i = 0; i < 3; i++) ring[i] = x * cosf(i * 2.0944f) + z * sinf(i * 2.0944f);
      // a rope tears while it flies: a thick front, then smaller and smaller drops that stay behind and to the side
      static const float kPart[5][3] = {
        { 0.62f, 0.38f, 1.0f }, { 0.12f, 0.26f, 0.72f }, { -0.28f, 0.19f, 0.52f }, { -0.62f, 0.13f, 0.38f }, { -0.92f, 0.07f, 0.28f }
      };
      for (int part = 0; part < (rope ? 5 : 1); part++) {
        const float torn = rope ? std::min(b.age * 9, 1.0f) : 0, drop = rope ? std::clamp((b.age - 0.08f) / 0.05f, 0.0f, 1.0f) : 0,
                    wave = sinf(b.own * 50 + part * 2.1f) * torn * half * 0.16f * 1.8f,
                    long_ = rope ? (half * kPart[part][1] * (1.25f - 0.45f * torn)) * (1 - drop) + s * kPart[part][2] * 1.5f * drop : half,
                    w = rope ? s * kPart[part][2] : s;
        const P3 mid = rope ? b.at + y * (half * kPart[part][0]) + x * wave - P3{ 0, 1, 0 } * (part * part * 0.5f * torn) : b.at,
                 head = mid + y * (rope ? w * 0.8f : long_ * 0.6f), tail = mid - y * long_;
        // round at both ends: a point, two rings and a point
        const P3 r1 = mid + (head - mid) * 0.55f, r2 = mid + (tail - mid) * 0.55f;
        for (int i = 0; i < 3; i++) {
          const P3 a = ring[i], b_ = ring[(i + 1) % 3], c[4] = { r1 + a * (w * 0.88f), r1 + b_ * (w * 0.88f), r2 + a * (w * 0.80f), r2 + b_ * (w * 0.80f) };
          const P3 to[12] = { head, c[0], c[1], c[0], c[2], c[1], c[1], c[2], c[3], tail, c[3], c[2] },
                   dirs[12] = { y, a, b_, a, a, b_, b_, a, b_, y * -1, b_, a };
          for (int k = 0; k < 12; k++)
            solid.push_back({ to[k].x, to[k].y, to[k].z, Pack4(dirs[k].x * 0.5f + 0.5f, dirs[k].y * 0.5f + 0.5f, dirs[k].z * 0.5f + 0.5f, 0),
                              Pack4(0.5f, 0.5f, (int)FUR / 255.0f, 0.2f), Pack4(b.color.x * tone, b.color.y * tone, b.color.z * tone, b.light) });
        }
      }
    } else if (b.kind == CHIP || b.kind == LEAFLET) {
      // it tumbles as long as it flies
      const float a = b.own * 40 + (b.rests ? 0 : b.age * (6 + 14 * b.own)), s = b.size * std::min((b.life - b.age) * 3, 1.0f);
      const P3 x = UnitP(P3{ cosf(a), 0.4f * sinf(a * 1.3f), sinf(a) }),
               y = UnitP(CrossP(x, b.rests ? P3{ sinf(b.own * 9), 0.1f, cosf(b.own * 9) } : P3{ sinf(a * 0.7f), cosf(a * 0.9f), 0.3f })), z = CrossP(x, y);
      if (b.kind == LEAFLET) {
        Quad4(solid, b.at + P3{ 0, 0.4f, 0 }, x * (s * 1.5f), (b.rests ? P3{ -x.z, 0, x.x } : y) * (s * 0.22f), 0, BLADE, b.own, b.color, b.light);
        continue;
      }
      const P3 c[4] = { b.at + x * (s * 1.5f), b.at - x * (s * 0.7f) + y * (s * 0.8f), b.at - x * (s * 0.6f) - y * (s * 0.6f) + z * (s * 0.6f),
                        b.at - x * (s * 0.4f) - y * (s * 0.5f) - z * (s * 0.7f) };
      static const int f[4][3] = { { 0, 1, 2 }, { 0, 2, 3 }, { 0, 3, 1 }, { 1, 3, 2 } };
      for (auto& e : f) {
        P3 n = UnitP(CrossP(c[e[1]] - c[e[0]], c[e[2]] - c[e[0]]));
        if (DotP(n, c[e[0]] - b.at) < 0) n = n * -1;
        for (int k : e)
          solid.push_back({ c[k].x, c[k].y, c[k].z, Pack4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 0),
                            Pack4(k * 0.3f, k * 0.25f, (int)FUR / 255.0f, 0.2f), Pack4(b.color.x, b.color.y, b.color.z, b.light) });
      }
    }
  }
}
// for tests: a point in the picture, through everything
void Impact_Dot(const float at[3], float r, float g, float b) { g_dots.push_back({ { at[0], at[1], at[2] }, 0.9f, {}, 0, { r, g, b, 1 } }); }
const std::vector<GlowBit>& Impact_Glow(bool lights) {
  static std::vector<GlowBit> all;
  all.clear();
  if (!lights) {
    all = g_dots;
    g_dots.clear();
  }
  if (lights) {
    for (const Flash& f : g_flashes) {
      const float k = 1 - f.age / f.life, s = k * k;
      all.push_back({ { f.at.x, f.at.y, f.at.z }, f.radius, {}, 0, { f.color.x * s, f.color.y * s, f.color.z * s, 0 } });
    }
    Fire_Glow(all, true);
    return all;
  }
  for (const Bit& b : g_bits) {
    if (b.kind > GLINT) continue;
    const float t = b.age / b.life;
    P3 c = b.color;
    float s = 1 - t * t;
    // white, yellow, red, gone
    if (b.kind == SPARK) {
      c = P3{ c.x, c.y * (1 - 0.6f * t), c.z * (1 - 0.85f * t) };
      s *= 2.4f - 1.2f * t;
    }
    if (b.kind == EMBER) {
      c = P3{ c.x, c.y * (1 - 0.55f * t), c.z * (1 - 0.8f * t) };
      s *= (0.75f + 0.45f * sinf(b.age * 21 + b.own * 60)) * 1.5f;
    }
    if (b.kind == GLINT) s *= powf(0.5f + 0.5f * sinf(b.age * (9 + 14 * b.own) + b.own * 50), 3) * 1.8f;
    P3 a = b.kind == SPARK ? b.v * 0.0125f : P3{};
    if (const float l = LongP(a); l > 6) a = a * (6 / l);
    all.push_back({ { b.at.x, b.at.y, b.at.z }, b.size, { a.x, a.y, a.z }, 0, { c.x * s, c.y * s, c.z * s, 0 } });
  }
  const double now = Marks_Time();
  // steel in the light, for two or three pictures
  g_glints.erase(std::remove_if(g_glints.begin(), g_glints.end(), [&](const Glint& g) { return now - g.since > 0.055; }), g_glints.end());
  for (const Glint& g : g_glints) {
    const float s = 1 - 0.6f * (float)(now - g.since) / 0.055f;
    all.push_back({ { g.at.x, g.at.y, g.at.z }, g.size * 0.32f, {}, 0, { 0.9f * s, 0.60f * s, 0.30f * s, 0 } });
    all.push_back(
        { { g.at.x, g.at.y, g.at.z }, 0.8f, { g.way.x * g.size * 2, g.way.y * g.size * 2, g.way.z * g.size * 2 }, 0, { 1.2f * s, 0.85f * s, 0.45f * s, 0 } });
  }
  g_arcs.erase(std::remove_if(g_arcs.begin(), g_arcs.end(), [&](const Arcs& a) { return now - a.since > 0.26; }), g_arcs.end());
  for (const Arcs& a : g_arcs) {
    // a new way sixteen times a second
    const float age = (float)(now - a.since), left = 1 - age / 0.26f;
    unsigned dice = (unsigned)(a.since * 1000) * 31 + (unsigned)(age * 16) * 7919 + 1;
    auto roll = [&] {
      dice = dice * 1664525u + 1013904223u;
      return (dice >> 8) / 16777216.0f;
    };
    const P3 x = UnitP(CrossP(a.n, { 0.1f, 0, 1 })), y = CrossP(a.n, x);
    // the channel from above, for a few pictures
    if (age < 0.12f) {
      const float s = 1.6f * (1 - age / 0.12f) * (0.6f + 0.6f * roll());
      P3 from = a.at;
      const float lean = a.turn, high = 420;
      for (int i = 1; i <= 12; i++) {
        const float h01 = i / 12.0f, off = 26 * sqrtf(h01);
        const P3 to = a.at + P3{ cosf(lean) * high * h01 * 0.35f + (roll() - 0.5f) * off, high * h01, sinf(lean) * high * h01 * 0.35f + (roll() - 0.5f) * off },
                 m = (from + to) * 0.5f, h = (to - from) * 0.5f;
        const float k = s * (1 - 0.75f * h01);
        all.push_back({ { m.x, m.y, m.z }, 1.6f, { h.x, h.y, h.z }, 0, { 0.9f * k, 1.0f * k, 1.3f * k, 0.7f } });
        all.push_back({ { m.x, m.y, m.z }, 9.0f, { h.x, h.y, h.z }, 0, { 0.08f * k, 0.12f * k, 0.28f * k, 0 } });
        if (i % 4 == 2) {
          // a side arm that ends in the air
          P3 at = to;
          const float w = roll() * 6.283f;
          for (int j = 1; j <= 4; j++) {
            const P3 next = at + P3{ cosf(w) * 15 + (roll() - 0.5f) * 12, -9 - 9 * roll(), sinf(w) * 15 + (roll() - 0.5f) * 12 }, m2 = (at + next) * 0.5f,
                     h2 = (next - at) * 0.5f;
            const float q = k * 0.5f * (1 - j / 5.0f);
            all.push_back({ { m2.x, m2.y, m2.z }, 0.8f, { h2.x, h2.y, h2.z }, 0, { 0.9f * q, 1.0f * q, 1.3f * q, 0 } });
            at = next;
          }
        }
        from = to;
      }
    }
    // the ground below its arms, asked once for each 25 cm
    static std::map<std::pair<int, int>, float> floors;
    static double floorsOf = -1;
    if (floorsOf != a.since) {
      floorsOf = a.since;
      floors.clear();
    }
    auto above = [&](P3 p, float high) {
      const std::pair<int, int> cell{ (int)floorf(p.x / 25), (int)floorf(p.z / 25) };
      auto it = floors.find(cell);
      if (it == floors.end())
        it = floors.emplace(cell, floors.size() < 160 ? FloorBelow({ (cell.first + 0.5f) * 25, a.at.y + 70, (cell.second + 0.5f) * 25 }) : a.at.y).first;
      if (fabsf(a.n.y) > 0.6f && fabsf(it->second - a.at.y) < 90) p.y = std::max(p.y, it->second + high);
      return p;
    };
    // Where it hits it breaks up like a root: each arm splits, and each of those again, always thinner and darker
    if (age < 0.12f) {
      std::function<void(P3, float, float, float, int)> grow = [&](P3 from, float turn, float left_, float bright, int depth) {
        const int steps = depth ? 4 : 10;
        for (int i = 1; i <= steps; i++) {
          turn += (roll() - 0.5f) * (depth ? 1.0f : 1.7f);
          const float r = left_ / steps;
          const P3 to = above(from + x * (cosf(turn) * r) + y * (sinf(turn) * r) + a.n * ((roll() - 0.42f) * r * 0.5f), 7), m = (from + to) * 0.5f,
                   h = (to - from) * 0.5f;
          const float s = bright * (1 - 0.6f * i / steps);
          all.push_back({ { m.x, m.y, m.z }, std::max(1.5f - 0.4f * depth, 0.5f), { h.x, h.y, h.z }, 0, { 0.9f * s, 1.0f * s, 1.3f * s, 0.55f } });
          if (depth < 2) all.push_back({ { m.x, m.y, m.z }, 7.0f - 2.5f * depth, { h.x, h.y, h.z }, 0, { 0.07f * s, 0.11f * s, 0.26f * s, 0 } });
          from = to;
          if (depth < 3 && i < steps && roll() < (depth ? 0.55f : 0.40f))
            grow(from, turn + (roll() < 0.5f ? -1 : 1) * (0.5f + 0.6f * roll()), left_ * (1 - (float)i / steps) * 0.75f, s * 0.62f, depth + 1);
        }
      };
      const float s = 1.9f * (1 - 0.5f * age / 0.12f);
      for (int i = 0; i < 4; i++) grow(a.at + a.n * 11, a.turn + i * 1.5708f + roll() * 0.8f, a.reach * (1.2f + 0.8f * roll()), s, 0);
      all.push_back({ { a.at.x, a.at.y, a.at.z }, 26, {}, 0, { 0.7f * s, 0.85f * s, 1.3f * s, 0 } });
    } else
      for (int arm = 0; arm < 7; arm++) {
        float turn = a.turn + arm * 0.8976f + roll() * 0.7f, far_ = a.reach * (0.45f + 0.55f * roll()) * std::min(age * 14 + 0.35f, 1.0f);
        P3 from = a.at + a.n * 6;
        const float bright = (0.9f + 1.2f * roll()) * left;
        for (int i = 1; i <= 7; i++) {
          const float r = far_ * i / 7;
          turn += (roll() - 0.5f) * 0.75f;
          const P3 to = a.at + x * (cosf(turn) * r) + y * (sinf(turn) * r) + a.n * (4 + 30 * roll() * (1 - i / 8.0f)), m = (from + to) * 0.5f,
                   h = (to - from) * 0.5f;
          const float s = bright * (1.15f - i * 0.12f);
          all.push_back({ { m.x, m.y, m.z }, 1.0f, { h.x, h.y, h.z }, 0, { 0.85f * s, 0.95f * s, 1.25f * s, 0 } });
          all.push_back({ { m.x, m.y, m.z }, 5.0f, { h.x, h.y, h.z }, 0, { 0.06f * s, 0.09f * s, 0.20f * s, 0 } });
          from = to;
        }
      }
  }
  Fire_Glow(all, false);
  return all;
}

// ---------------------------------------------------------------- the engine says when a spell hits something
static int KindOfSpell(const char* name) {
  std::string text = name ? name : "";
  for (char& c : text) c = (char)toupper(c);
  auto has = [&](std::initializer_list<const char*> parts) {
    for (const char* p : parts)
      if (text.find(p) != std::string::npos) return true;
    return false;
  };
  if (has({ "ICE", "FROST", "FREEZ", "WATER", "GEYSER", "COLD" })) return HIT_FROST;
  if (has({ "LIGHTN", "THUNDER", "CHAIN", "ZAP" })) return HIT_SHOCK;
  if (has({ "FIRE", "PYRO", "FLAME", "METEOR" })) return HIT_BURN;
  if (has({ "WIND", "FIST", "STORM", "WHIRL", "GRAV" })) return HIT_FORCE;
  if (has({ "DEATH", "BELIAR", "DESTROY", "HOLY", "PAL_", "CONCUSSION", "UNDEAD", "SKULL", "ENERGY", "BLOOD", "BREATH" })) return HIT_ARCANE;
  return -1;
}
void __fastcall SpellMeets_h(oCVisualFX*, void*, const zCCollisionReport&);
static auto Hook_SpellMeets = Union::CreateHook((void*)At(0x0048C6F0, 0x00494E80), &SpellMeets_h, Union::HookType::Hook_Detours);
void __fastcall SpellMeets_h(oCVisualFX* fx, void* edx, const zCCollisionReport& r) {
  if ((g_set.marks > 0 || g_set.impact > 0) && fx && ogame && fx->homeWorld == ogame->GetGameWorld()) {
    const int kind = KindOfSpell(fx->fxName.ToChar());
    const zVEC3 v = fx->GetAtVectorWorld();
    const float at[3] = { r.m_oContactPoint[0], r.m_oContactPoint[1], r.m_oContactPoint[2] }, way[3] = { v[0], v[1], v[2] };
    if (Testing()) Log("TEST spell %s meets something at %.0f %.0f %.0f: %d", fx->fxName.ToChar(), at[0], at[1], at[2], kind);
    if (kind >= 0) Impact_Spell(at, way, kind, 1);
  }
  Hook_SpellMeets(fx, edx, r);
}

}  // namespace ENGINE
