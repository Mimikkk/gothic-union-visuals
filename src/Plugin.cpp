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


namespace ENGINE {

Settings g_set;
Settings g_wanted;

void Log(const char* format, ...) {
  static std::string path = [] {
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string s = exe;
    s = s.substr(0, s.find_last_of("/\\") + 1) + "zVisuals.log";
    // one file for each start of the game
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
  for (char& c : over) if (c == '|') c = ';';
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
  Log("zVisuals " ZV_VERSION ": %s, night %.0f, shader %d (shadows %.0f, clarity %.0f, sharpness %.0f, colors %.0f, glow %.0f, edges %.0f, corners %.0f, sky %.0f, rays %.0f, air %.0f, lamps %.0f, reflected %.0f, water %.0f, wet %.0f, mist %.0f, talks %.0f, wind %.0f, clouds %.0f, relief %.0f, gloss %.0f, sun shadows %.0f, grass %.0f, inside %.0f, glowing air %.0f, sparks %.0f, dust %.0f, fireflies %.0f, haze %.0f, fire shadows %.0f, exposure %.0f, beams %.0f, over time %.0f, detail %.0f, ground cover %.0f)", g_wanted.on ? "on" : "off", g_wanted.night * 100, g_wanted.shader,
      g_wanted.shadows * 100, g_wanted.clarity * 100, g_wanted.sharpness * 100, g_wanted.colors * 100, g_wanted.glow * 100, g_wanted.edges * 100, g_wanted.corners * 100, g_wanted.sky * 100, g_wanted.rays * 100, g_wanted.air * 100, g_wanted.lamps * 100, g_wanted.bounce * 100,
      g_wanted.water * 100, g_wanted.wet * 100, g_wanted.mist * 100, g_wanted.talk * 100, g_wanted.wind * 100, g_wanted.clouds * 100, g_wanted.relief * 100, g_wanted.gloss * 100, g_wanted.sunShadows * 100, g_wanted.grass * 100, g_wanted.inside * 100, g_wanted.glowAir * 100, g_wanted.sparks * 100, g_wanted.dust * 100, g_wanted.fireflies * 100, g_wanted.haze * 100, g_wanted.fireShadows * 100, g_wanted.daylight * 100, g_wanted.beams * 100, g_wanted.steady * 100, g_wanted.detail * 100, g_wanted.litter * 100);
}
static void Use(bool on) {
  g_set = g_wanted;
  g_set.on = on;
  if (!on) { g_set.night = 0; g_set.shader = false; g_set.wind = 0; g_set.view = 0; }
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
    for (auto* w = p->wayList.GetNextInList(); w && many < 16; w = w->GetNextInList(), many++) if (zCWay* way = w->GetData()) { zCWaypoint* q = way->left == p ? way->right : way->left; if (q) to += std::string(" ") + q->name.ToChar(); }
    Log("WAY %s %.0f %.0f %.0f :%s", p->name.ToChar(), p->pos[0], p->pos[1], p->pos[2], to.c_str());
  }
}
// ZVISUALS_PATH=<file>: a flight. Each line is a tenth of a second: x y z, yaw and pitch in degrees. The hero goes along below, so that there is life around
static bool PathCamera(zMAT4& m) {
  struct Key { float v[5]; };
  static const std::vector<Key> keys = [] {
    std::vector<Key> all;
    char path[MAX_PATH] = {};
    if (GetEnvironmentVariableA("ZVISUALS_PATH", path, sizeof(path) - 1)) { std::ifstream in(path); Key k; while (in >> k.v[0] >> k.v[1] >> k.v[2] >> k.v[3] >> k.v[4]) all.push_back(k); }
    return all;
  }();
  oCNpc* hero = oCNpc::player;
  if (keys.size() < 4 || !hero) return false;
  static LARGE_INTEGER start{}, second{};
  static int frames = 0;
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  // the place needs a moment until all of it is there
  if (frames++ < 150) { start = now; QueryPerformanceFrequency(&second); }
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
  if (frames == 2 || hypotf(at[0] - v[0], at[2] - v[2]) > 1200) { zVEC3 to(v[0], v[1], v[2]); hero->ResetPos(to); }
  const float a = v[3] * 0.01745329f, down = v[4] * 0.01745329f, s = sinf(a), c = cosf(a), cd = cosf(down), sd = sinf(down);
  const float right[3] = { c, 0, -s }, ahead[3] = { s * cd, -sd, c * cd }, up[3] = { s * sd, cd, c * sd };
  for (int k = 0; k < 3; k++) { m[k][0] = right[k]; m[k][1] = up[k]; m[k][2] = ahead[k]; m[k][3] = v[k]; }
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
  if (x * x + y * y + z * z > 1000.0f * 1000.0f) { frames = 0; place++; Log("TEST film: a new place"); }
  last = at;
  if (frames < 90) stand = at;
  const float part = std::clamp((frames++ - 120) / 490.0f, 0.0f, 1.0f);
  const float a = place >= 0 && place < (int)look.size() ? look[place] * 0.01745329f - 0.26f * cosf(part * 3.14159f) : part * 6.2831853f;
  const float s = sinf(a), c = cosf(a), down = 0.13f, cd = cosf(down), sd = sinf(down);
  const float right[3] = { c, 0, -s }, ahead[3] = { s * cd, -sd, c * cd }, up[3] = { s * sd, cd, c * sd };
  const float eye[3] = { stand[0] - s * 330, stand[1] + 95, stand[2] - c * 330 };
  for (int k = 0; k < 3; k++) { m[k][0] = right[k]; m[k][1] = up[k]; m[k][2] = ahead[k]; m[k][3] = eye[k]; }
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
  if ((at - last).Length() > 1000) { frames = 0; if (!turn) place++; }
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
  static const float lifted = [] { char v[16] = {}; return GetEnvironmentVariableA("ZVISUALS_UP", v, sizeof(v)) > 0 ? (float)atof(v) : 0.0f; }();
  const float right[3] = { c, 0, -s }, ahead[3] = { s * cd, -sd, c * cd }, up[3] = { s * sd, cd, c * sd }, eye[3] = { stand[0] + s * (70 + way), stand[1] + 95 + lifted + std::min(way, 300.0f), stand[2] + c * (70 + way) };
  for (int i = 0; i < 3; i++) { m[i][0] = right[i]; m[i][1] = up[i]; m[i][2] = ahead[i]; m[i][3] = eye[i]; }
  return true;
}
// ZVISUALS_TAKE=<pictures>: the player takes something every two seconds, and so many pictures are saved one by one
// ZVISUALS_GO=<kind of soil>,<number>: the hero goes to such a place (0 forest, 1 meadow, 4 walls, 5 rock and caves, 6 shore of a lake)
static void GoTest() {
  static int kind = -1, number = 0;
  static const bool on = [] { char v[16] = {}; return GetEnvironmentVariableA("ZVISUALS_GO", v, sizeof(v)) > 0 && sscanf(v, "%d,%d", &kind, &number) > 0; }();
  if (!on || g_testFrame != 12 || !oCNpc::player || !oCNpc::player->homeWorld) return;
  float at[3] = {};
  if (Scene_BestPlace(kind, number, at)) { zVEC3 to(at[0], at[1] + 100, at[2]); oCNpc::player->ResetPos(to); }
}
// ZVISUALS_FLAT=<number>: the hero goes to a place that is flat for 5 m all around, below the open sky, with nothing beside it
static void GoFlat() {
  static const int number = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_FLAT", v, sizeof(v)) > 0 ? atoi(v) : -1; }();
  oCNpc* hero = oCNpc::player;
  if (number < 0 || g_testFrame != 12 || !hero || !hero->homeWorld || !hero->homeWorld->wayNet) return;
  zCWorld* world = hero->homeWorld;
  const int ground = zTRACERAY_VOB_IGNORE | zTRACERAY_STAT_POLY | zTRACERAY_POLY_IGNORE_TRANSP, all = zTRACERAY_STAT_POLY | zTRACERAY_VOB_IGNORE_CHARACTER | zTRACERAY_POLY_IGNORE_TRANSP;
  struct Spot { float rough; zVEC3 at; };
  std::vector<Spot> spots;
  int guard = 0, count = 0;
  for (auto* l = world->wayNet->wplist.GetNextInList(); l && guard < 6000; l = l->GetNextInList(), guard++) {
    zCWaypoint* p = l->GetData();
    if (!p) continue;
    count++;
    const zVEC3 at = p->GetPositionWorld();
    auto under = [&](float x, float z, float& y) { if (!world->TraceRayNearestHit(zVEC3(at[0] + x, at[1] + 150, at[2] + z), zVEC3(0, -500, 0), (zCVob*)nullptr, ground)) return false; y = world->traceRayReport.foundIntersection[1]; return true; };
    float mid, y, rough = 0;
    if (!under(0, 0, mid) || world->TraceRayNearestHit(zVEC3(at[0], mid + 100, at[2]), zVEC3(0, 6000, 0), (zCVob*)nullptr, all)) continue;
    bool good = true;
    for (int k = 0; k < 36 && good; k++) { const float a = k * 0.5236f, r = 170.0f * (1 + k / 12); good = under(cosf(a) * r, sinf(a) * r, y); rough = std::max(rough, fabsf(y - mid)); good = good && rough < 30; }
    for (int k = 0; k < 16 && good; k++) { const float a = k * 0.3927f; good = !world->TraceRayNearestHit(zVEC3(at[0], mid + 70, at[2]), zVEC3(cosf(a) * 750, 0, sinf(a) * 750), (zCVob*)nullptr, all); }
    if (good) spots.push_back({ rough, zVEC3(at[0], mid, at[2]) });
  }
  std::sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.rough < b.rough; });
  Log("TEST flat: %d places of %d, the flattest %.0f cm", (int)spots.size(), count, spots.empty() ? -1.0f : spots[0].rough);
  if (spots.empty()) return;
  zVEC3 to = spots[std::min(number, (int)spots.size() - 1)].at;
  // the fight is 260 cm in front of the hero
  to -= hero->GetAtVectorWorld() * 260.0f;
  to[1] += 100;
  hero->ResetPos(to);
}
static char g_sheetName[40] = {};
static int WoundTest() { static const int k = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_WOUND", v, sizeof(v)) > 0 ? atoi(v) : -1; }(); return k; }
// ZVISUALS_WOUND=<kind of wound, 9 = one of each>, ZVISUALS_WHO=<instance>: such an animal appears, is hurt, and the camera stays beside it.
// 10 = the engine itself hurts it, with a blade, fire and an arrow
// ZVISUALS_SHEET=<frames for each>: every kind of wound on each of the creatures in ZVISUALS_WHO (with commas between them), from close by, from where
// one stands when one fights, and dead from above. Pictures: zVisuals-s<creature><wound><view>.bmp
struct SheetCase { int kind; float share, high; };
static const SheetCase kSheet[] = { { 0, 0.05f, 0.72f }, { 0, 0.38f, 0.72f }, { 2, 0.38f, 0.75f }, { 5, 0.25f, 0.65f }, { 3, 0.40f, 0.65f }, { 4, 0.40f, 0.65f }, { 6, 0.35f, 0.65f }, { 100, 0.15f, 0 } };
static bool SheetCamera(zMAT4& m) {
  static const int each = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_SHEET", v, sizeof(v)) > 0 ? atoi(v) : 0; }();
  if (each <= 0) return false;
  static char names[200] = {};
  static std::vector<std::string> list;
  if (list.empty()) { GetEnvironmentVariableA("ZVISUALS_WHO", names, sizeof(names)); for (char* n = strtok(names, ","); n; n = strtok(nullptr, ",")) list.push_back(n); list.push_back(""); }
  oCNpc* hero = oCNpc::player;
  const int frame = g_testFrame - 200;
  if (!hero || !hero->homeWorld || frame < 0) return true;
  const int cases = (int)(sizeof(kSheet) / sizeof(kSheet[0])), at = frame / each, in = frame % each, one = at % cases, body = at / cases;
  if (body + 1 >= (int)list.size()) return true;
  static oCNpc* who = nullptr;
  static zVEC3 place, front, side;
  if (at == 0 && in == 0) {
    place = hero->GetPositionWorld(); front = hero->GetAtVectorWorld(); side = hero->GetRightVectorWorld(); place += front * 260.0f;
    // from which side one looks at it: there the sun may be behind the camera
    char v[8] = {};
    const float a = GetEnvironmentVariableA("ZVISUALS_SHEETTURN", v, sizeof(v)) > 0 ? (float)atof(v) * 0.01745f : 0;
    const zVEC3 f = front;
    front = f * cosf(a) + side * sinf(a); side = side * cosf(a) - f * sinf(a);
  }
  if (in == 0) {
    if (who && who->homeWorld) { zVEC3 far_ = place - front * 3000.0f; who->ResetPos(far_); }
    const int index = parser->GetIndex(zSTRING(list[body].c_str()));
    who = index >= 0 ? ogame->GetSpawnManager()->SummonNpc(index, place, 100) : nullptr;
    Log("TEST sheet: %s, wound %d, share %.2f, %s", list[body].c_str(), kSheet[one].kind, kSheet[one].share, who ? "there" : "NOT there");
  }
  if (!who || !who->homeWorld) return true;
  if (in < each * 6 / 10) { who->state.EndCurrentState(); who->GetEM(0)->KillMessages(); who->SetHeadingAtWorld(who->IsHuman() ? front * -0.8f + side * 0.6f : front * -0.3f + side * 0.95f); }
  const zTBBox3D& b = who->bbox3D;
  const float large = std::max({ b.maxs[0] - b.mins[0], b.maxs[1] - b.mins[1], b.maxs[2] - b.mins[2] }), tall = b.maxs[1] - b.mins[1];
  const zVEC3 mid((b.mins[0] + b.maxs[0]) / 2, (b.mins[1] + b.maxs[1]) / 2, (b.mins[2] + b.maxs[2]) / 2);
  const zVEC3 stand = who->GetPositionWorld() - front * 200.0f + side * 60.0f;
  // what the last one dropped lies there and glitters
  if (in == 1 || in == each * 6 / 10 + 3) {
    std::vector<oCItem*> lost;
    int guard = 0;
    for (auto* l = ogame->GetGameWorld()->voblist_items ? ogame->GetGameWorld()->voblist_items->GetNextInList() : nullptr; l && guard < 30000; l = l->GetNextInList(), guard++) if (oCItem* i = l->GetData()) { zVEC3 d = i->GetPositionWorld() - place; if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 700 * 700) lost.push_back(i); }
    for (oCItem* i : lost) ogame->GetGameWorld()->RemoveVob(i);
  }
  // nothing to loot: that would glitter as well
  if (in == each * 6 / 10 - 1) who->inventory2.ClearInventory();
  if (in == 6) who->attribute[0] = std::max(who->attribute[1] * 6 / 10, 1);
  if (in == 8) {
    const float from[3] = { stand[0], mid[1] + tall * 0.25f, stand[2] };
    // 100: a long fight, eight blows of all kinds
    static const int kFight[] = { 0, 0, 2, 5, 0, 4, 2, 3 };
    if (kSheet[one].kind == 100) for (int i = 0; i < 8; i++) Wounds_Test(who, kFight[i], from, 0.40f + 0.07f * ((i * 5) % 8), 0.08f + 0.03f * i);
    else Wounds_Test(who, kSheet[one].kind, from, kSheet[one].high, kSheet[one].share);
  }
  if (in == each * 6 / 10) { who->attribute[0] = 0; who->DoDie(hero); }
  const int view = in < each * 4 / 10 ? 0 : in < each * 6 / 10 ? 1 : 2;
  zVEC3 eye, to = mid;
  if (view == 0) { to[1] += tall * 0.12f; eye = to - front * (large * 0.55f + 45) + side * (large * 0.12f + 10); eye[1] += tall * 0.10f; }
  else if (view == 1) { eye = mid - front * 330.0f + side * 90.0f; eye[1] += 90; }
  else { eye = mid - front * (large * 0.45f + 30) + side * 20.0f; eye[1] += large * 0.75f + 60; }
  float look[3] = { to[0] - eye[0], to[1] - eye[1], to[2] - eye[2] };
  const float l = sqrtf(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
  for (float& v : look) v /= l;
  const float f = std::max(sqrtf(look[0] * look[0] + look[2] * look[2]), 0.01f), right[3] = { look[2] / f, 0, -look[0] / f }, up[3] = { look[1] * right[2], look[2] * right[0] - look[0] * right[2], -look[1] * right[0] };
  for (int i = 0; i < 3; i++) { m[i][0] = right[i]; m[i][1] = up[i]; m[i][2] = look[i]; m[i][3] = eye[i]; }
  if (in == each * 4 / 10 - 2 || in == each * 6 / 10 - 2 || in == each - 2) sprintf_s(g_sheetName, "zVisuals-s%d%d%d.bmp", body, one, view);
  return true;
}
// ZVISUALS_WOUND=25: a duel. ZVISUALS_PREY stands there alive, a fresh one each time. ZVISUALS_WHO strikes it with a real blow of the engine, 80 cm of air
// between them, from above, from the left and from the right. Then an arrow, fire, ice and lightning, each from three sides, from 7 m away.
// Seen from where the blow came from, and from the side. Pictures: zVisuals-d<kind><way><view>.bmp. ZVISUALS_SHARE: how much of the life is lost
// ZVISUALS_BLOWS=1: one creature for each row and 1, 3, 6 blows. Rows: light and heavy blows of a sword, light and heavy ones of a club
static bool Series() { static const bool on = GetEnvironmentVariableA("ZVISUALS_BLOWS", nullptr, 0) > 0; return on; }
static void Duel(zMAT4& m, oCNpc* who) {
  static oCNpc* prey = nullptr;
  static zVEC3 base, ahead, side, from;
  static float share = 0.35f;
  oCNpc* hero = oCNpc::player;
  // how even the pictures come: the mean and the three slowest of each round
  static LARGE_INTEGER last_{}; static double sum_ = 0, worst_[3] = {}; static int at_[3] = {}, many_ = 0;
  {
    LARGE_INTEGER now, hz; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
    const double ms = last_.QuadPart ? (now.QuadPart - last_.QuadPart) * 1000.0 / hz.QuadPart : 0; last_ = now;
    const int f = g_testFrame - 200, each = Series() ? 300 : 110;
    if (f >= 0 && f % each == 0 && many_) { Log("TEST even %d: mean %.2f ms, slowest %.1f (%d) %.1f (%d) %.1f (%d)", f / each - 1, sum_ / many_, worst_[0], at_[0], worst_[1], at_[1], worst_[2], at_[2]); sum_ = 0; many_ = 0; worst_[0] = worst_[1] = worst_[2] = 0; }
    else if (f > 0) { if (ms > 20 && f < 480) Log("TEST late %d: %.1f ms", f, ms); sum_ += ms; many_++; for (int i = 0; i < 3; i++) if (ms > worst_[i]) { for (int k = 2; k > i; k--) { worst_[k] = worst_[k - 1]; at_[k] = at_[k - 1]; } worst_[i] = ms; at_[i] = f % each; break; } }
  }
  const bool series = Series();
  // ZVISUALS_FROM: the round to begin with, three are one row
  static const int first = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_FROM", v, sizeof(v)) > 0 ? atoi(v) : 0; }();
  const int kRound = series ? 300 : 110, frame = g_testFrame - 200, round = frame / kRound + first, real = frame % kRound, row = round / 3, way = round % 3;
  // a series has two more blows in the middle of each round
  const int in = !series || real < 74 ? real : real < 264 ? 73 : real - 190, kind = series ? 0 : row;
  if (frame < 0 || row > (series ? 3 : 4)) return;
  if (series) share = row % 2 ? 0.14f : 0.05f;
  if (frame == 0) {
    ahead = hero->GetAtVectorWorld(); side = hero->GetRightVectorWorld(); base = hero->GetPositionWorld() + ahead * 260.0f;
    char v[8] = {};
    if (GetEnvironmentVariableA("ZVISUALS_SHARE", v, sizeof(v)) > 0) share = (float)atof(v);
  }
  if (in == 0 && (!series || way == 0)) {
    if (prey && prey->homeWorld) { zVEC3 far_ = base + ahead * 4000.0f; prey->ResetPos(far_); }
    zVEC3 away = base - side * 500.0f;
    who->ResetPos(away);
    char name[64] = "SCAVENGER";
    GetEnvironmentVariableA("ZVISUALS_PREY", name, sizeof(name));
    prey = nullptr;
    for (int k = 0; k < 8 && !prey; k++) { zVEC3 at = base + ahead * (k % 4 * 60.0f) + side * (k / 4 * 90.0f); prey = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING(name)), at, 100); }
    if (!prey) Log("TEST duel: %s is NOT there", name);
    // a sword meets it from the front, the rest from the front, from its left and from its right
    from = kind == 0 || way == 0 ? side * -1.0f : way == 1 ? ahead : ahead * -1.0f;
  }
  if (!prey || !prey->homeWorld) return;
  prey->state.EndCurrentState();
  if (in < 24) {
    prey->GetEM(0)->KillMessages(); prey->SetHeadingAtWorld(side * -1.0f);
    who->state.EndCurrentState(); who->GetEM(0)->KillMessages();
    if (in == 1 && kind == 0 && !series) who->EquipBestWeapon(2);
    if (in == 2 && kind == 0 && (series ? round == first || (way == 0 && row % 2 == 0) : !who->GetWeapon())) {
      const bool club = series && row > 1;
      char own[64] = {};
      int index = -1;
      // ZVISUALS_WEAPON: another club, such as a staff
      if (club && GetEnvironmentVariableA("ZVISUALS_WEAPON", own, sizeof(own)) > 0) index = parser->GetIndex(zSTRING(own));
      if (club) for (const char* n : { "ITMW_1H_MACE_03", "ITMW_1H_MACE_01", "ITMW_1H_CLUB_01", "ITMW_1H_VLK_MACE", "ITMW_1H_BAU_MACE" }) if (index < 0) index = parser->GetIndex(zSTRING(n));
      for (const char* n : { "ITMW_1H_SWORD_03", "ITMW_1H_SWORD_LONG_03", "ITMW_1H_SWORD_01", "ITMW_1H_SLD_SWORD", "ITMW_1H_MIL_SWORD", "ITMW_1H_VLK_SWORD" }) if (index < 0) index = parser->GetIndex(zSTRING(n));
      if (index >= 0) { who->PutInSlot(zSTRING("ZS_RIGHTHAND"), zfactory->CreateItem(index), 1); who->SetWeaponMode(strstr(own, "_2H_") ? 4 : 3); }
      Log("TEST duel: sword %d, %s", index, who->GetWeapon() ? "in the hand" : "NOT in the hand");
    }
    const zTBBox3D& b = prey->bbox3D;
    const float half = std::max(b.maxs[0] - b.mins[0], b.maxs[2] - b.mins[2]) / 2;
    if (in > 2 && in < 8) { zVEC3 to = prey->GetPositionWorld() + from * (kind == 0 ? half + 80.0f : 700.0f); who->ResetPos(to); if (in == 7) Log("TEST duel %d %d: %.0f cm from the middle, body %.0f", kind, way, (who->GetPositionWorld() - prey->GetPositionWorld()).Length(), half); }
    who->SetHeadingAtWorld(from * -1.0f);
    who->SetEnemy(prey);
    if (!series) prey->attribute[0] = prey->attribute[1] = 400;
  }
  // no matter which weapon it has
  if (in == 23 && kind == 0 && (!series || way == 0)) prey->attribute[0] = prey->attribute[1] = (int)(85 / std::max(share, 0.05f) * 0.75f);
  const int blow = !series ? 0 : real == 24 ? 0 : real == 90 && way > 0 ? 1 : real == 150 && way > 1 ? 2 : -1;
  if (series ? blow >= 0 : in == 24) {
    const int swing = series ? (way + blow) % 3 : way;
    const zVEC3 w = who->GetPositionWorld();
    const float at[3] = { w[0], w[1] + 40, w[2] };
    if (kind == 0) {
      const int ani = who->GetModel()->GetAniIDFromAniName(zSTRING(who->GetWeaponMode() == 4 ? (swing == 0 ? "S_2HATTACK" : swing == 1 ? "T_2HATTACKL" : "T_2HATTACKR") : swing == 0 ? "S_1HATTACK" : swing == 1 ? "T_1HATTACKL" : "T_1HATTACKR"));
      who->GetEM(0)->OnMessage(new oCMsgAttack(swing == 0 ? oCMsgAttack::EV_ATTACKFORWARD : swing == 1 ? oCMsgAttack::EV_ATTACKLEFT : oCMsgAttack::EV_ATTACKRIGHT, ani, 0), who);
    }
    else Wounds_Test(prey, kind == 1 ? 1 : kind == 2 ? 3 : kind == 3 ? 4 : 6, at, 0.6f, share);
  }
  if (in == 80) Log("TEST duel %d %d: life %d of %d", kind, way, prey->attribute[0], prey->attribute[1]);
  // out of the picture
  if (in == 74) { zVEC3 off = base - side * 1500.0f; who->ResetPos(off); }
  const zVEC3 across(from[2], 0, -from[0]);
  const int view = in < 92 ? 0 : 1;
  zVEC3 to = prey->GetPositionWorld(), eye = to + (view == 0 ? from * 220.0f + across * (way == 2 ? -110.0f : 110.0f) : from * 90.0f + across * (way == 2 ? 230.0f : -230.0f));
  eye[1] += 85;
  float look[3] = { to[0] - eye[0], to[1] - eye[1], to[2] - eye[2] };
  const float l = sqrtf(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
  for (float& v : look) v /= l;
  const float f = std::max(sqrtf(look[0] * look[0] + look[2] * look[2]), 0.01f), right[3] = { look[2] / f, 0, -look[0] / f }, up[3] = { look[1] * right[2], look[2] * right[0] - look[0] * right[2], -look[1] * right[0] };
  for (int i = 0; i < 3; i++) { m[i][0] = right[i]; m[i][1] = up[i]; m[i][2] = look[i]; m[i][3] = eye[i]; }
  if (in == 90 || in == 107) sprintf_s(g_sheetName, "zVisuals-d%d%d%d.bmp", row, way, view);
}
static void WoundCamera(zMAT4& m) {
  if (SheetCamera(m)) return;
  static oCNpc* who = nullptr;
  static zVEC3 stand;
  static oCNpc* prey = nullptr;
  oCNpc* hero = oCNpc::player;
  if (WoundTest() < 0 || !hero || !hero->homeWorld) return;
  if (g_testFrame == 30) {
    char name[64] = "SCAVENGER";
    GetEnvironmentVariableA("ZVISUALS_WHO", name, sizeof(name));
    const int index = parser->GetIndex(zSTRING(name));
    if (index >= 0) who = ogame->GetSpawnManager()->SummonNpc(index, hero->GetPositionWorld() + hero->GetAtVectorWorld() * 260.0f, 100);
    Log("TEST wound: %s is %d, %s", name, index, who ? "there" : "NOT there");
  }
  if (!who || !who->homeWorld) return;
  if (WoundTest() == 25) { Duel(m, who); return; }
  oCNpc* const shown = prey && prey->homeWorld ? prey : who;
  const zVEC3 at = shown->GetPositionWorld(), side = shown->GetRightVectorWorld(), ahead = shown->GetAtVectorWorld();
  const zTBBox3D& b = shown->bbox3D;
  const float large = std::max({ b.maxs[0] - b.mins[0], b.maxs[1] - b.mins[1], b.maxs[2] - b.mins[2] });
  zVEC3 eye = at + side * (large * 0.50f + 35) + ahead * large * 0.25f;
  eye[1] += large * 0.22f;
  if (WoundTest() == 22 && shown == prey) { eye = at + ahead * (large * 0.45f + 45) + side * (g_testFrame / 130 % 3 == 2 ? -70.0f : 70.0f); eye[1] += 60; }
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
    if (WoundTest() == 21 && g_testFrame == 95) { prey = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING("SCAVENGER")), who->GetPositionWorld() + who->GetAtVectorWorld() * 110.0f, 100); if (prey) prey->attribute[0] = prey->attribute[1] = 1000; }
    if (WoundTest() == 21 && prey && prey->homeWorld && g_testFrame >= 300) {
      const int k = g_testFrame / 150, in = g_testFrame % 150;
      if (in == 0) {
        if (who->IsHuman()) who->SetWeaponMode(3);
        who->SetPositionWorld(prey->GetPositionWorld() - prey->GetRightVectorWorld() * 100.0f);
        who->SetHeadingAtWorld(prey->GetRightVectorWorld());
        zCModel* m = who->GetModel();
        for (const char* ani : { "S_1HATTACK", "S_2HATTACK", "S_FISTATTACK" }) if (m && (!who->GetWeapon() ? strstr(ani, "FIST") != nullptr : strstr(ani, "FIST") == nullptr) && m->GetAniIDFromAniName(zSTRING(ani)) >= 0) { m->StartAni(zSTRING(ani), 0); break; }
      }
      if (in == 12 + k * 4) ((zCVob*)prey)->OnDamage(who, who, k == 2 ? 60.0f : k == 3 ? 250.0f : k == 4 ? 400.0f : 1500.0f, oEDamageType_Edge, prey->GetPositionWorld());
    }
    if (g_testFrame % 100 == 0) { const zVEC3 a = who->GetPositionWorld(), h = hero->GetPositionWorld(); Log("TEST attack: %.0f cm away, weapon %d, life of the player %d", (a - h).Length(), who->GetWeapon() != nullptr, hero->attribute[0]); }
  }
  // 22 = real blows of the engine against something that stands still: from above, from the left, from the right
  if (WoundTest() == 22) {
    if (g_testFrame == 240) { prey = ogame->GetSpawnManager()->SummonNpc(parser->GetIndex(zSTRING(who->IsHuman() ? "SCAVENGER" : "MEATBUG")), who->GetPositionWorld() + who->GetAtVectorWorld() * 130.0f, 100); stand = prey ? prey->GetPositionWorld() : stand; }
    if (prey && prey->homeWorld && g_testFrame > 250) {
      const int blow = g_testFrame / 130 % 3, in = g_testFrame % 130;
      if (in < 24) {
        prey->attribute[0] = prey->attribute[1] = 300;
        const zVEC3 way = prey->GetAtVectorWorld();
        prey->state.EndCurrentState(); who->state.EndCurrentState();
        prey->GetEM(0)->KillMessages(); who->GetEM(0)->KillMessages();
        if (in < 2) who->SetWeaponMode(3);
        if (in < 4) { zVEC3 to = prey->GetPositionWorld() + way * 130.0f; who->ResetPos(to); }
        who->SetHeadingAtWorld(way * -1.0f);
        who->SetEnemy(prey);
      }
      if (in == 24) {
        auto* c = who->human_ai;
        const int ani = who->GetModel()->GetAniIDFromAniName(zSTRING(blow == 0 ? "S_1HATTACK" : blow == 1 ? "T_1HATTACKL" : "T_1HATTACKR"));
        oCMsgAttack* m = new oCMsgAttack(blow == 0 ? oCMsgAttack::EV_ATTACKFORWARD : blow == 1 ? oCMsgAttack::EV_ATTACKLEFT : oCMsgAttack::EV_ATTACKRIGHT, ani, 0);

        who->GetEM(0)->OnMessage(m, who);
        Log("TEST blow %s, weapon %d, ani %d (%d %d %d), mode %d", blow == 0 ? "from above" : blow == 1 ? "to the left" : "to the right", who->GetWeapon() != nullptr, ani, c->_t_hitf, c->_t_hitl, c->_t_hitr, who->GetWeaponMode());
      }
      if (in > 24 && in < 40 && in % 4 == 0) { char s[160] = {}; zCModel* w = who->GetModel(); for (int i = 0; i < w->numActiveAnis && i < 6; i++) if (w->aniChannels[i] && w->aniChannels[i]->protoAni) sprintf_s(s + strlen(s), 160 - strlen(s), " %.20s@%.1f", w->aniChannels[i]->protoAni->aniName.ToChar(), w->aniChannels[i]->actFrame); Log("TEST now: %s, messages %d, %.0f cm", s, who->GetEM(0)->GetNumMessages(), (who->GetPositionWorld() - prey->GetPositionWorld()).Length()); }
    }
  }
  if (WoundTest() == 24 && g_testFrame == 120) Wounds_Test(who, 24, from, 0);
  // 20 = a limb is cut off
  if (WoundTest() == 20 && g_testFrame == 250) Wounds_Test(who, 10, from, 0.25f + 0.05f * (GetTickCount() % 12));
  if (WoundTest() == 9 && g_testFrame >= 120 && g_testFrame < 120 + 35 && g_testFrame % 5 == 0) Wounds_Test(who, (g_testFrame - 120) / 5, from, 0.35f + 0.09f * ((g_testFrame - 120) / 5 % 6));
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
  for (int i = 0; i < 3; i++) { m[i][0] = right[i]; m[i][1] = up[i]; m[i][2] = look[i]; m[i][3] = eye[i]; }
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
  auto key = [](WORD scan, bool down) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wScan = scan; i.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP); SendInput(1, &i, sizeof(i)); };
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
  if (part == 60) { if (item) p->SetFocusVob(item); key(0x1D, true); }
  if (part == 75) { key(0x1D, false); Log("TEST picture %d: the thing is %s", g_testFrame - 400, item && item->homeWorld ? "still there" : "gone"); }
#endif
}
void __fastcall Render_h(void*, void*);
static auto Hook_Render = Union::CreateHook((void*)At(0x0063DBE0, 0x006C86A0), &Render_h, Union::HookType::Hook_Detours);
void __fastcall Render_h(void* self, void* edx) {
  ReadSettings();
  static bool on = g_wanted.on, held = false;
  const bool down = (GetAsyncKeyState(VK_F8) & 0x8000) && GetActiveWindow();
  if (down && !held) { on = !on; if (screen) screen->PrintTimedCX(600, zSTRING(on ? "zVisuals: on" : "zVisuals: off"), 1500, nullptr); }
  held = down;
  // the panel changes it as well
  static bool enabled = g_wanted.on;
  if (g_wanted.on != enabled) on = enabled = g_wanted.on;
  Panel_Frame();
  if (TestHour() >= 0 && ogame && ogame->GetWorldTimer()) {
    int& frames = g_testFrame;
    // monsters do not wait until the pictures are done
    if (oCNpc::player) { oCNpc::player->attribute[NPC_ATR_HITPOINTS] = oCNpc::player->attribute[NPC_ATR_HITPOINTSMAX]; oCNpc::player->SetFlag(2); }
    // setting the time is expensive: all people get their daily routine again
    int hour = 0, minute = 0;
    ogame->GetWorldTimer()->GetTime(hour, minute);
    if (hour != TestHour()) ogame->SetTime(ogame->GetWorldTimer()->GetDay(), TestHour(), 30);
    // ZVISUALS_BAG: open the inventory for a second, close it, and again. Its items are drawn in worlds of their own
    static const bool bag = GetEnvironmentVariableA("ZVISUALS_BAG", nullptr, 0) > 0;
    if (bag && oCNpc::player && frames > 200 && frames % 100 == 20) { OpenBag(); Log("TEST inventory open"); }
    if (bag && oCNpc::player && frames > 200 && frames % 100 == 80) { oCNpc::player->CloseInventory(); Log("TEST inventory closed"); }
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
    static const bool always = GetEnvironmentVariableA("ZVISUALS_PROFILE", nullptr, 0) > 0;
    on = frames++ / 150 % 2 == 1 || always;
    if (Film() >= 0) on = Film() == 1;
    // ZVISUALS_ONLY=0: off all the time
    static const bool never = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_ONLY", v, sizeof(v)) > 0 && atoi(v) == 0; }();
    if (never) on = false;
  }
  Use(on);
  static bool roomMade = false;
  const bool out = Memory_Out();
  if (out) { Use(false); if (!roomMade) Post_Free(); }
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
      Log("TIMES %s: mean %.2f, median %.2f, 95%% %.2f, 99%% %.2f, slowest %.1f %.1f %.1f ms, more than twice the median: %d of 600", g_set.on ? "on" : "off", sum / 600, s[300], s[570], s[594], s[599], s[598], s[597], (int)(s.end() - std::upper_bound(s.begin(), s.end(), s[300] * 2)));
      all.clear();
    }
  }
  if (TestTake() >= 0) TakeItem();
  Hook_Render(self, edx);
  // every single picture, with the interface
  if (TestTake() >= 0 && g_testFrame >= 400 && g_testFrame < 400 + TestTake()) { char path[64]; sprintf(path, "zVisuals-f%04d.bmp", g_testFrame - 400); Post_Save(path, true); }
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
  static const int way = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_WALK", v, sizeof(v)) > 0 ? atoi(v) : -1; }();
  oCNpc* const p = oCNpc::player;
  if (way < 0 || !p) return;
  static const ULONGLONG start = GetTickCount64();
  static ULONGLONG last = start, told = 0;
  static zVEC3 ahead;
  static bool known = false;
  static int n = 0;
  const ULONGLONG now = GetTickCount64();
  if (!known) { known = true; const zVEC3 a = p->GetAtVectorWorld(); const float r = way * 0.01745329f, c = cosf(r), s = sinf(r); ahead = zVEC3(a[0] * c + a[2] * s, 0, a[2] * c - a[0] * s); p->SetHeadingAtWorld(ahead); }
  const float passed = std::min((now - last) / 1000.0f, 0.1f);
  last = now;
  if (now - start > 2000 && now - start < 6000) p->SetPositionWorld(p->GetPositionWorld() + ahead * (400 * passed));
  if (now - told < 400 || now - start > 9000) return;
  told = now;
  const zVEC3 at = p->GetPositionWorld();
  const zSTRING* sector = p->GetSectorNameVobIsIn();
  auto& info = oCInformationManager::GetInformationManager();
  Log("WALK %02d %.1f s at %.0f %.0f %.0f sector '%s' outdoors %.2f, talk %d %p, blur %.0f, fog %.0f to %.0f color %.2f %.2f %.2f, mist %.2f, sun %.2f", n, (now - start) / 1000.0f, at[0], at[1], at[2], sector && sector->ToChar() ? sector->ToChar() : "", place.rain[3], !info.HasFinished(), info.Npc,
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
  struct Number { const void* of = nullptr; float own = 1, ours = -1; };
  static Number ground, things;
  auto set = [](Number& n, const void* of, float& now, float times) {
    if (n.of != of || now != n.ours) { n.of = of; n.own = now; }
    now = n.ours = n.own * times;
  };
  if (!sky) return;
  set(ground, sky, sky->userFarZScalability, 1 + 9 * g_set.view);
  set(things, world, world->vobFarClipZScalability, 1 + 5 * g_set.view);
#endif
}
void __fastcall WorldRender_h(void*, void*, zCCamera&);
static auto Hook_WorldRender = Union::CreateHook((void*)At(0x005F3EC0, 0x00621700), &WorldRender_h, Union::HookType::Hook_Detours);
void __fastcall WorldRender_h(void* world, void* edx, zCCamera& camera) {
  // Items are drawn in small worlds of their own: in the inventory, and by other plugins (Hedin's Quick Loot shows what was taken) even in the
  // middle of our picture. That one is not ours, and it must not end ours
  if (!ogame || world != ogame->GetGameWorld()) {
    zCCamera* const camera_ = g_camera;
    const bool early = g_early, inside = camera_ != nullptr;
    if (TestTake() >= 0 && g_testFrame >= 400) { static int told = 0; if (told++ < 6) Log("TEST picture %d: another world, %s", g_testFrame - 400, inside ? "inside of the picture" : "outside"); }
    g_camera = nullptr;
    if (inside) Post_Aside(true);
    Hook_WorldRender(world, edx, camera);
    if (inside) Post_Aside(false);
    g_camera = camera_;
    g_early = early;
    return;
  }
  SeeFar();
  zMAT4 before{};
  zCVob* const eyes = Film() >= 0 && ogame && world == ogame->GetGameWorld() ? camera.connectedVob : nullptr;
  if (eyes) {
    zMAT4& m = eyes->trafoObjToWorld;
    before = m;
    FilmCamera(m);
  }
  zMAT4 seen{};
  zCVob* const still = !eyes && TestHour() >= 0 && ogame && world == ogame->GetGameWorld() ? camera.connectedVob : nullptr;
  if (still) { seen = still->trafoObjToWorld; GoTest(); GoFlat(); TellWays(); StillCamera(still->trafoObjToWorld); WoundCamera(still->trafoObjToWorld); }
  struct Back { zCVob* v; zMAT4& m; ~Back() { if (v) v->trafoObjToWorld = m; } } back{ still, seen };
  const bool ours = g_set.shader && ogame && world == ogame->GetGameWorld();
  if (ours) {
    g_camera = &camera;
    Post_Ready();
    Post_Begin();
    // the lights for the relief
    const Sun sun = SunNow(camera, 1, 1);
    g_lamps = LampsNow(camera);
    const Lamps& lamps = g_lamps;
    const Place place = PlaceNow(camera);
    g_wetNow = place.weather[1];
    g_place = place;
    Post_World(place);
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
  auto remember = [&] { if (!ours) return; const View eye = Eye(); seenSun = SunNow(camera, eye.halfWidth, eye.halfHeight); seenPlace = PlaceNow(camera); };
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
      for (int i = 0; i < 3; i++) { m[i][0] = right[i]; m[i][1] = up[i]; m[i][2] = look[i]; m[i][3] = eye[i]; }
    }
  }
  remember();
  { Watch watch("world with early"); Hook_WorldRender(world, edx, camera); }
  struct End { ~End() { Post_End(); } } end;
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
    if (NestTest() != 1) { g_camera = nullptr; return; }
  }
  if (TestHour() >= 0 && ogame && world == ogame->GetGameWorld()) SunNow(camera, 1, 1);
  if (ours && !Post_Is11()) { g_camera = &camera; const View eye = Eye(); Post_Late(eye, seenSun, seenPlace); }
  if (Post_Is11()) Post_End();
  static const bool above = GetEnvironmentVariableA("ZVISUALS_UP", nullptr, 0) > 0;
  if (above && ours && g_testFrame % 150 == 100) Log("TEST from above: far clip %.0f, fog %.0f to %.0f", camera.farClipZ, seenPlace.sea[1], seenPlace.sea[2]);
  if (world == ogame->GetGameWorld()) WalkTest(seenPlace);
  if (g_sheetName[0] && ogame && world == ogame->GetGameWorld()) { Post_Save(g_sheetName); g_sheetName[0] = 0; }
  // ZVISUALS_SERIES: a picture every sixth of a second, for what changes with time
  static const int series = [] { char v[8] = {}; return GetEnvironmentVariableA("ZVISUALS_SERIES", v, sizeof(v)) > 0 ? std::max(atoi(v), 1) : 0; }();
  if (series == 2 && g_testFrame >= 480 && g_testFrame < 580 && ogame && world == ogame->GetGameWorld()) { char path[64]; sprintf(path, "zVisuals-f%02d.bmp", g_testFrame - 480); Post_Save(path); }
  if (series == 1 && g_testFrame % 300 >= 180 && g_testFrame % 10 == 0 && ogame && world == ogame->GetGameWorld()) { char path[64]; sprintf(path, "zVisuals-%02d-s%02d.bmp", g_testFrame / 300, g_testFrame % 300 / 10 - 18); Post_Save(path); }
  if (eyes) { eyes->trafoObjToWorld = before; g_camera = nullptr; return; }
  // two moments of the same view show what moves in the wind
  if (g_testFrame % 300 == 286 && ogame && world == ogame->GetGameWorld()) { char path[64]; sprintf(path, "zVisuals-%02d-wind.bmp", g_testFrame / 300); Post_Save(path); }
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
  struct WorldPoly { void** table; zCRndAlphaSortObject* next; float distance; zCPolygon* poly; };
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
  auto isWater = [&](zCRndAlphaSortObject* o) { return kind(o) != 0; };
  // water that falls has been drawn already, better than the game does it
  if (Post_HasRock() && Falls_Any() && drawn == 0) {
    int gone = 0;
    for (int i = 0; i < MAXBUCKETS; i++) for (zCRndAlphaSortObject** o = &bucket[i]; *o;) {
      if (*(void***)*o == kWorldPoly && ((WorldPoly*)*o)->poly && (Scene_IsFall(((WorldPoly*)*o)->poly) || Scene_IsSplash(((WorldPoly*)*o)->poly))) { *o = (*o)->nextSortObject; gone++; }
      else o = &(*o)->nextSortObject;
    }
    waiting -= gone;
  }
  int water = 0;
  for (auto* o : bucket) for (; o; o = o->nextSortObject) water += isWater(o);
  if (TestHour() >= 0 && g_testFrame % 150 == 140) {
    int all = 0, polys = 0, groups[8] = {}; std::string names;
    for (auto* o : bucket) for (; o; o = o->nextSortObject) {
      all++;
      if (*(void***)o == kWorldPoly) { polys++; auto* p = ((WorldPoly*)o)->poly; if (p && p->material) { groups[p->material->matGroup & 7]++; if (names.size() < 150 && p->material->texture && names.find(p->material->texture->GetObjectName().ToChar()) == std::string::npos) names += std::string(" ") + p->material->texture->GetObjectName().ToChar(); } }
    }
    std::unordered_map<std::string, int> near_;
    for (auto* o : bucket) for (; o; o = o->nextSortObject) if (const int what = kind(o)) {
      auto* p = ((WorldPoly*)o)->poly;
      float lo = 1e9f, hi = -1e9f, away = 1e9f;
      for (int k = 0; k < p->polyNumVert; k++) { const auto& v = p->vertex[k]->position; lo = std::min(lo, v[1]); hi = std::max(hi, v[1]); away = std::min(away, hypotf(v[0] - place.world[0][3], v[2] - place.world[2][3])); }
      if (away > 6000) continue;
      char s[160]; sprintf(s, "kind %d, height %.0f to %.0f, normal %.2f, %s, alpha %d %d", what, lo, hi, p->polyPlane.normal[1], p->material->texture ? p->material->texture->GetObjectName().ToChar() : "-", p->material->color.alpha, (int)p->material->rndAlphaBlendFunc);
      near_[s]++;
    }
    for (auto& n : near_) Log("TEST water near: %d of %s", n.second, n.first.c_str());
    Log("TEST see-through: %d, of the world %d (%d waiting, %d drawn), water %d, groups %d %d %d %d %d %d %d,%s", all, polys, waiting, drawn, water, groups[0], groups[1], groups[2], groups[3], groups[4], groups[5], groups[6], names.c_str());
  }
  // the height of the nearest lake, for its wet shore
  float lake = -1e6f, nearest = 3500, nearestSea = 1e6f;
  for (auto* o : bucket) for (; o; o = o->nextSortObject) if (const int what = kind(o)) {
    const zCPolygon* p = ((WorldPoly*)o)->poly;
    if (!p->vertex || fabsf(p->polyPlane.normal[1]) < 0.95f) continue;
    float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }, away = 0;
    for (int k = 0; k < p->polyNumVert; k++) for (int c = 0; c < 2; c++) { const float v = p->vertex[k]->position[c * 2]; lo[c] = std::min(lo[c], v); hi[c] = std::max(hi[c], v); }
    for (int c = 0; c < 2; c++) { const float e = place.world[c * 2][3], d = std::max({ lo[c] - e, e - hi[c], 0.0f }); away += d * d; }
    away = sqrtf(away);
    if (what == 2) nearestSea = std::min(nearestSea, away);
    else if (away < nearest) { nearest = away; lake = p->vertex[0]->position[1]; }
  }
  // a pond as high as the sea has no surf
  Post_Shore(fabsf(lake - place.sea[3]) < 100 && nearest < nearestSea ? -1e6f : place.sea[3], lake);
  if (!water) { if (g_set.materials > 0 || Scene_WaterNear(place.world[0][3], place.world[2][3])) Post_LookAround(eye, place); return; }
  for (int wanted = 1; wanted <= 2; wanted++) {
    int count = 0;
    for (auto* o : bucket) for (; o; o = o->nextSortObject) count += kind(o) == wanted;
    if (!count) continue;
    if (drawn != 0 || !Post_WaterBegin(eye, place)) return;

    zCRndAlphaSortObject* rest[MAXBUCKETS];
    for (int i = 0; i < MAXBUCKETS; i++) {
      zCRndAlphaSortObject* o = bucket[i], ** toWater = &bucket[i], ** toRest = &rest[i];
      while (o) {
        zCRndAlphaSortObject* const next = o->nextSortObject;
        auto**& to = kind(o) == wanted ? toWater : toRest;
        *to = o;
        to = &o->nextSortObject;
        o = next;
      }
      *toWater = nullptr;
      *toRest = nullptr;
    }
    // the engine draws polygons in heaps, and the last heap when it has seen as many as it knows of
    const int all = waiting, polys = renderer->xd3d_numAlphaPolys;
    waiting = count;
    Hook_SeeThrough(renderer, edx);
    waiting = all - count;
    drawn = 0;
    renderer->xd3d_numAlphaPolys = polys;
    for (int i = 0; i < MAXBUCKETS; i++) bucket[i] = rest[i];
    Place here = place;
    if (wanted == 1) here.sea[3] = -1e6f;
    Post_WaterEnd(eye, sun, here);
  }
}

// ================================================================ the same for GD3D11, called by Post11.cpp
static Place Now11() {
  Place place = PlaceNow(*g_camera);
  // its fog comes after all of this, over everything
  place.sea[1] = 1e6f; place.sea[2] = 2e6f;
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
  Post_Shore(fabsf(lake - place.sea[3]) < 100 && lakeAway < seaAway ? -1e6f : place.sea[3], lake);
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
    const Sun sun = SunNow(*g_camera, eye.halfWidth, eye.halfHeight);
    const Lamps& lamps = g_lamps;
    const Place place = PlaceNow(*g_camera);
    Post_Early(eye, sun, lamps, place);
    DrawWater((zCRnd_D3D*)renderer, edx, eye, sun, place);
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
    for (const char* part : { "TREE", "BUSH", "GRASS", "PLANT", "FERN", "WEED", "REED", "LEAF", "FLOWER", "WHEAT", "CORN", "SHRUB", "TANNE", "FARN", "BAUM", "BUSCH", "STRAUCH", "SPRUCE", "PINE_", "OAK" }) k.second |= strstr(text, part) != nullptr;
    // dead wood does not bend
    for (const char* part : { "TRUNK", "STUMP", "LOG", "ROOT", "DEAD", "CUT", "STONE", "ROCK", "POT", "WOOD", "STAMM", "STUMPF", "STEIN" }) k.second &= strstr(text, part) == nullptr;
    if (k.second && TestHour() >= 0) { static int n = 0; if (n++ < 25) Log("TEST plant %s", text); }
  }
  return k.second;
}
// what something is made of, by the name of its picture. See Post_Detail
static const int kBark = 9, kMetal = 4;
// grain of the surface, and how it shines
static void Made(int kind, bool world) {
  Post_Detail(kind == kBark ? -1 : kind == kMetal ? 0 : kind, world);
  Post_Stuff(kind == kBark ? 5 : kind < 0 ? 3 : kind);
}
static float LeafOf(zCMaterial* material);
static int MadeOf(zCMaterial* material) {
  zCTexture* texture = material ? material->texture : nullptr;
  if (!texture) return -1;
  // the engine may use an address again for something else
  static std::unordered_map<zCTexture*, int> known;
  static unsigned world = 0, calls = 0;
  if (world != Scene_Known() || ++calls > 400000) { world = Scene_Known(); calls = 0; known.clear(); }
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  auto has = [&](std::initializer_list<const char*> parts) { for (const char* p : parts) if (text && strstr(text, p)) return true; return false; };
  int kind = -1;
  if (has({ "METAL", "IRON", "EISEN", "STEEL", "STAHL", "COPPER", "KUPFER", "BRONZE", "GOLD", "SILBER", "SILVER", "ANVIL", "AMBOSS", "ARMOR_", "KETTE", "CHAIN", "GITTER", "GRILL" })) kind = kMetal;
  else if (has({ "WATER", "LAVA", "GLASS", "SKY", "WINDOW", "ICE" })) kind = -1;
  else if (has({ "BARK", "RINDE", "STAMM", "LOG", "TRUNK", "BAUM" })) kind = kBark;
  else if (has({ "WOOD", "HOLZ", "PLANK", "BRETT", "TREE", "BEAM", "BALKEN", "ROOF", "DACH", "DOOR", "CHEST", "BARREL", "FASS", "TABLE", "CRATE", "KISTE", "FENCE", "BOARD" })) kind = 2;
  else if (has({ "STONE", "STEIN", "ROCK", "FELS", "WALL", "BRICK", "MAUER", "CASTLE", "CAVE", "HOEHLE", "MARBLE", "MINE", "RUIN", "TOWER", "PFLASTER", "TEMPLE" })) kind = 0;
  else if (has({ "GROUND", "BODEN", "ERDE", "SOIL", "DIRT", "SAND", "PATH", "WEG", "GRASS", "GRAS", "WIESE", "MUD", "MOSS", "LEAVES", "SNOW", "ACKER", "FIELD", "STRAND", "SWAMP" })) kind = 1;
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
    Post_Picture(list.GetNum() > 0 && list[0] && list[0]->material ? list[0]->material->texture : nullptr, Post_HasRock() && shape != SHAPE_NONE && shape != SHAPE_ROCK && shape != SHAPE_STONE && shape != SHAPE_BEAMS, shape == SHAPE_BEAMS);
    Made(kind, true);
  }
  // round logs and bark are drawn with all their folds already
  if (relief) Post_Relief((bark ? 0.9f : 1.9f) * g_set.relief, 0.5f * g_set.gloss, g_wetNow);
  float leaves = 0;
  if (relief && g_set.wind > 0) { auto& list = *(zCArray<zCPolygon*>*)polygons; leaves = list.GetNum() > 0 && list[0] ? LeafOf(list[0]->material) : 0; }
  const float nowhere[4] = {};
  if (leaves > 0) Post_Plant(nowhere, leaves, true);
  Hook_Pack(manager, polygons, shader);
  if (leaves > 0) Post_Plant(nullptr, 0, false);
  if (relief) { Post_Relief(0, 0, 0); Post_Picture(nullptr, false, false); }
}

// How far a thing is from the camera, in cm. What the engine says about it is only true for some: for the player it is the number of whatever
// was drawn before, and the shadow of the player came and went with it
static float FromCamera(zCVob* vob) {
  float d = 0;
  for (int i = 0; i < 3; i++) { const float x = vob->trafoObjToWorld[i][3] - g_place.world[i][3]; d += x * x; }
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
  if (world != Scene_Known()) { world = Scene_Known(); known.clear(); }
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  float much = 0;
  for (const char* part : { "TREE", "NEEDLE", "BRANCH", "LEAF", "LEAVE", "BUSH", "TANNE", "FARN", "FERN", "GRASS", "PLANT", "WEED", "REED" }) if (text && strstr(text, part)) much = 1;
  // ivy holds on to its wall
  for (const char* part : { "IVY", "VINE", "EFEU" }) if (text && strstr(text, part)) much = 0.16f;
  for (const char* part : { "BARK", "TRUNK", "WATER", "FENCE", "ZAUN", "NET" }) if (text && strstr(text, part)) much = 0;
  return known[texture] = much;
}
static int DrawVob(zCVob* vob, zTRenderContext& context) {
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
      const float at[3] = { (b.mins[0] + b.maxs[0]) / 2 - g_place.world[0][3], b.mins[1] + high * 0.60f - g_place.world[1][3], (b.mins[2] + b.maxs[2]) / 2 - g_place.world[2][3] };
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
    sky[0] *= in_ * 0.94f; sky[1] *= in_; sky[2] *= in_ * 1.02f;
    if (count > 0 || g_set.skin > 0) Post_Body(count, wounds, dry, person, sky);
  }
  if (hurt && FromCamera(vob) < 1700) Post_Round(FromCamera(vob) < 700 ? 2 : 1);
  else if (g_set.round > 0 && (body || tree)) { const float far_ = FromCamera(vob) / std::max(g_set.round, 0.25f); Post_Round(tree ? (far_ < 1500 ? 1 : 0) : far_ < 450 ? 2 : far_ < 1700 ? 1 : 0); }
  const int result = Hook_VobRender(vob, context);
  Post_Round(0);
  if (body) { Wounds_End(); Post_Body(-1, nullptr, false); }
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
  if (g_set.wind <= 0 || Post_OwnWind() || !vob->visual || vob->m_AniMode != zVISUAL_ANIMODE_NONE || vob->type != zVOB_TYPE_NORMAL || !IsPlant(vob->visual)) return DrawVob(vob, context);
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
  relief[1] = 2600; relief[3] = 0;
  if (body) {
    Post_Detail(3, false);
    Post_Stuff(3.25f);
    relief[0] = 0.35f * g_set.relief; relief[2] = g_set.gloss;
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
// GD3D11 draws people itself. It lets the engine move what a model carries just before that
void __fastcall ModelNext_h(zCModel*, void*);
static auto Hook_ModelNext = Union::CreateHook((void*)At(0x005667F0, 0x00580900), &ModelNext_h, Union::HookType::Hook_Detours);
static const void* g_modelNow = nullptr;
void Post11_ModelsEnd() { if (g_modelNow) { Wounds_Names(g_modelNow); g_modelNow = nullptr; Post_Body(-1, nullptr, false); Post11_Body(0); } }
void __fastcall ModelNext_h(zCModel* model, void* edx) {
  Hook_ModelNext(model, edx);
  if (!Post_Is11() || !Post11_Solids()) return;
  Post11_ModelsEnd();
  zCVob* const vob = model->homeVob;
  if (!vob || vob->type != zVOB_TYPE_NSC || g_set.relief <= 0) return;
  float wounds[64][4] = {}, person = 0;
  bool dry = false;
  Wounds_Track(vob);
  const int count = Wounds_Begin(vob, g_place, wounds, &dry, &person);
  Wounds_End();
  if (count <= 0 && g_set.skin <= 0) return;
  Post_Body(count, wounds, dry, person, nullptr);
  g_modelNow = vob;
  Post11_Body(count > 0 ? 2 : 1);
}
// The texture of Direct3D 11 for a picture of the game lies two steps behind it: picture > surface of GD3D11 > its texture. Where exactly is found by looking
// for one that has just been used
static bool ReadAt(const void* at, void* to, size_t n) { SIZE_T got = 0; return at && ReadProcessMemory(GetCurrentProcess(), at, to, n, &got) && got == n; }
void Post11_Names(const std::unordered_set<void*>& wanted, std::unordered_map<void*, const void*>& out) {
  static int first = -1, second = -1;
  auto& list = zCTexture::classDef->objectList;
  auto surface = [](zCObject* o) { void* s = nullptr; ReadAt(&((zCTex_D3D*)o)->xtex_pddtex[0], &s, 4); return s; };
  if (first < 0) {
    // memory is full of old pointers: the way that fits most often is the right one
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
        for (int b = 0; b < 12; b++) if (deeper[b] && wanted.count(deeper[b])) fits[a << 8 | b]++;
      }
    }
    int best = 0;
    for (auto& f : fits) if (f.second > best) { best = f.second; first = f.first >> 8; second = f.first & 255; }
    if (best < 5) { first = -1; return; }
    Log("GD3D11: textures found at %d, %d", first * 4, second * 4);
  }
  for (int i = 0; i < list.GetNum(); i++) {
    void* const s = list[i] ? surface(list[i]) : nullptr;
    void* t = nullptr, * v = nullptr;
    if (s && ReadAt((void**)s + first, &t, 4) && t && ReadAt((void**)t + second, &v, 4) && v) out[v] = list[i];
  }
}

} // namespace ENGINE

BOOL WINAPI DllMain(HMODULE, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH && GetGameVersion() != ENGINE_VERSION) return FALSE;
  if (reason == DLL_PROCESS_ATTACH) { ENGINE::Memory_Start(); ENGINE::Post11_Start(); ENGINE::Post_Start(); }
  return TRUE;
}
