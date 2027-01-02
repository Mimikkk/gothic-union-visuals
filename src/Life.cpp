// Small animals. What lives somewhere depends on what the ground around the camera is made of, on the hour and on the rain: some rays in each
// picture find that out. Every animal has a place of its own in the world, sees people and flees from them, from blows and from spells.
// Nothing of it exists for the game, and nothing of it is ever in a save.
//
// Moths do not fly to a lamp, they keep their backs to it (Fabian and others, 2024): that alone makes them circle, climb, stall and fall.
// Butterflies need warmth and light, and each kind has its own country: some want open grass, others the edge of a forest

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
#include "Shapes.h"
#include "Scene.h"
#include "Visuals.h"
#include "Marks.h"
#include "Life.h"

namespace ENGINE {

enum {
  BUTTERFLY_,
  MOTH,
  BEE,
  MIDGES,
  STRIDER,
  FROG,
  FISH_,
  HOPPER,
  CRAB,
  LIZARD,
  MOUSE,
  RAT,
  HARE,
  SQUIRREL,
  BEETLE,
  SPIDER,
  SONGBIRD,
  GULL,
  RAVEN,
  PIGEON,
  BAT,
  KINDS
};
static const char* const kBeasts[KINDS] = { "butterfly",   "moth",   "bee",      "midges", "water strider", "frog",   "fish",
                                            "grasshopper", "crab",   "lizard",   "mouse",  "rat",           "hare",   "squirrel",
                                            "beetle",      "spider", "songbird", "gull",   "raven",         "pigeon", "bat" };
// half of its length in cm, how fast it walks and flees, how near people may come, how long it rests at most
struct Habit {
  float size, walk, run, shy, rest;
};
static const Habit kHabits[KINDS] = { { 6.8f, 130, 260, 110, 4 }, { 3.0f, 150, 200, 0, 0 },   { 2.4f, 160, 320, 80, 2.5f }, { 1, 0, 0, 0, 0 },
                                      { 1.4f, 0, 140, 130, 2 },   { 7.0f, 30, 200, 170, 14 }, { 11, 0, 0, 0, 0 },           { 2.7f, 0, 220, 110, 4 },
                                      { 8.5f, 38, 170, 220, 6 },  { 11, 45, 330, 200, 12 },   { 6.0f, 60, 260, 220, 4 },    { 12, 70, 330, 280, 5 },
                                      { 25, 110, 760, 480, 9 },   { 13, 120, 420, 330, 5 },   { 2.4f, 9, 20, 0, 5 },        { 2.6f, 14, 110, 130, 9 },
                                      { 9.0f, 0, 620, 280, 0 },   { 19, 0, 700, 400, 0 },     { 21, 0, 720, 620, 0 },       { 13, 0, 700, 240, 0 },
                                      { 6.2f, 480, 480, 0, 0 } };

enum { REST, GO, FLEE, FLY, LANDING, CIRCLE, LEAP, CLIMB, PAIR };
struct Beast {
  int kind, look, state, group;
  P3 at, v, up, goal, home;
  float turn, want, phase, size, own, light, ground, shown;
  // seconds: how long this state goes on, until the next look at the ground
  float until, look_, age;
  // birds: how far the wings are open, how low the head is
  float wings, peck;
  bool leaves, tame;
  // birds that were frightened: so many seconds until they come down again somewhere else, 0 = they do not
  float back;
};
static std::vector<Beast> g_beasts;
static float LifeChance() {
  static unsigned n = GetTickCount() * 7 | 1;
  n = n * 1664525u + 1013904223u;
  return (n >> 8) / 16777216.0f;
}
static float R(float a, float b) { return a + (b - a) * LifeChance(); }
static bool LifeTest() {
  static const bool t = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
  return t;
}

// ---------------------------------------------------------------- the land around
struct Ground {
  P3 at, n;
  int land;
  float light, level;
  P3 toWater;
  bool grassy, inside;
  double time;
  bool sky;
};
static std::vector<Ground> g_land, g_edges;
static size_t g_landNext = 0;
static float g_share[LAND_WATER + 1] = {};
static unsigned g_lifeWorld = 0;
static bool Down(P3 from, float deep, SceneHit& h, bool water = true, bool things = false) {
  const float way[3] = { 0, -deep, 0 };
  return Scene_Trace(&from.x, way, h, water, things);
}
static bool Blocked(P3 from, P3 to) {
  const P3 way = to - from;
  SceneHit h;
  return Scene_Trace(&from.x, &way.x, h);
}
// no roof and no rock above it
static bool UnderSky(P3 at) { return !Blocked(at + P3{ 0, 25, 0 }, at + P3{ 0, 4000, 0 }); }
static P3 g_eye, g_ahead;
// how fast the player goes on, and where he will be when an animal has come to its place
static P3 g_going, g_soon;
static void LookAround(P3 eye, float open) {
  const double now = Marks_Time();
  static double last = 0;
  if (now - last < 0.022) return;
  last = now;
  // every second look goes to where the player looks, and nearer: that is where life is seen
  static bool front = false;
  front = !front;
  const float a = front ? atan2f(g_ahead.z, g_ahead.x) + R(-0.75f, 0.75f) : R(0, 6.2832f),
              r = front ? 280 + 2000 * LifeChance() : 350 + 2300 * sqrtf(LifeChance());
  const P3 from{ eye.x + cosf(a) * r, eye.y + (open > 0.5f ? 1500.0f : 90.0f), eye.z + sinf(a) * r };
  SceneHit h;
  if (!Down(from, open > 0.5f ? 4200.0f : 900.0f, h) || h.land == LAND_NONE || h.n[1] < 0.5f) return;
  Ground g{ { h.at[0], h.at[1], h.at[2] },
            { h.n[0], h.n[1], h.n[2] },
            h.land,
            h.light,
            -1e6f,
            {},
            h.grassy,
            h.inside,
            now,
            !h.inside && UnderSky({ h.at[0], h.at[1], h.at[2] }) };
  if (h.land == LAND_WATER) {
    g.level = h.at[1];
    // from the water towards some side: is there a shore?
    const float b = R(0, 6.2832f);
    const P3 way{ cosf(b), 0, sinf(b) };
    for (int i = 1; i <= 5; i++) {
      SceneHit s;
      if (!Down(g.at + way * (i * 130.0f) + P3{ 0, 120, 0 }, 260, s)) break;
      if (s.land == LAND_WATER) continue;
      if (s.at[1] > g.level + 45 || s.n[1] < 0.7f || s.inside) break;
      if (g_edges.size() > 40) g_edges.erase(g_edges.begin());
      g_edges.push_back({ { s.at[0], s.at[1], s.at[2] },
                          { s.n[0], s.n[1], s.n[2] },
                          s.land,
                          s.light,
                          g.level,
                          way * -1,
                          s.grassy,
                          false,
                          now,
                          UnderSky({ s.at[0], s.at[1], s.at[2] }) });
      break;
    }
  }
  if (g_land.size() < 140) g_land.push_back(g);
  else {
    g_land[g_landNext] = g;
    g_landNext = (g_landNext + 1) % g_land.size();
  }
  for (float& s : g_share) s = 0;
  int count = 0;
  for (const Ground& k : g_land)
    if (now - k.time < 9) {
      g_share[k.land] += 1;
      count++;
    }
  if (count)
    for (float& s : g_share) s /= count;
}

// ---------------------------------------------------------------- people, and what else frightens
struct Fright {
  P3 at;
  float range;
  double time;
};
static std::vector<Fright> g_frights;
void Life_Scare(const float at[3], float range) {
  if (g_frights.size() > 20) g_frights.erase(g_frights.begin());
  g_frights.push_back({ { at[0], at[1], at[2] }, range, Marks_Time() });
}
static float g_people[8][4], g_hurry[8];
static int g_peopleCount = 0;
// how near is the worst of them, 1 = as near as it bears, more = nearer. away: the direction from it
static float Danger(const Beast& b, float shy, P3& away) {
  float worst = 0;
  away = { 0, 0, 1 };
  if (b.tame) return 0;
  for (int i = 0; i < g_peopleCount; i++) {
    const P3 d{ b.at.x - g_people[i][0], 0, b.at.z - g_people[i][2] };
    if (fabsf(b.at.y - g_people[i][1]) > 500) continue;
    // who stands still or sneaks may come closer
    const float l = std::max(LongP(d) - g_people[i][3] * 0.5f, 1.0f), near_ = shy * (0.50f + 0.75f * g_hurry[i]) / l;
    if (near_ > worst) {
      worst = near_;
      away = UnitP(d + P3{ 0.01f, 0, 0 });
    }
  }
  const double now = Marks_Time();
  if (shy > 0)
    for (const Fright& f : g_frights)
      if (now - f.time < 0.4) {
        const P3 d = b.at - f.at;
        const float l = std::max(LongP(d), 1.0f), near_ = f.range / l;
        if (near_ > 1 && near_ > worst) {
          worst = near_;
          away = UnitP(P3{ d.x + 0.01f, 0, d.z });
        }
      }
  return worst;
}

// ---------------------------------------------------------------- who is born where
static float g_hour = 12, g_rainNow_ = 0, g_open = 1, g_nightNow = 0;
static bool InView(P3 at) {
  const P3 d = at - g_eye;
  return DotP(UnitP(d), g_ahead) > 0.55f;
}
static float g_wanted_[KINDS] = {};
// the trees around, for squirrels
static std::vector<Trunk> g_trees;
static void LookForTrees() {
  static double last = 0;
  const double now = Marks_Time();
  if (now - last < 1.5 && now >= last) return;
  last = now;
  g_trees.clear();
  const int cx = (int)floorf(g_eye.x / kCell), cz = (int)floorf(g_eye.z / kCell);
  for (int x = cx - 1; x <= cx + 1; x++)
    for (int z = cz - 1; z <= cz + 1; z++)
      for (const Trunk& t : Scene_Trunks(x, z))
        if (hypotf(t.x - g_eye.x, t.z - g_eye.z) < 1700 && fabsf(t.y - g_eye.y) < 700) g_trees.push_back(t);
}
static void Want() {
  const float day = std::clamp((g_hour - 6.0f) / 1.5f, 0.0f, 1.0f) * std::clamp((20.5f - g_hour) / 1.5f, 0.0f, 1.0f),
              warm = std::clamp((g_hour - 8.0f) / 1.5f, 0.0f, 1.0f) * std::clamp((19.0f - g_hour) / 1.5f, 0.0f, 1.0f);
  const float dusk = std::max(1 - fabsf(g_hour - 20.6f) / 1.8f, 0.0f), night = g_hour > 20.5f || g_hour < 4.8f ? 1.0f : 0.0f,
              dry = 1 - std::min(g_rainNow_ * 3, 1.0f);
  const float* const s = g_share;
  const float grass = s[LAND_MEADOW], wood = s[LAND_FOREST], sand = s[LAND_SAND], water = s[LAND_WATER], bog = s[LAND_SWAMP],
              town = s[LAND_HOUSE] + s[LAND_WOOD] * 0.5f, stone = s[LAND_ROCK] + s[LAND_EARTH] * 0.5f, snow = s[LAND_SNOW], out = g_open;
  auto up = [](float v, float most) { return std::min(v, most); };
  float* const w = g_wanted_;
  const bool shore = sand > 0.12f && water > 0.05f;
  w[BUTTERFLY_] = out * warm * dry * (1 - std::min(snow * 4, 1.0f)) * up(grass * 5 + wood * 4 + bog * 2, 3.2f);
  w[BEE] = out * warm * dry * up(grass * 4 + wood, 2);
  w[MIDGES] = out * std::max(dusk, warm * 0.4f) * dry * up((water + bog * 2) * 8, 3);
  w[STRIDER] = out * day * dry * (g_edges.empty() ? 0 : up(water * 14, 6)) * (shore ? 0 : 1);
  w[FROG] = out * (g_edges.empty() || shore || snow > 0.2f ? 0 : up(water * 12 + bog * 14, 6)) * (day > 0.3f || g_rainNow_ > 0 ? 1.0f : 0.7f);
  w[CRAB] = out * (shore ? up(sand * 14, 7) : 0);
  w[LIZARD] = out * warm * dry * up((sand * (shore ? 1.0f : 8.0f) + stone * 4), 3) * (1 - std::min(snow * 4, 1.0f));
  w[MOUSE] = out * up(grass * 1.6f + wood * 2.5f, 2);
  w[RAT] = (night > 0 || out < 0.5f ? 1.0f : 0.0f) * up(town * 4, 3) * dry;
  w[HARE] = out * dry * (grass > 0.22f && town < 0.20f ? std::max(day, 0.4f) : 0);
  w[SQUIRREL] = out * day * dry * (town < 0.35f ? up(g_trees.size() * 0.35f, 2) : 0);
  w[BEETLE] = out * up(wood * 5 + sand * (shore ? 0.0f : 6.0f), 4);
  w[SPIDER] = out < 0.3f ? up(s[LAND_ROCK] * 5, 4) : 0;
  w[SONGBIRD] = out * day * dry * up(grass * 9 + wood * 8 + s[LAND_EARTH] * 7 + town * 5 + snow * 5, 8) * (shore ? 0.2f : 1);
  w[GULL] = out * day * (shore ? up(sand * 16, 6) : water > 0.35f ? 2.0f : 0);
  w[PIGEON] = out * day * dry * (town > 0.25f ? up(town * 12, 6) : 0);
  w[BAT] = dry * (std::max(dusk, night * 0.6f) * out * up(wood * 5 + stone * 4 + town * 3, 3) + (out < 0.3f && s[LAND_ROCK] > 0.3f ? 3 : 0));
  static const float kMore[KINDS] = { 1, 1, 1, 1.5f, 1.4f, 1.5f, 1, 1, 1.4f, 1.8f, 2, 1.6f, 2, 2, 1.5f, 1.5f, 1.5f, 1.3f, 1, 1.5f, 1.6f };
  for (int k = 0; k < KINDS; k++) g_wanted_[k] *= kMore[k] * std::min(g_set.life, 2.0f);
}
// so many kinds have their turn at once: whoever walks must not leave the animals behind before they are there
static const int kTries = 8;
static Beast& Born(int kind, P3 at, const Ground* on) {
  Beast b{};
  b.kind = kind;
  b.at = b.home = b.goal = at;
  b.up = on ? on->n : P3{ 0, 1, 0 };
  b.turn = b.want = R(0, 6.2832f);
  b.own = LifeChance();
  b.size = kHabits[kind].size * R(0.82f, 1.18f);
  b.light = on ? on->light : 1;
  b.ground = on ? on->at.y : at.y;
  b.until = R(0.5f, 3);
  b.look = (int)(LifeChance() * 997);
  g_beasts.push_back(b);
  return g_beasts.back();
}
// bare: rather not in grass that is higher than the animal. Most of them are put where the player looks, the first tries ask for that
static bool SoonInView(P3 at) { return DotP(UnitP(at - g_soon), g_ahead) > 0.62f; }
// sky: only in the open, not under a roof
static const Ground* Pick(const std::vector<Ground>& from, unsigned lands, float nearest, float farthest, bool bare = false, bool sky = false) {
  const bool seen = LifeChance() < 0.8f;
  int looks = 0;
  for (int i = 0; i < 70 && !from.empty(); i++) {
    const Ground& g = from[(size_t)(LifeChance() * 0.9999f * from.size())];
    if (!(lands & 1u << g.land) || g.inside && !(lands & 1u << LAND_HOUSE) || sky && !g.sky) continue;
    const float d = LongP(g.at - g_soon);
    if (d < nearest || d > farthest || (d < nearest * 1.25f && InView(g.at))) continue;
    // if there is no bare place in sight: rather in sight than bare
    if ((i < 50 && seen && !SoonInView(g.at)) || (i < 28 && bare && g.grassy)) continue;
    // not behind a wall or a tree
    if (seen && i < 50 && looks < 4) {
      looks++;
      const P3 way = g.at + P3{ 0, 18, 0 } - g_eye;
      SceneHit h;
      if (Scene_Trace(&g_eye.x, &way.x, h, false, true)) continue;
    }
    return &g;
  }
  return nullptr;
}
// a place for one bird of a flock: beside the others, and rather not in high grass
static bool Perch(P3 mid, float wide, SceneHit& h) {
  for (int i = 0; i < 4; i++)
    if (Down(mid + P3{ R(-wide, wide), 200, R(-wide, wide) }, 500, h) && h.land != LAND_WATER && h.n[1] > 0.6f && (i == 3 || !h.grassy) && !h.inside &&
        UnderSky({ h.at[0], h.at[1], h.at[2] }))
      return true;
  return false;
}
static void SpawnOne(const Lamps& lamps, const Place& place) {
  float have[KINDS] = {};
  for (const Beast& b : g_beasts)
    if (!b.leaves) have[b.kind] += 1;
  static int turn = 0, groups = 1;
  const int kind = turn = (turn + 1) % KINDS;
  constexpr unsigned kGreen = 1u << LAND_MEADOW | 1u << LAND_FOREST | 1u << LAND_SWAMP, kSoil = kGreen | 1u << LAND_EARTH | 1u << LAND_SAND | 1u << LAND_SNOW;
  if (kind == MOTH) {
    // up to seven around each of the nearest flames, at night
    if (!(g_hour > 20.3f || g_hour < 5) || g_rainNow_ > 0.3f) return;
    for (int i = 0; i < (int)lamps.light[2]; i++) {
      if (lamps.source[i][3] <= 0 || lamps.source[i][3] > 700) continue;
      const float* const p = lamps.source[i];
      P3 at;
      for (int j = 0; j < 3; j++) (&at.x)[j] = place.world[j][0] * p[0] + place.world[j][1] * p[1] + place.world[j][2] * p[2] + place.world[j][3];
      if (LongP(at - g_eye) > 1500) continue;
      int here = 0;
      for (const Beast& b : g_beasts)
        if (b.kind == MOTH && LongP(b.home - at) < 60) here++;
      if (here >= (int)(6 * std::min(g_set.life, 2.0f)) || have[MOTH] > 26) continue;
      Beast& b = Born(MOTH, at + P3{ R(-90, 90), R(-20, 70), R(-90, 90) }, nullptr);
      b.home = at;
      b.v = P3{ R(-1, 1), R(-0.3f, 0.3f), R(-1, 1) } * 120.0f;
      b.up = { 0, 1, 0 };
      return;
    }
    return;
  }
  if (kind == RAVEN) {
    // they come to what lies dead, and only if it is quiet there
    if (g_open < 0.5f || g_rainNow_ > 0.3f || g_hour < 6 || g_hour > 20 || have[RAVEN] >= 3) return;
    // two of them are always somewhere above the land, but not above the sea
    if (have[RAVEN] < 2 && g_share[LAND_WATER] < 0.5f && LifeChance() < 0.02f * std::min(g_set.life, 2.0f)) {
      const float a = atan2f(g_ahead.z, g_ahead.x) + R(-0.8f, 0.8f), t = R(0, 6.28f), far_ = R(2000, 2700);
      const P3 mid{ g_eye.x + cosf(a) * far_, g_eye.y - 380, g_eye.z + sinf(a) * far_ };
      const int group = groups++;
      for (int i = 0; i < 2; i++) {
        Beast& b = Born(RAVEN, mid + P3{ cosf(t) * 2600, 1100, sinf(t) * 2600 }, nullptr);
        b.home = mid + P3{ R(-200, 200), R(-100, 100), R(-200, 200) };
        b.state = CIRCLE;
        b.until = 1e6f;
        b.phase = t + i * 0.5f;
        b.wings = 1;
        b.group = group;
      }
      return;
    }
    float dead[4][4];
    const int count = Scene_Dead(&g_eye.x, dead, 4);
    for (int i = 0; i < count; i++) {
      const P3 at{ dead[i][0], dead[i][1], dead[i][2] };
      if (LifeChance() > 0.05f / kTries || !UnderSky(at)) continue;
      const float a = R(0, 6.28f);
      Beast& b = Born(RAVEN, at + P3{ cosf(a) * 2600, 1300, sinf(a) * 2600 }, nullptr);
      b.home = at;
      b.state = CIRCLE;
      b.until = R(9, 22);
      b.phase = a;
      b.wings = 1;
      b.group = groups++;
    }
    return;
  }
  if (kind == FISH_) {
    if (g_open < 0.5f || LifeChance() > 0.10f / kTries * std::min(g_set.life, 2.0f)) return;
    const Ground* g = Pick(g_land, 1u << LAND_WATER, 500, 2200);
    SceneHit h;
    if (!g || !Down(g->at, 900, h, false) || g->level - h.at[1] < 90) return;
    Beast& b = Born(FISH_, g->at, g);
    b.state = LEAP;
    b.v = P3{ sinf(b.turn) * 130, R(300, 420), cosf(b.turn) * 130 };
    b.ground = g->level;
    Waves_Splash(b.at.x, b.at.z, b.ground, 0.7f);
    return;
  }
  if (kind == HOPPER || have[kind] >= g_wanted_[kind]) return;
  switch (kind) {
    case BUTTERFLY_:
    case BEE: {
      const Ground* g = Pick(g_land, kGreen, 260, 1300, false, true);
      if (!g) return;
      Beast& b = Born(kind, g->at + P3{ 0, R(50, 130), 0 }, g);
      // 0 cabbage white, 1 brimstone, 2 peacock, 3 common blue, 4 swallowtail, 5 marbled white, 6 speckled wood
      static const int kMeadow[] = { 0, 0, 1, 2, 3, 4, 4, 5 }, kForest[] = { 6, 1, 1, 1, 2, 2, 0, 0 };
      b.look = (g->land == LAND_FOREST ? kForest : kMeadow)[(int)(LifeChance() * 7.99f)];
      b.until = 0;
      return;
    }
    case MIDGES: {
      const Ground* g = Pick(g_edges.empty() ? g_land : g_edges, ~0u, 300, 1900, false, true);
      if (g) {
        Beast& b = Born(kind, g->at + P3{ 0, R(110, 210), 0 }, g);
        b.until = R(20, 50);
      }
      return;
    }
    case STRIDER: {
      const Ground* e = Pick(g_edges, ~0u, 200, 1500);
      if (!e) return;
      const P3 at{ e->at.x + e->toWater.x * R(60, 190), e->level + 0.6f, e->at.z + e->toWater.z * R(60, 190) };
      SceneHit h;
      if (Down(at + P3{ 0, 40, 0 }, 80, h) && h.land == LAND_WATER) {
        Beast& b = Born(kind, at, e);
        b.up = { 0, 1, 0 };
        b.ground = e->level;
      }
      return;
    }
    case FROG: {
      const Ground* e = Pick(g_edges, ~(1u << LAND_SNOW), 330, 1100, true);
      if (!e) return;
      Beast& b = Born(kind, e->at, e);
      b.goal = e->toWater;
      b.home.y = e->level;
      b.want = b.turn = atan2f(e->toWater.x, e->toWater.z) + R(-0.9f, 0.9f);
      b.until = R(4, 16);
      return;
    }
    case CRAB: {
      const Ground* g = Pick(LifeChance() < 0.6f && !g_edges.empty() ? g_edges : g_land, 1u << LAND_SAND, 380, 1500);
      if (g && g->at.y < Scene_Sea() + 260) Born(kind, g->at, g);
      return;
    }
    case LIZARD: {
      const Ground* g = Pick(g_land, 1u << LAND_SAND | 1u << LAND_ROCK | 1u << LAND_EARTH, 320, 900, true);
      if (g && g->n.y > 0.75f) Born(kind, g->at, g);
      return;
    }
    case MOUSE: {
      const Ground* g = Pick(g_land, kGreen | 1u << LAND_EARTH, 340, 1000, true);
      if (g && g->n.y > 0.8f) Born(kind, g->at, g);
      return;
    }
    case RAT: {
      const Ground* g = Pick(g_land, 1u << LAND_HOUSE | 1u << LAND_WOOD | 1u << LAND_EARTH, 450, 1500);
      if (g && g->n.y > 0.85f && fabsf(g->at.y - g_eye.y) < 500) Born(kind, g->at, g);
      return;
    }
    case HARE: {
      const Ground* g = Pick(g_land, 1u << LAND_MEADOW | 1u << LAND_EARTH, 700, 1500, true);
      if (g && g->n.y > 0.85f) Born(kind, g->at, g);
      return;
    }
    case SQUIRREL: {
      // at the foot of a tree that the player can see
      for (int i = 0; i < 6 && !g_trees.empty(); i++) {
        const Trunk& t = g_trees[(size_t)(LifeChance() * 0.9999f * g_trees.size())];
        const P3 d{ t.x - g_eye.x, 0, t.z - g_eye.z };
        const float l = LongP(d), a = atan2f(-d.z, -d.x) + R(-1.1f, 1.1f);
        if (l < 520 || l > 1500 || (i < 4 && !InView(P3{ t.x, g_eye.y, t.z }))) continue;
        SceneHit h;
        const P3 on{ t.x + cosf(a) * (t.wide + 60), t.y + 150, t.z + sinf(a) * (t.wide + 60) };
        if (!Down(on, 500, h) || h.land == LAND_WATER || h.n[1] < 0.7f || h.inside) continue;
        const Ground g{ { h.at[0], h.at[1], h.at[2] }, { h.n[0], h.n[1], h.n[2] }, h.land, h.light };
        Beast& b = Born(kind, g.at, &g);
        // every third one is on its way up
        if (LifeChance() < 0.34f) {
          b.state = CLIMB;
          b.goal = { t.x, 0, t.z };
          b.until = 6;
        }
        return;
      }
      return;
    }

    case BEETLE: {
      const Ground* g = Pick(g_land, 1u << LAND_FOREST | 1u << LAND_SAND, 200, 700, true);
      if (g) Born(kind, g->at, g);
      return;
    }
    case SPIDER: {
      const Ground* g = Pick(g_land, 1u << LAND_ROCK | 1u << LAND_EARTH, 260, 1300);
      if (g) Born(kind, g->at, g);
      return;
    }
    case SONGBIRD:
    case GULL:
    case PIGEON: {
      g_soon = g_eye + g_going * 3.5f;
      const Ground* g = Pick(g_land,
                             kind == GULL     ? 1u << LAND_SAND
                             : kind == PIGEON ? 1u << LAND_HOUSE | 1u << LAND_EARTH | 1u << LAND_WOOD
                                              : kSoil | 1u << LAND_HOUSE,
                             kind == GULL ? 700.0f : 420.0f, kind == GULL ? 2000.0f : 1200.0f, true, true);
      const bool high = kind == GULL && (!g || LifeChance() < 0.35f);
      if ((!g && !high) || (g && !high && g->n.y < 0.8f)) return;
      // a small flock comes from somewhere and lands
      const int count = high ? 1 : kind == SONGBIRD ? 2 + (int)(LifeChance() * 4) : 1 + (int)(LifeChance() * 4), group = groups++;
      // from the front or from a side, where one sees them come
      float a = 0;
      bool way = false;
      for (int i = 0; i < 6 && !way; i++) {
        a = atan2f(g_ahead.z, g_ahead.x) + R(-1.5f, 1.5f);
        way = high || !Blocked(g->at + P3{ 0, 25, 0 }, g->at + P3{ cosf(a) * 2500, 950, sinf(a) * 2500 });
      }
      // every way down goes through a wall or a roof
      if (!way) return;
      // sparrow, robin, tit, snow bunting
      const int look = g && g->land == LAND_SNOW ? 6 : g && g->land == LAND_FOREST ? 1 + (int)(LifeChance() * 1.99f) : LifeChance() < 0.75f ? 0 : 2;
      for (int i = 0; i < (look == 1 ? 1 : count); i++) {
        SceneHit h;
        if (!high && !Perch(g->at, 110, h)) continue;
        const P3 on = high ? g_eye + P3{ R(-900, 900), 0, R(-900, 900) } : P3{ h.at[0], h.at[1], h.at[2] };
        Beast& b = Born(kind, on + P3{ cosf(a) * 2500 + R(-150, 150), R(700, 1200), sinf(a) * 2500 + R(-150, 150) }, g);
        b.group = group;
        b.look = look;
        b.wings = 1;
        b.home = b.goal = on;
        b.state = high ? CIRCLE : LANDING;
        b.until = high ? 1e6f : R(0, 1);
        b.phase = a;
        if (!high) {
          b.up = { h.n[0], h.n[1], h.n[2] };
          b.light = h.light;
        }
      }
      return;
    }
    case BAT: {
      const float a = R(0, 6.28f), high = g_open > 0.5f ? R(350, 700) : R(30, 160);
      if (g_open > 0.5f && Blocked(g_eye, g_eye + P3{ cosf(a) * 1300, high, sinf(a) * 1300 })) return;
      Beast& b = Born(kind, g_eye + P3{ cosf(a) * 1300, high, sinf(a) * 1300 }, nullptr);
      b.state = FLY;
      b.light = g_open > 0.5f ? 1.0f : 0.25f;
      b.home.y = high;
      return;
    }
  }
}
static void Spawn(const Lamps& lamps, const Place& place) {
  static double last = 0;
  const double now = Marks_Time();
  if (now - last < 0.12) return;
  last = now;
  LookForTrees();
  Want();
  for (int i = 0; i < kTries; i++) {
    g_soon = g_eye + g_going * 1.0f;
    SpawnOne(lamps, place);
  }
}

// ---------------------------------------------------------------- how they move
// a new look at the ground below. false: it cannot go there
static bool Stand(Beast& b, float dt, float step = 45) {
  b.look_ -= dt;
  if (b.look_ <= 0) {
    b.look_ = 0.06f + 0.03f * LifeChance();
    SceneHit h;
    const bool wet = b.kind == CRAB;
    if (!Down(b.at + P3{ 0, 70, 0 }, 260, h, !wet) || h.land == LAND_WATER || fabsf(h.at[1] - b.ground) > step || h.n[1] < 0.5f) return false;
    b.ground = h.at[1];
    b.goal = b.goal;
    b.light = h.light;
    b.up = UnitP(MixP(b.up, { h.n[0], h.n[1], h.n[2] }, 0.45f));
  }
  b.at.y += (b.ground - b.at.y) * std::min(dt * 16, 1.0f);
  return true;
}
static void Turn(Beast& b, float dt, float fast) {
  float d = b.want - b.turn;
  d -= floorf(d / 6.2831853f + 0.5f) * 6.2831853f;
  b.turn += std::clamp(d, -fast * dt, fast * dt);
}
static P3 Facing(float turn) { return { sinf(turn), 0, cosf(turn) }; }

static void Runner(Beast& b, float dt) {
  const Habit& h = kHabits[b.kind];
  P3 away{};
  const float danger = h.shy > 0 ? Danger(b, h.shy, away) : 0;
  if (danger > 1 && b.state != FLEE && b.state != CLIMB) {
    b.state = FLEE;
    b.until = R(1.2f, 2.6f);
    b.want = atan2f(away.x, away.z) + R(-0.6f, 0.6f);
    b.look_ = 0;
    if (b.kind != CRAB && b.kind != LIZARD && b.kind != SPIDER) b.leaves = true;
  }
  b.until -= dt;
  float speed = 0;
  if (b.state == CLIMB) {
    // up the trunk of a tree, as long as there is one
    b.look_ -= dt;
    if (b.look_ <= 0) {
      b.look_ = 0.08f;
      SceneHit t;
      const P3 axis{ b.goal.x, b.at.y, b.goal.z }, out = UnitP(P3{ b.at.x - axis.x, 0, b.at.z - axis.z }), from = axis + out * 130.0f, way = out * -150.0f;
      if (Scene_Trace(&from.x, &way.x, t, false, true)) {
        b.at.x = t.at[0];
        b.at.z = t.at[2];
        b.up = out;
      } else b.until = 0;
    }
    b.at.y += h.run * 0.75f * dt;
    b.phase += dt * 9;
    if (b.at.y > b.ground + 620 || b.until <= 0) b.age = 1e6f;
    return;
  }
  if (b.state == FLEE) {
    speed = h.run;
    if (b.kind == SQUIRREL) {
      // to the next tree
      float best = 900;
      const Trunk* to = nullptr;
      const int cx = (int)floorf(b.at.x / kCell), cz = (int)floorf(b.at.z / kCell);
      for (int x = cx - 1; x <= cx + 1; x++)
        for (int z = cz - 1; z <= cz + 1; z++)
          for (const Trunk& t : Scene_Trunks(x, z)) {
            const P3 d{ t.x - b.at.x, 0, t.z - b.at.z };
            const float l = LongP(d) - 260 * DotP(UnitP(d + P3{ 0.01f, 0, 0 }), away);
            if (l < best && fabsf(t.y - b.at.y) < 260) {
              best = l;
              to = &t;
            }
          }
      if (to) {
        const P3 d{ to->x - b.at.x, 0, to->z - b.at.z };
        b.want = atan2f(d.x, d.z);
        if (LongP(d) < to->wide + 26) {
          b.state = CLIMB;
          b.goal = { to->x, 0, to->z };
          b.until = 5;
          b.look_ = 0;
          return;
        }
      }
    }
    // hares run in corners
    else if (b.kind == HARE && LifeChance() < dt * 1.6f)
      b.want += LifeChance() < 0.5f ? 0.9f : -0.9f;
    if (danger > 0.8f && b.kind != SQUIRREL && LifeChance() < dt * 5) b.want = atan2f(away.x, away.z) + R(-0.5f, 0.5f);
    if (b.until <= 0) {
      if (danger > 0.6f) b.until = 0.8f;
      else {
        b.state = REST;
        b.until = R(1, h.rest);
      }
    }
  } else if (b.state == GO) {
    speed = h.walk;
    if (b.until <= 0) {
      b.state = REST;
      b.until = R(0.4f, h.rest);
    }
  } else if (b.until <= 0) {
    b.state = GO;
    b.until = R(0.5f, 2.2f);
    b.want = LongP(b.at - b.home) > 350 ? atan2f(b.home.x - b.at.x, b.home.z - b.at.z) : b.turn + R(-1.6f, 1.6f);
  }
  Turn(b, dt, b.state == FLEE ? 11.0f : 5.0f);
  // crabs go sideways
  const P3 way = Facing(b.kind == CRAB ? b.turn + (b.own < 0.5f ? 1.5708f : -1.5708f) : b.turn);
  if (b.kind == CRAB && b.state == FLEE) b.want = atan2f(away.x, away.z) - (b.own < 0.5f ? 1.5708f : -1.5708f);
  // lizards and mice go in jerks
  if ((b.kind == LIZARD || b.kind == SPIDER || b.kind == MOUSE) && b.state == GO) speed *= sinf(b.age * 7 + b.own * 20) > -0.1f ? 1.6f : 0;
  const P3 was = b.at;
  b.at = b.at + way * (speed * dt);
  if (!Stand(b, speed > 0 ? dt : dt * 0.1f)) {
    b.at = was;
    b.look_ = 0.15f;
    b.want = b.turn + R(1.2f, 3.0f);
    b.state = b.state == FLEE ? FLEE : GO;
  }
  b.phase += speed * dt / b.size;
  b.v = way * speed;
}

// Butterflies and bees fly on to where the player is and looks: he turns and walks, and they would all be behind him
static void Follow(Beast& b) {
  if (b.tame || LongP(b.home - g_eye) < 1500 || LifeChance() > 0.6f) return;
  constexpr unsigned kGreen = 1u << LAND_MEADOW | 1u << LAND_FOREST | 1u << LAND_SWAMP;
  for (int i = 0; i < 20 && !g_land.empty(); i++) {
    const Ground& g = g_land[(size_t)(LifeChance() * 0.9999f * g_land.size())];
    const float d = LongP(g.at - g_eye);
    if (!(kGreen & 1u << g.land) || !g.sky || d < 300 || d > 1200 || fabsf(g.at.y - b.ground) > 350) continue;
    b.home = g.at;
    b.ground = g.at.y;
    return;
  }
}
// towards it, as far as nothing is in the way. Not under a roof: rather back to where it was born
static P3 Free(const Beast& b, P3 to) {
  if (!UnderSky(to)) to = b.home + P3{ 0, 120, 0 };
  const P3 way = to - b.at;
  SceneHit h;
  return Scene_Trace(&b.at.x, &way.x, h) ? b.at + UnitP(way) * std::max(LongP(P3{ h.at[0], h.at[1], h.at[2] } - b.at) - 40, 0.0f) : to;
}
static void Butterfly_(Beast& b, float dt) {
  P3 away{};
  const float danger = Danger(b, kHabits[b.kind].shy, away);
  b.until -= dt;
  if (b.kind == BEE) {
    // from flower to flower: a straight way, then it hangs in the air
    if (danger > 1.2f && b.state != FLEE) {
      b.state = FLEE;
      b.goal = Free(b, b.at + away * 420.0f + P3{ 0, 90, 0 });
      b.until = 1.5f;
    }
    if (b.until <= 0) {
      b.state = b.state == GO || b.state == FLEE ? REST : GO;
      b.until = b.state == GO ? 2.4f : R(0.7f, 2.5f);
      if (b.state == GO) Follow(b);
      if (b.state == GO) b.goal = Free(b, { b.home.x + R(-420, 420), b.ground + R(50, 110), b.home.z + R(-420, 420) });
    }
    const P3 to = b.goal - b.at, want = to * (1 / std::max(LongP(to), 1.0f)) * std::min(LongP(to) * 3, kHabits[BEE].run);
    b.v = b.v + (want + P3{ sinf(b.age * 11 + b.own * 9) * 26, cosf(b.age * 13) * 18, cosf(b.age * 9 + b.own * 5) * 26 } - b.v) * std::min(dt * 5, 1.0f);
    b.at = b.at + b.v * dt;
    if (LongP(P3{ b.v.x, 0, b.v.z }) > 25) b.want = atan2f(b.v.x, b.v.z);
    Turn(b, dt, 9);
    return;
  }
  // it never flies straight: each stroke lifts it, and the next one sends it somewhere else
  if (danger > 1 && b.state != FLEE) {
    b.state = FLEE;
    b.until = R(1.2f, 2.2f);
    b.goal = Free(b, b.at + away * 500.0f + P3{ 0, R(80, 190), 0 });
  }
  if (b.state == PAIR) {
    // two of them circle around each other and climb
    const float a = b.age * 5.2f + (b.own < 0.5f ? 0 : 3.1416f), r = 17 + 6 * sinf(b.age * 2.1f);
    b.home.y += 42 * dt;
    b.goal = b.home + P3{ cosf(a) * r, 0, sinf(a) * r };
    const P3 was = b.at;
    b.at = MixP(b.at, b.goal, std::min(dt * 6, 1.0f));
    b.v = (b.at - was) * (1 / std::max(dt, 0.001f));
    b.want = atan2f(b.v.x, b.v.z);
    Turn(b, dt, 12);
    b.phase += dt * 11;
    if (b.until <= 0 || danger > 1) {
      b.state = GO;
      b.until = 0;
      b.home.y = b.ground;
    }
    return;
  }
  if (b.until <= 0 || LongP(b.goal - b.at) < 35) {
    b.state = GO;
    b.until = R(1.0f, 3.4f);
    Follow(b);
    b.goal = { b.home.x + R(-480, 480), b.ground + R(80, 200), b.home.z + R(-480, 480) };
    SceneHit h;
    if (Down(b.goal + P3{ 0, 260, 0 }, 900, h)) {
      b.goal.y = h.at[1] + R(80, 200);
      b.ground = h.at[1];
    }
    b.goal = Free(b, b.goal);
    for (Beast& o : g_beasts)
      if (&o != &b && o.kind == BUTTERFLY_ && o.look == b.look && o.state == GO && LongP(o.at - b.at) < 420 && LifeChance() < 0.22f) {
        const P3 mid = (o.at + b.at) * 0.5f;
        o.state = b.state = PAIR;
        o.home = b.home = mid;
        o.until = b.until = R(3.5f, 6);
        b.own = 0.25f;
        o.own = 0.75f;
        o.age = b.age;
        break;
      }
  }
  const float fast = b.state == FLEE || LongP(b.home - b.at) > 700 ? kHabits[BUTTERFLY_].run
                                                                   : kHabits[BUTTERFLY_].walk * (b.look == 4 || b.look == 1 ? 1.35f
                                                                                                 : b.look == 3              ? 0.8f
                                                                                                                            : 1);
  const P3 to = UnitP(b.goal - b.at);
  const float beat = b.phase * 2;
  const P3 wild{ sinf(b.age * 5.1f + b.own * 40) + 0.7f * sinf(b.age * 11.3f + b.own * 9), 0,
                 cosf(b.age * 4.3f + b.own * 60) + 0.7f * cosf(b.age * 9.7f + b.own * 21) };
  const P3 want = to * fast + wild * (fast * 0.62f) + P3{ 0, 95 * sinf(beat) + 45 * sinf(b.age * 2.7f + b.own * 30), 0 };
  b.v = b.v + (want - b.v) * std::min(dt * 4.5f, 1.0f);
  b.at = b.at + b.v * dt;
  // above the grass, or nobody sees it
  if (b.at.y < b.ground + 45) b.at.y += (b.ground + 45 - b.at.y) * std::min(dt * 5, 1.0f);
  b.want = atan2f(b.v.x, b.v.z);
  Turn(b, dt, 8);
  // some strokes, then it glides for a moment
  const bool glides = (b.look == 4 || b.look == 2 || b.look == 1) && sinf(b.age * 1.3f + b.own * 20) > 0.55f;
  b.wings += ((glides ? 1.0f : 0.0f) - b.wings) * std::min(dt * 8, 1.0f);
  b.phase += dt * 13 * (1 - 0.9f * b.wings);
}
static void Moth_(Beast& b, float dt) {
  // Its back turns to the light. It always pushes to where its back and its nose point: next to a lamp that is a circle, below it a climb until it has
  // no speed left, above it it hangs on its back and falls
  const P3 to = b.home - b.at, light = UnitP(to);
  const float far_ = LongP(to);
  b.up = UnitP(b.up + (light - b.up) * std::min(dt * 5.5f, 1.0f) +
               P3{ sinf(b.age * 13 + b.own * 50), 0.5f * sinf(b.age * 9), cosf(b.age * 11 + b.own * 30) } * (dt * 2.4f));
  P3 nose = b.v - b.up * DotP(b.v, b.up);
  nose = UnitP(LongP(nose) > 4 ? nose : CrossP(b.up, { 0.2f, 1, 0.1f }));
  const float fast = LongP(b.v);
  b.v = b.v + (nose * 420.0f + b.up * 560.0f + P3{ 0, -430, 0 } + light * std::clamp((far_ - 45) * 5.5f, -420.0f, 900.0f) - b.v * (1.1f + fast * 0.012f)) * dt;
  if (far_ < 14) b.v = b.v - light * 260.0f * std::min(dt * 20, 1.0f);
  b.at = b.at + b.v * dt;
  b.phase += dt * 34;
  if (far_ > 420) b.leaves = true;
}
// not through walls: it turns away from what is ahead. true: it had to
static bool Bounce(Beast& b, float dt, float each, float seconds) {
  b.look_ -= dt;
  if (b.look_ > 0) return false;
  b.look_ = each;
  const P3 ahead = b.v * seconds;
  SceneHit h;
  if (!Scene_Trace(&b.at.x, &ahead.x, h, true)) return false;
  const P3 n{ h.n[0], h.n[1], h.n[2] };
  b.v = b.v - n * (DotP(b.v, n) * 1.7f);
  return true;
}
static void Bird(Beast& b, float dt) {
  const Habit& h = kHabits[b.kind];
  const float flap = b.kind == SONGBIRD ? 15.0f : b.kind == PIGEON ? 8.5f : 4.6f;
  P3 away{};
  b.until -= dt;
  // whoever flies minds only people where it wants to land, not those that it passes
  Beast there_ = b;
  if (b.state == LANDING) there_.at = b.goal;
  float danger = b.state == REST || b.state == LEAP || b.state == LANDING ? Danger(there_, b.state == LANDING ? h.shy * 0.8f : h.shy, away) : 0;
  // The player has gone on, and nobody sees them any more: they come along
  const bool lost = danger <= 1 && b.state == REST && (b.kind == SONGBIRD || b.kind == PIGEON) && !b.tame && b.group < 2000 && LongP(b.at - g_eye) > 650 &&
                    !InView(b.at) && LifeChance() < dt * 0.22f;
  if (lost) {
    danger = 2;
    away = UnitP(P3{ g_eye.x - b.at.x, 0, g_eye.z - b.at.z });
  }
  if (danger > 1) {
    // most of them only move on to another place, where they can still be seen
    g_soon = g_eye + g_going * 3.5f;
    const Ground* const next = b.kind == GULL || (!lost && LifeChance() > 0.75f)
                                   ? nullptr
                                   : Pick(g_land, ~(1u << LAND_WATER | 1u << LAND_NONE), lost ? 550.0f : 800.0f, lost ? 1300.0f : 1700.0f, true, true);
    const P3 there = next ? next->at : P3{};
    // when one goes, all go
    for (Beast& o : g_beasts)
      if (o.group == b.group && o.kind == b.kind && (o.state == REST || o.state == LEAP || o.state == LANDING) && !o.leaves) {
        const float turn = atan2f(away.x, away.z) + R(-0.55f, 0.55f);
        o.leaves = !next;
        o.goal = Facing(turn);
        o.phase += R(0, 3);
        o.back = next ? R(1.1f, 1.9f) : 0;
        if (next) o.home = there;
        if (o.state != LANDING) o.v = P3{ o.goal.x * 130, R(210, 330), o.goal.z * 130 };
        o.state = FLY;
        o.until = &o == &b ? 0 : R(0.03f, 0.30f);
      }
  }
  // not all at once: the others need a moment to see it
  if (b.state == FLY && b.until > 0) b.wings = std::min(b.wings + dt * 2, 0.4f);
  else if (b.state == FLY) {
    // steep at first, then away. Some climb more than others
    const float up_ = b.age < 0 ? 0 : std::max(260 - LongP(P3{ b.v.x, 0, b.v.z }) * 0.18f, 110.0f) * (0.70f + 0.60f * (b.own * 7.3f - floorf(b.own * 7.3f)));
    const P3 want = P3{ b.goal.x, 0, b.goal.z } * h.run + P3{ sinf(b.age * 1.7f + b.own * 9) * 90, up_, cosf(b.age * 1.4f + b.own * 7) * 90 };
    b.v = b.v + (want - b.v) * std::min(dt * 2.6f, 1.0f);
    const bool looks = b.look_ <= dt;
    if (Bounce(b, dt, 0.1f, 0.35f)) b.goal = UnitP(P3{ b.v.x, 0, b.v.z });
    // nor through a gate into a house: up, and back
    else if (looks && UnderSky(b.at) && !UnderSky(b.at + b.v * 0.35f)) {
      b.goal = Facing(atan2f(-b.v.x, -b.v.z) + R(-0.9f, 0.9f));
      b.v = { b.v.x * -0.3f, std::max(b.v.y, 200.0f), b.v.z * -0.3f };
    }
    b.at = b.at + b.v * dt;
    b.wings = std::min(b.wings + dt * 7, 1.0f);
    b.phase += dt * flap * 6.2832f * (b.kind == SONGBIRD && sinf(b.age * 4.5f + b.own * 9) > 0.5f ? 0.1f : 1);
    if (LongP(b.at - g_eye) > 4200) b.age = 1e6f;
    if (b.back > 0 && (b.back -= dt) <= 0) {
      SceneHit h;
      b.back = 0;
      if (!Perch(b.home, 130, h)) b.leaves = true;
      else if (Blocked({ h.at[0], h.at[1] + 25, h.at[2] }, b.at)) b.back = 0.4f;
      else {
        b.state = LANDING;
        b.goal = b.home = { h.at[0], h.at[1], h.at[2] };
        b.up = { h.n[0], h.n[1], h.n[2] };
        b.light = h.light;
      }
    }
  } else if (b.state == LANDING) {
    const P3 to = b.goal - b.at;
    const float l = LongP(to);
    const P3 want = UnitP(to + P3{ 0, std::min(l * 0.10f, 90.0f), 0 }) * std::clamp(l * 1.7f, 55.0f, h.run);
    b.v = b.v + (want - b.v) * std::min(dt * 3.5f, 1.0f);
    b.at = b.at + b.v * dt;
    b.wings = 1;
    b.phase += dt * flap * 6.2832f * (l < 260 ? 1.0f : 0.55f);
    if (l < 9) {
      b.state = REST;
      b.at = b.goal;
      b.ground = b.goal.y;
      b.v = {};
      b.until = R(0.3f, 1.5f);
      b.home = b.goal;
    }
  } else if (b.state == CIRCLE) {
    const float r = b.kind == GULL ? 1100 + 500 * b.own : 700 + 300 * b.own, w = (b.kind == GULL ? 0.42f : 0.55f);
    b.phase += w * dt;
    // above the roofs and hills that come next
    b.look_ -= dt;
    if (b.look_ <= 0) {
      b.look_ = 0.3f;
      SceneHit g;
      b.ground = Down({ b.home.x + cosf(b.phase + w) * r, b.home.y + 4000, b.home.z + sinf(b.phase + w) * r }, 5000, g) ? g.at[1] : -1e6f;
    }
    const P3 to{ b.home.x + cosf(b.phase) * r, std::max(b.home.y + (b.kind == GULL ? 750.0f : 900.0f), b.ground + 350) + 160 * sinf(b.age * 0.35f + b.own * 9),
                 b.home.z + sinf(b.phase) * r },
        was = b.at;
    b.at = MixP(b.at, to, std::min(dt * 0.9f, 1.0f));
    b.v = b.v + ((b.at - was) * (1 / std::max(dt, 0.001f)) - b.v) * std::min(dt * 5, 1.0f);
    b.wings = 1;
    if (b.kind == GULL && LongP(P3{ b.home.x - g_eye.x, 0, b.home.z - g_eye.z }) > 3200) b.home = { g_eye.x, b.home.y, g_eye.z };
    // those that circle above the land drift along with the player
    if (b.kind == RAVEN && b.until > 1e5f) {
      const P3 d{ g_eye.x + g_ahead.x * 2200 - b.home.x, g_eye.y - 380 - b.home.y, g_eye.z + g_ahead.z * 2200 - b.home.z };
      if (LongP(d) > 900) b.home = b.home + UnitP(d) * (260 * dt);
    }
    if (b.until <= 0) {
      // down to the dead, a step beside it
      const float a = R(0, 6.28f);
      const P3 on = b.home + P3{ cosf(a) * 95, 160, sinf(a) * 95 };
      SceneHit g;
      Beast probe = b;
      probe.at = on;
      P3 dummy;
      if (Danger(probe, h.shy * 1.3f, dummy) < 1 && Down(on, 500, g) && g.land != LAND_WATER && !g.inside &&
          !Blocked({ g.at[0], g.at[1] + 25, g.at[2] }, b.at)) {
        b.state = LANDING;
        b.goal = { g.at[0], g.at[1], g.at[2] };
        b.up = { g.n[0], g.n[1], g.n[2] };
        b.light = g.light;
      } else b.until = R(4, 9);
    }
  } else {
    // on the ground: a look around, a peck, a hop
    b.wings = std::max(b.wings - dt * 5, 0.0f);
    if (b.state == LEAP) {
      b.v.y -= 980 * dt;
      b.at = b.at + b.v * dt;
      if (b.v.y < 0 && b.at.y <= b.ground) {
        b.at.y = b.ground;
        b.state = REST;
        b.until = R(0.05f, 0.9f);
        b.v = {};
        b.look_ = 0;
        if (!Stand(b, 0.02f)) {
          b.at = b.home;
          b.ground = b.home.y;
        }
      }
    } else {
      Turn(b, dt, 14);
      b.peck = std::max(b.peck - dt * 2.4f, 0.0f);
      if (b.until <= 0) {
        const float c = LifeChance();
        if (c < 0.42f) {
          b.peck = 1;
          b.until = R(0.3f, 0.8f);
        } else if (c < 0.62f) {
          b.want = b.turn + R(-1.4f, 1.4f);
          b.until = R(0.3f, 1.2f);
        } else {
          b.want = LongP(b.at - b.home) > 160 || !UnderSky(b.at) ? atan2f(b.home.x - b.at.x, b.home.z - b.at.z) : b.turn + R(-0.7f, 0.7f);
          const P3 way = Facing(b.want);
          const float hop = b.kind == SONGBIRD ? 1.0f : 1.35f;
          b.turn = b.want;
          b.v = P3{ way.x * 55, 75, way.z * 55 } * hop;
          b.state = LEAP;
        }
      }
    }
  }
  if (b.state == FLY || b.state == LANDING || b.state == CIRCLE) {
    if (b.v.x * b.v.x + b.v.z * b.v.z > 400) b.want = atan2f(b.v.x, b.v.z);
    Turn(b, dt, 7);
  }
}
static void Bat_(Beast& b, float dt) {
  // the player went into a house: it stays outside. In a cave it is at home
  if (g_open < 0.3f && g_share[LAND_ROCK] <= 0.3f) b.leaves = true;
  // it turns all the time, faster than one can follow
  if (LifeChance() < dt * 3.2f) b.want = b.turn + R(-1.9f, 1.9f);
  const P3 off{ b.at.x - g_eye.x, 0, b.at.z - g_eye.z };
  if (LongP(off) > (g_open > 0.5f ? 1500.0f : 700.0f)) b.want = atan2f(-off.x, -off.z) + R(-0.4f, 0.4f);
  Turn(b, dt, 5.5f);
  const float speed = g_open > 0.5f ? 520.0f : 330.0f, high = g_eye.y + b.home.y + 90 * sinf(b.age * 1.9f + b.own * 9);
  const P3 want = Facing(b.turn) * speed + P3{ 0, std::clamp((high - b.at.y) * 1.8f, -220.0f, 220.0f) + 60 * sinf(b.age * 7.7f), 0 };
  b.v = b.v + (want - b.v) * std::min(dt * 5, 1.0f);
  const P3 was = b.at;
  if (Bounce(b, dt, 0.08f, 0.22f)) b.want = b.turn = atan2f(b.v.x, b.v.z);
  b.at = b.at + b.v * dt;
  b.phase += dt * 62;
  b.wings = 1;
}
static void Small(Beast& b, float dt) {
  P3 away{};
  const Habit& h = kHabits[b.kind];
  b.until -= dt;
  if (b.kind == MIDGES) {
    if (b.until <= 0) b.leaves = true;
    return;
  }
  if (b.kind == STRIDER) {
    const float danger = Danger(b, h.shy, away);
    if (b.until <= 0 || (danger > 1 && LongP(b.v) < 25)) {
      b.want = danger > 1 ? atan2f(away.x, away.z) : LongP(b.at - b.home) > 130 ? atan2f(b.home.x - b.at.x, b.home.z - b.at.z) : b.turn + R(-1.5f, 1.5f);
      b.turn = b.want;
      b.v = Facing(b.turn) * (danger > 1 ? 210.0f : R(50, 130));
      b.until = danger > 1 ? 0.25f : R(0.4f, h.rest);
      Waves_Splash(b.at.x, b.at.z, b.ground, 0.16f);
    }
    const P3 next = b.at + b.v * dt;
    b.look_ -= dt;
    if (b.look_ <= 0) {
      b.look_ = 0.1f;
      SceneHit g;
      const P3 probe = next + b.v * 0.1f + P3{ 0, 30, 0 };
      if (!Down(probe, 60, g) || g.land != LAND_WATER) {
        b.v = b.v * -0.6f;
        return;
      }
    }
    b.at = next;
    b.v = b.v * std::max(1 - 3.6f * dt, 0.0f);
    return;
  }
  // frogs, fish and grasshoppers: they sit, or they are in the air
  if (b.state == LEAP) {
    b.v.y -= 980 * dt;
    b.at = b.at + b.v * dt;
    if (b.v.y < 0) {
      if ((b.kind == FROG && b.leaves && b.at.y < b.home.y) || (b.kind == FISH_ && b.at.y < b.ground)) {
        Waves_Splash(b.at.x, b.at.z, b.kind == FROG ? b.home.y : b.ground, b.kind == FROG ? 0.75f : 0.9f);
        b.age = 1e6f;
        return;
      }
      if (b.kind != FISH_ && b.at.y < b.ground) {
        b.at.y = b.ground;
        b.state = REST;
        b.until = R(0.6f, 4);
        b.v = {};
        b.look_ = 0;
        Stand(b, 0.02f, 120);
        if (b.kind == HOPPER && b.phase > 1) b.leaves = true;
      }
    }
    return;
  }
  const float danger = Danger(b, h.shy, away);
  Turn(b, dt, 5);
  if (b.kind == FROG && (danger > 1 || (b.until <= 0 && LifeChance() < 0.25f))) {
    // the water is safe
    b.turn = b.want = atan2f(b.goal.x, b.goal.z) + R(-0.35f, 0.35f);
    b.v = Facing(b.turn) * R(170, 230) + P3{ 0, R(230, 300), 0 };
    b.state = LEAP;
    b.leaves = true;
  } else if (b.kind == HOPPER && (danger > 1.3f || b.until <= 0)) {
    b.want = b.turn = danger > 1 ? atan2f(away.x, away.z) + R(-0.6f, 0.6f) : b.turn + R(-1, 1);
    b.v = Facing(b.turn) * R(140, 230) + P3{ 0, R(210, 330), 0 };
    b.state = LEAP;
    b.phase += 1;
    b.ground = b.at.y - 4;
  } else if (b.until <= 0) {
    b.until = R(2, h.rest);
    b.want = b.turn + R(-0.8f, 0.8f);
  }
}

// ---------------------------------------------------------------- how they look
struct Frame {
  P3 at, x, y, z;
  float s;
  P3 To(float a, float b, float c) const { return at + x * (a * s) + y * (b * s) + z * (c * s); }
  P3 Way(P3 d) const { return UnitP(x * d.x + y * d.y + z * d.z); }
};
static std::vector<ClutterPoint>*g_solidTo = nullptr, *g_veilTo = nullptr;
static float g_shine = 1;
static DWORD Tone3(P3 c) {
  const float grey = c.x * 0.3f + c.y * 0.59f + c.z * 0.11f;
  c = MixP({ grey, grey, grey }, c, 0.62f) * 0.88f;
  return Pack4(c.x, c.y, c.z, g_shine);
}
static DWORD Way3(P3 n) { return Pack4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 0); }
static void Corner3(P3 p, P3 n, float u, float v, int kind, float own, P3 c) {
  g_solidTo->push_back({ p.x, p.y, p.z, Way3(n), Pack4(u, v, kind / 255.0f, own), Tone3(c) });
}
// rows from the tail to the nose: place along it, height, half width, half height. tints: a color for each row, or nothing
static void Hull(const Frame& f, const float (*rows)[4], int count, int sides, P3 back, P3 belly, float own, const P3* tints = nullptr) {
  // each corner is worked out once, and used by up to six triangles
  static std::vector<ClutterPoint> ring;
  static std::vector<std::vector<std::pair<float, float>>> turns(32);
  auto& turn = turns[sides & 31];
  if ((int)turn.size() != sides) {
    turn.clear();
    for (int i = 0; i < sides; i++) {
      const float t = (i + 0.5f) * 6.2831853f / sides;
      turn.push_back({ cosf(t), sinf(t) });
    }
  }
  ring.clear();
  for (int r = 0; r < count; r++) {
    const int a = std::max(r - 1, 0), b = std::min(r + 1, count - 1);
    const float dz = std::max(rows[b][0] - rows[a][0], 0.01f), slope = -((rows[b][2] + rows[b][3]) - (rows[a][2] + rows[a][3])) * 0.5f / dz;
    for (int i = 0; i < sides; i++) {
      const float co = turn[i].first, si = turn[i].second;
      const P3 at = f.To(co * rows[r][2], rows[r][1] + si * rows[r][3], rows[r][0]);
      const P3 color = tints ? tints[r] * (0.70f + 0.30f * si) : MixP(belly, back, std::clamp((si + 0.75f) * 0.85f, 0.0f, 1.0f));
      ring.push_back({ at.x, at.y, at.z, Way3(f.Way({ co * rows[r][3], si * rows[r][2], slope * std::max(rows[r][2], 0.03f) })), 0, Tone3(color) });
    }
  }
  const size_t begin = g_solidTo->size();
  g_solidTo->resize(begin + (count - 1) * sides * 6);
  ClutterPoint* to = g_solidTo->data() + begin;
  for (int r = 0; r + 1 < count; r++)
    for (int i = 0; i < sides; i++) {
      const int j = (i + 1) % sides, q[4] = { r * sides + i, r * sides + j, (r + 1) * sides + j, (r + 1) * sides + i };
      const float u0 = i / (float)sides, u1 = (i + 1) / (float)sides, v0 = 1 - r / (float)(count - 1), v1 = 1 - (r + 1) / (float)(count - 1);
      const DWORD what[4] = { Pack4(u0, v0, (int)FUR / 255.0f, own), Pack4(u1, v0, (int)FUR / 255.0f, own), Pack4(u1, v1, (int)FUR / 255.0f, own),
                              Pack4(u0, v1, (int)FUR / 255.0f, own) };
      for (int k : { 0, 1, 2, 0, 2, 3 }) {
        *to = ring[q[k]];
        to->what = what[k];
        to++;
      }
    }
}
// a leg: three sides are enough
static void Limb(P3 a, P3 b, float ra, float rb, P3 c, float own = 0.2f) {
  const P3 way = UnitP(b - a), x = UnitP(CrossP(way, fabsf(way.y) > 0.8f ? P3{ 1, 0, 0 } : P3{ 0, 1, 0 })), y = CrossP(way, x);
  P3 n[3];
  for (int i = 0; i < 3; i++) n[i] = x * cosf(i * 2.0944f) + y * sinf(i * 2.0944f);
  for (int i = 0; i < 3; i++) {
    const int j = (i + 1) % 3;
    const P3 q[4] = { a + n[i] * ra, a + n[j] * ra, b + n[j] * rb, b + n[i] * rb };
    for (int k : { 0, 1, 2, 0, 2, 3 }) Corner3(q[k], k == 1 || k == 2 ? n[j] : n[i], 0.5f, 0.5f, FUR, own, c);
  }
}
static void Flat(P3 a, P3 b, P3 c, P3 n, P3 ca, P3 cc, int kind = FUR, float own = 0.8f) {
  Corner3(a, n, 0.1f, 0.2f, kind, own, ca);
  Corner3(b, n, 0.5f, 0.6f, kind, own, MixP(ca, cc, 0.5f));
  Corner3(c, n, 0.9f, 1, kind, own, cc);
}
// feathers: each corner has its place on the painted wing, see PS_Clutter
struct Quill {
  P3 at;
  float u, v;
  P3 c;
};
static void Feathers(const Quill& a, const Quill& b, const Quill& c, P3 n) {
  for (const Quill* q : { &a, &b, &c }) Corner3(q->at, n, q->u, q->v, FUR, 0.78f, q->c);
}
static void Eyes(const Frame& f, float x, float y, float z, float r, P3 c = { 0.012f, 0.012f, 0.012f }) {
  static const float rows[4][4] = { { -1, 0, 0.05f, 0.05f }, { -0.45f, 0, 0.9f, 0.9f }, { 0.45f, 0, 0.9f, 0.9f }, { 1, 0, 0.05f, 0.05f } };
  for (float s : { -1.0f, 1.0f }) {
    Frame e = f;
    e.at = f.To(x * s, y, z);
    e.s = f.s * r;
    Hull(e, rows, 4, 4, c, c, 0.1f);
  }
}
static void Shadow_(P3 at, P3 n, float r, float strong) {
  const P3 x = UnitP(CrossP(n, { 0.1f, 0, 1 })), y = CrossP(n, x), o = at + n * 0.9f;
  static const float k[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
  for (auto& e : k) {
    const P3 p = o + x * ((e[0] * 2 - 1) * r) + y * ((e[1] * 2 - 1) * r);
    g_veilTo->push_back({ p.x, p.y, p.z, Pack4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, strong), Pack4(e[0], e[1], (int)PUFF / 255.0f, 0),
                          Pack4(0.012f, 0.011f, 0.010f, 1) });
  }
}
static Frame Standing(const Beast& b, float s) {
  const P3 y = UnitP(b.up), z0 = Facing(b.turn), z = UnitP(z0 - y * DotP(z0, y));
  return { b.at, CrossP(y, z), y, z, s };
}
static Frame Flying(const Beast& b, float s, float pitch = 1) {
  const P3 z = UnitP(P3{ sinf(b.turn), std::clamp(b.v.y / std::max(sqrtf(b.v.x * b.v.x + b.v.z * b.v.z), 60.0f) * pitch, -0.9f, 0.9f), cosf(b.turn) }),
           x = UnitP(CrossP({ 0, 1, 0 }, z));
  return { b.at, x, CrossP(z, x), z, s };
}

static void DrawBird(const Beast& b, float s, int sides) {
  struct Dress {
    P3 back, belly, head, wing, beak;
    float beakLong, legs;
  };
  static const Dress kDress[7] = {
    { { 0.27f, 0.17f, 0.095f }, { 0.46f, 0.41f, 0.33f }, { 0.25f, 0.19f, 0.14f }, { 0.20f, 0.13f, 0.075f }, { 0.12f, 0.10f, 0.08f }, 0.22f, 0.45f },
    { { 0.21f, 0.18f, 0.12f }, { 0.60f, 0.55f, 0.46f }, { 0.64f, 0.23f, 0.055f }, { 0.17f, 0.145f, 0.10f }, { 0.09f, 0.08f, 0.07f }, 0.20f, 0.60f },
    { { 0.19f, 0.27f, 0.20f }, { 0.66f, 0.56f, 0.13f }, { 0.055f, 0.06f, 0.09f }, { 0.16f, 0.22f, 0.31f }, { 0.06f, 0.06f, 0.06f }, 0.16f, 0.45f },
    { { 0.47f, 0.49f, 0.52f }, { 0.80f, 0.80f, 0.79f }, { 0.80f, 0.80f, 0.79f }, { 0.43f, 0.45f, 0.49f }, { 0.72f, 0.50f, 0.08f }, 0.36f, 0.50f },
    { { 0.115f, 0.115f, 0.138f },
      { 0.100f, 0.100f, 0.118f },
      { 0.108f, 0.108f, 0.130f },
      { 0.105f, 0.106f, 0.130f },
      { 0.025f, 0.025f, 0.026f },
      0.42f,
      0.50f },
    { { 0.30f, 0.32f, 0.37f }, { 0.36f, 0.34f, 0.38f }, { 0.14f, 0.20f, 0.20f }, { 0.33f, 0.35f, 0.40f }, { 0.20f, 0.17f, 0.15f }, 0.22f, 0.36f },
    { { 0.50f, 0.40f, 0.29f }, { 0.80f, 0.78f, 0.74f }, { 0.72f, 0.62f, 0.49f }, { 0.13f, 0.11f, 0.10f }, { 0.50f, 0.38f, 0.14f }, 0.18f, 0.40f }
  };
  const Dress& d = kDress[b.kind == GULL ? 3 : b.kind == RAVEN ? 4 : b.kind == PIGEON ? 5 : b.look % 7];
  const bool air = b.state == FLY || b.state == LANDING || b.state == CIRCLE;
  Frame f = air ? Flying(b, s, 0.6f) : Standing(b, s);
  if (!air) {
    // a bird on the ground holds itself up, and goes down with its whole body to pick something
    const float lean = 0.45f - 1.15f * sinf(std::min(b.peck * 3.14f, 3.14f)), c = cosf(lean), si = sinf(lean);
    const P3 z = f.z * c + f.y * si, y = f.y * c - f.z * si;
    f.at = f.at + f.y * (s * (d.legs + 0.32f));
    f.z = z;
    f.y = y;
  }
  static const float body[7][4] = { { -1.05f, 0.05f, 0.05f, 0.04f }, { -0.75f, 0.03f, 0.19f, 0.15f }, { -0.30f, -0.01f, 0.34f, 0.31f },
                                    { 0.15f, -0.02f, 0.39f, 0.38f }, { 0.48f, 0.06f, 0.31f, 0.32f },  { 0.72f, 0.20f, 0.20f, 0.21f },
                                    { 0.80f, 0.25f, 0.05f, 0.05f } };
  Hull(f, body, 7, sides, d.back, b.look % 7 == 1 && b.kind == SONGBIRD ? MixP(d.belly, d.head, 0.55f) : d.belly, 0.75f);
  Frame h = f;
  h.at = f.To(0, 0.36f, 0.78f);
  h.s = s * 0.27f;
  if (!air) {
    h.z = UnitP(f.z + P3{ 0, -0.45f, 0 });
    h.x = UnitP(CrossP({ 0, 1, 0 }, h.z));
    h.y = CrossP(h.z, h.x);
  }
  static const float head[6][4] = { { -1, 0, 0.1f, 0.1f },      { -0.6f, 0.02f, 0.78f, 0.78f },  { 0, 0.04f, 1, 0.98f },
                                    { 0.55f, 0, 0.78f, 0.75f }, { 0.92f, -0.05f, 0.36f, 0.33f }, { 1.02f, -0.06f, 0.1f, 0.1f } };
  Hull(h, head, 6, sides, d.head, b.kind == SONGBIRD && b.look % 7 == 2 ? P3{ 0.75f, 0.75f, 0.72f } : d.head, 0.7f);
  Limb(h.To(0, -0.02f, 0.80f), h.To(0, -0.18f, 0.95f + d.beakLong * 3), s * 0.075f, s * 0.012f, d.beak);
  Eyes(h, 0.80f, 0.20f, 0.42f, 0.17f);
  // the tail opens in the air
  const float fan = 0.10f + 0.24f * b.wings, tail = b.kind == GULL ? 0.65f : b.kind == RAVEN ? 0.95f : 0.85f;
  for (float x : { -1.0f, 1.0f }) {
    const Quill root{ f.To(0, 0.07f, -0.66f), 0.585f, 0.745f, d.wing }, mid{ f.To(0, 0.05f, -1.02f - tail), 0.965f, 0.755f, d.wing },
        half{ f.To(x * fan * 0.5f, 0.05f, -1.0f - tail * 0.95f), 0.965f, 0.755f - x * 0.09f, d.wing },
        side{ f.To(x * fan, 0.06f, -0.95f - tail * 0.75f), 0.90f, 0.755f - x * 0.17f, d.wing };
    Feathers(root, half, side, f.y);
    Feathers(root, mid, half, f.y);
  }
  const P3 dark = b.kind == GULL ? P3{ 0.05f, 0.05f, 0.055f } : d.wing * 0.55f;
  const float stroke = b.state == CIRCLE
                           ? 0.10f + 0.10f * sinf(b.age * 1.3f + b.own * 9) + (sinf(b.age * 0.7f + b.own * 20) > 0.6f ? 0.55f * sinf(b.age * 14) : 0)
                           : sinf(b.phase),
              bend = b.state == CIRCLE ? 0.06f : cosf(b.phase) * 0.35f;
  const float span = b.kind == SONGBIRD ? 1.75f : b.kind == PIGEON ? 1.9f : 2.65f, deep = b.kind == GULL ? 0.56f : b.kind == RAVEN ? 0.55f : 0.50f;
  for (float x : { -1.0f, 1.0f }) {
    if (b.wings > 0.35f) {
      // arm, hand and the long feathers at the tip: three parts, each a little later in the stroke
      const float o = b.wings, h1 = 0.16f + stroke * 0.55f * span * 0.38f, h2 = h1 + (stroke - bend * 0.5f) * 0.55f * span * 0.32f,
                  h3 = h2 + (stroke - bend * 1.4f) * 0.55f * span * 0.30f;
      const float out_[4] = { 0.22f, 0.24f + span * 0.38f * o, 0.24f + span * 0.70f * o, 0.24f + span * o }, up_[4] = { 0.16f, h1, h2, h3 },
                  front[4] = { 0.42f, 0.60f, 0.46f, 0.02f }, wide[4] = { 1.45f, 1.50f, 1.25f, 0.42f };
      static const float kFront[4][2] = { { 0.215f, 0.66f }, { 0.225f, 0.33f }, { 0.46f, 0.135f }, { 0.94f, 0.235f } },
                         kBack[4][2] = { { 0.33f, 0.93f }, { 0.50f, 0.74f }, { 0.68f, 0.50f }, { 0.96f, 0.29f } };
      Quill lead[4], trail[4];
      for (int i = 0; i < 4; i++) {
        const P3 tone = i == 3 ? dark : i == 2 ? MixP(d.wing, dark, b.kind == GULL ? 0.15f : 0.4f) : d.wing;
        lead[i] = { f.To(x * out_[i], up_[i], front[i]), kFront[i][0], kFront[i][1], i < 2 ? d.back : tone };
        trail[i] = { f.To(x * (out_[i] - (i == 3 ? 0.10f : 0)), up_[i] - 0.05f, front[i] - deep * wide[i]), kBack[i][0], kBack[i][1], tone };
      }
      for (int i = 0; i < 3; i++) {
        const P3 n = UnitP(CrossP(lead[i + 1].at - lead[i].at, trail[i].at - lead[i].at) * -x);
        Feathers(lead[i], lead[i + 1], trail[i], n);
        Feathers(lead[i + 1], trail[i + 1], trail[i], n);
      }
    } else {
      const P3 a = f.To(x * 0.31f, 0.15f, 0.40f), m = f.To(x * 0.41f, 0.02f, -0.10f), l = f.To(x * 0.36f, -0.16f, 0.05f), t = f.To(x * 0.12f, 0.10f, -1.25f),
               u = f.To(x * 0.22f, 0.27f, -0.15f), n = f.Way({ x, 0.5f, 0 });
      const Quill qa{ a, 0.27f, 0.50f, d.back }, qm{ m, 0.46f, 0.56f, d.wing }, ql{ l, 0.33f, 0.80f, d.wing * 1.2f }, qt{ t, 0.80f, 0.33f, dark },
          qu{ u, 0.42f, 0.26f, d.back };
      Feathers(qa, qm, qu, n);
      Feathers(qa, ql, qm, n);
      Feathers(qm, qt, qu, n);
      Feathers(ql, qt, qm, n);
    }
    if (!air) {
      const Frame g = Standing(b, s);
      const P3 hip = f.To(x * 0.13f, -0.30f, 0), foot = g.To(x * 0.15f, b.state == LEAP ? -0.02f : 0.02f, 0.10f);
      Limb(hip, foot, s * 0.035f, s * 0.025f, d.beak * 0.9f);
      Limb(foot, foot + g.z * (s * 0.24f), s * 0.03f, s * 0.012f, d.beak * 0.9f);
    }
  }
}
static void DrawBeast4(const Beast& b, float s, int sides) {
  // mouse, rat, hare, squirrel
  const bool hare = b.kind == HARE, squirrel = b.kind == SQUIRREL, climbs = b.state == CLIMB;
  static const P3 kBack[4] = { { 0.24f, 0.16f, 0.09f }, { 0.13f, 0.115f, 0.10f }, { 0.30f, 0.23f, 0.15f }, { 0.36f, 0.135f, 0.045f } },
                  kBelly[4] = { { 0.50f, 0.44f, 0.36f }, { 0.24f, 0.21f, 0.19f }, { 0.62f, 0.56f, 0.48f }, { 0.66f, 0.60f, 0.52f } };
  const int w = b.kind - MOUSE;
  const P3 back = kBack[w] * (0.85f + 0.3f * b.own), belly = kBelly[w];
  Frame f = Standing(b, s);
  if (climbs) {
    f.z = { 0, 1, 0 };
    f.y = b.up;
    f.x = CrossP(f.y, f.z);
  }
  const float run = std::min(LongP(b.v) / 200, 1.0f), stride = b.phase * (hare ? 1.1f : 2.2f),
              bound = (hare || squirrel) ? std::max(sinf(stride), 0.0f) * run : 0, sits = b.state == REST && (hare || squirrel) ? 1.0f : 0.0f;
  f.at = f.at + f.y * (s * (0.30f + (hare || squirrel ? 0.55f * bound : 0)));
  // the back bends while it leaps
  const float arch = (hare || squirrel ? 0.10f + 0.14f * cosf(stride) * run : 0.06f);
  const float body[7][4] = { { -1.0f, 0, 0.05f, 0.05f },
                             { -0.82f, 0.05f + 0.10f * sits, 0.27f, 0.27f },
                             { -0.45f, 0.10f + arch + 0.05f * sits, 0.36f, 0.37f },
                             { 0, 0.09f + arch + 0.10f * sits, 0.31f, 0.33f },
                             { 0.38f, 0.08f + 0.28f * sits, 0.25f, 0.27f },
                             { 0.60f, 0.14f + 0.42f * sits, 0.18f, 0.19f },
                             { 0.68f, 0.18f + 0.48f * sits, 0.08f, 0.08f } };
  static const float thin[7][4] = { { -1.0f, 0.04f, 0.05f, 0.05f }, { -0.84f, 0.08f, 0.25f, 0.27f }, { -0.45f, 0.16f, 0.29f, 0.33f },
                                    { 0, 0.11f, 0.23f, 0.25f },     { 0.36f, 0.11f, 0.20f, 0.22f },  { 0.60f, 0.21f, 0.17f, 0.18f },
                                    { 0.80f, 0.30f, 0.12f, 0.12f } };
  float slim[7][4];
  static const float rise[7] = { 0, 0.05f, 0.03f, 0.10f, 0.28f, 0.42f, 0.48f };
  for (int i = 0; i < 7; i++) {
    slim[i][0] = thin[i][0];
    slim[i][1] = thin[i][1] + rise[i] * sits + (i == 2 || i == 3 ? arch : 0);
    slim[i][2] = thin[i][2];
    slim[i][3] = thin[i][3];
  }
  Hull(f, hare ? slim : body, 7, sides, back, belly, 0.85f);
  if (hare)
    for (float x : { -1.0f, 1.0f }) {
      // the haunches are the largest part of it
      static const float thigh[5][4] = { { -1, 0, 0.12f, 0.15f },
                                         { -0.55f, 0.04f, 0.50f, 0.78f },
                                         { 0.05f, 0.05f, 0.58f, 0.92f },
                                         { 0.62f, -0.10f, 0.42f, 0.60f },
                                         { 1.0f, -0.28f, 0.10f, 0.14f } };
      Frame q = f;
      q.at = f.To(x * 0.20f, 0.02f + 0.04f * sits, -0.56f);
      q.s = s * 0.36f;
      Hull(q, thigh, 5, sides, back, MixP(back, belly, 0.35f), 0.88f);
    }
  Frame h = f;
  h.at = f.To(0, 0.24f + 0.50f * sits + 0.015f * sinf(b.age * 9), 0.74f - 0.06f * sits);
  h.s = s * (hare ? 0.27f : squirrel ? 0.30f : 0.33f);
  static const float head[6][4] = { { -0.9f, 0, 0.15f, 0.15f },      { -0.5f, 0.05f, 0.72f, 0.70f }, { 0, 0.05f, 0.80f, 0.76f },
                                    { 0.55f, -0.10f, 0.52f, 0.50f }, { 1.0f, -0.22f, 0.24f, 0.24f }, { 1.12f, -0.24f, 0.06f, 0.06f } };
  Hull(h, head, 6, sides, back, MixP(back, belly, 0.6f), 0.85f);
  Eyes(h, 0.68f, 0.24f, 0.25f, hare ? 0.17f : 0.16f);
  const float ear = hare ? 1.9f : squirrel ? 0.75f : 0.62f, wide = hare ? 0.26f : 0.34f, lay = hare ? 0.35f + 0.8f * run : 0.15f;
  for (float x : { -1.0f, 1.0f }) {
    const P3 r = h.To(x * 0.42f, 0.55f, -0.18f), t = h.To(x * (0.55f + 0.1f * ear), 0.55f + ear * cosf(lay), -0.25f - ear * sinf(lay)),
             n = h.Way({ x * 0.4f, 0.1f, 1 });
    if (hare) {
      const P3 m = MixP(r, t, 0.45f);
      Limb(r, m, wide * h.s * 0.55f, wide * h.s * 0.95f, back, 0.85f);
      Limb(m, t, wide * h.s * 0.95f, wide * h.s * 0.15f, back * 0.75f, 0.85f);
    } else Flat(r - h.x * (wide * h.s), t, r + h.x * (wide * h.s), n, MixP(back, { 0.5f, 0.32f, 0.26f }, 0.35f), back);
  }
  if (squirrel) {
    // the tail is as large as the rest of it
    Frame t = f;
    const float up_ = climbs ? 0.15f : 1.0f - 0.65f * run;
    t.at = f.To(0, 0.10f, -0.95f);
    t.z = UnitP(f.y * up_ - f.z * (1.05f - up_ * 0.75f));
    t.y = UnitP(CrossP(t.z, f.x));
    t.x = CrossP(t.y, t.z);
    static const float bush[6][4] = { { 0, 0, 0.07f, 0.07f },        { 0.3f, 0, 0.21f, 0.18f },       { 0.75f, 0.05f, 0.29f, 0.22f },
                                      { 1.2f, 0.02f, 0.27f, 0.20f }, { 1.55f, -0.10f, 0.17f, 0.14f }, { 1.72f, -0.18f, 0.03f, 0.03f } };
    Hull(t, bush, 6, sides, back * 1.15f, back, 0.95f);
  } else if (hare) {
    Frame t = f;
    t.at = f.To(0, 0.20f, -0.98f);
    t.s = s * 0.15f;
    static const float ball[4][4] = { { -1, 0, 0.1f, 0.1f }, { -0.4f, 0, 0.9f, 0.9f }, { 0.4f, 0, 0.9f, 0.9f }, { 1, 0, 0.1f, 0.1f } };
    Hull(t, ball, 4, 6, back * 0.4f, { 0.75f, 0.72f, 0.66f }, 0.9f);
  } else {
    P3 p = f.To(0, 0, -0.95f);
    for (int i = 1; i <= 5; i++) {
      const P3 q = f.To(0.16f * sinf(b.age * 3 + i * 0.9f + b.phase) * i * 0.35f, -0.18f + 0.03f * i, -0.95f - i * 0.30f);
      Limb(p, q, s * 0.055f * (1.15f - i * 0.17f), s * 0.055f * (1.0f - i * 0.17f), { 0.36f, 0.25f, 0.21f });
      p = q;
    }
  }
  for (int i = 0; i < 4; i++) {
    const float x = i & 1 ? 1.0f : -1.0f, front = i < 2 ? 1.0f : 0.0f,
                swing = hare || squirrel ? sinf(stride + (front > 0 ? 0 : 2.6f) + x * 0.2f) : sinf(stride * 1.6f + (i == 0 || i == 3 ? 0 : 3.14f));
    const float reach = swing * run * (hare || squirrel ? 0.55f : 0.24f), down = -0.30f - (hare || squirrel ? 0.0f : 0);
    const P3 hip = front > 0 ? f.To(x * 0.17f, 0.02f + 0.18f * sits, 0.42f) : f.To(x * 0.28f, 0.0f, -0.55f),
             foot = front > 0 ? f.To(x * 0.15f, down + 0.12f * bound, 0.46f + reach) : f.To(x * 0.27f, down + 0.10f * bound, -0.50f + reach);
    if (front <= 0) Limb(hip, foot + f.z * (s * (hare ? 0.16f : 0.10f)), s * 0.14f, s * 0.05f, back, 0.85f);
    else Limb(hip, foot, s * 0.075f, s * 0.04f, back, 0.85f);
    Limb(foot, foot + f.z * (s * (front > 0 ? 0.10f : hare ? 0.40f : 0.20f)), s * 0.045f, s * 0.03f, MixP(back, belly, 0.4f));
  }
}
static void DrawInsectLegs(const Frame& f, float phase, int pairs, float reach, float high, float thick, P3 c, float spread = 0.55f) {
  for (int i = 0; i < pairs; i++)
    for (float x : { -1.0f, 1.0f }) {
      const float z = (i - (pairs - 1) * 0.5f) * spread, w = sinf(phase + (i & 1 ? 3.14f : 0) + (x > 0 ? 1.6f : 0)), out = reach * (1 - 0.1f * fabsf(z));
      const P3 a = f.To(x * 0.25f, 0.02f, z * 0.45f), k = f.To(x * out * 0.55f, high + 0.10f * std::max(w, 0.0f), z * 0.95f + w * 0.12f),
               e = f.To(x * out, -0.30f + 0.12f * std::max(w, 0.0f), z * 1.35f + w * 0.26f);
      Limb(a, k, thick * f.s, thick * 0.8f * f.s, c);
      Limb(k, e, thick * 0.8f * f.s, thick * 0.35f * f.s, c);
    }
}
static void Draw(const Beast& b) {
  const float away = LongP(b.at - g_eye), s = b.size * b.shown;
  if (s < 0.05f || away > 4400) return;
  const int sides = away < 350 ? 8 : away < 1100 ? 6 : 5;
  g_shine = b.light;
  switch (b.kind) {
    case BUTTERFLY_:
    case MOTH: {
      // white, sulphur, russet, blue, cream, white, brown
      static const P3 kWings[7] = { { 0.95f, 0.92f, 0.80f }, { 0.95f, 0.88f, 0.16f }, { 0.56f, 0.20f, 0.09f }, { 0.34f, 0.46f, 0.95f },
                                    { 0.95f, 0.80f, 0.32f }, { 0.90f, 0.87f, 0.73f }, { 0.44f, 0.29f, 0.14f } };
      static const P3 kNight[4] = { { 0.36f, 0.29f, 0.20f }, { 0.50f, 0.46f, 0.38f }, { 0.28f, 0.20f, 0.14f }, { 0.42f, 0.36f, 0.24f } };
      const bool moth = b.kind == MOTH;
      Frame f = Flying(b, s, 0.5f);
      if (moth) {
        f.y = b.up;
        f.z = UnitP(b.v - f.y * DotP(b.v, f.y));
        f.x = CrossP(f.y, f.z);
      }
      const float angle = moth ? sinf(b.phase) * 1.0f : (0.30f + 0.98f * sinf(b.phase)) * (1 - b.wings) + 0.22f * b.wings, ca = cosf(angle), sa = sinf(angle);
      const P3 c = moth ? kNight[b.look % 4] : kWings[b.look % 7];
      const float own = (moth ? 7.2f : b.look % 7 + 0.2f) / 10, big = moth                         ? 1.0f
                                                                      : b.look == 4                ? 1.25f
                                                                      : b.look == 3                ? 0.68f
                                                                      : b.look == 1 || b.look == 2 ? 1.05f
                                                                                                   : 0.95f;
      for (float x : { -1.0f, 1.0f }) {
        const P3 out = f.x * (x * ca) + f.y * sa, n = UnitP(f.y * ca - f.x * (x * sa)), z = f.z;
        const P3 q[4] = { f.at + z * (-0.95f * s * big), f.at + z * (0.85f * s * big), f.at + z * (0.85f * s * big) + out * (1.12f * s * big),
                          f.at + z * (-0.95f * s * big) + out * (1.12f * s * big) };
        static const float uv[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } };
        for (int k : { 0, 1, 2, 0, 2, 3 }) Corner3(q[k], n, uv[k][0], uv[k][1], WING, own, c);
      }
      if (away < 700) {
        static const float body[5][4] = { { -0.62f, 0, 0.02f, 0.02f },
                                          { -0.25f, 0, 0.055f, 0.06f },
                                          { 0.10f, 0.01f, 0.095f, 0.10f },
                                          { 0.34f, 0.01f, 0.07f, 0.07f },
                                          { 0.44f, 0.01f, 0.02f, 0.02f } };
        const P3 dark = moth ? c * 0.8f : P3{ 0.06f, 0.05f, 0.045f };
        Hull(f, body, 5, 5, dark, dark * 1.4f, 0.9f);
        for (float x : { -1.0f, 1.0f }) Limb(f.To(x * 0.02f, 0.03f, 0.40f), f.To(x * 0.26f, 0.14f, 0.92f), s * 0.010f, s * (moth ? 0.02f : 0.014f), dark);
      }
      return;
    }
    case BEE: {
      Frame f = Flying(b, s, 0.2f);
      static const float body[8][4] = { { -1, -0.12f, 0.08f, 0.08f },    { -0.75f, -0.08f, 0.40f, 0.38f }, { -0.45f, -0.02f, 0.52f, 0.50f },
                                        { -0.12f, 0.02f, 0.50f, 0.48f }, { 0.12f, 0.05f, 0.44f, 0.44f },   { 0.42f, 0.05f, 0.44f, 0.42f },
                                        { 0.75f, 0, 0.30f, 0.28f },      { 0.92f, -0.03f, 0.08f, 0.08f } };
      static const P3 y{ 0.62f, 0.38f, 0.05f }, d{ 0.035f, 0.028f, 0.022f }, w{ 0.66f, 0.62f, 0.52f }, tints[8] = { w, w, d, y, d, y, d, d };
      Hull(f, body, 8, sides, d, d, 0.95f, tints);
      const float up_ = 0.55f * sinf(b.age * 170);
      for (float x : { -1.0f, 1.0f }) {
        const P3 a = f.To(x * 0.2f, 0.42f, 0.35f), t = f.x * (x * 1.35f * s) + f.y * ((0.35f + up_) * s) - f.z * (0.45f * s),
                 side = UnitP(f.z + f.x * (x * 0.3f)) * (0.30f * s);
        const P3 q[4] = { a - side, a + side, a + t + side, a + t - side };
        static const float uv[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } };
        for (int k : { 0, 1, 2, 0, 2, 3 }) Corner3(q[k], f.y, uv[k][0], uv[k][1], MEMBRANE, 0.5f, { 0.5f, 0.5f, 0.48f });
      }
      return;
    }
    case MIDGES: {
      const P3 x = UnitP(CrossP({ 0, 1, 0 }, g_ahead)), y = CrossP(g_ahead, x);
      for (int k = 0; k < 34; k++) {
        const float a = b.age * (1.1f + k * 0.13f) + k * 2.4f, r = 10 + 26 * fabsf(sinf(b.age * 0.6f + k * 1.7f));
        const P3 at{ b.at.x + cosf(a) * r + 14 * sinf(b.age * 0.5f), b.at.y + 30 * sinf(b.age * (1.6f + k * 0.05f) + k * 2.9f), b.at.z + sinf(a * 0.9f) * r };
        static const float uv[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
        const float q = 0.42f * b.shown;
        for (auto& e : uv) Corner3(at + x * ((e[0] * 2 - 1) * q) + y * ((e[1] * 2 - 1) * q), { 0, 1, 0 }, e[0], e[1], BUZZ, 0, { 0.10f, 0.09f, 0.08f });
      }
      return;
    }
    case STRIDER: {
      const Frame f = Standing(b, s);
      const P3 c{ 0.055f, 0.045f, 0.035f };
      static const float body[4][4] = {
        { -0.8f, 0.35f, 0.03f, 0.03f }, { -0.3f, 0.36f, 0.12f, 0.10f }, { 0.4f, 0.36f, 0.13f, 0.11f }, { 0.85f, 0.34f, 0.04f, 0.04f }
      };
      Hull(f, body, 4, 5, c, c, 0.2f);
      const float push = std::min(LongP(b.v) / 90, 1.0f);
      for (float x : { -1.0f, 1.0f })
        for (int i = 0; i < 2; i++) {
          const float z = i ? 1.5f - push * 1.4f : -1.7f - push * 0.4f;
          const P3 k = f.To(x * 0.95f, 0.75f, z * 0.45f), e = f.To(x * 1.9f, 0.03f, z);
          Limb(f.To(x * 0.1f, 0.36f, i ? 0.15f : -0.1f), k, s * 0.045f, s * 0.035f, c);
          Limb(k, e, s * 0.035f, s * 0.02f, c);
        }
      return;
    }
    case FROG: {
      Frame f = Standing(b, s);
      const bool air = b.state == LEAP;
      if (air) f = Flying(b, s, 0.8f);
      const P3 back = (b.look % 3 == 0   ? P3{ 0.25f, 0.18f, 0.085f }
                       : b.look % 3 == 1 ? P3{ 0.13f, 0.24f, 0.055f }
                                         : P3{ 0.19f, 0.22f, 0.075f }),
               belly{ 0.55f, 0.53f, 0.36f };
      f.at = f.at + f.y * (s * 0.32f);
      if (!air) {
        const P3 z = UnitP(f.z + f.y * 0.35f);
        f.y = UnitP(f.y - f.z * 0.35f);
        f.z = z;
      }
      const float throat = air ? 0 : 0.05f * std::max(sinf(b.age * 5), 0.0f);
      const float body[7][4] = { { -0.95f, -0.05f, 0.08f, 0.06f },        { -0.60f, 0, 0.36f, 0.24f },
                                 { -0.15f, 0.04f, 0.50f, 0.34f },         { 0.25f, 0.04f, 0.46f, 0.31f + throat },
                                 { 0.60f, 0.04f, 0.40f, 0.23f + throat }, { 0.88f, 0, 0.24f, 0.13f },
                                 { 0.96f, -0.01f, 0.06f, 0.04f } };
      Hull(f, body, 7, sides, back, belly, 0.3f);
      Eyes(f, 0.27f, 0.27f, 0.48f, 0.13f, { 0.05f, 0.04f, 0.01f });
      for (float x : { -1.0f, 1.0f }) {
        const float o = air ? 1.0f : 0.0f;
        const P3 hip = f.To(x * 0.30f, -0.05f, -0.60f), knee = f.To(x * (0.70f - 0.30f * o), 0.05f, 0.05f - 1.15f * o),
                 heel = f.To(x * (0.52f - 0.2f * o), -0.28f, -0.62f - 1.35f * o), toe = f.To(x * (0.78f - 0.35f * o), -0.36f, -0.10f - 2.5f * o);
        Limb(hip, knee, s * 0.15f, s * 0.10f, back, 0.3f);
        Limb(knee, heel, s * 0.10f, s * 0.05f, back, 0.3f);
        Limb(heel, toe, s * 0.055f, s * 0.07f, back * 0.9f, 0.3f);
        const P3 sh = f.To(x * 0.36f, -0.08f, 0.38f), hand = f.To(x * (0.52f - 0.15f * o), air ? -0.25f : -0.55f, 0.58f - 0.5f * o);
        Limb(sh, hand, s * 0.09f, s * 0.05f, back, 0.3f);
      }
      return;
    }
    case FISH_: {
      const Frame f = Flying(b, s, 1);
      static const float body[7][4] = { { -0.80f, 0, 0.03f, 0.10f }, { -0.50f, 0, 0.08f, 0.15f },     { 0, 0, 0.16f, 0.28f },
                                        { 0.40f, 0, 0.17f, 0.27f },  { 0.75f, -0.01f, 0.12f, 0.18f }, { 0.95f, -0.02f, 0.05f, 0.07f },
                                        { 1, -0.02f, 0.01f, 0.01f } };
      Hull(f, body, 7, 7, { 0.15f, 0.19f, 0.17f }, { 0.72f, 0.74f, 0.70f }, 0.25f);
      const float w = 0.25f * sinf(b.age * 30);
      for (float y : { -1.0f, 1.0f })
        Flat(f.To(0, 0, -0.75f), f.To(w, y * 0.38f, -1.25f), f.To(w * 0.6f, 0, -1.02f), f.x, { 0.20f, 0.23f, 0.21f }, { 0.28f, 0.30f, 0.27f }, FUR, 0.2f);
      Eyes(f, 0.125f, 0.04f, 0.74f, 0.045f);
      return;
    }
    case HOPPER: {
      Frame f = b.state == LEAP ? Flying(b, s, 1) : Standing(b, s);
      const P3 c = b.own < 0.6f ? P3{ 0.24f, 0.36f, 0.07f } : P3{ 0.33f, 0.25f, 0.12f };
      f.at = f.at + f.y * (s * 0.38f);
      static const float body[6][4] = { { -1.1f, 0.02f, 0.04f, 0.05f }, { -0.5f, 0, 0.13f, 0.16f }, { 0.2f, 0, 0.17f, 0.21f },
                                        { 0.6f, 0.03f, 0.16f, 0.22f },  { 0.9f, 0, 0.11f, 0.17f },  { 1, -0.03f, 0.03f, 0.05f } };
      Hull(f, body, 6, 5, c, c * 1.2f, 0.2f);
      for (float x : { -1.0f, 1.0f }) {
        const float o = b.state == LEAP ? 1.0f : 0.0f;
        const P3 hip = f.To(x * 0.17f, 0.02f, 0), knee = f.To(x * 0.38f, 0.62f - 0.6f * o, -0.72f), foot = f.To(x * 0.36f, -0.36f, -0.45f - 1.35f * o);
        Limb(hip, knee, s * 0.10f, s * 0.045f, c);
        Limb(knee, foot, s * 0.035f, s * 0.025f, c * 0.8f);
        Limb(f.To(x * 0.12f, -0.05f, 0.5f), f.To(x * 0.42f, -0.36f, 0.75f), s * 0.03f, s * 0.02f, c);
        Limb(f.To(x * 0.06f, 0.10f, 0.95f), f.To(x * 0.45f, 0.45f, 1.9f), s * 0.012f, s * 0.008f, c * 0.6f);
        if (o > 0)
          Flat(f.To(x * 0.1f, 0.2f, 0.4f), f.To(x * 1.5f, 0.35f + 0.3f * sinf(b.age * 90), 0.1f), f.To(x * 0.4f, 0.2f, -0.9f), f.y, c, { 0.55f, 0.30f, 0.24f },
               MEMBRANE, 0.5f);
      }
      return;
    }
    case CRAB: {
      Frame f = Standing(b, s);
      f.at = f.at + f.y * (s * 0.38f);
      const P3 shell = b.look % 3 == 0   ? P3{ 0.50f, 0.155f, 0.06f }
                       : b.look % 3 == 1 ? P3{ 0.42f, 0.25f, 0.12f }
                                         : P3{ 0.30f, 0.29f, 0.20f },
               pale{ 0.70f, 0.56f, 0.40f };
      static const float body[6][4] = { { -0.62f, 0, 0.45f, 0.07f },    { -0.40f, 0.02f, 0.78f, 0.20f }, { 0, 0.03f, 1.0f, 0.27f },
                                        { 0.32f, 0.02f, 0.92f, 0.23f }, { 0.52f, 0, 0.62f, 0.12f },      { 0.58f, 0, 0.4f, 0.04f } };
      Hull(f, body, 6, sides + 2, shell, pale, 0.3f);
      DrawInsectLegs(f, b.phase * 3.2f, 4, 1.75f, 0.32f, 0.075f, shell * 0.9f, 0.42f);
      for (float x : { -1.0f, 1.0f }) {
        const float open = 0.10f + 0.10f * std::max(sinf(b.age * 1.7f + x + b.own * 9), 0.0f), up_ = b.state == FLEE ? 0.35f : 0.05f;
        const P3 e = f.To(x * 1.05f, 0.05f + up_, 0.85f), w = f.To(x * 0.62f, 0.02f + up_, 1.15f);
        Limb(f.To(x * 0.72f, 0, 0.38f), e, s * 0.12f, s * 0.13f, shell);
        Limb(e, w, s * 0.15f, s * 0.21f, shell);
        Limb(w, f.To(x * 0.34f, 0.02f + up_ + open, 1.48f), s * 0.15f, s * 0.02f, shell);
        Limb(w, f.To(x * 0.30f, -0.03f + up_ - open, 1.42f), s * 0.13f, s * 0.02f, MixP(shell, pale, 0.4f));
        const P3 stalk = f.To(x * 0.22f, 0.40f, 0.56f);
        Limb(f.To(x * 0.20f, 0.10f, 0.50f), stalk, s * 0.035f, s * 0.035f, pale * 0.7f);
        Frame q = f;
        q.at = stalk;
        q.s = s * 0.07f;
        static const float ball[3][4] = { { -1, 0, 0.1f, 0.1f }, { 0, 0, 1, 1 }, { 1, 0, 0.1f, 0.1f } };
        Hull(q, ball, 3, 5, { 0.01f, 0.01f, 0.01f }, { 0.01f, 0.01f, 0.01f }, 0.1f);
      }
      return;
    }
    case LIZARD: {
      Frame f = Standing(b, s);
      f.at = f.at + f.y * (s * 0.13f);
      const P3 c = b.own < 0.5f ? P3{ 0.24f, 0.21f, 0.12f } : P3{ 0.17f, 0.26f, 0.10f }, belly{ 0.55f, 0.50f, 0.34f };
      const float w = b.phase * 1.7f;
      // it bends from side to side
      P3 p = f.To(0.10f * sinf(w), 0, -0.42f);
      for (int i = 1; i <= 6; i++) {
        const P3 q = f.To(0.17f * sinf(w - i * 0.75f), -0.05f, -0.42f - i * 0.27f);
        Limb(p, q, s * 0.105f * (1.12f - i * 0.16f), s * 0.105f * (0.97f - i * 0.16f), c, 0.3f);
        p = q;
      }
      static const float body[8][4] = { { -0.50f, 0, 0.09f, 0.08f },    { -0.25f, 0.01f, 0.155f, 0.12f }, { 0.10f, 0.01f, 0.165f, 0.13f },
                                        { 0.40f, 0.02f, 0.12f, 0.10f }, { 0.52f, 0.04f, 0.11f, 0.09f },   { 0.70f, 0.05f, 0.14f, 0.10f },
                                        { 0.90f, 0.04f, 0.09f, 0.06f }, { 1.0f, 0.03f, 0.03f, 0.02f } };
      Hull(f, body, 8, sides, c, belly, 0.35f);
      Eyes(f, 0.105f, 0.09f, 0.76f, 0.032f);
      for (int i = 0; i < 4; i++) {
        const float x = i & 1 ? 1.0f : -1.0f, z = i < 2 ? 0.36f : -0.32f, g = sinf(w * 1.4f + (i == 0 || i == 3 ? 0 : 3.14f)) * 0.15f;
        const P3 k = f.To(x * 0.34f, 0.06f, z + g * 0.5f), e = f.To(x * 0.44f, -0.12f, z + 0.10f + g);
        Limb(f.To(x * 0.12f, 0, z), k, s * 0.05f, s * 0.04f, c);
        Limb(k, e, s * 0.04f, s * 0.025f, c);
      }
      return;
    }
    case BEETLE:
    case SPIDER: {
      Frame f = Standing(b, s);
      const bool spider = b.kind == SPIDER;
      f.at = f.at + f.y * (s * (spider ? 0.55f : 0.34f));
      const P3 c = spider ? P3{ 0.055f, 0.045f, 0.040f } : b.own < 0.5f ? P3{ 0.030f, 0.035f, 0.060f } : P3{ 0.055f, 0.110f, 0.040f };
      static const float beetle[7][4] = { { -1, -0.05f, 0.10f, 0.08f },   { -0.65f, 0.02f, 0.42f, 0.32f }, { -0.10f, 0.05f, 0.52f, 0.40f },
                                          { 0.30f, 0.03f, 0.44f, 0.33f }, { 0.55f, 0, 0.32f, 0.24f },      { 0.80f, -0.03f, 0.24f, 0.17f },
                                          { 0.95f, -0.05f, 0.06f, 0.05f } };
      static const float spin[7][4] = { { -1.05f, 0.06f, 0.08f, 0.08f }, { -0.80f, 0.12f, 0.36f, 0.33f }, { -0.45f, 0.13f, 0.42f, 0.38f },
                                        { -0.10f, 0.04f, 0.14f, 0.13f }, { 0.15f, 0.02f, 0.27f, 0.20f },  { 0.42f, 0, 0.20f, 0.15f },
                                        { 0.55f, -0.02f, 0.05f, 0.05f } };
      Hull(f, spider ? spin : beetle, 7, sides, c, c * 0.7f, spider ? 0.9f : 0.15f);
      DrawInsectLegs(f, b.phase * 2.6f, spider ? 4 : 3, spider ? 1.9f : 0.95f, spider ? 0.62f : 0.12f, spider ? 0.055f : 0.05f, c, spider ? 0.62f : 0.55f);
      return;
    }
    case BAT: {
      const Frame f = Flying(b, s, 0.5f);
      const P3 c{ 0.075f, 0.055f, 0.045f }, skin{ 0.045f, 0.034f, 0.030f };
      static const float body[6][4] = { { -0.8f, 0, 0.05f, 0.05f },    { -0.4f, 0, 0.26f, 0.24f },     { 0.1f, 0.02f, 0.32f, 0.30f },
                                        { 0.5f, 0.08f, 0.24f, 0.24f }, { 0.80f, 0.10f, 0.17f, 0.17f }, { 0.96f, 0.08f, 0.05f, 0.05f } };
      Hull(f, body, 6, 5, c, c * 1.3f, 0.9f);
      const float st = sinf(b.phase), be = cosf(b.phase) * 0.6f;
      for (float x : { -1.0f, 1.0f }) {
        Flat(f.To(x * 0.10f, 0.22f, 0.62f), f.To(x * 0.26f, 0.62f, 0.60f), f.To(x * 0.24f, 0.16f, 0.60f), f.z, c, c);
        const float h1 = 0.1f + st * 0.75f, h2 = h1 + (st - be) * 0.85f;
        const P3 a = f.To(x * 0.2f, 0.1f, 0.35f), a2 = f.To(x * 0.15f, 0, -0.75f), w = f.To(x * 1.25f, h1, 0.75f), t = f.To(x * 2.9f, h2, 0.15f),
                 m1 = f.To(x * 2.0f, h2 * 0.6f + h1 * 0.4f, -0.75f), m2 = f.To(x * 1.05f, h1 * 0.8f, -0.85f), n = UnitP(CrossP(w - a, a2 - a) * -x);
        Flat(a, w, m2, n, skin, skin * 1.3f);
        Flat(a, m2, a2, n, skin, skin * 1.3f);
        Flat(w, t, m1, n, skin, skin * 1.3f);
        Flat(w, m1, m2, n, skin * 1.2f, skin);
      }
      return;
    }
    case MOUSE:
    case RAT:
    case HARE:
    case SQUIRREL: DrawBeast4(b, s, sides); return;
    default: DrawBird(b, s, sides);
  }
}

// ---------------------------------------------------------------- for tests: ZVISUALS_ZOO=1 puts all of them in rows in front of the player
// for tests: a flock on the ground, see ZVISUALS_FLOCK
void Life_Flock(const float at[3]) {
  int made = 0;
  for (int i = 0; i < 11; i++) {
    const P3 on{ at[0] + R(-170, 170), at[1], at[2] + R(-170, 170) };
    SceneHit h;
    if (!Down(on + P3{ 0, 150, 0 }, 400, h)) continue;
    Ground g{ { h.at[0], h.at[1], h.at[2] }, { h.n[0], h.n[1], h.n[2] }, h.land, h.light };
    Beast& b = Born(i < 7 ? SONGBIRD : PIGEON, g.at, &g);
    b.look = 0;
    b.group = i < 7 ? 2000 : 2001;
    b.state = REST;
    b.shown = 1;
    b.until = R(0.5f, 3);
    b.home = b.goal = g.at;
    b.turn = b.want = R(0, 6.28f);
    made++;
  }
  Log("TEST flock: %d birds", made);
}
static bool Zoo() {
  static const bool on = GetEnvironmentVariableA("ZVISUALS_ZOO", nullptr, 0) > 0;
  return on;
}
void Life_Zoo(const float at[3], const float ahead[3], const float side[3]) {
  if (!Zoo()) return;
  static bool done = false;
  if (done) return;
  done = true;
  g_beasts.clear();
  const P3 a{ ahead[0], 0, ahead[2] }, x{ side[0], 0, side[2] };
  struct Row {
    int line, kind, look;
  } static const row[] = { { 0, BUTTERFLY_, 0 }, { 0, BUTTERFLY_, 1 }, { 0, BUTTERFLY_, 2 }, { 0, BUTTERFLY_, 3 }, { 0, BUTTERFLY_, 4 }, { 0, BUTTERFLY_, 5 },
                           { 0, BUTTERFLY_, 6 }, { 0, MOTH, 1 },       { 0, BEE, 0 },        { 1, MOUSE, 0 },      { 1, CRAB, 0 },       { 1, LIZARD, 0 },
                           { 1, FROG, 1 },       { 1, HOPPER, 0 },     { 1, BEETLE, 0 },     { 1, SPIDER, 0 },     { 1, STRIDER, 0 },    { 1, FISH_, 0 },
                           { 2, SONGBIRD, 0 },   { 2, SONGBIRD, 1 },   { 2, SONGBIRD, 2 },   { 2, SONGBIRD, 6 },   { 2, RAT, 0 },        { 2, SQUIRREL, 0 },
                           { 2, PIGEON, 0 },     { 2, BAT, 0 },        { 3, HARE, 0 },       { 3, GULL, 0 },       { 3, RAVEN, 0 },      { 3, GULL, 1 },
                           { 3, CRAB, 1 } };
  static const float gap[4] = { 13, 17, 30, 75 };
  int in[4] = {}, all[4] = {};
  for (const Row& r : row) all[r.line]++;
  for (int i = 0; i < (int)(sizeof(row) / sizeof(row[0])); i++) {
    const Row& r = row[i];
    // each row stands on a line of its own, 6 m apart
    const P3 on = P3{ at[0], at[1], at[2] } + a * (r.line * 60.0f) + x * ((in[r.line]++ - (all[r.line] - 1) * 0.5f) * gap[r.line]);
    SceneHit h;
    if (!Down(on + P3{ 0, 100, 0 }, 400, h)) continue;
    Ground g{ { h.at[0], h.at[1], h.at[2] }, { h.n[0], h.n[1], h.n[2] }, h.land, h.light };
    Beast& b = Born(r.kind, g.at, &g);
    b.look = r.look;
    b.tame = true;
    b.shown = 1;
    b.state = REST;
    b.group = 1000 + i;
    b.turn = b.want = atan2f(-a.x, -a.z) + 0.95f;
    b.age = i * 0.37f;
    if (b.kind == BUTTERFLY_ || b.kind == MOTH || b.kind == BEE) {
      b.at.y += 26;
      b.up = UnitP(P3{ 0, 1, 0 } - a * 0.9f);
      b.v = Facing(b.turn) * 100.0f;
    }
    if (b.kind == FISH_ || b.kind == BAT || (b.kind == GULL && r.look == 1)) {
      b.at.y += b.kind == GULL ? 45 : 14;
      b.state = b.kind == GULL ? CIRCLE : LEAP;
      b.wings = 1;
      b.v = Facing(b.turn) * 100.0f;
    }
  }
  Log("TEST zoo: %d animals", (int)g_beasts.size());
}

bool g_lifeRests = false;
void Life_Frame(const Place& place, const Lamps& lamps) {
  if (g_lifeRests) return;
  if (g_set.life <= 0) {
    if (!Zoo()) g_beasts.clear();
    return;
  }
  static double last = 0;
  const double now = Marks_Time();
  const float dt = (float)std::clamp(now - last, 0.0, 0.05);
  last = now;
  if (g_lifeWorld != Scene_Known()) {
    g_lifeWorld = Scene_Known();
    if (!Zoo()) g_beasts.clear();
    g_land.clear();
    g_edges.clear();
    g_frights.clear();
    g_landNext = 0;
  }
  if (!g_lifeWorld) return;
  const P3 was_ = g_eye;
  g_eye = { place.world[0][3], place.world[1][3], place.world[2][3] };
  if (dt > 0.001f) {
    const P3 v{ (g_eye.x - was_.x) / dt, 0, (g_eye.z - was_.z) / dt };
    if (LongP(v) < 1500) g_going = g_going + (v - g_going) * std::min(dt * 1.5f, 1.0f);
  }
  g_ahead = { place.world[0][2], place.world[1][2], place.world[2][2] };
  g_hour = place.hour;
  g_rainNow_ = place.clouds[1];
  g_open = place.rain[3];
  g_nightNow = NightNow();
  if (Zoo()) {
    for (Beast& b : g_beasts) {
      b.age += dt;
      if (b.kind == BUTTERFLY_ || b.kind == MOTH || b.kind == BAT) b.phase = b.kind != BAT && b.look % 2 == 0 ? -0.35f : 0.9f;
    }
    return;
  }
  g_peopleCount = Scene_Feet(&g_eye.x, g_people, g_hurry);
  g_edges.erase(std::remove_if(g_edges.begin(), g_edges.end(), [&](const Ground& g) { return LongP(g.at - g_eye) > 3600; }), g_edges.end());
  LookAround(g_eye, g_open);
  Spawn(lamps, place);
  // grasshoppers jump up where somebody walks through a meadow
  if (g_share[LAND_MEADOW] > 0.2f && g_hour > 8 && g_hour < 20.5f && g_rainNow_ < 0.2f && g_open > 0.5f)
    for (int i = 0; i < std::min(g_peopleCount, 3); i++)
      if (g_hurry[i] > 0.25f && LifeChance() < dt * 0.9f * g_set.life) {
        const float a = R(0, 6.28f);
        SceneHit h;
        if (!Down(P3{ g_people[i][0] + cosf(a) * 120, g_people[i][1] + 80, g_people[i][2] + sinf(a) * 120 }, 240, h) || !h.grassy) continue;
        const Ground g{ { h.at[0], h.at[1], h.at[2] }, { h.n[0], h.n[1], h.n[2] }, h.land, h.light };
        Beast& b = Born(HOPPER, g.at + P3{ 0, 12, 0 }, &g);
        b.shown = 1;
        b.turn = b.want = a + R(-0.7f, 0.7f);
        b.v = Facing(b.turn) * R(150, 230) + P3{ 0, R(210, 320), 0 };
        b.state = LEAP;
        b.phase = 0;
      }
  Watch watch("life");
  for (size_t i = 0; i < g_beasts.size(); i++) {
    Beast& b = g_beasts[i];
    b.age += dt;
    switch (b.kind) {
      case BUTTERFLY_:
      case BEE: Butterfly_(b, dt); break;
      case MOTH: Moth_(b, dt); break;
      case SONGBIRD:
      case GULL:
      case RAVEN:
      case PIGEON: Bird(b, dt); break;
      case BAT: Bat_(b, dt); break;
      case MIDGES:
      case STRIDER:
      case FROG:
      case FISH_:
      case HOPPER: Small(b, dt); break;
      default: Runner(b, dt);
    }
    // small ones that nobody needs any more go when nobody looks, or far away
    const float away = LongP(b.at - g_eye), most = b.kind >= SONGBIRD && b.kind <= PIGEON                                                      ? 4400.0f
                                                   : b.kind == HARE                                                                            ? 3300.0f
                                                   : b.kind == RAT || b.kind == SQUIRREL || b.kind == BAT || b.kind == MOTH || b.kind == FISH_ ? 2600.0f
                                                   : InView(b.at)                                                                              ? 1900.0f
                                                                                                                                               : 1300.0f;
    const bool birdAway = b.state == FLY && b.kind != BAT,
               fades = b.leaves && !birdAway && b.state != CLIMB && b.state != LEAP && (b.state != FLEE || away > 1500 || b.kind == MOUSE || b.kind == RAT);
    b.shown += ((fades && (b.age > 1.5f) ? -0.55f : 2.0f) * dt);
    b.shown = std::min(b.shown, 1.0f);
    if (away > most || b.shown <= 0 || b.age > 1e5f) {
      g_beasts[i] = g_beasts.back();
      g_beasts.pop_back();
      i--;
    }
  }
  // more than the hour or the weather allows: some leave
  static double thin = 0;
  if (now - thin > 1.5) {
    thin = now;
    float have[KINDS] = {};
    for (Beast& b : g_beasts) {
      if (b.leaves) continue;
      have[b.kind] += 1;
      if (b.kind == MOTH) {
        if (g_hour > 5 && g_hour < 20.3f) b.leaves = true;
        continue;
      }
      if (b.kind == RAVEN || b.kind == FISH_ || b.kind == HOPPER) continue;
      if (have[b.kind] > g_wanted_[b.kind] * 1.6f + 3) {
        b.leaves = true;
        if (b.kind >= SONGBIRD && b.kind <= PIGEON) {
          b.state = FLY;
          b.goal = Facing(R(0, 6.28f));
        }
      }
    }
    if (LifeTest()) {
      // what lives in the open must not be seen in houses
      std::string in;
      for (const Beast& b : g_beasts)
        if ((b.kind == BUTTERFLY_ || b.kind == BEE || (b.kind >= SONGBIRD && b.kind <= PIGEON)) && !UnderSky(b.at)) {
          char t[48];
          sprintf_s(t, " %s %.0fm", kBeasts[b.kind], LongP(b.at - g_eye) / 100);
          if (in.size() < 600) in += t;
        }
      Log("TEST under a roof:%s", in.c_str());
      std::string s;
      for (int k = 0; k < KINDS; k++)
        if (have[k] > 0 || g_wanted_[k] > 0.5f) {
          char t[64];
          sprintf_s(t, " %s %.0f/%.1f", kBeasts[k], have[k], g_wanted_[k]);
          s += t;
        }
      std::string v;
      for (const Beast& b : g_beasts) {
        const P3 d = b.at - g_eye;
        if (DotP(UnitP(d), g_ahead) < 0.72f) continue;
        char t[48];
        sprintf_s(t, " %s %.0fm", kBeasts[b.kind], LongP(d) / 100);
        if (v.size() < 600) v += t;
      }
      Log("TEST in view:%s", v.c_str());
      // what a person can really see: large enough on a screen that is 1440 high, nothing before it, and not in the grass
      static float seen[KINDS] = {}, times = 0;
      times += 1;
      int now_[KINDS] = {};
      for (const Beast& b : g_beasts) {
        const P3 d = b.at + P3{ 0, b.size * 0.4f, 0 } - g_eye;
        const float far_ = LongP(d);
        SceneHit h;
        if (DotP(UnitP(d), g_ahead) < 0.72f || b.shown < 0.5f || b.kind != MIDGES && b.size * 2 / far_ * 1150 < 14) continue;
        const P3 way = d * 0.97f, down{ 0, -60, 0 }, from = b.at + P3{ 0, 20, 0 };
        if (Scene_Trace(&g_eye.x, &way.x, h, false, true)) continue;
        const bool air = b.state == FLY || b.state == LANDING || b.state == CIRCLE || b.kind == BUTTERFLY_ || b.kind == BEE || b.kind == MOTH ||
                         b.kind == MIDGES || b.kind == BAT;
        if (!air && b.size < 12 && Scene_Trace(&from.x, &down.x, h, true) && h.grassy) continue;
        now_[b.kind]++;
      }
      std::string t_;
      for (int k = 0; k < KINDS; k++) {
        seen[k] += now_[k];
        if (seen[k] > 0) {
          char t[64];
          sprintf_s(t, " %s %.1f", kBeasts[k], seen[k] / times);
          t_ += t;
        }
      }
      Log("TEST really seen, mean of %.0f:%s", times, t_.c_str());
      Log("TEST life at %.1f h: meadow %.2f forest %.2f sand %.2f earth %.2f rock %.2f swamp %.2f snow %.2f house %.2f wood %.2f water %.2f, %d shores;%s",
          g_hour, g_share[1], g_share[2], g_share[3], g_share[4], g_share[5], g_share[6], g_share[7], g_share[8], g_share[9], g_share[10], (int)g_edges.size(),
          s.c_str());
    }
  }
}
void Life_Shapes(const Place&, std::vector<ClutterPoint>& solid, std::vector<ClutterPoint>& veil) {
  g_solidTo = &solid;
  g_veilTo = &veil;
  for (const Beast& b : g_beasts) {
    const P3 d = b.at - g_eye;
    if (DotP(d, g_ahead) < -60) continue;
    Draw(b);
    // a soft shadow where it touches the ground
    const bool on = b.state == REST || b.state == GO || b.state == FLEE || b.state == LEAP;
    if (on && b.kind != BUTTERFLY_ && b.kind != BEE && b.kind != MOTH && b.kind != MIDGES && b.kind != STRIDER && b.kind != FISH_ && LongP(d) < 1600) {
      const float up_ = std::max(b.at.y - b.ground, 0.0f);
      Shadow_({ b.at.x, b.ground, b.at.z }, b.up, b.size * b.shown * 0.95f, 0.55f / (1 + up_ * 0.05f));
    }
  }
}

}  // namespace ENGINE
