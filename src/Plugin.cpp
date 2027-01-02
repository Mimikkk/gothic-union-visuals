// zVisuals - a clearer and nicer picture for Gothic, Gothic II and The Chronicles of Myrtana: Archolos.
//
//   Light.cpp   nights with moonlight
//   Post.cpp    a shader over the world, before the interface is drawn
//
// F8 switches everything off and on, to compare.

#include <Windows.h>
#include <Union/Hook.h>
#include <ZenGin/zGothicAPI.h>
#include "Engine.h"
#include <algorithm>
#include <fstream>
#include <intrin.h>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
#include "Visuals.h"
#include "Post11.h"
#include "Scene.h"
#include "Marks.h"
#include "Traces.h"
#include "Dents.h"
#include "Hang11.h"
#include "Impact.h"
#include "Life.h"
#include "Profile.h"

namespace ENGINE {

Settings g_set;
Settings g_wanted;

void Log(const char* format, ...) {
  static std::string path = [] {
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string s = exe;
    s = s.substr(0, s.find_last_of("/\\") + 1) + "zVisuals.log";
    // one file for each start of the game, and that of the start before
    MoveFileExA(s.c_str(), (s.substr(0, s.size() - 4) + "-before.log").c_str(), MOVEFILE_REPLACE_EXISTING);
    DeleteFileA(s.c_str());
    return s;
  }();
  FILE* f = fopen(path.c_str(), "ab");
  if (!f) return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  fprintf(f, "%02d:%02d:%02d  ", t.wHour, t.wMinute, t.wSecond);
  va_list a;
  va_start(a, format);
  vfprintf(f, format, a);
  va_end(a);
  fputs("\r\n", f);
  fclose(f);
}

// Missing entries are added by the game
static void ReadSettings() {
  static bool done = false;
  if (done || !zoptions) return;
  done = true;
  const zSTRING section("VISUALS");
  // for tests: ZVISUALS_SET=Relief=0;Glow=50 without touching the settings of the player
  char over[700] = ";";
  GetEnvironmentVariableA("ZVISUALS_SET", over + 1, sizeof(over) - 1);
  for (char& c : over)
    if (c == '|') c = ';';
  auto percent = [&](const char* key, int usual = 100) {
    const std::string name = std::string(";") + key + "=";
    if (const char* found = strstr(over, name.c_str())) return atoi(found + name.size()) / 100.0f;
    return std::clamp(zoptions->ReadInt(section, key, usual), 0, 200) / 100.0f;
  };
  g_wanted.on = zoptions->ReadInt(section, "Enabled", 1) != 0;
  g_wanted.night = percent("NightLight");
  g_wanted.shader = zoptions->ReadInt(section, "Shader", 1) != 0;
  g_wanted.shadows = percent("Shadows");
  g_wanted.clarity = percent("Clarity");
  g_wanted.sharpness = percent("Sharpness");
  g_wanted.colors = percent("Colors");
  g_wanted.glow = percent("Glow");
  g_wanted.edges = percent("SmoothEdges");
  g_wanted.corners = percent("AmbientOcclusion");
  g_wanted.sky = percent("SoftSky");
  g_wanted.rays = percent("SunRays");
  g_wanted.air = percent("SunnyAir");
  g_wanted.lamps = percent("LampLight");
  g_wanted.bounce = percent("ReflectedLight");
  g_wanted.water = percent("Water");
  g_wanted.wet = percent("WetGround");
  g_wanted.mist = percent("MorningMist");
  g_wanted.talk = percent("SoftTalks");
  g_wanted.wind = percent("Wind");
  g_wanted.clouds = percent("Clouds");
#if defined(__G1)
  g_wanted.valley = percent("ValleySky") > 0;
#else
  g_wanted.valley = false;
#endif
  g_wanted.relief = percent("Relief");
  g_wanted.gloss = percent("Gloss");
  g_wanted.skin = percent("Skin");
  g_wanted.materials = percent("Materials");
  g_wanted.contact = percent("ContactShadows");
  g_wanted.fog = percent("ValleyFog");
  g_wanted.ground = percent("GroundShape");
  g_wanted.scale = percent("RenderScale");
  g_wanted.round = percent("RoundBodies");
  g_wanted.waves = percent("Waves");
  g_wanted.clutter = percent("Clutter");
  g_wanted.life = percent("Life");
  g_wanted.wounds = percent("Wounds");
  g_wanted.marks = percent("Marks");
  g_wanted.dents = percent("GroundDamage");
  g_wanted.impact = percent("Impact");
  g_wanted.shake = percent("HitFeel");
  g_wanted.parry = percent("Parry", 0) > 0;
  g_wanted.sunShadows = percent("SunShadows");
  g_wanted.inside = percent("InsideLight");
  g_wanted.glowAir = percent("GlowingAir");
  g_wanted.sparks = percent("Sparks");
  g_wanted.dust = percent("Dust");
  g_wanted.fireflies = percent("Fireflies");
  g_wanted.haze = percent("HeatHaze");
  g_wanted.fireShadows = percent("FireShadows");
  g_wanted.daylight = percent("Exposure", 0);
  g_wanted.beams = percent("SunBeams");
  g_wanted.steady = percent("SmoothOverTime");
  g_wanted.detail = percent("SurfaceDetail");
  g_wanted.view = percent("ViewDistance");
  g_wanted.litter = percent("GroundCover");
  g_wanted.rocks = percent("RockShape");
  g_wanted.grass = percent("Grass");
  g_wanted.grassFar = percent("GrassDistance");
  Log("zVisuals " ZV_VERSION
      ": %s, night %.0f, shader %d (shadows %.0f, clarity %.0f, sharpness %.0f, colors %.0f, glow %.0f, edges %.0f, corners %.0f, sky %.0f, rays %.0f, air %.0f, lamps %.0f, reflected %.0f, water %.0f, wet %.0f, mist %.0f, talks %.0f, wind %.0f, clouds %.0f, relief %.0f, gloss %.0f, sun shadows %.0f, grass %.0f, inside %.0f, glowing air %.0f, sparks %.0f, dust %.0f, fireflies %.0f, haze %.0f, fire shadows %.0f, exposure %.0f, beams %.0f, over time %.0f, detail %.0f, ground cover %.0f)",
      g_wanted.on ? "on" : "off", g_wanted.night * 100, g_wanted.shader, g_wanted.shadows * 100, g_wanted.clarity * 100, g_wanted.sharpness * 100,
      g_wanted.colors * 100, g_wanted.glow * 100, g_wanted.edges * 100, g_wanted.corners * 100, g_wanted.sky * 100, g_wanted.rays * 100, g_wanted.air * 100,
      g_wanted.lamps * 100, g_wanted.bounce * 100, g_wanted.water * 100, g_wanted.wet * 100, g_wanted.mist * 100, g_wanted.talk * 100, g_wanted.wind * 100,
      g_wanted.clouds * 100, g_wanted.relief * 100, g_wanted.gloss * 100, g_wanted.sunShadows * 100, g_wanted.grass * 100, g_wanted.inside * 100,
      g_wanted.glowAir * 100, g_wanted.sparks * 100, g_wanted.dust * 100, g_wanted.fireflies * 100, g_wanted.haze * 100, g_wanted.fireShadows * 100,
      g_wanted.daylight * 100, g_wanted.beams * 100, g_wanted.steady * 100, g_wanted.detail * 100, g_wanted.litter * 100);
}
static int g_testIn = -1;
static void Use(bool on) {
  g_set = g_wanted;
  g_set.on = on;
  if (!on) {
    g_set.night = 0;
    g_set.shader = false;
    g_set.wind = 0;
    g_set.view = 0;
  }
  // Nothing of a fight either: what flies off is drawn by us, and an animal would lose a head that nobody sees
  if (!g_set.shader) g_set.wounds = g_set.marks = g_set.dents = g_set.impact = g_set.shake = 0, g_set.parry = false;
}

// ================================================================ for tests: ZVISUALS_TEST=<hour> sets the time and changes between off and on
static int g_testFrame = 0;
static int TestHour() {
  static const int hour = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_TEST", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  return hour;
}

// ZVISUALS_FILM=0|1: all the time off or on, the camera pans slowly, no pictures are saved. Two films of the same places can be put side by side
static int Film() {
  static const int film = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_FILM", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  return film;
}
// ZVISUALS_WAYS: all places of the way net and what they are tied to, into the log. A flight of the camera is planned with them
static void TellWays() {
  static const bool on = GetEnvironmentVariableA("ZVISUALS_WAYS", nullptr, 0) > 0;
  oCNpc* hero = oCNpc::player;
  if (!on || g_testFrame != 40 || !hero || !hero->homeWorld || !hero->homeWorld->wayNet) return;
  int guard = 0;
  for (auto* l = hero->homeWorld->wayNet->wplist.GetNextInList(); l && guard < 30000; l = l->GetNextInList(), guard++) {
    zCWaypoint* p = l->GetData();
    if (!p) continue;
    std::string to;
    int many = 0;
    for (auto* w = p->wayList.GetNextInList(); w && many < 16; w = w->GetNextInList(), many++)
      if (zCWay* way = w->GetData()) {
        zCWaypoint* q = way->left == p ? way->right : way->left;
        if (q) to += std::string(" ") + q->name.ToChar();
      }
    Log("WAY %s %.0f %.0f %.0f :%s", p->name.ToChar(), p->pos[0], p->pos[1], p->pos[2], to.c_str());
  }
}
// ZVISUALS_PATH=<file>: a flight. Each line is a tenth of a second: x y z, yaw and pitch in degrees. The hero goes along below, so that there is life around
static bool PathCamera(zMAT4& m) {
  struct Key {
    float v[5];
  };
  static const std::vector<Key> keys = [] {
    std::vector<Key> all;
    char path[MAX_PATH] = {};
    if (GetEnvironmentVariableA("ZVISUALS_PATH", path, sizeof(path) - 1)) {
      std::ifstream in(path);
      Key k;
      while (in >> k.v[0] >> k.v[1] >> k.v[2] >> k.v[3] >> k.v[4]) all.push_back(k);
    }
    return all;
  }();
  oCNpc* hero = oCNpc::player;
  if (keys.size() < 4 || !hero) return false;
  static LARGE_INTEGER start{}, second{};
  static int frames = 0;
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  // the place needs a moment until all of it is there
  if (frames++ < 150) {
    start = now;
    QueryPerformanceFrequency(&second);
  }
  if (frames == 151) Log("TEST flight begins");
  const float t = std::min((now.QuadPart - start.QuadPart) * 10.0f / second.QuadPart, keys.size() - 3.001f);
  const int i = (int)t;
  const float f = t - i;
  float v[5];
  for (int k = 0; k < 5; k++) {
    const float a = keys[i].v[k], b = keys[i + 1].v[k], c = keys[i + 2].v[k], d = keys[i + 3].v[k];
    v[k] = b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
  }
  const zVEC3 at = hero->GetPositionWorld();
  hero->showVisual = 0;
  ogame->SetShowPlayerStatus(0);
  if (frames == 2 || hypotf(at[0] - v[0], at[2] - v[2]) > 1200) {
    zVEC3 to(v[0], v[1], v[2]);
    hero->ResetPos(to);
  }
  const float a = v[3] * 0.01745329f, down = v[4] * 0.01745329f, s = sinf(a), c = cosf(a), cd = cosf(down), sd = sinf(down);
  const float right[3] = { c, 0, -s }, ahead[3] = { s * cd, -sd, c * cd }, up[3] = { s * sd, cd, c * sd };
  for (int k = 0; k < 3; k++) {
    m[k][0] = right[k];
    m[k][1] = up[k];
    m[k][2] = ahead[k];
    m[k][3] = v[k];
  }
  return true;
}
// A camera of its own, the same in every film: behind the place where the player stands, turning slowly.
// ZVISUALS_LOOK=20,180 = where to look in each place, in degrees. Without it: once around
static void FilmCamera(zMAT4& m) {
  if (PathCamera(m)) return;
  static std::vector<float> look = [] {
    char v[128] = {};
    GetEnvironmentVariableA("ZVISUALS_LOOK", v, sizeof(v) - 1);
    std::vector<float> all;
    for (char* p = strtok(v, ","); p; p = strtok(nullptr, ",")) all.push_back((float)atof(p));
    return all;
  }();
  static zVEC3 last(0, 0, 0), stand(0, 0, 0);
  static int frames = 0, place = -2;
  if (!oCNpc::player) return;
  const zVEC3 at = oCNpc::player->GetPositionWorld();
  const float x = at[0] - last[0], y = at[1] - last[1], z = at[2] - last[2];
  // the first place is where the save was made
  if (x * x + y * y + z * z > 1000.0f * 1000.0f) {
    frames = 0;
    place++;
    Log("TEST film: a new place");
  }
  last = at;
  if (frames < 90) stand = at;
  const float part = std::clamp((frames++ - 120) / 490.0f, 0.0f, 1.0f);
  const float a = place >= 0 && place < (int)look.size() ? look[place] * 0.01745329f - 0.26f * cosf(part * 3.14159f) : part * 6.2831853f;
  const float s = sinf(a), c = cosf(a), down = 0.13f, cd = cosf(down), sd = sinf(down);
  const float right[3] = { c, 0, -s }, ahead[3] = { s * cd, -sd, c * cd }, up[3] = { s * sd, cd, c * sd };
  const float eye[3] = { stand[0] - s * 330, stand[1] + 95, stand[2] - c * 330 };
  for (int k = 0; k < 3; k++) {
    m[k][0] = right[k];
    m[k][1] = up[k];
    m[k][2] = ahead[k];
    m[k][3] = eye[k];
  }
}
static void OpenBag() {
#if defined(__G1)
  oCNpc::player->OpenInventory();
#else
  oCNpc::player->OpenInventory(0);
#endif
}
// ZVISUALS_CAM=yaw,pitch,yaw,pitch...: a camera that stands still, one view for each place (the first is where the save was made), in degrees.
// The player is behind it. Pictures of two versions show exactly the same
static std::vector<float> CamViews() {
  char v[256] = {};
  GetEnvironmentVariableA("ZVISUALS_CAM", v, sizeof(v) - 1);
  std::vector<float> all;
  for (char* p = strtok(v, ","); p; p = strtok(nullptr, ",")) all.push_back((float)atof(p));
  return all;
}
static Place g_place{};
static bool StillCamera(zMAT4& m) {
  static const std::vector<float> views = CamViews();
  static zVEC3 last(0, 0, 0), stand(0, 0, 0);
  static int frames = 0, place = -1;
  if (views.size() < 2 || !oCNpc::player) return false;
  const zVEC3 at = oCNpc::player->GetPositionWorld();
  // ZVISUALS_TURN: another view for each picture, without going anywhere
  static const bool turn = GetEnvironmentVariableA("ZVISUALS_TURN", nullptr, 0) > 0;
  if (turn) place = g_testFrame / 300;
  if ((at - last).Length() > 1000) {
    frames = 0;
    if (!turn) place++;
  }
  last = at;
  // until the player has landed on the ground
  if (frames++ < 40) stand = at;
  // ZVISUALS_WALK: the camera goes on at the speed of a runner, a little above the ground
  static const bool walk = GetEnvironmentVariableA("ZVISUALS_WALK", nullptr, 0) > 0;
  static float way = 0;
  static LARGE_INTEGER before{};
  if (walk) {
    LARGE_INTEGER now, second;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&second);
    if (before.QuadPart && frames > 100) way += std::min((now.QuadPart - before.QuadPart) / (float)second.QuadPart, 0.1f) * 600;
    if (frames < 5) way = 0;
    before = now;
  }
  const size_t k = (size_t)std::max(place, 0) % (views.size() / 2) * 2;
  const float a = views[k] * 0.01745329f, down = views[k + 1] * 0.01745329f, s = sinf(a), c = cosf(a), cd = cosf(down), sd = sinf(down);
  // ZVISUALS_UP: so many cm above the player, for what is far away
  static const float lifted = [] {
    char v[16] = {};
    return GetEnvironmentVariableA("ZVISUALS_UP", v, sizeof(v)) > 0 ? (float)atof(v) : 0.0f;
  }();
  const float right[3] = { c, 0, -s }, ahead[3] = { s * cd, -sd, c * cd }, up[3] = { s * sd, cd, c * sd },
              eye[3] = { stand[0] + s * (70 + way), stand[1] + 95 + lifted + std::min(way, 300.0f), stand[2] + c * (70 + way) };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = ahead[i];
    m[i][3] = eye[i];
  }
  return true;
}
// ZVISUALS_TAKE=<pictures>: the player takes something every two seconds, and so many pictures are saved one by one
// ZVISUALS_GO=<kind of soil>,<number>: the hero goes to such a place (0 forest, 1 meadow, 4 walls, 5 rock and caves, 6 shore of a lake)
static void TourTest() {
  // ZVISUALS_TOUR=<pictures>: so long in each of 400 places spread over the way net. For the memory
  static const int each = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_TOUR", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  oCNpc* const hero = oCNpc::player;
  static int frame = 0;
  if (each <= 0 || ++frame < 100 || frame % each || !hero || !hero->homeWorld || !hero->homeWorld->wayNet) return;
  std::vector<zCWaypoint*> all;
  for (auto* l = hero->homeWorld->wayNet->wplist.GetNextInList(); l && all.size() < 30000; l = l->GetNextInList())
    if (zCWaypoint* p = l->GetData()) all.push_back(p);
  static size_t n = 0;
  if (all.empty()) return;
  zVEC3 to = all[n++ * 37 % 400 * all.size() / 400]->pos;
  hero->ResetPos(to);
  Log("TEST tour: place %u", (unsigned)n);
}
static void GoTest() {
  static int kind = -1, number = 0;
  static const bool on = [] {
    char v[16] = {};
    return GetEnvironmentVariableA("ZVISUALS_GO", v, sizeof(v)) > 0 && sscanf(v, "%d,%d", &kind, &number) > 0;
  }();
  if (!on || g_testFrame != 12 || !oCNpc::player || !oCNpc::player->homeWorld) return;
  float at[3] = {};
  if (Scene_BestPlace(kind, number, at)) {
    zVEC3 to(at[0], at[1] + 100, at[2]);
    oCNpc::player->ResetPos(to);
  }
}
// ZVISUALS_FLAT=<number>: the hero goes to a place that is flat for 5 m all around, below the open sky, with nothing beside it
static void GoFlat() {
  static const int number = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_FLAT", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  oCNpc* hero = oCNpc::player;
  if (number < 0 || g_testFrame != 12 || !hero || !hero->homeWorld || !hero->homeWorld->wayNet) return;
  zCWorld* world = hero->homeWorld;
  const int ground = zTRACERAY_VOB_IGNORE | zTRACERAY_STAT_POLY | zTRACERAY_POLY_IGNORE_TRANSP,
            all = zTRACERAY_STAT_POLY | zTRACERAY_VOB_IGNORE_CHARACTER | zTRACERAY_POLY_IGNORE_TRANSP;
  struct Spot {
    float rough;
    zVEC3 at;
  };
  std::vector<Spot> spots;
  int guard = 0, count = 0;
  for (auto* l = world->wayNet->wplist.GetNextInList(); l && guard < 6000; l = l->GetNextInList(), guard++) {
    zCWaypoint* p = l->GetData();
    if (!p) continue;
    count++;
    const zVEC3 at = p->GetPositionWorld();
    auto under = [&](float x, float z, float& y) {
      if (!world->TraceRayNearestHit(zVEC3(at[0] + x, at[1] + 150, at[2] + z), zVEC3(0, -500, 0), (zCVob*)nullptr, ground)) return false;
      y = world->traceRayReport.foundIntersection[1];
      return true;
    };
    float mid, y, rough = 0;
    if (!under(0, 0, mid) || world->TraceRayNearestHit(zVEC3(at[0], mid + 100, at[2]), zVEC3(0, 6000, 0), (zCVob*)nullptr, all)) continue;
    bool good = true;
    for (int k = 0; k < 36 && good; k++) {
      const float a = k * 0.5236f, r = 170.0f * (1 + k / 12);
      good = under(cosf(a) * r, sinf(a) * r, y);
      rough = std::max(rough, fabsf(y - mid));
      good = good && rough < (number >= 100 ? 55 : 30);
    }
    for (int k = 0; k < 16 && good; k++) {
      const float a = k * 0.3927f;
      good = !world->TraceRayNearestHit(zVEC3(at[0], mid + 70, at[2]), zVEC3(cosf(a) * (number >= 100 ? 420 : 750), 0, sinf(a) * (number >= 100 ? 420 : 750)),
                                        (zCVob*)nullptr, all);
    }
    if (good && number >= 100) {
      int green = 0;
      for (int k = 0; k < 24; k++) {
        SceneHit h;
        const float r = 90.0f * (1 + k / 6), from[3] = { at[0] + cosf(k * 1.047f) * r, mid + 120, at[2] + sinf(k * 1.047f) * r }, down[3] = { 0, -300, 0 };
        green += Scene_Trace(from, down, h) && h.grassy;
      }
      good = green > 21;
    }
    if (good) spots.push_back({ rough, zVEC3(at[0], mid, at[2]) });
  }
  std::sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.rough < b.rough; });
  Log("TEST flat: %d places of %d, the flattest %.0f cm", (int)spots.size(), count, spots.empty() ? -1.0f : spots[0].rough);
  if (spots.empty()) return;
  zVEC3 to = spots[std::min(number % 100, (int)spots.size() - 1)].at;
  // the fight is 260 cm in front of the hero
  to -= hero->GetAtVectorWorld() * 260.0f;
  to[1] += 100;
  hero->ResetPos(to);
}
// ZVISUALS_ZOO=1: every animal, every trace and every spell in front of the camera, another view every 300 pictures. 2: only traces and spells
static bool ZooCamera(zMAT4& m) {
  static const int zoo = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_ZOO", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  static zVEC3 at(0, 0, 0), a(0, 0, 0);
  if (!zoo || !oCNpc::player || g_testFrame < 60) return false;
  static bool made = false;
  if (!made) {
    made = true;
    at = oCNpc::player->GetPositionWorld();
    at[1] -= 85;
    // the sun comes from behind on the left
    const float t = atan2f(-g_sunWay[0], -g_sunWay[2]) + 0.7f;
    a = zVEC3(sinf(t), 0, cosf(t));
    at += a * 180.0f;
    const float side[3] = { a[2], 0, -a[0] };
    Life_Zoo(&at[0], &a[0], side);
  }
  const int view = g_testFrame / 300 % 9 + (zoo == 2 ? 4 : 0);
  static const float kView[9][4] = { { 0, 70, 50, 0.32f },     { 60, 80, 55, 0.60f },    { 120, 125, 70, 0.48f },
                                     { 180, 190, 75, 0.25f },  { 300, 260, 210, 0.62f }, { 420, 330, 190, 0.45f },
                                     { 420, 330, 190, 0.45f }, { 420, 330, 190, 0.45f }, { 420, 330, 190, 0.45f } };
  // 3: the same animals beside a scavenger of the game, from farther away
  static const float kBeside[4][4] = { { 20, 190, 80, 0.32f }, { 70, 200, 85, 0.34f }, { 130, 220, 95, 0.33f }, { 190, 300, 120, 0.30f } };
  if (zoo == 3) {
    static oCNpc* one = nullptr;
    static int tries = 0;
    if (!one && tries++ < 20) {
      zVEC3 to = at + a * 215.0f + zVEC3(a[2], 0, -a[0]) * 95.0f;
      to[1] += 60;
      one = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING("SCAVENGER")), to, 100);
    }
    if (one && one->homeWorld) {
      one->state.EndCurrentState();
      one->GetEM(0)->KillMessages();
      one->SetHeadingAtWorld(zVEC3(a[2], 0, -a[0]) * -1.0f);
    }
  }
  const float *const v = zoo == 3 ? kBeside[view % 4] : kView[view % 9], c = cosf(v[3]), s = sinf(v[3]);
  const zVEC3 eye = at + a * (v[0] - v[1]) + zVEC3(0, v[2], 0);
  const float right[3] = { a[2], 0, -a[0] }, look[3] = { a[0] * c, -s, a[2] * c }, up[3] = { a[0] * s, c, a[2] * s };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  auto ground = [&](float x, float z, SceneHit& h) {
    const float from[3] = { at[0] + a[0] * z + right[0] * x, at[1] + 120, at[2] + a[2] * z + right[2] * x }, down[3] = { 0, -400, 0 };
    return Scene_Trace(from, down, h);
  };
  static bool marked = false;
  if (view >= 4 && !marked && zoo != 3) {
    marked = true;
    static const Mark kinds[] = { { MARK_SPLAT, {}, {}, {}, 13, 13, 30, 1, 900 }, { MARK_SPLAT, {}, {}, {}, 9, 26, 30, 1, 900 },
                                  { MARK_POOL, {}, {}, {}, 45, 50, 14, 1, 900 },  { MARK_SCORCH, {}, {}, {}, 60, 60, 40, 1, 900 },
                                  { MARK_RIME, {}, {}, {}, 60, 60, 40, 1, 900 },  { MARK_BOLT, {}, {}, {}, 60, 60, 40, 1, 900 } };
    for (int i = 0; i < 6; i++) {
      SceneHit h;
      if (!ground((i % 3 - 1) * 130.0f, 270 + i / 3 * 130.0f, h)) continue;
      Mark k = kinds[i];
      for (int j = 0; j < 3; j++) {
        k.at[j] = h.at[j];
        k.n[j] = h.n[j];
        k.along[j] = a[j];
      }
      Marks_Add(k);
    }
  }
  if (view >= 5 && g_testFrame % 150 == (view == 6 ? 144 : 138)) {
    const int kind = (view - 5) % 4;
    SceneHit h;
    if (ground((kind - 1.5f) * 95.0f, 420, h)) {
      const float way[3] = { a[0] * 0.8f, -0.5f, a[2] * 0.8f };
      Impact_Spell(h.at, way, kind == 0 ? HIT_BURN : kind == 1 ? HIT_SHOCK : kind == 2 ? HIT_FROST : HIT_FORCE, 1);
    }
  }
  return true;
}
static char g_sheetName[40] = {};
// ZVISUALS_STROLL=<seconds between two pictures>: the hero walks from one place of the way net to the next, stands still now and then, and the camera is where
// a player has it. For what one sees of the animals. Pictures: zVisuals-w<n>.bmp
static float StrollEach() {
  static const float s = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_STROLL", v, sizeof(v)) > 0 ? (float)atof(v) : 0.0f;
  }();
  return s;
}
static void StrollCamera(zMAT4& m) {
  oCNpc* const hero = oCNpc::player;
  if (StrollEach() <= 0 || g_testFrame < 90 || !hero || !hero->homeWorld || !hero->homeWorld->wayNet) return;
  static zCWaypoint *to = nullptr, *from = nullptr;
  static std::vector<zCWaypoint*> been;
  static double start = 0, last = 0, shot = 0;
  static float turn = 0, high = 90, y = 0;
  static int shots = 0;
  const double now = Marks_Time();
  const float dt = std::min((float)(now - last), 0.05f);
  last = now;
  zVEC3 at = hero->GetPositionWorld();
  if (!to) {
    float best = 1e9f;
    int guard = 0;
    for (auto* l = hero->homeWorld->wayNet->wplist.GetNextInList(); l && guard < 30000; l = l->GetNextInList(), guard++)
      if (zCWaypoint* p = l->GetData()) {
        const float d = (p->pos - at).Length();
        if (d < best) {
          best = d;
          to = p;
        }
      }
    if (!to) return;
    start = shot = now;
    y = at[1];
    SceneHit h;
    const float a[3] = { at[0], at[1], at[2] }, d[3] = { 0, -300, 0 };
    if (Scene_Trace(a, d, h)) high = std::clamp(at[1] - h.at[1], 60.0f, 120.0f);
    Log("TEST stroll begins at %s", to->name.ToChar());
  }
  zVEC3 way = to->pos - at;
  way[1] = 0;
  if (way.Length() < 60) {
    // the next one: rather on than back, and not where he has been
    been.push_back(to);
    zCWaypoint* next = nullptr;
    float best = -9;
    const zVEC3 ahead = hero->GetAtVectorWorld();
    int many = 0;
    for (auto* w = to->wayList.GetNextInList(); w && many < 16; w = w->GetNextInList(), many++)
      if (zCWay* e = w->GetData())
        if (zCWaypoint* q = e->left == to ? e->right : e->left) {
          zVEC3 d = q->pos - to->pos;
          d[1] = 0;
          const float l = std::max(d.Length(), 1.0f), score = (d[0] * ahead[0] + d[2] * ahead[2]) / l - 3.0f * std::count(been.begin(), been.end(), q);
          if (score > best) {
            best = score;
            next = q;
          }
        }
    if (next) {
      from = to;
      to = next;
      way = to->pos - at;
      way[1] = 0;
    }
  }
  // eight seconds on foot, four still
  const bool goes = fmod(now - start, 12.0) < 8;
  const float l = std::max(way.Length(), 1.0f), aim = atan2f(way[0], way[2]);
  if (now == start) turn = aim;
  float d = aim - turn;
  d -= floorf(d / 6.2831853f + 0.5f) * 6.2831853f;
  turn += std::clamp(d, -2.0f * dt, 2.0f * dt);
  if (goes) at += way * (std::min(l, 380 * dt) / l);
  SceneHit h;
  const float a[3] = { at[0], at[1] + 60, at[2] }, fall[3] = { 0, -700, 0 };
  if (Scene_Trace(a, fall, h)) at[1] = h.at[1] + high;
  hero->SetPositionWorld(at);
  hero->SetHeadingAtWorld(zVEC3(sinf(turn), 0, cosf(turn)));
  y += (at[1] - y) * std::min(dt * 6, 1.0f);
  const float s = sinf(turn), c = cosf(turn), cd = 0.985f, sd = 0.17f;
  const float right[3] = { c, 0, -s }, look[3] = { s * cd, -sd, c * cd }, up[3] = { s * sd, cd, c * sd }, eye[3] = { at[0] - s * 300, y + 95, at[2] - c * 300 };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  if (now - shot > StrollEach() && shots < 30) {
    shot = now;
    sprintf_s(g_sheetName, "zVisuals-w%02d.bmp", shots++);
  }
}
// ZVISUALS_GROUND=<what>: something hits the ground in front of a low camera, and pictures show it before and up to 20 seconds later. 1 fire, 2 frost, 3 lightning,
// 4 force, 5 furrows, footprints, a body and mown grass, 6 blood from close by, 7 fire on frost. ZVISUALS_GROUNDCAM=<height,distance,angle to the sun in degrees>
static int GroundTest() {
  static const int k = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_GROUND", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  return k;
}
static float Chance01() {
  static unsigned n = 7171;
  n = n * 1664525u + 1013904223u;
  return (n >> 8) / 16777216.0f;
}
static bool GroundCamera(zMAT4& m) {
  if (!GroundTest() || !oCNpc::player || g_testFrame < 40) return false;
  static float high = 60, away = 330, angle = 60;
  static zVEC3 at(0, 0, 0), a(0, 0, 0);
  static double start = 0;
  static int shots = 0;
  static bool made = false;
  if (!made) {
    made = true;
    char v[40] = {};
    if (GetEnvironmentVariableA("ZVISUALS_GROUNDCAM", v, sizeof(v)) > 0) sscanf(v, "%f,%f,%f", &high, &away, &angle);
    at = oCNpc::player->GetPositionWorld();
    at[1] -= 85;
    const float t = atan2f(g_sunWay[0], g_sunWay[2]) + angle * 0.01745f;
    a = zVEC3(sinf(t), 0, cosf(t));
    at += a * 200.0f;
  }
  const float right[3] = { a[2], 0, -a[0] };
  auto ground = [&](float x, float z, SceneHit& h) {
    const float from[3] = { at[0] + a[0] * z + right[0] * x, at[1] + 120, at[2] + a[2] * z + right[2] * x }, down[3] = { 0, -400, 0 };
    return Scene_Trace(from, down, h);
  };
  SceneHit g;
  if (!ground(0, away, g)) return false;
  const zVEC3 eye = zVEC3(at[0], 0, at[2]) + zVEC3(0, g.at[1] + high, 0);
  const float down = atan2f(high - 12, away), c = cosf(down), s = sinf(down), look[3] = { a[0] * c, -s, a[2] * c }, up[3] = { a[0] * s, c, a[2] * s };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  const double now = Marks_Time();
  if (GroundTest() == 8 && start > 0 && now - start > 1.5) {
    static int left = 600;
    for (int i = 0; i < 20 && left > 0; i++, left--) {
      SceneHit h;
      const float t = Chance01() * 6.283f, r = 300 * Chance01() * (0.4f + 0.6f * Chance01());
      if (ground(cosf(t) * r, away + sinf(t) * r, h)) Dents_Wear(h.at, 0.15f, 15);
    }
  }
  if (g_testFrame == 240) sprintf_s(g_sheetName, "zVisuals-g0.bmp");
  if (g_testFrame == 242) {
    start = now;
    const float way[3] = { a[0] * 0.7f, -0.7f, a[2] * 0.7f }, flat[3] = { 0, 1, 0 };
    const int what = GroundTest();
    if (what == 7) Impact_Spell(g.at, way, HIT_FROST, 1);
    // the steps of three who fight for 20 seconds, and of 40 more, see below
    if (what == 8)
      for (int i = 0; i < 300; i++) {
        SceneHit h;
        const float t = Chance01() * 6.283f, r = 270 * Chance01() * (0.4f + 0.6f * Chance01());
        if (ground(cosf(t) * r, away + sinf(t) * r, h)) Dents_Wear(h.at, 0.15f, 15);
      }
    if (what == 9) {
      for (int i = 0; i < 14; i++) {
        SceneHit h;
        if (ground(150, away - 160 + i * 26.0f, h)) {
          Dents_Add({ DENT_MOW, { h.at[0], h.at[1], h.at[2] }, { a[0], a[2] }, 30, 30, 0, 0, 300 });
          Fire_Bare(h.at, 36);
        }
      }
      Impact_Spell(g.at, way, HIT_BURN, 1);
    }
    if (what <= 4) Impact_Spell(g.at, way, what == 1 ? HIT_BURN : what == 2 ? HIT_FROST : what == 3 ? HIT_SHOCK : HIT_FORCE, 1);
    if (what == 5) {
      auto dent = [&](int kind, float x, float z, float turn, float wide, float long_, float rise, float press) {
        SceneHit h;
        if (ground(x, away + z, h)) {
          const float ax = a[0] * cosf(turn) + right[0] * sinf(turn), az = a[2] * cosf(turn) + right[2] * sinf(turn);
          Dents_Add({ kind, { h.at[0], h.at[1], h.at[2] }, { ax, az }, wide, long_, rise, press, 600 });
        }
      };
      dent(DENT_FURROW, -95, -40, 0.5f, 22, 44, 4, 4);
      dent(DENT_FURROW, -60, 60, -0.9f, 22, 44, 4, 4);
      dent(DENT_FURROW, 60, -80, 0.1f, 17, 23, 2.6f, 3.2f);
      dent(DENT_FURROW, 90, -78, 0.1f, 17, 23, 2.6f, 3.2f);
      for (int i = 0; i < 7; i++) dent(DENT_FOOT, (i & 1 ? 12.0f : -12.0f) + 5, -150 + i * 42.0f, 0.05f, 9.5f, 19, 1.5f, 2.3f);
      dent(DENT_BODY, 120, 70, 1.2f, 55, 95, 5, 0);
      for (int i = 0; i < 8; i++) {
        const float t = -1.0f + i * 0.28f;
        dent(DENT_MOW, sinf(t) * 120 - 60, 150 + cosf(t) * 60, t, 30, 30, 0, 0);
      }
    }
    if (what == 6) {
      static const Mark kinds[] = { { MARK_POOL, {}, {}, {}, 42, 46, 14, 1, 900 },  { MARK_SPLAT, {}, {}, {}, 13, 17, 20, 1, 900 },
                                    { MARK_SPLAT, {}, {}, {}, 11, 26, 20, 1, 900 }, { MARK_SPLAT, {}, {}, {}, 9, 12, 20, 1, 900 },
                                    { MARK_SPLAT, {}, {}, {}, 14, 15, 20, 1, 900 }, { MARK_SPLAT, {}, {}, {}, 8, 21, 20, 1, 900 },
                                    { MARK_SPLAT, {}, {}, {}, 12, 14, 20, 1, 900 } };
      static const float kAt[][2] = { { 10, 10 }, { -55, -15 }, { -38, 22 }, { -62, 40 }, { 58, -25 }, { 66, 18 }, { -10, -42 } };
      for (int i = 0; i < 7; i++) {
        SceneHit h;
        if (!ground(kAt[i][0], away + kAt[i][1], h)) continue;
        Mark k = kinds[i];
        if (h.grassy) k.high = i ? 40.0f : 26.0f;
        for (int j = 0; j < 3; j++) {
          k.at[j] = h.at[j];
          k.n[j] = h.n[j];
          k.along[j] = a[j];
        }
        Marks_Add(k);
      }
    }
    (void)flat;
  }
  // 9: fire, and force beside it. A strip is mown before
  static bool blown = false;
  if (GroundTest() == 9 && start > 0 && now - start > 1.6 && !blown) {
    blown = true;
    const float way[3] = { a[0] * 0.7f, -0.7f, a[2] * 0.7f };
    float beside[3] = { g.at[0] - right[0] * 60, g.at[1], g.at[2] - right[2] * 60 };
    Impact_Spell(beside, way, HIT_FORCE, 1);
  }
  static bool second = false;
  if (GroundTest() == 7 && start > 0 && now - start > 1.2 && !second) {
    second = true;
    const float way[3] = { a[0] * 0.7f, -0.7f, a[2] * 0.7f };
    Impact_Spell(g.at, way, HIT_BURN, 1);
  }
  static double before = 0;
  if (start > 0 && before > 0 && now - before > 0.06) Log("TEST stutter: %.0f ms, %.2f s after the blow", (now - before) * 1000, now - start);
  before = now;
  static const float kWhen[] = { 0.04f, 0.25f, 0.6f, 1.2f, 2.0f, 3.5f, 5.0f, 9.0f, 14.0f, 20.0f };
  if (start > 0 && shots < 10 && now - start > kWhen[shots]) { sprintf_s(g_sheetName, "zVisuals-g%d.bmp", ++shots); }
  return true;
}
static int WoundTest() {
  static const int k = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_WOUND", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  return k;
}
// ZVISUALS_WOUND=<kind of wound, 9 = one of each>, ZVISUALS_WHO=<instance>: such an animal appears, is hurt, and the camera stays beside it.
// 10 = the engine itself hurts it, with a blade, fire and an arrow
// ZVISUALS_SHEET=<frames for each>: every kind of wound on each of the creatures in ZVISUALS_WHO (with commas between them), from close by, from where
// one stands when one fights, and dead from above. Pictures: zVisuals-s<creature><wound><view>.bmp
struct SheetCase {
  int kind;
  float share, high;
};
static const SheetCase kSheet[] = { { 0, 0.05f, 0.72f }, { 0, 0.38f, 0.72f }, { 2, 0.38f, 0.75f }, { 5, 0.25f, 0.65f },
                                    { 3, 0.40f, 0.65f }, { 4, 0.40f, 0.65f }, { 6, 0.35f, 0.65f }, { 100, 0.15f, 0 } };
static bool SheetCamera(zMAT4& m) {
  static const int each = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_SHEET", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  if (each <= 0) return false;
  static char names[200] = {};
  static std::vector<std::string> list;
  if (list.empty()) {
    GetEnvironmentVariableA("ZVISUALS_WHO", names, sizeof(names));
    for (char* n = strtok(names, ","); n; n = strtok(nullptr, ",")) list.push_back(n);
    list.push_back("");
  }
  oCNpc* hero = oCNpc::player;
  const int frame = g_testFrame - 200;
  if (!hero || !hero->homeWorld || frame < 0) return true;
  const int cases = (int)(sizeof(kSheet) / sizeof(kSheet[0])), at = frame / each, in = frame % each, one = at % cases, body = at / cases;
  if (body + 1 >= (int)list.size()) return true;
  static oCNpc* who = nullptr;
  static zVEC3 place, front, side;
  if (at == 0 && in == 0) {
    place = hero->GetPositionWorld();
    front = hero->GetAtVectorWorld();
    side = hero->GetRightVectorWorld();
    place += front * 260.0f;
    // from which side one looks at it: there the sun may be behind the camera
    char v[8] = {};
    const float a = GetEnvironmentVariableA("ZVISUALS_SHEETTURN", v, sizeof(v)) > 0 ? (float)atof(v) * 0.01745f : 0;
    const zVEC3 f = front;
    front = f * cosf(a) + side * sinf(a);
    side = side * cosf(a) - f * sinf(a);
  }
  if (in == 0) {
    if (who && who->homeWorld) {
      zVEC3 far_ = place - front * 3000.0f;
      who->ResetPos(far_);
    }
    const int index = parser->GetIndex(zSTRING(list[body].c_str()));
    who = index >= 0 ? ogame->GetSpawnManager()->SummonNpc(index, place, 100) : nullptr;
    Log("TEST sheet: %s, wound %d, share %.2f, %s", list[body].c_str(), kSheet[one].kind, kSheet[one].share, who ? "there" : "NOT there");
  }
  if (!who || !who->homeWorld) return true;
  if (in < each * 6 / 10) {
    who->state.EndCurrentState();
    who->GetEM(0)->KillMessages();
    who->SetHeadingAtWorld(who->IsHuman() ? front * -0.8f + side * 0.6f : front * -0.3f + side * 0.95f);
  }
  const zTBBox3D& b = who->bbox3D;
  const float large = std::max({ b.maxs[0] - b.mins[0], b.maxs[1] - b.mins[1], b.maxs[2] - b.mins[2] }), tall = b.maxs[1] - b.mins[1];
  const zVEC3 mid((b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2);
  const zVEC3 stand = who->GetPositionWorld() - front * 200.0f + side * 60.0f;
  // what the last one dropped lies there and glitters
  if (in == 1 || in == each * 6 / 10 + 3) {
    std::vector<oCItem*> lost;
    int guard = 0;
    for (auto* l = ogame->GetGameWorld()->voblist_items ? ogame->GetGameWorld()->voblist_items->GetNextInList() : nullptr; l && guard < 30000;
         l = l->GetNextInList(), guard++)
      if (oCItem* i = l->GetData()) {
        zVEC3 d = i->GetPositionWorld() - place;
        if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 700 * 700) lost.push_back(i);
      }
    for (oCItem* i : lost) ogame->GetGameWorld()->RemoveVob(i);
  }
  // nothing to loot: that would glitter as well
  if (in == each * 6 / 10 - 1) who->inventory2.ClearInventory();
  if (in == 6) who->attribute[0] = std::max(who->attribute[1] * 6 / 10, 1);
  if (in == 8) {
    const float from[3] = { stand[0], mid[1] + tall * 0.25f, stand[2] };
    // 100: a long fight, eight blows of all kinds
    static const int kFight[] = { 0, 0, 2, 5, 0, 4, 2, 3 };
    if (kSheet[one].kind == 100)
      for (int i = 0; i < 8; i++) Wounds_Test(who, kFight[i], from, 0.40f + 0.07f * ((i * 5) % 8), 0.08f + 0.03f * i);
    else Wounds_Test(who, kSheet[one].kind, from, kSheet[one].high, kSheet[one].share);
  }
  if (in == each * 6 / 10) {
    who->attribute[0] = 0;
    who->DoDie(hero);
  }
  const int view = in < each * 4 / 10 ? 0 : in < each * 6 / 10 ? 1 : 2;
  zVEC3 eye, to = mid;
  if (view == 0) {
    to[1] += tall * 0.12f;
    eye = to - front * (large * 0.55f + 45) + side * (large * 0.12f + 10);
    eye[1] += tall * 0.10f;
  } else if (view == 1) {
    eye = mid - front * 330.0f + side * 90.0f;
    eye[1] += 90;
  } else {
    eye = mid - front * (large * 0.45f + 30) + side * 20.0f;
    eye[1] += large * 0.75f + 60;
  }
  float look[3] = { to[0] - eye[0], to[1] - eye[1], to[2] - eye[2] };
  const float l = sqrtf(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
  for (float& v : look) v /= l;
  const float f = std::max(sqrtf(look[0] * look[0] + look[2] * look[2]), 0.01f), right[3] = { look[2] / f, 0, -look[0] / f },
              up[3] = { look[1] * right[2], look[2] * right[0] - look[0] * right[2], -look[1] * right[0] };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  if (in == each * 4 / 10 - 2 || in == each * 6 / 10 - 2 || in == each - 2) sprintf_s(g_sheetName, "zVisuals-s%d%d%d.bmp", body, one, view);
  return true;
}
// ZVISUALS_WOUND=25: a duel. ZVISUALS_PREY stands there alive, a fresh one each time. ZVISUALS_WHO strikes it with a real blow of the engine, 80 cm of air
// between them, from above, from the left and from the right. Then an arrow, fire, ice and lightning, each from three sides, from 7 m away.
// Seen from where the blow came from, and from the side. Pictures: zVisuals-d<kind><way><view>.bmp. ZVISUALS_SHARE: how much of the life is lost
// ZVISUALS_BLOWS=1: one creature for each row and 1, 3, 6 blows. Rows: light and heavy blows of a sword, light and heavy ones of a club
static bool Series() {
  static const bool on = GetEnvironmentVariableA("ZVISUALS_BLOWS", nullptr, 0) > 0;
  return on;
}
// ZVISUALS_DUELCAM=1: the hero strikes, seen as a player sees it, 2: from the side. Pictures zVisuals-k<round><n>.bmp: just before the blow lands and 0 to 0.5 s after it,
// and zVisuals-ktop<round>.bmp from above when all is over
static int DuelCam() {
  static const int k = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_DUELCAM", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  return k;
}
static void Duel(zMAT4& m, oCNpc* who) {
  if (DuelCam()) {
    if (who && who != oCNpc::player) {
      zVEC3 off = oCNpc::player->GetPositionWorld() - oCNpc::player->GetAtVectorWorld() * 3500.0f;
      who->ResetPos(off);
    }
    who = oCNpc::player;
  }
  static oCNpc* prey = nullptr;
  static zVEC3 base, ahead, side, from;
  static float share = 0.35f;
  oCNpc* hero = oCNpc::player;
  // how even the pictures come: the mean and the three slowest of each round
  static LARGE_INTEGER last_{};
  static double sum_ = 0, worst_[3] = {};
  static int at_[3] = {}, many_ = 0;
  {
    LARGE_INTEGER now, hz;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&hz);
    const double ms = last_.QuadPart ? (now.QuadPart - last_.QuadPart) * 1000.0 / hz.QuadPart : 0;
    last_ = now;
    const int f = g_testFrame - 200, each = Series() ? 300 : 110;
    if (f >= 0 && f % each == 0 && many_) {
      Log("TEST even %d: mean %.2f ms, slowest %.1f (%d) %.1f (%d) %.1f (%d)", f / each - 1, sum_ / many_, worst_[0], at_[0], worst_[1], at_[1], worst_[2],
          at_[2]);
      sum_ = 0;
      many_ = 0;
      worst_[0] = worst_[1] = worst_[2] = 0;
    } else if (f > 0) {
      if (ms > 20 && f < 480) {
        // how far the log of DXVK is by now: what it has built since the last time
        static char dir[MAX_PATH] = {};
        static const bool has = GetEnvironmentVariableA("DXVK_LOG_PATH", dir, sizeof(dir)) > 0;
        WIN32_FILE_ATTRIBUTE_DATA a{};
        unsigned at = 0;
        if (has)
          for (const char* n : { "/Gothic2_d3d9.log", "/GOTHIC_d3d9.log" })
            if (GetFileAttributesExA((std::string(dir) + n).c_str(), GetFileExInfoStandard, &a)) at = a.nFileSizeLow;
        Log("TEST late %d: %.1f ms, log %u", f, ms, at);
      }
      sum_ += ms;
      many_++;
      for (int i = 0; i < 3; i++)
        if (ms > worst_[i]) {
          for (int k = 2; k > i; k--) {
            worst_[k] = worst_[k - 1];
            at_[k] = at_[k - 1];
          }
          worst_[i] = ms;
          at_[i] = f % each;
          break;
        }
    }
  }
  const bool series = Series();
  // ZVISUALS_FROM: the round to begin with, three are one row
  static const int first = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_FROM", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  const int kRound = series ? 300 : 110, frame = g_testFrame - 200, round = frame / kRound + first, real = frame % kRound, row = round / 3, way = round % 3;
  // a series has two more blows in the middle of each round
  const int in = !series || real < 74 ? real : real < 264 ? 73 : real - 190, kind = series ? 0 : row;
  if (frame < 0 || row > (series ? 3 : 4)) return;
  if (series) share = row % 2 ? 0.14f : 0.05f;
  if (frame == 0) {
    ahead = hero->GetAtVectorWorld();
    side = hero->GetRightVectorWorld();
    base = hero->GetPositionWorld() + ahead * 260.0f;
    char v[8] = {};
    if (GetEnvironmentVariableA("ZVISUALS_SHARE", v, sizeof(v)) > 0) share = (float)atof(v);
  }
  if (in == 0 && (!series || way == 0)) {
    if (prey && prey->homeWorld) {
      zVEC3 far_ = base + ahead * 4000.0f;
      prey->ResetPos(far_);
    }
    zVEC3 away = base - side * 500.0f;
    who->ResetPos(away);
    char name[64] = "SCAVENGER";
    GetEnvironmentVariableA("ZVISUALS_PREY", name, sizeof(name));
    prey = nullptr;
    if (parser->GetIndex(zSTRING(name)) < 0) {
      Log("TEST duel: there is no %s in this game", name);
      return;
    }
    for (int k = 0; k < 8 && !prey; k++) {
      zVEC3 at = base + ahead * (k % 4 * 60.0f) + side * (k / 4 * 90.0f);
      prey = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING(name)), at, 100);
    }
    if (!prey) Log("TEST duel: %s is NOT there", name);
    // a sword meets it from the front, the rest from the front, from its left and from its right
    from = kind == 0 || way == 0 ? side * -1.0f : way == 1 ? ahead : ahead * -1.0f;
  }
  if (!prey || !prey->homeWorld) return;
  static const bool strikes = GetEnvironmentVariableA("ZVISUALS_PARRY", nullptr, 0) > 0;
  if (!strikes || in < 24) prey->state.EndCurrentState();
  // ZVISUALS_PARRY=1: the prey is a man with a sword and parries, 2: the prey strikes and the hero parries
  static const int parry = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_PARRY", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  if (parry && in >= 3 && in < 90) {
    if (in == 3)
      for (const char* n : { "ITMW_1H_SWORD_03", "ITMW_1H_SWORD_01", "ITMW_1H_SLD_SWORD", "ITMW_1H_MIL_SWORD", "ITMW_1H_VLK_SWORD" })
        if (const int i = parser->GetIndex(zSTRING(n)); i >= 0) {
          prey->PutInSlot(zSTRING("ZS_RIGHTHAND"), zfactory->CreateItem(i), 1);
          prey->SetWeaponMode(3);
          Log("TEST parry: the prey has %s", prey->GetWeapon() ? "a weapon" : "nothing");
          break;
        }
    prey->SetEnemy(who);
    prey->SetFocusVob(who);
    if (in == 3) {
      prey->SetAttitude(0);
      prey->SetTmpAttitude(0);
    }
    if (in < 24) prey->SetHeadingAtWorld(from);
    oCNpc *const d = parry == 2 ? who : prey, *const a = parry == 2 ? prey : who;
    if (parry == 2 && in >= 24 && in < 60 && in % 4 == 0) {
      zCModel* w = prey->GetModel();
      for (int i = 0; i < w->numActiveAnis && i < 6; i++)
        if (w->aniChannels[i] && w->aniChannels[i]->protoAni)
          Log("TEST prey %d: %s %.1f, enemy %d, mode %d, %.0f cm", in, w->aniChannels[i]->protoAni->aniName.ToChar(), w->aniChannels[i]->actFrame,
              prey->enemy == who, prey->GetWeaponMode(), (prey->GetPositionWorld() - who->GetPositionWorld()).Length());
    }
    // the engine does not count the blow of the prey here, so the parry is told to it by hand while the blade passes
    static double before = 0;
    if (in == 24) {
      before = Impact_LastBlow();
      Log("TEST parry: the hero has %d", who->attribute[0]);
    }
    if (in == 36 || in == 40) {
      zCModel* const w = d->GetModel();
      for (int i = 0; i < w->numActiveAnis && i < 6; i++)
        if (w->aniChannels[i] && w->aniChannels[i]->protoAni) Log("TEST parry: %d he plays %s", in, w->aniChannels[i]->protoAni->aniName.ToChar());
    }
    if (parry == 2 && in == 38) {
      zCModel* const m_ = who->GetModel();
      const int id = m_->GetAniIDFromAniName(zSTRING("T_1HPARADE_O"));
      Log("TEST parry: the pose is number %d", id);
      if (id >= 0) m_->StartAni(id, 0);
    }
    if (parry == 2 && in == 44 && Impact_LastBlow() == before) {
      Log("TEST parry: by hand, the hero has %d", who->attribute[0]);
      prey->GetAnictrl()->StartParadeEffects(who);
    }
    if (in == 33) {
      d->GetEM(0)->OnMessage(new oCMsgAttack(oCMsgAttack::EV_PARADE, a, 0.0f), d);
      Log("TEST parry: ordered");
    }
  }
  if (in < 24) {
    prey->GetEM(0)->KillMessages();
    prey->SetHeadingAtWorld(side * -1.0f);
    who->state.EndCurrentState();
    who->GetEM(0)->KillMessages();
    if (in == 1 && kind == 0 && !series) who->EquipBestWeapon(2);
    if (in == 2 && kind == 0 && (series ? round == first || (way == 0 && row % 2 == 0) : !who->GetWeapon())) {
      const bool club = series && row > 1;
      char own[64] = {};
      int index = -1;
      // ZVISUALS_WEAPON: another club, such as a staff
      if (club && GetEnvironmentVariableA("ZVISUALS_WEAPON", own, sizeof(own)) > 0) index = parser->GetIndex(zSTRING(own));
      if (club)
        for (const char* n : { "ITMW_1H_MACE_03", "ITMW_1H_MACE_01", "ITMW_1H_CLUB_01", "ITMW_1H_VLK_MACE", "ITMW_1H_BAU_MACE" })
          if (index < 0) index = parser->GetIndex(zSTRING(n));
      for (const char* n : { "ITMW_1H_SWORD_03", "ITMW_1H_SWORD_LONG_03", "ITMW_1H_SWORD_01", "ITMW_1H_SLD_SWORD", "ITMW_1H_MIL_SWORD", "ITMW_1H_VLK_SWORD" })
        if (index < 0) index = parser->GetIndex(zSTRING(n));
      if (index >= 0) {
        who->PutInSlot(zSTRING("ZS_RIGHTHAND"), zfactory->CreateItem(index), 1);
        who->SetWeaponMode(strstr(own, "_2H_") ? 4 : 3);
      }
      Log("TEST duel: sword %d, %s", index, who->GetWeapon() ? "in the hand" : "NOT in the hand");
    }
    const zTBBox3D& b = prey->bbox3D;
    const float half = std::max(b.maxs[0] - b.mins[0], b.maxs[2] - b.mins[2]) / 2;
    if (in > 2 && in < 8) {
      zVEC3 to =
          prey->GetPositionWorld() +
          from * (kind == 0 ? strikes ? 145.0f : half + (DuelCam() ? (GetEnvironmentVariableA("ZVISUALS_SWING", nullptr, 0) > 0 ? 45.0f : 130.0f) : 80.0f)
                            : 700.0f);
      who->ResetPos(to);
      if (in == 7) Log("TEST duel %d %d: %.0f cm from the middle, body %.0f", kind, way, (who->GetPositionWorld() - prey->GetPositionWorld()).Length(), half);
    }
    who->SetHeadingAtWorld(from * -1.0f);
    who->SetEnemy(prey);
    if (DuelCam()) who->SetFocusVob(prey);
    if (!series) prey->attribute[0] = prey->attribute[1] = 400;
  }
  // no matter which weapon it has
  if (in == 23 && kind == 0 && (!series || way == 0))
    prey->attribute[0] = prey->attribute[1] = DuelCam() ? (GetEnvironmentVariableA("ZVISUALS_LIFE", nullptr, 0) > 0 ? 440
                                                           : round % 2                                              ? 62
                                                                                                                    : At(20, 4))
                                                        : (int)(85 / std::max(share, 0.05f) * 0.75f);
  static const bool flock = GetEnvironmentVariableA("ZVISUALS_FLOCK", nullptr, 0) > 0;
  if (flock && in == 26) {
    const zVEC3 p = prey->GetPositionWorld();
    const float on[3] = { p[0] + from[0] * 40 - from[2] * -1 * -330, p[1], p[2] + from[2] * 40 + from[0] * 330 };
    Life_Flock(on);
  }
  g_testIn = in;
  // ZVISUALS_AFTER: pictures by the clock, also if no blow of ours was counted
  // more than 1: one every so many pictures
  static const int after = [] {
    char v[8] = {};
    const int n = GetEnvironmentVariableA("ZVISUALS_AFTER", v, sizeof(v)) > 0 ? atoi(v) : 0;
    return n == 1 ? 14 : n;
  }();
  if (after > 0 && in >= 24 && in < (after > 1 ? 290 : 195) && (in - 24) % after == 0) sprintf_s(g_sheetName, "zVisuals-after%d%02d.bmp", round, in - 24);
  const int blow = !series ? 0 : real == 24 ? 0 : real == 90 && way > 0 ? 1 : real == 150 && way > 1 ? 2 : -1;
  // ZVISUALS_SWING: the engine does not count side blows of others in this test, so the damage is done by hand while the blade passes
  static const int swing_ = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_SWING", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  static const bool sideways = GetEnvironmentVariableA("ZVISUALS_SWING", nullptr, 0) > 0;
  if (sideways && in == (swing_ == 2 ? 42 : 37)) ((zCVob*)prey)->OnDamage(who, who, 22.0f, oEDamageType_Edge, prey->GetPositionWorld());
  if (series ? blow >= 0 : in == 24) {
    static const int only = [] {
      char v[8] = {};
      return GetEnvironmentVariableA("ZVISUALS_SWING", v, sizeof(v)) > 0 ? atoi(v) : -1;
    }();
    oCNpc* const striker = parry == 2 ? prey : who;
    const int swing = only >= 0 ? only : series ? (way + blow) % 3 : way;
    const zVEC3 w = who->GetPositionWorld();
    const float at[3] = { w[0], w[1] + 40, w[2] };
    if (kind == 0) {
      const int ani = striker->GetModel()->GetAniIDFromAniName(zSTRING(striker->GetWeaponMode() == 4 ? (swing == 0   ? "S_2HATTACK"
                                                                                                        : swing == 1 ? "T_2HATTACKL"
                                                                                                                     : "T_2HATTACKR")
                                                                       : swing == 0                  ? "S_1HATTACK"
                                                                       : swing == 1                  ? "T_1HATTACKL"
                                                                                                     : "T_1HATTACKR"));
      striker->GetEM(0)->OnMessage(new oCMsgAttack(swing == 0   ? oCMsgAttack::EV_ATTACKFORWARD
                                                   : swing == 1 ? oCMsgAttack::EV_ATTACKLEFT
                                                                : oCMsgAttack::EV_ATTACKRIGHT,
                                                   ani, 0),
                                   striker);
    } else Wounds_Test(prey, kind == 1 ? 1 : kind == 2 ? 3 : kind == 3 ? 4 : 6, at, 0.6f, share);
  }
  if (in == 80) Log("TEST duel %d %d: life %d of %d", kind, way, prey->attribute[0], prey->attribute[1]);
  // out of the picture
  if (in == 74 && !DuelCam()) {
    zVEC3 off = base - side * 1500.0f;
    who->ResetPos(off);
  }
  const zVEC3 across(from[2], 0, -from[0]);
  const int view = in < 92 ? 0 : 1;
  zVEC3 to = prey->GetPositionWorld(),
        eye = to + (view == 0 ? from * 220.0f + across * (way == 2 ? -110.0f : 110.0f) : from * 90.0f + across * (way == 2 ? 230.0f : -230.0f));
  eye[1] += 85;
  const bool above = DuelCam() && real > 268 && way == 2;
  if (DuelCam()) {
    to = prey->GetPositionWorld();
    to[1] += 25;
    const zVEC3 w = to + from * 140.0f;
    if (DuelCam() == 1) eye = w + from * 170.0f + across * 120.0f;
    else eye = to + from * 70.0f + across * 330.0f;
    eye[1] += DuelCam() == 1 ? 125 : 55;
    if (above) {
      eye = to + from * 150.0f;
      eye[1] += 330;
    }
  }
  float look[3] = { to[0] - eye[0], to[1] - eye[1], to[2] - eye[2] };
  const float l = sqrtf(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
  for (float& v : look) v /= l;
  const float f = std::max(sqrtf(look[0] * look[0] + look[2] * look[2]), 0.01f), right[3] = { look[2] / f, 0, -look[0] / f },
              up[3] = { look[1] * right[2], look[2] * right[0] - look[0] * right[2], -look[1] * right[0] };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  if (DuelCam()) {
    static const float kAt[] = { 0.0f, 0.05f, 0.12f, 0.22f, 0.35f, 0.5f, 0.9f, 1.4f };
    static double seen = -1;
    static int shot = 99, blows = 0;
    if (blow >= 0 || in == 24) shot = -1;
    static int since = 0;
    since = blow >= 0 || in == 24 ? 0 : since + 1;
    const double hit = Impact_LastBlow();
    if (shot == -1 && since == 34) { sprintf_s(g_sheetName, "zVisuals-k%d%d-before.bmp", round, blow < 0 ? 0 : blow); }
    if (since == 9 || since == 15) sprintf_s(g_sheetName, "zVisuals-k%02d-%c.bmp", blows + 1, since == 9 ? 'a' : 'b');
    if (hit != seen) {
      if (seen >= 0 && hit > 0) {
        shot = 0;
        blows++;
        Log("TEST duel: contact %d, frame %d after the order", blows, since);
      }
      seen = hit;
    }
    {
      static float was = 1;
      const float pace = Impact_Pace(prey);
      if ((pace < 0.5f) != (was < 0.5f))
        Log("TEST duel: the prey moves at %.2f, the world at %.2f, %.3f s after the contact", pace, ztimer->factorMotion, Marks_Time() - hit);
      was = pace;
    }
    if (shot >= 0 && shot < 4 && Marks_Time() - hit >= kAt[shot]) {
      zCModel* w = who->GetModel();
      for (int i = 0; i < w->numActiveAnis && i < 6; i++)
        if (w->aniChannels[i] && w->aniChannels[i]->protoAni && strstr(w->aniChannels[i]->protoAni->aniName.ToChar(), "ATTACK"))
          Log("TEST stop: %.3f s, the blow is at %.2f", Marks_Time() - hit, w->aniChannels[i]->actFrame);
    }
    if (shot >= 0 && shot < (flock ? 8 : 6) && Marks_Time() - hit >= kAt[shot]) {
      sprintf_s(g_sheetName, "zVisuals-k%02d%d.bmp", blows, shot);
      shot++;
    }
    if (above && real == 290) sprintf_s(g_sheetName, "zVisuals-ktop%d.bmp", row);
    return;
  }
  if (in == 90 || in == 107) sprintf_s(g_sheetName, "zVisuals-d%d%d%d.bmp", row, way, view);
}
// 1 = from where the camera of the player is, else from the side
static int ZVISUALS_VIEW() {
  static const int k = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_VIEW", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  return k;
}
// ZVISUALS_WOUND=26: a real fight. One man against two animals (ZVISUALS_PREY), everybody with the mind that the game gave them. From above, and at the end
// from the height of the eyes. Pictures: zVisuals-b<0..5>.bmp
static void Brawl(zMAT4& m, oCNpc* who) {
  // ZVISUALS_BRAWL=1: the player himself
  static const bool self = GetEnvironmentVariableA("ZVISUALS_BRAWL", nullptr, 0) > 0;
  if (self) who = oCNpc::player;
  static oCNpc* foes[2] = {};
  static zVEC3 mid, ahead, aside;
  static int blows = 0, series = -1, count = 0;
  oCNpc* hero = oCNpc::player;
  const int frame = g_testFrame - 200;
  if (frame < 0) return;
  auto fight = [&](oCNpc* a, oCNpc* b) {
    a->SetEnemy(b);
    if (zCPar_Symbol* other = parser->GetSymbol(zSTRING("OTHER"))) other->offset = (int)(size_t)b;
    return a->state.StartAIState(zSTRING(a->IsHuman() ? "ZS_ATTACK" : "ZS_MM_ATTACK"), 0, 0, 0, 0);
  };
  if (frame == 0) {
    char name[64] = "WOLF";
    GetEnvironmentVariableA("ZVISUALS_PREY", name, sizeof(name));
    ahead = hero->GetAtVectorWorld();
    aside = hero->GetRightVectorWorld();
    mid = hero->GetPositionWorld() + ahead * 420.0f;
    zVEC3 at = mid;
    who->ResetPos(at);
    for (int i = 0; i < 2; i++) foes[i] = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING(name)), mid + aside * (i ? 190.0f : -190.0f), 100);
    int index = -1;
    for (const char* n : { "ITMW_1H_SWORD_03", "ITMW_1H_SWORD_LONG_03", "ITMW_1H_SWORD_01", "ITMW_1H_SLD_SWORD", "ITMW_1H_MIL_SWORD", "ITMW_1H_VLK_SWORD" })
      if (index < 0) index = parser->GetIndex(zSTRING(n));
    if (index >= 0) {
      who->PutInSlot(zSTRING("ZS_RIGHTHAND"), zfactory->CreateItem(index), 1);
      who->SetWeaponMode(3);
    }
  }
  if (!foes[0] || !foes[1]) {
    if (frame == 1) Log("TEST brawl: the animals are NOT there");
    return;
  }
  if (frame % 400 == 5)
    for (int i = 0; i < 2; i++) {
      const int a = fight(foes[i], who);
      if (frame < 10) Log("TEST brawl: animal %d %d", i, a);
    }
  if (frame % 400 == 6 && !self) {
    who->SetWeaponMode(3);
    const int a = fight(who, foes[frame / 400 % 2]);
    if (frame < 10) Log("TEST brawl: man %d", a);
  }
  for (oCNpc* n : { who, foes[0], foes[1] })
    if (n->attribute[0] > 0) {
      n->attribute[1] = n == who ? 3000 : 260;
      n->attribute[0] = n != who && self && frame > 2700 ? 1 : n->attribute[1];
    }
  // they circle for a long time. So each second and a half he strikes as well
  if (frame > 100 && frame % (self ? 80 : 150) == 20) {
    oCNpc* foe = foes[0];
    if ((foes[1]->GetPositionWorld() - who->GetPositionWorld()).Length() < (foe->GetPositionWorld() - who->GetPositionWorld()).Length()) foe = foes[1];
    zVEC3 to = foe->GetPositionWorld() - who->GetPositionWorld();
    to[1] = 0;
    const float l = to.Length();
    if (l > 1 && l < (self ? 380 : 420) && Marks_Time() - Impact_LastBlow() > 0.6) {
      who->SetHeadingAtWorld(to * (1 / l));
      who->SetEnemy(foe);
      if (self) {
        who->SetFocusVob(foe);
        if (who->GetWeaponMode() != 3) who->SetWeaponMode(3);
      }
      who->GetEM(0)->OnMessage(new oCMsgAttack(oCMsgAttack::EV_ATTACKFORWARD, who->GetModel()->GetAniIDFromAniName(zSTRING("S_1HATTACK")), 0), who);
    }
  }
  static double seen = -1;
  if (Impact_LastBlow() != seen) {
    seen = Impact_LastBlow();
    blows++;
    if (self && series < 0 && ((count == 0 && frame > 2000) || (count == 7 && frame > 2700 && (foes[0]->attribute[0] <= 0 || foes[1]->attribute[0] <= 0))))
      series = frame;
  }
  // seven pictures of one blow, and of one that kills: from the side
  static const int kAfter[7] = { 0, 1, 2, 3, 5, 8, 12 };
  if (series >= 0) {
    if (frame == series + kAfter[count % 7]) {
      sprintf_s(g_sheetName, "zVisuals-b%d.bmp", 6 + count);
      count++;
    }
    if (count % 7 == 0 && frame > series + 13) series = -1;
  }
  if (frame % 500 == 0) {
    const zVEC3 w = who->GetPositionWorld();
    Log("TEST brawl: %d s, %d blows, the man is %.0f cm from the middle, the animals %.0f and %.0f from him", frame / 100, blows, (w - mid).Length(),
        (foes[0]->GetPositionWorld() - w).Length(), (foes[1]->GetPositionWorld() - w).Length());
  }
  // ZVISUALS_EVERY=1: each blow, two pictures after it
  static const bool every = GetEnvironmentVariableA("ZVISUALS_EVERY", nullptr, 0) > 0;
  if (every) {
    static int last = 0, since = 99;
    if (blows != last) {
      last = blows;
      since = 0;
    } else since++;
    if (since == 2) sprintf_s(g_sheetName, "zVisuals-e%02d.bmp", blows);
  }
  static const int kShots[6] = { 60, 1000, 2000, 2950, 3080, 3150 };
  const bool low = frame > 3000;
  const zVEC3 back = ahead * -1.0f;
  zVEC3 eye = mid + (low ? aside * 450.0f : back * 330.0f), to = mid;
  eye[1] += low ? 85 : 470;
  to[1] -= 60;
  if (self && frame > 1990 && frame <= 2950) {
    static zVEC3 turn;
    if (series < 0)
      turn = who->GetRightVectorWorld() * (ZVISUALS_VIEW() == 1 ? 0.0f : 260.0f) - who->GetAtVectorWorld() * (ZVISUALS_VIEW() == 1 ? 330.0f : -60.0f);
    to = who->GetPositionWorld() + who->GetAtVectorWorld() * 50.0f;
    eye = to + turn;
    eye[1] += ZVISUALS_VIEW() == 1 ? 110.0f : 45.0f;
  }
  float look[3] = { to[0] - eye[0], to[1] - eye[1], to[2] - eye[2] };
  const float l = sqrtf(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
  for (float& v : look) v /= l;
  const float f = std::max(sqrtf(look[0] * look[0] + look[2] * look[2]), 0.01f), right[3] = { look[2] / f, 0, -look[0] / f },
              up[3] = { look[1] * right[2], look[2] * right[0] - look[0] * right[2], -look[1] * right[0] };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  for (int i = 0; i < 6; i++)
    if (frame == kShots[i]) sprintf_s(g_sheetName, "zVisuals-b%d.bmp", i);
}
// ZVISUALS_WOUND=27: what a save keeps. First load: one animal dies by a blade, one is hurt and lives, fire and frost hit the meadow. Then the test saves,
// and another one dies. The camera stands at the same place after each further load. Pictures: zVisuals-t<load><a or b>.bmp
static void KeepCamera(zMAT4& m) {
  static int load = -1, f = 0;
  static zVEC3 base(0, 0, 0), a(0, 0, 0), side(0, 0, 0);
  oCNpc* const hero = oCNpc::player;
  if (load != Traces_Loads()) {
    load = Traces_Loads();
    f = 0;
  }
  f++;
  if (load == 1 && f == 60) {
    base = hero->GetPositionWorld();
    a = hero->GetAtVectorWorld();
    side = hero->GetRightVectorWorld();
  }
  if (base[0] == 0 && base[2] == 0) return;
  const zVEC3 mid = base + a * 300.0f;
  static oCNpc *dies = nullptr, *lives = nullptr, *later = nullptr;
  auto summon = [&](const char* n, zVEC3 at) { return ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING(n)), at, 100); };
  auto kill = [&](oCNpc* n) {
    if (!n) {
      Log("TEST keep: NOBODY to kill");
      return;
    }
    n->attribute[0] = n->attribute[1] = 20;
    if (!hero->GetWeapon())
      for (const char* w : { "ITMW_1H_SWORD_03", "ITMW_1H_SWORD_01", "ITMW_1H_SLD_SWORD", "ITMW_1H_MIL_SWORD", "ITMW_1H_VLK_SWORD" })
        if (const int i = parser->GetIndex(zSTRING(w)); i >= 0) {
          hero->PutInSlot(zSTRING("ZS_RIGHTHAND"), zfactory->CreateItem(i), 1);
          break;
        }
    hero->SetWeaponMode(3);
    ((zCVob*)n)->OnDamage(hero, hero, 400.0f, oEDamageType_Edge, n->GetPositionWorld());
    Log("TEST keep: one struck, life %d", n->attribute[0]);
  };
  if (load == 1) {
    if (f == 70) {
      dies = summon("SCAVENGER", mid);
      lives = summon("WOLF", mid + side * 190.0f);
    }
    if (f == 72)
      for (oCNpc* n : { dies, lives })
        if (n) n->SetHeadingAtWorld(side * -1.0f);
    const float down[3] = { a[0] * 0.7f, -0.7f, a[2] * 0.7f };
    auto spell = [&](zVEC3 at, int what) {
      const float from[3] = { at[0], at[1] + 100, at[2] }, way[3] = { 0, -500, 0 };
      SceneHit h;
      if (Scene_Trace(from, way, h)) Impact_Spell(h.at, down, what, 1);
    };
    if (f == 90) {
      spell(mid + a * 260.0f - side * 160.0f, HIT_BURN);
      spell(mid + a * 260.0f + side * 200.0f, HIT_FROST);
    }
    if (f == 100 && lives) {
      const zVEC3 p = hero->GetPositionWorld();
      const float from[3] = { p[0], p[1] + 40, p[2] };
      for (int k = 0; k < 3; k++) Wounds_Test(lives, 0, from, 0.45f + 0.15f * k, 0.35f);
    }
    if (f == 170) kill(dies);
    if (f == 470) later = summon("SCAVENGER", mid - side * 200.0f);
    if (f == 500) kill(later);
  }
  int guard = 0;
  std::vector<oCNpc*> near_;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++)
    if (oCNpc* const n = l->GetData())
      if (n != hero && n->attribute[0] > 0 && (n->GetPositionWorld() - mid).Length() < 700) near_.push_back(n);
  for (oCNpc* n : near_) {
    const zSTRING who_ = n->GetInstanceName();
    // whoever else is about goes out of the picture
    if (!strstr(who_.ToChar() ? who_.ToChar() : "", "WOLF") && !strstr(who_.ToChar() ? who_.ToChar() : "", "SCAVENGER")) {
      zVEC3 off = base - a * 2500.0f;
      n->ResetPos(off);
      continue;
    }
    n->state.EndCurrentState();
    if (n->GetEM(0)) n->GetEM(0)->KillMessages();
  }
  zVEC3 eye = base - a * 60.0f;
  eye[1] += 170;
  const float c = 0.90f, s = 0.436f, look[3] = { a[0] * c, -s, a[2] * c }, up[3] = { a[0] * s, c, a[2] * s };
  for (int i = 0; i < 3; i++) {
    m[i][0] = side[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  if (f == 380) sprintf_s(g_sheetName, "zVisuals-t%da.bmp", load);
  if (f == 680) sprintf_s(g_sheetName, "zVisuals-t%db.bmp", load);
}
// ZVISUALS_WOUND=28: five people in a row, and each loses another limb. ZVISUALS_PREY: who they are, one or several with + in between. ZVISUALS_DIES=1: also those who would
// only fall down. ZVISUALS_HURT=1: everybody has all the wounds that fit before the limb goes. Pictures: zVisuals-p<load><n>.bmp. A test that saves and loads sees them again
static void PeopleCamera(zMAT4& m) {
  static int load = -1, f = 0;
  static zVEC3 base(0, 0, 0), a(0, 0, 0), side(0, 0, 0);
  static oCNpc* all[5] = {};
  static const char* const limbs[5] = { "R UPPERARM", "HEAD", "L THIGH", "L FOREARM", "R CALF" };
  oCNpc* const hero = oCNpc::player;
  if (load != Traces_Loads()) {
    load = Traces_Loads();
    f = 0;
  }
  f++;
  if (load == 1 && f == 60) {
    base = hero->GetPositionWorld();
    a = hero->GetAtVectorWorld();
    side = hero->GetRightVectorWorld();
  }
  if (base[0] == 0 && base[2] == 0) return;
  if (load == 1 && f == 70) {
    char names[300] = "BDT_1013_BANDIT_L";
    GetEnvironmentVariableA("ZVISUALS_PREY", names, sizeof(names));
    std::vector<std::string> who;
    for (char* t = strtok(names, "+"); t; t = strtok(nullptr, "+")) who.push_back(t);
    for (int k = 0; k < 5; k++) {
      const std::string& n = who[k % who.size()];
      const int index = parser->GetIndex(zSTRING(n.c_str()));
      const zVEC3 at = base + a * 330.0f + side * ((k - 2) * 135.0f);
      all[k] = index >= 0 ? ogame->GetSpawnManager()->SummonNpc(index, at, 100) : nullptr;
      if (!all[k]) Log("TEST people: %s is NOT there (%d)", n.c_str(), index);
    }
    if (!hero->GetWeapon())
      for (const char* w : { "ITMW_1H_SWORD_03", "ITMW_1H_SWORD_01", "ITMW_1H_SLD_SWORD", "ITMW_1H_MIL_SWORD", "ITMW_1H_VLK_SWORD" })
        if (const int i = parser->GetIndex(zSTRING(w)); i >= 0) {
          hero->PutInSlot(zSTRING("ZS_RIGHTHAND"), zfactory->CreateItem(i), 1);
          break;
        }
    hero->SetWeaponMode(3);
  }
  static const int near_ = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_NEAR", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  static const bool dies = GetEnvironmentVariableA("ZVISUALS_DIES", nullptr, 0) > 0;
  if (load == 1 && f > 70 && f < 200)
    for (oCNpc* n : all)
      if (n && n->attribute[0] > 1) {
        n->state.EndCurrentState();
        if (n->GetEM(0)) n->GetEM(0)->KillMessages();
        n->SetHeadingAtWorld(a * -1.0f);
      }
  static const bool still = GetEnvironmentVariableA("ZVISUALS_STILL", nullptr, 0) > 0;
  if (load == 1)
    for (int k = 0; k < 5; k++)
      if (f == 160 + (still ? 0 : k * 6) && all[k]) {
        oCNpc* const n = all[k];
        n->attribute[0] = n->attribute[1] = 60;
        static const bool hurt = GetEnvironmentVariableA("ZVISUALS_HURT", nullptr, 0) > 0;
        if (hurt)
          for (int i = 0; i < 24; i++) {
            const zVEC3 p = n->GetPositionWorld() + a * (i & 1 ? 200.0f : -200.0f);
            const float from[3] = { p[0], p[1] + 40, p[2] };
            Wounds_Test(n, i % 7, from, 0.30f + 0.06f * (i * 5 % 11), 0.30f);
          }
        Wounds_TestLimb(limbs[k]);
        ((zCVob*)n)->OnDamage(hero, hero, 900.0f, oEDamageType_Edge, n->GetPositionWorld());
        Wounds_TestLimb(nullptr);
        Log("TEST people: %d without %s: life %d, %s", k, limbs[k], n->attribute[0],
            n->IsDead()          ? "dead"
            : n->IsUnconscious() ? "on the ground, alive"
                                 : "alive");
        if (dies && !n->IsDead()) {
          n->attribute[0] = 0;
          n->DoDie(hero);
        }
      }
  // the hero is not in the picture
  if (f > 200) {
    zVEC3 off = base - a * 250.0f;
    hero->ResetPos(off);
  }
  zVEC3 eye = base + a * 35.0f;
  eye[1] += f < 200 ? 75 : 110;
  if (near_ >= 0) {
    eye = eye + side * ((near_ - 2) * 135.0f) + a * 170.0f;
    eye[1] += f < 200 ? 10 : 20;
  }
  const float s = f < 200 ? 0.25f : 0.45f, c = sqrtf(1 - s * s), look[3] = { a[0] * c, -s, a[2] * c }, up[3] = { a[0] * s, c, a[2] * s };
  for (int i = 0; i < 3; i++) {
    m[i][0] = side[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
  const int kAt[6] = { still ? 159 : 150, still ? 163 : 166, 175, 196, 250, 390 };
  for (int i = 0; i < 6; i++)
    if (f == kAt[i] + (load > 1 ? 1 : 0)) sprintf_s(g_sheetName, "zVisuals-p%d%d.bmp", load, i);
}
static void WoundCamera(zMAT4& m) {
  if (SheetCamera(m)) return;
  static oCNpc* who = nullptr;
  static zVEC3 stand;
  static oCNpc* prey = nullptr;
  oCNpc* hero = oCNpc::player;
  if (WoundTest() < 0 || !hero || !hero->homeWorld) return;
  if (WoundTest() == 27) {
    KeepCamera(m);
    return;
  }
  if (WoundTest() == 28) {
    PeopleCamera(m);
    return;
  }
  if (g_testFrame == 30) {
    char name[64] = "SCAVENGER";
    GetEnvironmentVariableA("ZVISUALS_WHO", name, sizeof(name));
    const int index = parser->GetIndex(zSTRING(name));
    if (index >= 0) who = ogame->GetSpawnManager()->SummonNpc(index, hero->GetPositionWorld() + hero->GetAtVectorWorld() * 260.0f, 100);
    Log("TEST wound: %s is %d, %s", name, index, who ? "there" : "NOT there");
  }
  if (!who || !who->homeWorld) return;
  if (WoundTest() == 25) {
    Duel(m, who);
    return;
  }
  if (WoundTest() == 26) {
    Brawl(m, who);
    return;
  }
  oCNpc* const shown = prey && prey->homeWorld ? prey : who;
  const zVEC3 at = shown->GetPositionWorld(), side = shown->GetRightVectorWorld(), ahead = shown->GetAtVectorWorld();
  const zTBBox3D& b = shown->bbox3D;
  const float large = std::max({ b.maxs[0] - b.mins[0], b.maxs[1] - b.mins[1], b.maxs[2] - b.mins[2] });
  zVEC3 eye = at + side * (large * 0.50f + 35) + ahead * large * 0.25f;
  eye[1] += large * 0.22f;
  if (WoundTest() == 22 && shown == prey) {
    eye = at + ahead * (large * 0.45f + 45) + side * (g_testFrame / 130 % 3 == 2 ? -70.0f : 70.0f);
    eye[1] += 60;
  }
  const float from[3] = { eye[0], eye[1], eye[2] };
  if (g_testFrame == 110 && (WoundTest() < 10 || WoundTest() == 20 || WoundTest() == 24)) who->attribute[0] = std::max(who->attribute[1] * 6 / 10, 1);
  if (WoundTest() < 9 && g_testFrame == 120) Wounds_Test(who, WoundTest(), from, 0.65f);
  // 21 = it attacks the player, and the engine says where the blows go
  if (WoundTest() == 21 || WoundTest() == 22) {
    hero->attribute[0] = hero->attribute[1] = 400;
    if (g_testFrame == 90) {
      who->SetEnemy(hero);
      const char* name = who->IsHuman() ? "ZS_ATTACK" : "ZS_MM_ATTACK";
      zCPar_Symbol* target = parser->GetSymbol(zSTRING("OTHER"));
      if (target) target->offset = (int)(size_t)(oCNpc*)hero;
      if (who->IsHuman()) who->EquipBestWeapon(2);
      const int went = who->state.StartAIState(zSTRING(name), 0, 0, 0, 0);
      Log("TEST attack: %s, %d", name, went);
    }
    // The swing by hand, since they only circle, and at something else: the player cannot be hurt in tests. The blow falls at another moment each time
    if (WoundTest() == 21 && g_testFrame == 95) {
      prey = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING("SCAVENGER")), who->GetPositionWorld() + who->GetAtVectorWorld() * 110.0f, 100);
      if (prey) prey->attribute[0] = prey->attribute[1] = 1000;
    }
    if (WoundTest() == 21 && prey && prey->homeWorld && g_testFrame >= 300) {
      const int k = g_testFrame / 150, in = g_testFrame % 150;
      if (in == 0) {
        if (who->IsHuman()) who->SetWeaponMode(3);
        who->SetPositionWorld(prey->GetPositionWorld() - prey->GetRightVectorWorld() * 100.0f);
        who->SetHeadingAtWorld(prey->GetRightVectorWorld());
        zCModel* m = who->GetModel();
        for (const char* ani : { "S_1HATTACK", "S_2HATTACK", "S_FISTATTACK" })
          if (m && (!who->GetWeapon() ? strstr(ani, "FIST") != nullptr : strstr(ani, "FIST") == nullptr) && m->GetAniIDFromAniName(zSTRING(ani)) >= 0) {
            m->StartAni(zSTRING(ani), 0);
            break;
          }
      }
      if (in == 12 + k * 4)
        ((zCVob*)prey)->OnDamage(who, who, k == 2 ? 60.0f : k == 3 ? 250.0f : k == 4 ? 400.0f : 1500.0f, oEDamageType_Edge, prey->GetPositionWorld());
    }
    if (g_testFrame % 100 == 0) {
      const zVEC3 a = who->GetPositionWorld(), h = hero->GetPositionWorld();
      Log("TEST attack: %.0f cm away, weapon %d, life of the player %d", (a - h).Length(), who->GetWeapon() != nullptr, hero->attribute[0]);
    }
  }
  // 22 = real blows of the engine against something that stands still: from above, from the left, from the right
  if (WoundTest() == 22) {
    if (g_testFrame == 240) {
      prey = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING(who->IsHuman() ? "SCAVENGER" : "MEATBUG")),
                                                 who->GetPositionWorld() + who->GetAtVectorWorld() * 130.0f, 100);
      stand = prey ? prey->GetPositionWorld() : stand;
    }
    if (prey && prey->homeWorld && g_testFrame > 250) {
      const int blow = g_testFrame / 130 % 3, in = g_testFrame % 130;
      if (in < 24) {
        prey->attribute[0] = prey->attribute[1] = 300;
        const zVEC3 way = prey->GetAtVectorWorld();
        prey->state.EndCurrentState();
        who->state.EndCurrentState();
        prey->GetEM(0)->KillMessages();
        who->GetEM(0)->KillMessages();
        if (in < 2) who->SetWeaponMode(3);
        if (in < 4) {
          zVEC3 to = prey->GetPositionWorld() + way * 130.0f;
          who->ResetPos(to);
        }
        who->SetHeadingAtWorld(way * -1.0f);
        who->SetEnemy(prey);
      }
      if (in == 24) {
        auto* c = who->human_ai;
        const int ani = who->GetModel()->GetAniIDFromAniName(zSTRING(blow == 0 ? "S_1HATTACK" : blow == 1 ? "T_1HATTACKL" : "T_1HATTACKR"));
        oCMsgAttack* m = new oCMsgAttack(blow == 0   ? oCMsgAttack::EV_ATTACKFORWARD
                                         : blow == 1 ? oCMsgAttack::EV_ATTACKLEFT
                                                     : oCMsgAttack::EV_ATTACKRIGHT,
                                         ani, 0);

        who->GetEM(0)->OnMessage(m, who);
        Log("TEST blow %s, weapon %d, ani %d (%d %d %d), mode %d",
            blow == 0   ? "from above"
            : blow == 1 ? "to the left"
                        : "to the right",
            who->GetWeapon() != nullptr, ani, c->_t_hitf, c->_t_hitl, c->_t_hitr, who->GetWeaponMode());
      }
      if (in > 24 && in < 40 && in % 4 == 0) {
        char s[160] = {};
        zCModel* w = who->GetModel();
        for (int i = 0; i < w->numActiveAnis && i < 6; i++)
          if (w->aniChannels[i] && w->aniChannels[i]->protoAni)
            sprintf_s(s + strlen(s), 160 - strlen(s), " %.20s@%.1f", w->aniChannels[i]->protoAni->aniName.ToChar(), w->aniChannels[i]->actFrame);
        Log("TEST now: %s, messages %d, %.0f cm", s, who->GetEM(0)->GetNumMessages(), (who->GetPositionWorld() - prey->GetPositionWorld()).Length());
      }
    }
  }
  if (WoundTest() == 24 && g_testFrame == 120) Wounds_Test(who, 24, from, 0);
  // 20 = a limb is cut off
  if (WoundTest() == 20 && g_testFrame == 250) Wounds_Test(who, 10, from, 0.25f + 0.05f * (GetTickCount() % 12));
  if (WoundTest() == 9 && g_testFrame >= 120 && g_testFrame < 120 + 35 && g_testFrame % 5 == 0)
    Wounds_Test(who, (g_testFrame - 120) / 5, from, 0.35f + 0.09f * ((g_testFrame - 120) / 5 % 6));
  if (WoundTest() == 10 && (g_testFrame == 120 || g_testFrame == 150 || g_testFrame == 180)) {
    who->attribute[0] = who->attribute[1] = 1000;
    const int kind = g_testFrame == 120 ? oEDamageType_Edge : g_testFrame == 150 ? oEDamageType_Fire : oEDamageType_Point;
    ((zCVob*)who)->OnDamage(hero, hero, 300, kind, who->GetPositionWorld());
    Log("TEST wound: the engine did %d, life %d", kind, who->attribute[0]);
  }
  float look[3] = { at[0] - eye[0], (b.mins[1] + b.maxs[1]) / 2 - eye[1], at[2] - eye[2] };
  const float l = sqrtf(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]), f = std::max(sqrtf(look[0] * look[0] + look[2] * look[2]), 1.0f);
  for (float& v : look) v /= l;
  const float right[3] = { look[2] * l / f, 0, -look[0] * l / f }, up[3] = { look[1] * right[2], look[2] * right[0] - look[0] * right[2], -look[1] * right[0] };
  for (int i = 0; i < 3; i++) {
    m[i][0] = right[i];
    m[i][1] = up[i];
    m[i][2] = look[i];
    m[i][3] = eye[i];
  }
}
static int TestTake() {
  static const int count = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_TAKE", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  return count;
}
static void TakeItem() {
#if !defined(__G1)
  oCNpc* p = oCNpc::player;
  if (!p || !p->homeWorld || g_testFrame < 300 || !parser) return;
  static oCItem* item = nullptr;
  const int part = g_testFrame % 120;
  auto key = [](WORD scan, bool down) {
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wScan = scan;
    i.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
    SendInput(1, &i, sizeof(i));
  };
  if (part == 40) {
    const char* const names[] = { "ITMI_GOLD", "ITPO_HEALTH_01", "ITFO_APPLE" };
    const int index = parser->GetIndex(zSTRING(names[g_testFrame / 120 % 3]));
    if (index < 0) return;
    item = zfactory->CreateItem(index);
    zVEC3 at = p->GetPositionWorld() + p->GetAtVectorWorld() * 110.0f;
    at[1] -= 60;
    item->SetPositionWorld(at);
    p->homeWorld->AddVob(item);
    Log("TEST picture %d puts %s down", g_testFrame - 400, names[g_testFrame / 120 % 3]);
  }
  // the action key of a person, for whatever looks at it
  if (part == 60) {
    if (item) p->SetFocusVob(item);
    key(0x1D, true);
  }
  if (part == 75) {
    key(0x1D, false);
    Log("TEST picture %d: the thing is %s", g_testFrame - 400, item && item->homeWorld ? "still there" : "gone");
  }
#endif
}
// ZVISUALS_TRADE: the nearest person comes with a halberd and many weapons and trades with the player. At the end somebody stands right before
// the camera: what is so near must not hide the things in the bags
static void TradeTest() {
#if !defined(__G1)
  static const int how = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_TRADE", v, sizeof(v)) > 0 ? std::max(atoi(v), 1) : 0;
  }();
  static int frames = 0;
  static oCNpc* who = nullptr;
  oCNpc* const p = oCNpc::player;
  if (!how || !p || !p->homeWorld || !parser || ++frames < 250) return;
  if (frames == 250) {
    const int guard = parser->GetIndex(zSTRING("MIL_6308_GUARD"));
    if (guard < 0 || !(who = ogame->GetSpawnManager()->SummonNpc(guard, p->GetPositionWorld() + p->GetAtVectorWorld() * 190.0f, 0))) {
      Log("TEST trade: nobody is there");
      return;
    }
    int count = 0;
    const int kind = parser->GetIndex(zSTRING("C_ITEM"));
    for (int i = parser->GetInstance(kind, 0), left = 20000; i >= 0 && left > 0 && count < 60; i++, left--) {
      zCPar_Symbol* const s = parser->GetSymbol(i);
      if (!s) break;
      const char* const name = s->name.ToChar();
      if (!name || (strncmp(name, "ITMW_", 5) && strncmp(name, "ITRW_", 5)) || strchr(name, '.')) continue;
      if (oCItem* const item = zfactory->CreateItem(i)) {
        who->PutInInv(item);
        count++;
      }
    }
    if (const int i = parser->GetIndex(zSTRING("ITMW_HALBERD")); i >= 0)
      if (oCItem* item = zfactory->CreateItem(i)) {
        who->SetAttribute(NPC_ATR_STRENGTH, 500);
        who->SetAttribute(NPC_ATR_DEXTERITY, 500);
        item = who->PutInInv(item);
        who->EquipItem(item);
      }
    Log("TEST trade: %d weapons ", count);
  }
  auto put = [&](const zVEC3& at) {
    who->SetCollDet(FALSE);
    who->SetPositionWorld(at);
  };
  if (who && frames < 330) {
    put(p->GetPositionWorld() + p->GetAtVectorWorld() * 190.0f);
    who->SetHeadingAtWorld(p->GetAtVectorWorld());
  }
  if (who && frames == 330) {
    oCInformationManager& m = oCInformationManager::GetInformationManager();
    m.DlgTrade->SetNpcLeft(who);
    m.DlgTrade->SetNpcRight(p);
    m.DlgTrade->Activate(1);
    m.DlgTrade->StartSelection();
  }
  if (who && frames > 400) {
    const zMAT4& m = ogame->GetCamera()->connectedVob->trafoObjToWorld;
    put(zVEC3(m[0][3] + m[0][2] * 75 - m[0][0] * 45, m[1][3] + m[1][2] * 75, m[2][3] + m[2][2] * 75 - m[2][0] * 45));
  }
  if (frames == 320 || frames == 400 || frames == 440) {
    char path[64];
    sprintf(path, "zVisuals-trade-%d.bmp", frames);
    Post_Save(path);
  }
#endif
}
void __fastcall Render_h(void*, void*);
static auto Hook_Render = Union::CreateHook((void*)At(0x0063DBE0, 0x006C86A0), &Render_h, Union::HookType::Hook_Detours);
void __fastcall Render_h(void* self, void* edx) {
  ReadSettings();
  static bool on = g_wanted.on, held = false, roomMade = false;
  const bool down = (GetAsyncKeyState(VK_F8) & 0x8000) && GetActiveWindow();
  static bool said = false;
  if (Post_Is11() && ogame && ogame->GetGameWorld()) {
    Hang11_World(zSTRING(ogame->GetGameWorld()->GetWorldFilename()).ToChar());
    oCNpc* const n = oCNpc::player ? oCNpc::player->GetFocusNpc() : nullptr;
    Hang11_Looking(n ? zSTRING(n->GetInstanceName()).ToChar() : "");
  }
  if (!said && Hang11_Careful() && screen) {
    said = true;
    screen->PrintTimedCX(600,
                         zSTRING(Polish() ? "zVisuals: karta graficzna ostatnio si\xEA zatrzyma\xB3"
                                            "a. Ten start jest wolniejszy i szuka przyczyny"
                                          : "zVisuals: the graphics card stopped last time. This start is slower and looks for the cause"),
                         9000, nullptr);
  }
  // without memory it cannot switch anything on, and says why
  if (down && !held && roomMade) {
    on = true;
    if (screen)
      screen->PrintTimedCX(600,
                           zSTRING(Polish() ? "zVisuals: czeka, bo grze brakuje pami\xEA"
                                              "ci. Pomo\xBF"
                                              "e zapis i ponowny start"
                                            : "zVisuals: waiting, the game is out of memory. A save and a restart help"),
                           4000, nullptr);
  } else if (down && !held) {
    on = !on;
    if (screen)
      screen->PrintTimedCX(600,
                           zSTRING(Polish() ? (on ? "zVisuals: w\xB3\xB9"
                                                    "czone"
                                                  : "zVisuals: wy\xB3\xB9"
                                                    "czone")
                                   : on     ? "zVisuals: on"
                                            : "zVisuals: off"),
                           1500, nullptr);
  }
  held = down;
  // the panel changes it as well
  static bool enabled = g_wanted.on;
  if (g_wanted.on != enabled) on = enabled = g_wanted.on;
  Panel_Frame();
  {
    Cost work(COST_FIGHT);
    Traces_Frame();
  }
  if (TestHour() >= 0 && ogame && ogame->GetWorldTimer()) {
    int& frames = g_testFrame;
    // monsters do not wait until the pictures are done
    if (oCNpc::player) {
      oCNpc::player->attribute[NPC_ATR_HITPOINTS] = oCNpc::player->attribute[NPC_ATR_HITPOINTSMAX];
      oCNpc::player->SetFlag(2);
    }
    // setting the time is expensive: all people get their daily routine again
    int hour = 0, minute = 0;
    ogame->GetWorldTimer()->GetTime(hour, minute);
    if (hour != TestHour()) ogame->SetTime(ogame->GetWorldTimer()->GetDay(), TestHour(), 30);
    // ZVISUALS_BAG: open the inventory for a second, close it, and again. Its items are drawn in worlds of their own
    static const bool bag = GetEnvironmentVariableA("ZVISUALS_BAG", nullptr, 0) > 0;
    if (bag && oCNpc::player && frames > 200 && frames % 100 == 20) {
      OpenBag();
      Log("TEST inventory open");
    }
    if (bag && oCNpc::player && frames > 200 && frames % 100 == 80) {
      oCNpc::player->CloseInventory();
      Log("TEST inventory closed");
    }
    // look at the sun
    static const bool still = GetEnvironmentVariableA("ZVISUALS_STILL", nullptr, 0) > 0;
    if (!still && frames % 60 == 30 && oCNpc::player) {
      const zVEC3 at = oCNpc::player->GetPositionWorld();
      oCNpc::player->SetHeadingYWorld(zVEC3(at[0] + g_sunWay[0] * 1000, at[1], at[2] + g_sunWay[2] * 1000));
    }
    static ULONGLONG since = 0;
    if (frames % 150 == 0) {
      if (since) Log("TEST 150 pictures with zVisuals %s: %.1f ms each", on ? "on" : "off", (GetTickCount64() - since) / 150.0);
      since = GetTickCount64();
    }
    // measuring needs the effects all the time
    static const bool always =
        GetEnvironmentVariableA("ZVISUALS_PROFILE", nullptr, 0) > 0 || GetEnvironmentVariableA("ZVISUALS_GROUND", nullptr, 0) > 0 || StrollEach() > 0;
    on = frames++ / 150 % 2 == 1 || always;
    if (Film() >= 0) on = Film() == 1;
    // ZVISUALS_ONLY=0: off all the time
    static const bool never = [] {
      char v[8] = {};
      return GetEnvironmentVariableA("ZVISUALS_ONLY", v, sizeof(v)) > 0 && atoi(v) == 0;
    }();
    if (never) on = false;
    if ((DuelCam() || WoundTest() == 27) && !never) on = true;
  }
  // ZVISUALS_OFFAT=n: off for 40 pictures in the middle of a fight, then on again
  static const int offAt = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_OFFAT", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  if (offAt && g_testIn >= offAt && g_testIn < offAt + 40) on = false;
  Use(on);
  if (on && Panel_Probe()) Use(false);
  const bool out = Memory_Out();
  if (out) {
    Use(false);
    if (!roomMade) Post_Free();
  }
  roomMade = out;
  // ZVISUALS_TIMES: how long each picture takes. The mean hides a picture that stands still
  static const bool times = GetEnvironmentVariableA("ZVISUALS_TIMES", nullptr, 0) > 0;
  if (times && ogame) {
    static LARGE_INTEGER last{}, second{};
    static std::vector<float> all;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!second.QuadPart) QueryPerformanceFrequency(&second);
    const float ms = (now.QuadPart - last.QuadPart) * 1000.0f / second.QuadPart;
    last = now;
    if (g_testFrame > 200) all.push_back(ms);
    if (all.size() == 600) {
      std::vector<float> s = all;
      std::sort(s.begin(), s.end());
      float sum = 0;
      for (float x : s) sum += x;
      Log("TIMES %s: mean %.2f, median %.2f, 95%% %.2f, 99%% %.2f, slowest %.1f %.1f %.1f ms, more than twice the median: %d of 600", g_set.on ? "on" : "off",
          sum / 600, s[300], s[570], s[594], s[599], s[598], s[597], (int)(s.end() - std::upper_bound(s.begin(), s.end(), s[300] * 2)));
      all.clear();
    }
  }
  {
    Cost work(COST_FIGHT);
    Impact_Frame();
  }
  if (TestTake() >= 0) TakeItem();
  Hook_Render(self, edx);
  TradeTest();
  // every single picture, with the interface
  if (TestTake() >= 0 && g_testFrame >= 400 && g_testFrame < 400 + TestTake()) {
    char path[64];
    sprintf(path, "zVisuals-f%04d.bmp", g_testFrame - 400);
    Post_Save(path, true);
  }
}

// The world has been drawn, the interface has not
static zCCamera* g_camera = nullptr;
static bool g_early = false;
static float g_wetNow = 0;
static Lamps g_lamps{};
static bool g_personShadows = false;
static View Eye() {
  float x = 90, y = 60;
  g_camera->GetFOV(x, y);
  // GD3D11 has a near and a far end of its own
  if (const float* p = Post_Is11() ? Post11_Projection() : nullptr) return { p[0], p[1], p[2], p[3] };
  return { g_camera->nearClipZ, g_camera->farClipZ, tanf(x * 0.00872665f), tanf(y * 0.00872665f) };
}
// A save can be loaded in the middle of a picture. The game has a new camera then, and the one of this picture is gone
static bool Alive(const zCCamera& camera) { return ogame && (ogame->GetCamera() == &camera || zCCamera::activeCam == &camera); }
// The new camera usually gets the memory of the old one, and then nothing happens. For the test the old memory is overwritten instead,
// as if something else had been faster. zCSession::CamInit makes the new camera
static void __fastcall CamInit_h(zCSession*, void*);
using CamInitHook = decltype(Union::CreateHook((void*)At(0x005B7560, 0x005DEA80), &CamInit_h, Union::HookType::Hook_Detours));
static CamInitHook* g_camInit = nullptr;
static void __fastcall CamInit_h(zCSession* session, void* edx) {
  zCCamera* const old = session->camera;
  session->camera = nullptr;
  (*g_camInit)(session, edx);
  Log("TEST old camera %p, new camera %p", old, session->camera);
  if (!old) return;
  ((void(__thiscall*)(zCCamera*))At(0x005360C0, 0x0054A290))(old);
  memset((void*)old, 0xF1, 0x924);
}
// for tests: ZVISUALS_NEST = load slot 18 when the world has been drawn, but not yet the rest of the picture. 1 = without the check for the camera
static int NestTest() {
  static const int nest = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_NEST", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  return nest;
}
// for tests: ZVISUALS_WALK=<degrees>: two seconds after the load the hero goes 16 m that way (0 = ahead), with a line in the log and a small
// picture every 0.4 seconds
static void WalkTest(const Place& place) {
  static const int way = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_WALK", v, sizeof(v)) > 0 ? atoi(v) : -1;
  }();
  oCNpc* const p = oCNpc::player;
  if (way < 0 || !p) return;
  static const ULONGLONG start = GetTickCount64();
  static ULONGLONG last = start, told = 0;
  static zVEC3 ahead;
  static bool known = false;
  static int n = 0;
  const ULONGLONG now = GetTickCount64();
  if (!known) {
    known = true;
    const zVEC3 a = p->GetAtVectorWorld();
    const float r = way * 0.01745329f, c = cosf(r), s = sinf(r);
    ahead = zVEC3(a[0] * c + a[2] * s, 0, a[2] * c - a[0] * s);
    p->SetHeadingAtWorld(ahead);
  }
  const float passed = std::min((now - last) / 1000.0f, 0.1f);
  last = now;
  if (now - start > 2000 && now - start < 6000) p->SetPositionWorld(p->GetPositionWorld() + ahead * (400 * passed));
  if (now - told < 400 || now - start > 9000) return;
  told = now;
  const zVEC3 at = p->GetPositionWorld();
  const zSTRING* sector = p->GetSectorNameVobIsIn();
  auto& info = oCInformationManager::GetInformationManager();
  Log("WALK %02d %.1f s at %.0f %.0f %.0f sector '%s' outdoors %.2f, talk %d %p, blur %.0f, fog %.0f to %.0f color %.2f %.2f %.2f, mist %.2f, sun %.2f", n,
      (now - start) / 1000.0f, at[0], at[1], at[2], sector && sector->ToChar() ? sector->ToChar() : "", place.rain[3], !info.HasFinished(), info.Npc,
      place.weather[2], place.sea[1], place.sea[2], place.above[0], place.above[1], place.above[2], place.weather[0], place.clouds[3]);
  char path[64];
  sprintf(path, "zVisuals-walk-%02d.bmp", n++);
  Post_Save(path);
}
// The engine can draw the whole map when it is allowed to, and its fog goes along. The game gets both numbers from its files before this plugin
// is there, and writes them back when it is left, so they are changed here, in each picture, and only in memory
static void SeeFar() {
#if defined(__G1)
  oCWorld* world = ogame ? ogame->GetGameWorld() : nullptr;
  zCSkyControler_Outdoor* sky = world ? zDYNAMIC_CAST<zCSkyControler_Outdoor>(world->GetActiveSkyControler()) : nullptr;
  // what the game wanted, and what stands there because of us
  struct Number {
    const void* of = nullptr;
    float own = 1, ours = -1;
  };
  static Number ground, things;
  auto set = [](Number& n, const void* of, float& now, float times) {
    if (n.of != of || now != n.ours) {
      n.of = of;
      n.own = now;
    }
    now = n.ours = n.own * times;
  };
  if (!sky) return;
  set(ground, sky, sky->userFarZScalability, 1 + 9 * g_set.view);
  set(things, world, world->vobFarClipZScalability, 1 + 5 * g_set.view);
#endif
}
struct GivesWay {
  struct One {
    zCVob* vob;
    zMAT4 was, shown;
  };
  std::vector<One> all;
  GivesWay() {
    const void* who;
    float off[3], axis[3], tilt, turn;
    for (int i = 0; Impact_Shift(i, who, off, axis, tilt); i++) {
      // does it still exist?
      oCNpc* npc = nullptr;
      int guard = 0;
      for (auto* l = ogame->GetGameWorld()->voblist_npcs; l && guard++ < 5000; l = l->GetNextInList())
        if (l->GetData() == who) {
          npc = l->GetData();
          break;
        }
      if (!npc || std::any_of(all.begin(), all.end(), [&](const One& o) { return o.vob == npc; })) continue;
      all.push_back({ npc, npc->trafoObjToWorld, npc->trafoObjToWorld });
      zMAT4& m = npc->trafoObjToWorld;
      const float foot = npc->bbox3D.mins[1] - m[1][3], c = cosf(tilt), s = sinf(tilt), x = axis[0], z = axis[2];
      // around a level axis that goes through the feet
      const float r[3][3] = { { c + x * x * (1 - c), -z * s, x * z * (1 - c) }, { z * s, c, -x * s }, { x * z * (1 - c), x * s, c + z * z * (1 - c) } };
      float n[3][4];
      for (int a = 0; a < 3; a++) {
        for (int b = 0; b < 3; b++) n[a][b] = r[a][0] * m[0][b] + r[a][1] * m[1][b] + r[a][2] * m[2][b];
        n[a][3] = m[a][3] + off[a] - r[a][1] * foot + (a == 1 ? foot : 0);
      }
      for (int a = 0; a < 3; a++)
        for (int b = 0; b < 4; b++) m[a][b] = n[a][b];
    }
    for (int i = 0; Wounds_Apart(i, who, off, turn); i++) {
      oCNpc* npc = nullptr;
      int guard = 0;
      for (auto* l = ogame->GetGameWorld()->voblist_npcs; l && guard++ < 5000; l = l->GetNextInList())
        if (l->GetData() == who) {
          npc = l->GetData();
          break;
        }
      if (!npc) continue;
      if (std::none_of(all.begin(), all.end(), [&](const One& o) { return o.vob == npc; })) all.push_back({ npc, npc->trafoObjToWorld, npc->trafoObjToWorld });
      if (turn != 0) {
        zMAT4& m = npc->trafoObjToWorld;
        const float c = cosf(turn), s = sinf(turn);
        for (int k = 0; k < 3; k++) {
          const float x = m[0][k], z = m[2][k];
          m[0][k] = x * c + z * s;
          m[2][k] = z * c - x * s;
        }
      }
      npc->trafoObjToWorld[0][3] += off[0];
      npc->trafoObjToWorld[1][3] += off[1];
      npc->trafoObjToWorld[2][3] += off[2];
    }
    for (One& o : all) o.shown = o.vob->trafoObjToWorld;
    Wounds_Moved(true);
  }
  // While the world is drawn the game moves people on: whoever dies sinks to the ground then. That must stay, only our own shift is taken back
  ~GivesWay() {
    Wounds_Moved(false);
    for (One& o : all) {
      zMAT4& m = o.vob->trafoObjToWorld;
      zMAT4 now = m;
      bool turned = false, ours = false;
      for (int a = 0; a < 3; a++)
        for (int b = 0; b < 3; b++) {
          if (now[a][b] != o.shown[a][b]) turned = true;
          if (o.was[a][b] != o.shown[a][b]) ours = true;
        }
      m = o.was;
      // back = was * (shown turned the other way) * now
      if (turned && !ours)
        for (int a = 0; a < 3; a++)
          for (int b = 0; b < 3; b++) m[a][b] = now[a][b];
      else if (turned) {
        for (int a = 0; a < 3; a++)
          for (int b = 0; b < 3; b++) {
            float sum = 0;
            for (int i = 0; i < 3; i++)
              for (int k = 0; k < 3; k++) sum += o.was[a][i] * o.shown[k][i] * now[k][b];
            m[a][b] = sum;
          }
        // the axes stay as long as they are and square to each other, or he would shrink from picture to picture
        for (int b = 0; b < 3; b++) {
          float size = 0, l = 0;
          for (int a = 0; a < 3; a++) size += now[a][b] * now[a][b];
          for (int c = 0; c < b; c++) {
            float in = 0, own = 0;
            for (int a = 0; a < 3; a++) {
              in += m[a][b] * m[a][c];
              own += m[a][c] * m[a][c];
            }
            if (own > 0)
              for (int a = 0; a < 3; a++) m[a][b] -= m[a][c] * in / own;
          }
          for (int a = 0; a < 3; a++) l += m[a][b] * m[a][b];
          if (l > 0)
            for (int a = 0; a < 3; a++) m[a][b] *= sqrtf(size / l);
        }
      }
      for (int a = 0; a < 3; a++) m[a][3] = o.was[a][3] + now[a][3] - o.shown[a][3];
    }
  }
};
void __fastcall WorldRender_h(void*, void*, zCCamera&);
static auto Hook_WorldRender = Union::CreateHook((void*)At(0x005F3EC0, 0x00621700), &WorldRender_h, Union::HookType::Hook_Detours);
void __fastcall WorldRender_h(void* world, void* edx, zCCamera& camera) {
  // Items are drawn in small worlds of their own: in the inventory, and by other plugins (Hedin's Quick Loot shows what was taken) even in the
  // middle of our picture. That one is not ours, and it must not end ours
  if (!ogame || world != ogame->GetGameWorld()) {
    zCCamera* const camera_ = g_camera;
    const bool early = g_early, inside = camera_ != nullptr;
    if (TestTake() >= 0 && g_testFrame >= 400) {
      static int told = 0;
      if (told++ < 6) Log("TEST picture %d: another world, %s", g_testFrame - 400, inside ? "inside of the picture" : "outside");
    }
    g_camera = nullptr;
    if (inside) Post_Aside(true);
    Hook_WorldRender(world, edx, camera);
    if (inside) Post_Aside(false);
    g_camera = camera_;
    g_early = early;
    return;
  }
  // under GD3D11 limbs that were cut off are gone for as long as the world is drawn
  struct Folded {
    Folded() {
      Cost work(COST_BODIES);
      Wounds_Fold();
    }
    ~Folded() {
      Cost work(COST_BODIES);
      Wounds_Unfold();
    }
  } folded;
  SeeFar();
  TourTest();
  zMAT4 before{};
  zCVob* const eyes = Film() >= 0 && ogame && world == ogame->GetGameWorld() ? camera.connectedVob : nullptr;
  if (eyes) {
    zMAT4& m = eyes->trafoObjToWorld;
    before = m;
    FilmCamera(m);
  }
  zMAT4 seen{};
  zCVob* const still = !eyes && TestHour() >= 0 && ogame && world == ogame->GetGameWorld() ? camera.connectedVob : nullptr;
  if (still) {
    seen = still->trafoObjToWorld;
    GoTest();
    GoFlat();
    TellWays();
    StillCamera(still->trafoObjToWorld);
    ZooCamera(still->trafoObjToWorld);
    GroundCamera(still->trafoObjToWorld);
    StrollCamera(still->trafoObjToWorld);
    WoundCamera(still->trafoObjToWorld);
  }
  struct Back {
    zCVob* v;
    zMAT4& m;
    ~Back() {
      if (v) v->trafoObjToWorld = m;
    }
  } back{ still, seen };
  const bool ours = g_set.shader && ogame && world == ogame->GetGameWorld();
  // what the game costs alone
  if (!ours) Post_Measure(false);
  if (ours) {
    g_camera = &camera;
    Post_Ready();
    Post_Begin();
    Cost work(COST_LAMPS);
    // the lights for the relief
    const Sun sun = SunNow(camera, 1, 1);
    g_lamps = LampsNow(camera);
    const Lamps& lamps = g_lamps;
    const Place place = PlaceNow(camera);
    g_wetNow = place.weather[1];
    g_place = place;
    {
      Cost life(COST_LIFE);
      Life_Frame(place, lamps);
    }
    {
      Cost surfaces(COST_SURFACES);
      Post_World(place);
    }
    g_personShadows = g_set.sunShadows > 0 && place.clouds[3] * place.rain[3] > 0.05f;
    const float light[4] = { sun.way[0], sun.way[1], sun.way[2], place.clouds[3] * SunOpen() * (1 - 0.7f * place.clouds[1]) };
    float lamp[4] = { 0, 0, 0, 1 };
    if (lamps.color[0][0] + lamps.color[0][1] + lamps.color[0][2] > 0) memcpy(lamp, lamps.place[0], 16);
    const float up[4] = { place.world[1][0], place.world[1][1], place.world[1][2], 0 };
    Post_ReliefLight(light, lamp, up);
  }
  // At the end of its drawing the engine moves the camera on for the next picture. What comes after that still belongs to this one
  Place seenPlace{};
  Sun seenSun{};
  auto remember = [&] {
    if (!ours) return;
    Cost work(COST_LAMPS);
    const View eye = Eye();
    seenSun = SunNow(camera, eye.halfWidth, eye.halfHeight);
    seenPlace = PlaceNow(camera);
  };
  g_early = false;
  // for tests: ZVISUALS_SHORE = stand at the nearest shore and look down at it
  static const bool shore = GetEnvironmentVariableA("ZVISUALS_SHORE", nullptr, 0) > 0;
  if (shore && TestHour() >= 0 && ogame && world == ogame->GetGameWorld() && oCNpc::player && camera.connectedVob) {
    static float at[3] = {}, out[2] = {};
    static bool found = false;
    if (g_testFrame % 150 == 20) {
      const zVEC3 p = oCNpc::player->GetPositionWorld();
      const float here[3] = { p[0], p[1], p[2] };
      found = Scene_Shore(here, at, out);
      if (found) Log("TEST shore at %.0f %.0f %.0f", at[0], at[1], at[2]);
    }
    if (found) {
      // along the shore, a little on land, the water on the right
      const float ahead[2] = { out[1], -out[0] }, down = 0.62f, c = cosf(down), s = sinf(down);
      zMAT4& m = camera.connectedVob->trafoObjToWorld;
      const float right[3] = { ahead[1], 0, -ahead[0] }, look[3] = { ahead[0] * c, -s, ahead[1] * c }, up[3] = { ahead[0] * s, c, ahead[1] * s };
      const float eye[3] = { at[0] - ahead[0] * 330 - out[0] * 40, at[1] + 330, at[2] - ahead[1] * 330 - out[1] * 40 };
      for (int i = 0; i < 3; i++) {
        m[i][0] = right[i];
        m[i][1] = up[i];
        m[i][2] = look[i];
        m[i][3] = eye[i];
      }
    }
  }
  remember();
  {
    // Whoever was just hit is drawn a little beside its place. Both renderers read the place during this call, the game never sees it
    const GivesWay gives;
    Watch watch("world with early");
    Hook_WorldRender(world, edx, camera);
    if (!ours) Post_Measure(true);
  }
  struct End {
    ~End() { Post_End(); }
  } end;
  static bool loading = false;
  if (NestTest() >= 0 && ours && !loading && g_testFrame % 300 == 250 && gameMan) {
    loading = true;
    Log("TEST load at the end of the world");
    if (!g_camInit) g_camInit = new CamInitHook(Union::CreateHook((void*)At(0x005B7560, 0x005DEA80), &CamInit_h, Union::HookType::Hook_Detours));
    gameMan->Read_Savegame(18);
    loading = false;
  }
  if (!Alive(camera)) {
    if (NestTest() >= 0) Log("TEST the camera was replaced while the picture was drawn");
    if (NestTest() != 1) {
      g_camera = nullptr;
      return;
    }
  }
  if (TestHour() >= 0 && ogame && world == ogame->GetGameWorld()) SunNow(camera, 1, 1);
  if (ours && !Post_Is11()) {
    g_camera = &camera;
    const View eye = Eye();
    Post_Late(eye, seenSun, seenPlace);
    Post_Interface();
  }
  if (Post_Is11()) Post_End();
  static const bool above = GetEnvironmentVariableA("ZVISUALS_UP", nullptr, 0) > 0;
  if (above && ours && g_testFrame % 150 == 100) Log("TEST from above: far clip %.0f, fog %.0f to %.0f", camera.farClipZ, seenPlace.sea[1], seenPlace.sea[2]);
  if (world == ogame->GetGameWorld()) WalkTest(seenPlace);
  if (g_sheetName[0] && ogame && world == ogame->GetGameWorld()) {
    Post_Save(g_sheetName);
    g_sheetName[0] = 0;
  }
  // ZVISUALS_SERIES: a picture every sixth of a second, for what changes with time
  static const int series = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_SERIES", v, sizeof(v)) > 0 ? std::max(atoi(v), 1) : 0;
  }();
  if (series == 2 && g_testFrame >= 480 && g_testFrame < 580 && ogame && world == ogame->GetGameWorld()) {
    char path[64];
    sprintf(path, "zVisuals-f%02d.bmp", g_testFrame - 480);
    Post_Save(path);
  }
  if (series == 1 && g_testFrame % 300 >= 180 && g_testFrame % 10 == 0 && ogame && world == ogame->GetGameWorld()) {
    char path[64];
    sprintf(path, "zVisuals-%02d-s%02d.bmp", g_testFrame / 300, g_testFrame % 300 / 10 - 18);
    Post_Save(path);
  }
  if (eyes) {
    eyes->trafoObjToWorld = before;
    g_camera = nullptr;
    return;
  }
  // two moments of the same view show what moves in the wind
  if (g_testFrame % 300 == 286 && ogame && world == ogame->GetGameWorld()) {
    char path[64];
    sprintf(path, "zVisuals-%02d-wind.bmp", g_testFrame / 300);
    Post_Save(path);
  }
  // the last picture of each part of a test
  if (g_testFrame % 150 == 148 && ogame && world == ogame->GetGameWorld()) {
    char path[64];
    sprintf(path, "zVisuals-%02d-%s.bmp", g_testFrame / 300, g_set.on ? "on" : "off");
    Post_Save(path);
  }
  g_camera = nullptr;
}

// zCRnd_D3D::RenderAlphaSortList: water, smoke, glass. It is called seven times in a picture: for the sky, for the world, for
// rain. The one that counts comes from the sky after the world has been drawn (under a roof
// 0x005E02D9, outdoors 0x005E0489). At the end of the picture (0x00621847) it is
// called once more, for worlds without a sky. Gothic I: from the sky 0x005BB429 and 0x005BB56B, from the world 0x005F3FAC and 0x005F3FBA.
// Whichever comes first has the water, those after it find an empty list
static bool ByTheWorld(unsigned from) {
#if defined(__G1)
  return from == 0x005BB429 || from == 0x005BB56B || from == 0x005F3FAC || from == 0x005F3FBA;
#else
  return from == 0x005E02D9 || from == 0x005E0489 || from == 0x00621847;
#endif
}
void __fastcall SeeThrough_h(void*, void*);
static auto Hook_SeeThrough = Union::CreateHook((void*)At(0x00718770, 0x00650A60), &SeeThrough_h, Union::HookType::Hook_Detours);

// Water first and alone, then its shader, then smoke and glass and everything else over it
static void DrawWater(zCRnd_D3D* renderer, void* edx, const View& eye, const Sun& sun, const Place& place) {
  // zCRndAlphaSortObject_WorldPoly: a polygon of the world. It is the second thing after the head of the list entry
  struct WorldPoly {
    void** table;
    zCRndAlphaSortObject* next;
    float distance;
    zCPolygon* poly;
  };
  void** const kWorldPoly = (void**)At(0x007D4798, 0x00832BC8);
  int& waiting = *(int*)At(0x008CE91C, 0x0099AA70);
  int& drawn = *(int*)At(0x008CE928, 0x0099AA7C);
  auto& bucket = renderer->xd3d_alphaSortBucket;
  // 0 = no water, 1 = a lake, a pond or a river, 2 = the sea. The sea has one height and never the texture of a swamp
  auto kind = [&](zCRndAlphaSortObject* o) {
    if (*(void***)o != kWorldPoly) return 0;
    const zCPolygon* p = ((WorldPoly*)o)->poly;
    if (!p || !p->material || p->material->matGroup != zMAT_GROUP_WATER) return 0;
    return Scene_IsSea(p) ? 2 : 1;
  };
  // One walk over the list does all: water that falls has been drawn already, better than the game does it, so it goes. The height of the nearest lake is needed for its
  // wet shore. And each kind of water gets a list of its own
  Post_WaterTurn(place);
  const bool falls = drawn == 0 && Post_HasRock() && Falls_Any(), split = drawn == 0 && Post_WaterCan();
  static zCRndAlphaSortObject* lists[3][MAXBUCKETS];
  int counts[3] = {}, gone = 0;
  float lake = -1e6f, nearest = 3500, nearestSea = 1e6f;
  for (int i = 0; i < MAXBUCKETS; i++) {
    zCRndAlphaSortObject **ends[3] = { &lists[0][i], &lists[1][i], &lists[2][i] }, **at = &bucket[i];
    while (zCRndAlphaSortObject* const o = *at) {
      if (*(void***)o != kWorldPoly) {
        if (split) {
          *ends[0] = o;
          ends[0] = &o->nextSortObject;
        }
        counts[0]++;
        at = &o->nextSortObject;
        continue;
      }
      zCPolygon* const p = ((WorldPoly*)o)->poly;
      static const WaterPolygon none{};
      const WaterPolygon& w = p ? Scene_Water(p) : none;
      if (falls && w.falls) {
        *at = o->nextSortObject;
        gone++;
        continue;
      }
      const int what = w.kind;
      counts[what]++;
      if (split) {
        *ends[what] = o;
        ends[what] = &o->nextSortObject;
      }
      at = &o->nextSortObject;
      if (!what || !w.flat) continue;
      float away = 0;
      for (int c = 0; c < 2; c++) {
        const float e = place.world[c * 2][3], d = std::max(std::max(w.lo[c] - e, e - w.hi[c]), 0.0f);
        away += d * d;
      }
      away = sqrtf(away);
      if (what == 2) nearestSea = std::min(nearestSea, away);
      else if (away < nearest) {
        nearest = away;
        lake = w.y;
      }
    }
    if (split)
      for (auto** end : ends) *end = nullptr;
  }
  waiting -= gone;
  const int water = counts[1] + counts[2];
  if (TestHour() >= 0 && g_testFrame % 150 == 140) {
    int all = 0, polys = 0, groups[8] = {};
    std::string names;
    for (int l = 0; l < (split ? 3 : 1); l++)
      for (auto* o : split ? lists[l] : bucket)
        for (; o; o = o->nextSortObject) {
          all++;
          if (*(void***)o == kWorldPoly) {
            polys++;
            auto* p = ((WorldPoly*)o)->poly;
            if (p && p->material) {
              groups[p->material->matGroup & 7]++;
              if (names.size() < 150 && p->material->texture && names.find(p->material->texture->GetObjectName().ToChar()) == std::string::npos)
                names += std::string(" ") + p->material->texture->GetObjectName().ToChar();
            }
          }
        }
    std::unordered_map<std::string, int> near_;
    for (int l = 0; l < (split ? 3 : 1); l++)
      for (auto* o : split ? lists[l] : bucket)
        for (; o; o = o->nextSortObject)
          if (const int what = kind(o)) {
            auto* p = ((WorldPoly*)o)->poly;
            float lo = 1e9f, hi = -1e9f, away = 1e9f;
            for (int k = 0; k < p->polyNumVert; k++) {
              const auto& v = p->vertex[k]->position;
              lo = std::min(lo, v[1]);
              hi = std::max(hi, v[1]);
              away = std::min(away, hypotf(v[0] - place.world[0][3], v[2] - place.world[2][3]));
            }
            if (away > 6000) continue;
            char s[160];
            sprintf(s, "kind %d, height %.0f to %.0f, normal %.2f, %s, alpha %d %d", what, lo, hi, p->polyPlane.normal[1],
                    p->material->texture ? p->material->texture->GetObjectName().ToChar() : "-", p->material->color.alpha, (int)p->material->rndAlphaBlendFunc);
            near_[s]++;
          }
    for (auto& n : near_) Log("TEST water near: %d of %s", n.second, n.first.c_str());
    Log("TEST see-through: %d, of the world %d (%d waiting, %d drawn), water %d, groups %d %d %d %d %d %d %d,%s", all, polys, waiting, drawn, water, groups[0],
        groups[1], groups[2], groups[3], groups[4], groups[5], groups[6], names.c_str());
  }
  // a pond as high as the sea has no surf
  const float here_[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  Post_Shore(fabsf(lake - place.sea[3]) < 100 && nearest < nearestSea ? -1e6f : Scene_SeaNear(here_), lake);
  bool shown = false;
  if (split)
    for (int wanted = 1; wanted <= 2; wanted++) {
      if (!counts[wanted]) continue;
      Cost ours_(-1);
      const bool hidden = Post_WaterHidden(wanted), begun = !hidden && Post_WaterBegin(eye, place);
      shown |= begun;
      // the engine draws polygons in heaps, and the last heap when it has seen as many as it knows of
      const int all = waiting, polys = renderer->xd3d_numAlphaPolys;
      memcpy(bucket, lists[wanted], sizeof(lists[wanted]));
      waiting = counts[wanted];
      {
        Cost game(-1);
        Post_WaterAsk(wanted, true);
        Hook_SeeThrough(renderer, edx);
        Post_WaterAsk(wanted, false);
      }
      waiting = all - counts[wanted];
      drawn = 0;
      renderer->xd3d_numAlphaPolys = polys;
      memcpy(bucket, lists[0], sizeof(lists[0]));
      if (!begun) {
        Post_WaterPlain();
        continue;
      }
      Place here = place;
      if (wanted == 1) here.sea[3] = -1e6f;
      Post_WaterEnd(eye, sun, here);
    }
  if (!shown && (g_set.materials > 0 || water || Scene_WaterNear(place.world[0][3], place.world[2][3]))) {
    Cost ours_(-1);
    Post_LookAround(eye, place);
  }
}

// ================================================================ the same for GD3D11, called by Post11.cpp
static Place Now11() {
  Place place = PlaceNow(*g_camera);
  // its fog comes after all of this, over everything
  place.sea[1] = 1e6f;
  place.sea[2] = 2e6f;
  return place;
}
void Post11_Solid() {
  if (!g_camera) return;
  const View eye = Eye();
  Post_Solid(eye, SunNow(*g_camera, eye.halfWidth, eye.halfHeight), Now11());
}
void Post11_Early() {
  if (!g_camera) return;
  const View eye = Eye();
  const Place place = Now11();
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  float seaAway = 0, lakeAway = 0;
  const float lake = Scene_Lake(at, place.sea[3], &seaAway, &lakeAway);
  Post_Shore(fabsf(lake - place.sea[3]) < 100 && lakeAway < seaAway ? -1e6f : Scene_SeaNear(at), lake);
  Post_Early(eye, SunNow(*g_camera, eye.halfWidth, eye.halfHeight), g_lamps, place);
  // the picture and the distances before there is water
  if (!Post_WaterBegin(eye, place)) Post_LookAround(eye, place);
}
void Post11_Water() {
  if (!g_camera || g_set.water <= 0) return;
  const View eye = Eye();
  const Place place = Now11();
  Post_WaterEnd(eye, SunNow(*g_camera, eye.halfWidth, eye.halfHeight), place);
  Post_Mist(eye, place);
}
void Post11_Last() {
  if (!g_camera) return;
  const View eye = Eye();
  Post_Late(eye, SunNow(*g_camera, eye.halfWidth, eye.halfHeight), Now11());
}

void __fastcall SeeThrough_h(void* renderer, void* edx) {
  const unsigned from = (unsigned)_ReturnAddress();
  if (g_camera && !Alive(*g_camera) && NestTest() != 1) g_camera = nullptr;
  if (g_camera && !g_early && !Post_Is11() && ByTheWorld(from)) {
    g_early = true;
    const View eye = Eye();
    const int was = g_costing ? Cost_Switch(COST_LAMPS) : -1;
    const Sun sun = SunNow(*g_camera, eye.halfWidth, eye.halfHeight);
    const Lamps& lamps = g_lamps;
    const Place place = PlaceNow(*g_camera);
    if (g_costing) Cost_Switch(was);
    Post_Early(eye, sun, lamps, place);
    {
      Cost list(COST_WATERLIST);
      DrawWater((zCRnd_D3D*)renderer, edx, eye, sun, place);
    }
    Post_Mist(eye, place);
  }
  Hook_SeeThrough(renderer, edx);
}

// zCOutdoorRainFX::RenderParticles
void __fastcall Rain_h(void*, void*, void*, zCOLOR);
static auto Hook_Rain = Union::CreateHook((void*)At(0x005B93F0, 0x005E25D0), &Rain_h, Union::HookType::Hook_Detours);
void __fastcall Rain_h(void* rain, void* edx, void* context, zCOLOR color) {
  // for tests: a dry night
  static const bool dry = GetEnvironmentVariableA("ZVISUALS_DRY", nullptr, 0) > 0;
  if (dry) return;
  const bool on = g_set.on && g_set.shader;
  if (on) Post_Rain(true);
  Hook_Rain(rain, edx, context, color);
  if (on) Post_Rain(false);
}

// ================================================================ the clouds of the game
// The sky has layers with a texture each: stars, clouds. The shader draws better clouds, so those of the game stay away
// The stars of the night have clouds painted into them, so they go as well: the shader has stars of its own
zCSkyControler_Outdoor* Sky();
bool IsDark(zCSkyControler_Outdoor* sky);
static bool IsCloud(zCSkyState*) {
  if (!Post_HasClouds()) return false;
  // places that the story wants to be dark keep their sky
  auto* sky = Sky();
  return sky && !IsDark(sky);
}
void __fastcall SkyPoly_h(zCSkyLayer*, void*, zCSkyState*);
static auto Hook_SkyPoly = Union::CreateHook((void*)At(0x005BEE20, 0x005E4E30), &SkyPoly_h, Union::HookType::Hook_Detours);
void __fastcall SkyPoly_h(zCSkyLayer* layer, void* edx, zCSkyState* state) {
  if (!IsCloud(state)) Hook_SkyPoly(layer, edx, state);
}
// Gothic I has no dome
#if !defined(__G1)
void __fastcall SkyDome_h(zCSkyLayer*, void*, zCSkyState*);
static auto Hook_SkyDome = Union::CreateHook((void*)0x005E5240, &SkyDome_h, Union::HookType::Hook_Detours);
void __fastcall SkyDome_h(zCSkyLayer* layer, void* edx, zCSkyState* state) {
  if (!IsCloud(state)) Hook_SkyDome(layer, edx, state);
}
#endif

// the grey ones that come with rain
void __fastcall SkyRain_h(zCSkyLayer*, void*, zCOLOR);
static auto Hook_SkyRain = Union::CreateHook((void*)At(0x005BF230, 0x005E5D00), &SkyRain_h, Union::HookType::Hook_Detours);
void __fastcall SkyRain_h(zCSkyLayer* layer, void* edx, zCOLOR color) {
  if (Post_HasStorm() && Sky() && !IsDark(Sky())) return;
  if (!IsCloud(nullptr)) Hook_SkyRain(layer, edx, color);
}

#if defined(__G1)
// for tests: ZVISUALS_BARRIER = the barrier can be seen all the time, not only now and then
int __fastcall Barrier_h(void*, void*, void*, int, int);
static auto Hook_Barrier = Union::CreateHook((void*)0x006307C0, &Barrier_h, Union::HookType::Hook_Detours);
int __fastcall Barrier_h(void* barrier, void* edx, void* context, int fade, int always) {
  static const bool test = GetEnvironmentVariableA("ZVISUALS_BARRIER", nullptr, 0) > 0;
  return Hook_Barrier(barrier, edx, context, fade, test ? 1 : always);
}
#endif

// ================================================================ wind
// The engine can bend trees and bushes in the wind, but hardly anything in the world asks for it. Plants get it only while they are drawn,
// so nothing of it can get into a saved game
static bool IsPlant(zCVisual* visual) {
  // the engine may use an address again for something else, so the name is kept with it, and looked at again every now and then
  static std::unordered_map<zCVisual*, std::pair<std::string, bool>> known;
  static unsigned calls = 0;
  if (++calls % 16) {
    const auto it = known.find(visual);
    if (it != known.end()) return it->second.second;
  }
  const zSTRING name = visual->GetVisualName();
  const char* text = name.ToChar();
  if (!text) return false;
  auto& k = known[visual];
  if (k.first != text) {
    k.first = text;
    k.second = false;
    for (const char* part : { "TREE", "BUSH",  "GRASS", "PLANT", "FERN", "WEED",  "REED",    "LEAF",   "FLOWER", "WHEAT",
                              "CORN", "SHRUB", "TANNE", "FARN",  "BAUM", "BUSCH", "STRAUCH", "SPRUCE", "PINE_",  "OAK" })
      k.second |= strstr(text, part) != nullptr;
    // dead wood does not bend
    for (const char* part : { "TRUNK", "STUMP", "LOG", "ROOT", "DEAD", "CUT", "STONE", "ROCK", "POT", "WOOD", "STAMM", "STUMPF", "STEIN" })
      k.second &= strstr(text, part) == nullptr;
    if (k.second && TestHour() >= 0) {
      static int n = 0;
      if (n++ < 25) Log("TEST plant %s", text);
    }
  }
  return k.second;
}
// what something is made of, by the name of its picture. See Post_Detail
static const int kBark = 9, kMetal = 4;
// grain of the surface, and how it shines
static void Made(int kind, bool world) {
  Post_Detail(kind == kBark ? -1 : kind == kMetal ? 0 : kind, world);
  Post_Stuff((float)(kind == kBark ? 5 : kind < 0 ? 3 : kind));
}
static float LeafOf(zCMaterial* material);
static int MadeOf(zCMaterial* material) {
  zCTexture* texture = material ? material->texture : nullptr;
  if (!texture) return -1;
  // the engine may use an address again for something else
  static std::unordered_map<zCTexture*, int> known;
  static unsigned world = 0, calls = 0;
  if (world != Scene_Known() || ++calls > 400000) {
    world = Scene_Known();
    calls = 0;
    known.clear();
  }
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  auto has = [&](std::initializer_list<const char*> parts) {
    for (const char* p : parts)
      if (text && strstr(text, p)) return true;
    return false;
  };
  int kind = -1;
  if (has({ "METAL", "IRON", "EISEN", "STEEL", "STAHL", "COPPER", "KUPFER", "BRONZE", "GOLD", "SILBER", "SILVER", "ANVIL", "AMBOSS", "ARMOR_", "KETTE", "CHAIN",
            "GITTER", "GRILL" }))
    kind = kMetal;
  else if (has({ "WATER", "LAVA", "GLASS", "SKY", "WINDOW", "ICE" })) kind = -1;
  else if (has({ "BARK", "RINDE", "STAMM", "LOG", "TRUNK", "BAUM" })) kind = kBark;
  else if (has({ "WOOD", "HOLZ", "PLANK", "BRETT", "TREE", "BEAM", "BALKEN", "ROOF", "DACH", "DOOR", "CHEST", "BARREL", "FASS", "TABLE", "CRATE", "KISTE",
                 "FENCE", "BOARD" }))
    kind = 2;
  else if (has({ "STONE", "STEIN", "ROCK", "FELS", "WALL", "BRICK", "MAUER", "CASTLE", "CAVE", "HOEHLE", "MARBLE", "MINE", "RUIN", "TOWER", "PFLASTER",
                 "TEMPLE" }))
    kind = 0;
  else if (has({ "GROUND", "BODEN", "ERDE", "SOIL", "DIRT", "SAND", "PATH", "WEG", "GRASS", "GRAS", "WIESE", "MUD", "MOSS", "LEAVES", "SNOW", "ACKER", "FIELD",
                 "STRAND", "SWAMP" }))
    kind = 1;
  else if (has({ "PLASTER", "PUTZ", "CLOTH", "CARPET", "TEPPICH", "STOFF", "CURTAIN", "BED", "LEATHER", "STRAW", "STROH" })) kind = 3;
  else if (!texture->hasAlpha) kind = 3;
  return known[texture] = kind;
}
int __fastcall VobRender_h(zCVob*, zTRenderContext&);
static auto Hook_VobRender = Union::CreateHook((void*)At(0x005D6090, 0x006015D0), &VobRender_h, Union::HookType::Hook_Detours);
// zCRenderManager::PackVB: draws the polygons of the world
void __fastcall Pack_h(void*, void*, void*);
static auto Hook_Pack = Union::CreateHook((void*)At(0x005B2D60, 0x005D9700), &Pack_h, Union::HookType::Hook_Detours);
void __fastcall Pack_h(void* manager, void* polygons, void* shader) {
  Cost work(g_camera ? COST_SURFACES : -1);
  // our waterfall has foam of its own: the torn splashes of the game would stand in front of it
  if (g_camera && Post_HasRock()) {
    auto& list = *(zCArray<zCPolygon*>*)polygons;
    if (list.GetNum() > 0 && list[0] && Scene_IsSplash(list[0]) && Falls_Any()) return;
  }
  const bool relief = g_camera && !g_early && g_set.relief > 0;
  bool bark = false;
  if (relief) {
    // all polygons of one call have the same picture
    auto& list = *(zCArray<zCPolygon*>*)polygons;
    const int kind = list.GetNum() > 0 && list[0] ? MadeOf(list[0]->material) : -1;
    bark = kind == kBark;
    const int shape = list.GetNum() > 0 && list[0] ? Scene_Shape(list[0]) : 0;
    Post_Picture(list.GetNum() > 0 && list[0] && list[0]->material ? list[0]->material->texture : nullptr,
                 Post_HasRock() && shape != SHAPE_NONE && shape != SHAPE_ROCK && shape != SHAPE_STONE && shape != SHAPE_BEAMS, shape == SHAPE_BEAMS);
    Made(kind, true);
  }
  // round logs and bark are drawn with all their folds already
  if (relief) Post_Relief((bark ? 0.9f : 1.9f) * g_set.relief, 0.5f * g_set.gloss, g_wetNow);
  float leaves = 0;
  if (relief && g_set.wind > 0) {
    auto& list = *(zCArray<zCPolygon*>*)polygons;
    leaves = list.GetNum() > 0 && list[0] ? LeafOf(list[0]->material) : 0;
  }
  const float nowhere[4] = {};
  if (leaves > 0) Post_Plant(nowhere, leaves, true);
  {
    Cost game(-1);
    Hook_Pack(manager, polygons, shader);
  }
  if (leaves > 0) Post_Plant(nullptr, 0, false);
  if (relief) {
    Post_Relief(0, 0, 0);
    Post_Picture(nullptr, false, false);
  }
}

// How far a thing is from the camera, in cm. What the engine says about it is only true for some: for the player it is the number of whatever
// was drawn before, and the shadow of the player came and went with it
static float FromCamera(zCVob* vob) {
  float d = 0;
  for (int i = 0; i < 3; i++) {
    const float x = vob->trafoObjToWorld[i][3] - g_place.world[i][3];
    d += x * x;
  }
  return sqrtf(d);
}
// the round spot below people and things: not together with real shadows
void __fastcall GroundShadow_h(zCVob*, zTRenderContext&);
static auto Hook_GroundShadow = Union::CreateHook((void*)At(0x005D5880, 0x00600CD0), &GroundShadow_h, Union::HookType::Hook_Detours);
void __fastcall GroundShadow_h(zCVob* vob, zTRenderContext& context) {
  if (!(g_camera && g_personShadows && FromCamera(vob) < 2600)) Hook_GroundShadow(vob, context);
}

// leaves in the world itself, by the name of their picture: how far they move, 0 = not at all
static float LeafOf(zCMaterial* material) {
  zCTexture* texture = material ? material->texture : nullptr;
  if (!texture || !texture->hasAlpha) return 0;
  static std::unordered_map<zCTexture*, float> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  float much = 0;
  for (const char* part : { "TREE", "NEEDLE", "BRANCH", "LEAF", "LEAVE", "BUSH", "TANNE", "FARN", "FERN", "GRASS", "PLANT", "WEED", "REED" })
    if (text && strstr(text, part)) much = 1;
  // ivy holds on to its wall
  for (const char* part : { "IVY", "VINE", "EFEU" })
    if (text && strstr(text, part)) much = 0.16f;
  for (const char* part : { "BARK", "TRUNK", "WATER", "FENCE", "ZAUN", "NET" })
    if (text && strstr(text, part)) much = 0;
  return known[texture] = much;
}
static int DrawVob(zCVob* vob, zTRenderContext& context) {
  Cost work(!g_camera ? -1 : vob->type == zVOB_TYPE_NSC ? COST_BODIES : COST_SURFACES);
  float depth = 0;
  // things that stand around get depth. People only get gloss and the folds of their clothes, and items nothing
  if (g_camera && !g_early && g_set.relief > 0 && vob->visual && vob->type != zVOB_TYPE_ITEM) {
    if (zDYNAMIC_CAST<zCProgMeshProto>(vob->visual)) depth = 1.0f;
    else if (zDYNAMIC_CAST<zCModel>(vob->visual)) depth = 0.35f;
  }
  bool tree = false;
  float folds = 1;
  if (depth >= 1) {
    auto* mesh = zDYNAMIC_CAST<zCProgMeshProto>(vob->visual);
    const int kind = mesh && mesh->numSubMeshes > 0 ? MadeOf(mesh->subMeshList[0].material) : -1;
    Made(kind, false);
    if (kind == kBark) folds = 0.5f;
    const zTBBox3D& b = vob->bbox3D;
    const float high = b.maxs[1] - b.mins[1];
    tree = high > 260 && IsPlant(vob->visual);
    if (tree) {
      // the crown: the upper part of the box
      const float at[3] = { (b.mins[0] + b.maxs[0]) / 2 - g_place.world[0][3], b.mins[1] + high * 0.60f - g_place.world[1][3],
                            (b.mins[2] + b.maxs[2]) / 2 - g_place.world[2][3] };
      float crown[8] = {};
      for (int i = 0; i < 3; i++) crown[i] = at[0] * g_place.world[0][i] + at[1] * g_place.world[1][i] + at[2] * g_place.world[2][i];
      crown[3] = std::max({ b.maxs[0] - b.mins[0], b.maxs[2] - b.mins[2], high * 0.8f }) * 0.5f;
      const float own = fabsf(vob->trafoObjToWorld[0][3] * 0.0137f + vob->trafoObjToWorld[2][3] * 0.0211f);
      crown[4] = own - floorf(own);
      Post_Crown(crown);
    }
  }
  // people: cloth has a grain, and the shader leaves out their skin. Animals have hide in their pictures already
  else {
    const bool npc = depth > 0 && vob->type == zVOB_TYPE_NSC, human = npc && ((oCNpc*)vob)->IsHuman();
    Post_Detail(depth > 0 && (!npc || human) ? 3 : -1, false);
    Post_Stuff(npc ? 3.25f : 3.0f);
    if (npc) Wounds_Track(vob);
  }
  if (depth > 0) Post_Relief(depth * folds * g_set.relief, g_set.gloss, g_wetNow * 0.6f);
  // people within the reach of the detailed shadows
  const bool person = depth > 0 && depth < 1 && g_personShadows && FromCamera(vob) < 2600;
  if (person) Post_Person(true, &g_place);
  const bool plant = depth >= 1 && g_set.wind > 0 && Post_OwnWind() && vob->type == zVOB_TYPE_NORMAL && IsPlant(vob->visual);
  if (plant) {
    const zTBBox3D& b = vob->bbox3D;
    const float high = b.maxs[1] - b.mins[1], at[4] = { vob->trafoObjToWorld[0][3], b.mins[1], vob->trafoObjToWorld[2][3], std::max(high, 20.0f) };
    Post_Plant(at, 1, high > 420);
  }
  const bool body = depth > 0 && depth < 1 && vob->type == zVOB_TYPE_NSC;
  bool hurt = false;
  if (body) {
    float wounds[64][4] = {};
    bool dry = false;
    float person = 0;
    const int count = Wounds_Begin(vob, g_place, wounds, &dry, &person);
    hurt = count > 0;
    // Light of the sky on the side that the sun does not reach: the game leaves that black. As much as the place lets in, and little at night
    float dark[3], sky[4] = {};
    Scene_Light(dark, sky);
    const zCOLOR own = vob->lightColorStat;
    const float in_ = (own.r * 0.3f + own.g * 0.59f + own.b * 0.11f) / 255 * 0.36f;
    sky[0] *= in_ * 0.94f;
    sky[1] *= in_;
    sky[2] *= in_ * 1.02f;
    if (count > 0 || g_set.skin > 0) Post_Body(count, wounds, dry, person, sky);
  }
  if (hurt && FromCamera(vob) < 1700) Post_Round(FromCamera(vob) < 700 ? 2 : 1);
  else if (g_set.round > 0 && (body || tree)) {
    const float far_ = FromCamera(vob) / std::max(g_set.round, 0.25f);
    Post_Round(tree ? (far_ < 1500 ? 1 : 0) : far_ < 450 ? 2 : far_ < 1700 ? 1 : 0);
  }
  int result;
  {
    Cost game(-1);
    result = Hook_VobRender(vob, context);
  }
  Post_Round(0);
  if (body) {
    Wounds_End();
    Post_Body(-1, nullptr, false);
  }
  if (plant) Post_Plant(nullptr, 0, false);
  if (person) Post_Person(false, nullptr);
  if (depth > 0) Post_Relief(0, 0, 0);
  if (tree) Post_Crown(nullptr);
  return result;
}
int __fastcall VobRender_h(zCVob* vob, zTRenderContext& context) {
#if defined(__G1)
  // the engine of Gothic I cannot bend anything
  return DrawVob(vob, context);
#else
  if (g_set.wind <= 0 || Post_OwnWind() || !vob->visual || vob->m_AniMode != zVISUAL_ANIMODE_NONE || vob->type != zVOB_TYPE_NORMAL || !IsPlant(vob->visual))
    return DrawVob(vob, context);
  const float strength = vob->m_aniModeStrength;
  vob->m_AniMode = zVISUAL_ANIMODE_WIND;
  vob->m_aniModeStrength = 0.6f * g_set.wind;
  const int result = DrawVob(vob, context);
  vob->m_AniMode = zVISUAL_ANIMODE_NONE;
  vob->m_aniModeStrength = strength;
  return result;
#endif
}

// ================================================================ surfaces and bodies for GD3D11
Place Post11_Place() { return g_camera ? PlaceNow(*g_camera) : Place{}; }
bool Post11_MadeOf(const void* picture, bool body, float* relief) {
  relief[1] = 2600;
  relief[3] = 0;
  if (body) {
    Post_Detail(3, false);
    Post_Stuff(3.25f);
    relief[0] = 0.35f * g_set.relief;
    relief[2] = g_set.gloss;
    return true;
  }
  if (picture && ((zCTexture*)picture)->hasAlpha) return false;
  const bool world = !picture || Scene_InWorld(picture);
  static thread_local char room[sizeof(zCMaterial)];
  zCMaterial* const m = (zCMaterial*)room;
  m->texture = (zCTexture*)picture;
  const int kind = picture ? MadeOf(m) : 0;
  Made(kind, world);
  relief[0] = (world ? (kind == kBark ? 0.9f : 1.9f) : kind == kBark ? 0.5f : 1.0f) * g_set.relief;
  relief[2] = (world ? 0.5f : 1.0f) * g_set.gloss;
  return true;
}
const void* Scene_SurfaceNow() { return zrenderer ? ((zCRnd_D3D*)zrenderer)->xd3d_pd3dtexture[0] : nullptr; }
bool Scene_IsOf(const void* picture, const void* surface) {
  if (!picture || !surface) return false;
  const zCTex_D3D* const t = (const zCTex_D3D*)picture;
  for (const auto* s : t->xtex_pddtex)
    if (s == surface) return true;
  return false;
}
// GD3D11 draws people itself. It lets the engine move what a model carries just before that
void __fastcall ModelNext_h(zCModel*, void*);
static auto Hook_ModelNext = Union::CreateHook((void*)At(0x005667F0, 0x00580900), &ModelNext_h, Union::HookType::Hook_Detours);
static const void* g_modelNow = nullptr;
static std::string WhoIs(const void* vob) {
  oCNpc* const n = vob ? zDYNAMIC_CAST<oCNpc>((zCVob*)vob) : nullptr;
  return n ? std::string(zSTRING(n->GetInstanceName()).ToChar()) : std::string();
}
void Post11_ModelsEnd() {
  if (g_modelNow) {
    Hang11_Mark("person " + WhoIs(g_modelNow));
    Wounds_Names(g_modelNow);
    g_modelNow = nullptr;
    Post_Body(-1, nullptr, false);
    Post11_Body(0);
  }
}
void __fastcall ModelNext_h(zCModel* model, void* edx) {
  Hook_ModelNext(model, edx);
  if (!Post_Is11() || !Post11_Solids()) return;
  Post11_ModelsEnd();
  Hang11_Mark("the world with our materials");
  zCVob* const vob = model->homeVob;
  if (!vob || vob->type != zVOB_TYPE_NSC || g_set.relief <= 0) return;
  float wounds[64][4] = {}, person = 0;
  bool dry = false;
  Wounds_Track(vob);
  const int count = Wounds_Begin(vob, g_place, wounds, &dry, &person);
  Wounds_End();
  if (count <= 0 && g_set.skin <= 0) return;
  const bool warm = Post_BodyWarm11();  // before the numbers: it decides which pictures are bound
  Post_Body(count, wounds, dry, person, nullptr);
  g_modelNow = vob;
  Post11_Body(warm || count > 0 ? 2 : 1);
}
// The texture of Direct3D 11 for a picture of the game lies two steps behind it: picture > surface of GD3D11 > its texture. Where exactly is found by looking
// for one that has just been used
static bool ReadAt(const void* at, void* to, size_t n) {
  SIZE_T got = 0;
  return at && ReadProcessMemory(GetCurrentProcess(), at, to, n, &got) && got == n;
}
void Post11_Names(const std::unordered_set<void*>& wanted, std::unordered_map<void*, const void*>& out) {
  static int first = -1, second = -1;
  auto& list = zCTexture::classDef->objectList;
  auto surface = [](zCObject* o) {
    void* s = nullptr;
    ReadAt(&((zCTex_D3D*)o)->xtex_pddtex[0], &s, 4);
    return s;
  };
  if (first < 0) {
    // Memory is full of old pointers, so the way has to fit often. The surface of the next texture lies right behind this one and fits as often: with the one that fits
    // most, each texture in a village of Archolos had the name of its neighbor, and paths showed walls. So it is the first of those that fit
    std::unordered_map<int, int> fits;
    int seen = 0;
    for (int i = 0; i < list.GetNum() && seen < 400; i++) {
      void* const s = list[i] ? surface(list[i]) : nullptr;
      void* inside[128] = {};
      if (!s || !ReadAt(s, inside, sizeof(inside))) continue;
      seen++;
      for (int a = 1; a < 128; a++) {
        void* deeper[12] = {};
        if ((size_t)inside[a] < 0x10000 || ((size_t)inside[a] & 3) || !ReadAt(inside[a], deeper, sizeof(deeper))) continue;
        for (int b = 0; b < 12; b++)
          if (deeper[b] && wanted.count(deeper[b])) fits[a << 8 | b]++;
      }
    }
    int best = 0;
    for (auto& f : fits) best = std::max(best, f.second);
    if (best < 5) return;
    int way = 1 << 30;
    for (auto& f : fits)
      if (f.second * 2 >= best) way = std::min(way, f.first);
    first = way >> 8;
    second = way & 255;
    Log("GD3D11: textures found at %d, %d (%d of %d, most %d)", first * 4, second * 4, fits[way], seen, best);
  }
  for (int i = 0; i < list.GetNum(); i++) {
    void* const s = list[i] ? surface(list[i]) : nullptr;
    void *t = nullptr, *v = nullptr;
    if (s && ReadAt((void**)s + first, &t, 4) && t && ReadAt((void**)t + second, &v, 4) && v) out[v] = list[i];
  }
}

}  // namespace ENGINE

BOOL WINAPI DllMain(HMODULE, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH && GetGameVersion() != ENGINE_VERSION) return FALSE;
  if (reason == DLL_PROCESS_ATTACH) {
    ENGINE::Memory_Start();
    ENGINE::Post11_Start();
    ENGINE::Post_Start();
  }
  return TRUE;
}
