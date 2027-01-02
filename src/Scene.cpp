#include <Windows.h>
#include <ZenGin/zGothicAPI.h>
#include "Engine.h"
#include <algorithm>
#include <string>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include "Scene.h"
#include "Dents.h"
#include "Impact.h"
#include "Marks.h"
#include "Visuals.h"

namespace ENGINE {

static std::unordered_map<unsigned, std::vector<zCPolygon*>> g_cells;
static unsigned Key(int x, int z) { return (unsigned)(x + 32768) << 16 | (unsigned)(z + 32768) & 0xFFFF; }

static bool HasHoles(zCMaterial* m) { return m && m->texture && m->texture->hasAlpha; }
static bool CastsShadow(zCMaterial* m) { return m && m->matGroup != zMAT_GROUP_WATER && m->texture; }

static float g_sea = -1e6f;
static std::unordered_map<unsigned, std::vector<zCPolygon*>> g_waters;
float Scene_Sea() { return Scene_World() ? g_sea : -1e6f; }

// The polygons are in the leaves of the tree of the world. A polygon can be in several of them. The nodes above have coarser ones for the
// distance, which are left out
static unsigned g_number = 0;
unsigned Scene_Known() { return g_number; }
static std::unordered_set<const void*> g_worldPictures, g_seaPolygons;
bool Scene_IsSea(const void* polygon) { return g_seaPolygons.count(polygon) != 0; }
static void FindSea(const std::vector<zCPolygon*>& all) {
  g_seaPolygons.clear();
  if (g_sea < -1e5f) return;
  std::unordered_map<zCTexture*, bool> swamps;
  std::unordered_map<const void*, std::vector<zCPolygon*>> around;
  std::vector<zCPolygon*> open;
  for (zCPolygon* p : all) {
    if (!p->material || p->material->matGroup != zMAT_GROUP_WATER || p->polyNumVert < 3 || !p->vertex) continue;
    zCTexture* const t = p->material->texture;
    auto known = swamps.find(t);
    if (known == swamps.end()) {
      const zSTRING name = t ? t->GetObjectName() : zSTRING("");
      known = swamps.emplace(t, name.ToChar() && strstr(name.ToChar(), "SWAMP")).first;
    }
    if (known->second) continue;
    float far_ = 0;
    for (int k = 0; k < p->polyNumVert; k++) far_ = std::max(far_, fabsf(p->vertex[k]->position[1] - g_sea));
    if (far_ > 400) continue;
    for (int k = 0; k < p->polyNumVert; k++) around[p->vertex[k]].push_back(p);
    if (fabsf(p->vertex[0]->position[1] - g_sea) <= 100 && g_seaPolygons.insert(p).second) open.push_back(p);
  }
  // (only what is nearly flat: a river that comes down to the shore is none)
  while (!open.empty()) {
    zCPolygon* const p = open.back();
    open.pop_back();
    for (int k = 0; k < p->polyNumVert; k++)
      for (zCPolygon* q : around[p->vertex[k]])
        if (fabsf(q->polyPlane.normal[1]) > 0.985f && g_seaPolygons.insert(q).second) open.push_back(q);
  }
}
unsigned Scene_World() {
  static zCBspLeaf* known = nullptr;
  static int count = 0;
  static unsigned number = 0;
  struct Tell {
    const unsigned& n;
    ~Tell() {
      if (known) g_number = n;
    }
  } tell{ number };
  zCBspTree* tree = ogame && ogame->GetGameWorld() ? &ogame->GetGameWorld()->bspTree : nullptr;
  if (!tree || !tree->bspRoot || !tree->leafList || tree->numLeafs <= 0) {
    known = nullptr;
    g_cells.clear();
    return 0;
  }
  // a new world can get the same address as the one before, so some of its polygons are compared as well
  size_t mark = (size_t)tree->treePolyList * 31 + (size_t)ogame->GetGameWorld();
  for (int i = 0; i < 64; i++) {
    const zCBspLeaf& leaf = tree->leafList[(long long)tree->numLeafs * i / 64];
    mark = mark * 31 + (size_t)(leaf.numPolys > 0 && leaf.polyList ? leaf.polyList[0] : nullptr);
  }
  static size_t before = 0;
  if (tree->leafList == known && tree->numPolys == count && mark == before) return number;
  before = mark;
  known = tree->leafList;
  count = tree->numPolys;
  number++;
  g_cells.clear();
  const ULONGLONG start = GetTickCount64();
  std::vector<zCPolygon*> all;
  for (int l = 0; l < tree->numLeafs; l++) {
    const zCBspLeaf& leaf = tree->leafList[l];
    for (int i = 0; i < leaf.numPolys; i++)
      if (leaf.polyList && leaf.polyList[i]) all.push_back(leaf.polyList[i]);
  }
  std::sort(all.begin(), all.end());
  all.erase(std::unique(all.begin(), all.end()), all.end());
  // steps of 25 cm. The highest of them with much water: some places have a second sea below the first
  std::unordered_map<int, float> water;
  for (zCPolygon* p : all)
    if (p->material && p->material->matGroup == zMAT_GROUP_WATER && p->polyNumVert > 2 && p->vertex && fabsf(p->polyPlane.normal[1]) > 0.95f)
      water[(int)floorf(p->vertex[0]->position[1] / 25)] += p->GetArea() / 10000;
  float most = 0;
  g_sea = -1e6f;
  for (auto& w : water) most = std::max(most, w.second);
  // a world with a little pond has no sea
  if (most > 40000) {
    for (auto& w : water)
      if (w.second > most * 0.3f) g_sea = std::max(g_sea, w.first * 25 + 12.5f);
    // its exact height: the mean of what lies close to that step
    double sum = 0, area = 0;
    for (zCPolygon* p : all)
      if (p->material && p->material->matGroup == zMAT_GROUP_WATER && p->polyNumVert > 2 && p->vertex && fabsf(p->polyPlane.normal[1]) > 0.95f &&
          fabsf(p->vertex[0]->position[1] - g_sea) < 13) {
        const double a = p->GetArea();
        sum += a * p->vertex[0]->position[1];
        area += a;
      }
    if (area > 0) g_sea = (float)(sum / area);
  }
  FindSea(all);
  g_worldPictures.clear();
  for (zCPolygon* p : all)
    if (p->material && p->material->texture) g_worldPictures.insert(p->material->texture);
  g_waters.clear();
  for (zCPolygon* p : all)
    if (p->material && p->material->matGroup == zMAT_GROUP_WATER && p->polyNumVert > 2 && p->vertex) {
      const zVEC3& at = p->vertex[0]->position;
      g_waters[Key((int)floorf(at[0] / kCell), (int)floorf(at[2] / kCell))].push_back(p);
    }
  for (zCPolygon* p : all) {
    if (p->polyNumVert < 3 || !p->vertex || p->flags.portalPoly || p->flags.ghostOccluder || !CastsShadow(p->material)) continue;
    const zVEC3& at = p->vertex[0]->position;
    g_cells[Key((int)floorf(at[0] / kCell), (int)floorf(at[2] / kCell))].push_back(p);
  }
  if (GetEnvironmentVariableA("ZVISUALS_NAMES", nullptr, 0) > 0) {
    struct Sum {
      double area = 0, big = 0;
      int count = 0, lit = 0;
    };
    std::unordered_map<std::string, Sum> names;
    for (zCPolygon* p : all)
      if (p->material && p->material->texture && p->polyNumVert > 2 && fabsf(p->polyPlane.normal[1]) < 0.72f) {
        const zSTRING name = p->material->texture->GetObjectName();
        Sum& s = names[name.ToChar()];
        const double a = p->GetArea() / 10000;
        s.area += a;
        s.big = std::max(s.big, a);
        s.count++;
        s.lit += p->lightmap != nullptr;
      }
    std::vector<std::pair<std::string, Sum>> list(names.begin(), names.end());
    std::sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.second.area > b.second.area; });
    for (size_t i = 0; i < list.size() && i < 170; i++)
      Log("TEST steep %8.0f m2 %6d polygons, mean %.1f, biggest %.0f, light maps %d  %s", list[i].second.area, list[i].second.count,
          list[i].second.area / list[i].second.count, list[i].second.big, list[i].second.lit, list[i].first.c_str());
  }
  Log("world: %u polygons in %u cells, sea at %.1f (%.0f m2), %u ms", (unsigned)all.size(), (unsigned)g_cells.size(), g_sea, most,
      (unsigned)(GetTickCount64() - start));
  return number;
}

bool Scene_Shore(const float near_[3], float at[3], float out[2]) {
  if (!Scene_World() || g_sea < -9e5f) return false;
  float best = 9000.0f * 9000.0f;
  bool found = false;
  const int cx = (int)floorf(near_[0] / kCell), cz = (int)floorf(near_[2] / kCell);
  for (int x = cx - 3; x <= cx + 3; x++)
    for (int z = cz - 3; z <= cz + 3; z++) {
      const auto cell = g_cells.find(Key(x, z));
      if (cell == g_cells.end()) continue;
      for (zCPolygon* p : cell->second) {
        const float up = p->polyPlane.normal[1];
        // a beach, not a wall
        if (fabsf(up) < 0.88f || fabsf(up) > 0.998f) continue;
        for (int i = 0; i < p->polyNumVert; i++) {
          const zVEC3 &a = p->vertex[i]->position, &b = p->vertex[(i + 1) % p->polyNumVert]->position;
          if ((a[1] > g_sea) == (b[1] > g_sea)) continue;
          const float t = (g_sea - a[1]) / (b[1] - a[1]), px = a[0] + (b[0] - a[0]) * t, pz = a[2] + (b[2] - a[2]) * t;
          const float d = (px - near_[0]) * (px - near_[0]) + (pz - near_[2]) * (pz - near_[2]);
          if (d >= best) continue;
          best = d;
          at[0] = px;
          at[1] = g_sea;
          at[2] = pz;
          // downhill
          const float nx = p->polyPlane.normal[0] * (up > 0 ? 1 : -1), nz = p->polyPlane.normal[2] * (up > 0 ? 1 : -1),
                      l = std::max(sqrtf(nx * nx + nz * nz), 0.001f);
          out[0] = nx / l;
          out[1] = nz / l;
          found = true;
        }
      }
    }
  return found;
}

void Scene_Cell(int x, int z, std::vector<ScenePoint>& out) {
  Watch watch("cell");
  out.clear();
  const auto cell = g_cells.find(Key(x, z));
  if (cell == g_cells.end()) return;
  for (zCPolygon* p : cell->second) {
    const float leaf = HasHoles(p->material) ? 1.0f : 0.0f;
    for (int i = 2; i < p->polyNumVert; i++) {
      for (int k : { 0, i - 1, i }) {
        const zVEC3& at = p->vertex[k]->position;
        const float u = p->feature ? p->feature[k]->texu : 0, v = p->feature ? p->feature[k]->texv : 0;
        out.push_back({ at[0], at[1], at[2], u, v, leaf });
      }
    }
  }
}

// how much grass grows on a texture
struct Growth {
  float dense = 0;
  bool forest = false;
};
static Growth Dense(zCMaterial* m) {
  static std::unordered_map<zCTexture*, Growth> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  zCTexture* texture = m ? m->texture : nullptr;
  if (!texture || texture->hasAlpha) return {};
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  float dense = 0;
  bool forest = false;
  if (text) {
    if (strstr(text, "GRASS") || strstr(text, "WIESE") || strstr(text, "GRAS") || strstr(text, "MEADOW")) dense = strstr(text, "STONE") ? 0.6f : 1.0f;
    else if (strstr(text, "WALDBODEN") || strstr(text, "WBODEN") || strstr(text, "FORESTGROUND") || strstr(text, "DARKWOOD_BODEN") || strstr(text, "MOSS")) {
      dense = 0.72f;
      forest = true;
    }
    if (strstr(text, "TRANS")) dense *= 0.75f;
    if (strstr(text, "ROOF") || strstr(text, "WALL") || strstr(text, "PATH")) dense = 0;
    // Gothic I calls its paths over grass like that: ..ODPA for the path itself
    if (strstr(text, "ODPA")) dense = 0;
  }
  static const bool test = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
  if (test) Log("TEST grass %.2f on %s", dense, text ? text : "?");
  return known[texture] = { dense, forest };
}
void Scene_Grass(int x, int z, std::vector<GrassGround>& out) {
  out.clear();
  const auto cell = g_cells.find(Key(x, z));
  if (cell == g_cells.end()) return;
  if (GetEnvironmentVariableA("ZVISUALS_NAMES", nullptr, 0) > 0) {
    std::unordered_map<std::string, std::pair<float, float>> names;
    for (zCPolygon* p : cell->second)
      if (fabsf(p->polyPlane.normal[1]) > 0.6f && p->material->texture) {
        const zSTRING name = p->material->texture->GetObjectName();
        auto& s = names[std::string(name.ToChar()) + (p->flags.sectorPoly ? " sector" : "") + (p->polyPlane.normal[1] < 0 ? " down" : "") +
                        (Dense(p->material).dense > 0 ? " GROWS" : "")];
        s.first += p->GetArea() / 10000;
        s.second = p->vertex[0]->position[1] - g_sea;
      }
    for (auto& n : names)
      if (n.second.first > 20) Log("TEST ground %d %d: %.0f m2, %.0f above the sea, %s", x, z, n.second.first, n.second.second, n.first.c_str());
  }
  for (zCPolygon* p : cell->second) {
    const Growth grows = fabsf(p->polyPlane.normal[1]) > 0.58f && !p->flags.sectorPoly ? Dense(p->material) : Growth{};
    if (grows.dense <= 0) continue;
    const zCOLOR color = p->material->color;
    for (int i = 2; i < p->polyNumVert; i++) {
      GrassGround g{ {}, grows.dense, grows.forest, { 1, 1, 1 }, { color.r / 255.0f, color.g / 255.0f, color.b / 255.0f } };
      int n = 0;
      for (int k : { 0, i - 1, i }) {
        for (int c = 0; c < 3; c++) g.p[n][c] = p->vertex[k]->position[c];
        if (p->feature && p->feature[k]) g.light[n] = p->feature[k]->lightStat.r / 255.0f;
        n++;
      }
      out.push_back(g);
    }
  }
}

struct Strewn {
  float stones = 0, leaves = 0;
};
static Strewn Lies(zCMaterial* m) {
  static std::unordered_map<zCTexture*, Strewn> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  zCTexture* texture = m ? m->texture : nullptr;
  if (!texture || texture->hasAlpha) return {};
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  auto has = [&](std::initializer_list<const char*> parts) {
    for (const char* p : parts)
      if (text && strstr(text, p)) return true;
    return false;
  };
  Strewn s;
  // houses, roofs and crowns look up as well
  if (!has({ "UNDERWATER", "ROOF", "DACH",   "TREE",   "BRANCH",  "CITY",   "MONASTERY", "TILE",    "WOOD_",     "HOLZ",   "DIELEN",   "FLOOR",
             "CUPBOARD",   "BARK", "STAIRS", "INSIDE", "HARBOUR", "TEMPLE", "MAYA",      "LEATHER", "STONEPATH", "SEWERS", "PFLASTER", "COBBLE" })) {
    if (has({ "KIES", "STREAM_GROUND" })) s.stones = 1;
    else if (has({ "PATH", "WEG", "DIRT", "PAIGRASS", "PATGRAS" })) s.stones = 0.55f;
    else if (has({ "GRASSSTONES", "VOLCANO", "ACKER" })) s.stones = 0.40f;
    else if (has({ "MOUNTAIN", "STEIN", "ROCK", "FELS" })) s.stones = 0.30f;
    else if (has({ "WALDBODEN", "WBODEN", "DARKWOOD_BODEN", "FORESTGROUND", "FOREST_GROUND", "WOODGROUND" })) {
      s.stones = 0.10f;
      s.leaves = 1;
    } else if (has({ "GROUND", "ERDE", "SOIL", "WASTELAND" })) s.stones = 0.40f;
    else if (has({ "SAND", "STRAND" })) s.stones = 0.12f;
    else if (has({ "GRASS", "GRAS", "WIESE" })) s.stones = 0.05f;
    if (has({ "TRANS_ACKER", "WALDBODEN_TRANS", "KIES_WALD" })) {
      s.leaves = 0.5f;
      s.stones = std::max(s.stones, 0.3f);
    }
  }
  static const bool test = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
  if (test && s.stones > 0) Log("TEST stones %.2f on %s", s.stones, text);
  return known[texture] = s;
}
void Scene_Litter(int x, int z, std::vector<LitterGround>& out) {
  out.clear();
  const auto cell = g_cells.find(Key(x, z));
  if (cell == g_cells.end()) return;
  for (zCPolygon* p : cell->second) {
    if (fabsf(p->polyPlane.normal[1]) < 0.78f || p->flags.sectorPoly || !p->material) continue;
    const Strewn s = Lies(p->material);
    if (s.stones <= 0 && s.leaves <= 0) continue;
    const zCOLOR color = p->material->color;
    for (int i = 2; i < p->polyNumVert; i++) {
      LitterGround g{ {}, s.stones, s.leaves, { 1, 1, 1 }, { color.r / 255.0f, color.g / 255.0f, color.b / 255.0f } };
      int n = 0;
      float high = -1e9f;
      for (int k : { 0, i - 1, i }) {
        for (int c = 0; c < 3; c++) g.p[n][c] = p->vertex[k]->position[c];
        high = std::max(high, g.p[n][1]);
        if (p->feature && p->feature[k]) g.light[n] = p->feature[k]->lightStat.r / 255.0f;
        n++;
      }
      // the bottom of the sea
      if (high > Scene_Sea() - 150) out.push_back(g);
    }
  }
}

// what is rock, by the name of its picture
static bool IsRock(zCMaterial* m) {
  static std::unordered_map<zCTexture*, bool> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  zCTexture* texture = m ? m->texture : nullptr;
  if (!texture || texture->hasAlpha) return false;
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  auto has = [&](std::initializer_list<const char*> parts) {
    for (const char* p : parts)
      if (text && strstr(text, p)) return true;
    return false;
  };
  const bool rock = has({ "NATURE_STEIN", "SURFACE_MOUNTAIN", "SEQ_MOUNTAIN", "NATURESTONE", "NATURE_STONE", "FOREST_STONE", "FOREST_ROCK", "SURFACE_ROCK",
                          "DARKWOOD_STEIN", "FELS", "CAVEWALL", "NATURE_WALL", "FOREST_STEIN", "KM_VOLCANO_0", "DRAGON_VOLCANO", "KM_SURFACE_TRANS",
                          // Gothic I
                          "MOUNTAINCLOSE", "OMWAGREY", "OMWABROWN", "SMALLSONE" }) &&
                    !has({ "GROUND", "PATH", "TILE", "BRICK", "ODFL", "FARCLOSE" });
  return known[texture] = rock;
}
// The same for what people have built
static int WallOf(zCMaterial* m) {
  static std::unordered_map<zCTexture*, int> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  zCTexture* texture = m ? m->texture : nullptr;
  if (!texture || texture->hasAlpha) return SHAPE_NONE;
  const auto it = known.find(texture);
  if (it != known.end()) return it->second;
  const zSTRING name = texture->GetObjectName();
  const char* text = name.ToChar();
  auto has = [&](std::initializer_list<const char*> parts) {
    for (const char* p : parts)
      if (text && strstr(text, p)) return true;
    return false;
  };
  int kind = SHAPE_NONE;
  if (has({ "INSIDE", "WINDOW", "DOOR", "CARPET", "CUPBOARD", "SHIP", "GROUND", "PATH", "TRANS", "GLASS", "METAL", "IRON" })) kind = SHAPE_NONE;
  else if (has({ "STRENGTHENING", "FACHWERK" })) kind = SHAPE_BEAMS;
  else if (has({ "ROOF", "DACH" })) kind = SHAPE_ROOF;
  else if (has({ "STONEWALL", "MONASTERY_WALL", "CAMP_WALL", "CITY_WALL", "HARBOUR_WALL", "HAFEN_WALL", "CITY_STONE", "VINEYARD_WALL", "MAYA_WALL", "BASEMENT",
                 "MAUER", "BRICK", "CASTLE_WALL", "TOWER_WALL", "RUIN" }))
    kind = SHAPE_STONE;
  else if (has({ "WOODEN_WALL", "HOLZWAND", "FARM_WALL", "PLANKWALL", "RINGBRETTER", "BIGWOOD", "OLDWOOD" })) kind = SHAPE_PLANKS;
  // Gothic I: the castle and its walls, the old temples
  else if (has({ "ODWATOR", "ODWARING", "ODWAZIEGEL", "ODWASIFF", "NCODWAWAND", "ODWABROWNSTONE", "OTWASTONE", "ORKODWA" })) kind = SHAPE_STONE;
  return known[texture] = kind;
}
bool Scene_InWorld(const void* picture) { return g_worldPictures.count(picture) != 0; }
bool Scene_WaterNear(float x, float z) {
  const int cx = (int)floorf(x / kCell), cz = (int)floorf(z / kCell);
  for (int i = cx - 2; i <= cx + 2; i++)
    for (int k = cz - 2; k <= cz + 2; k++)
      if (g_waters.count(Key(i, k))) return true;
  return false;
}
// The harbour of Archolos lies more than a metre below its sea, which comes down to it in slopes. The surf needs the height that the sea has here
float Scene_SeaNear(const float at[3]) {
  static float last[2] = { 1e9f, 0 }, known = -1e6f;
  static unsigned world = 0;
  const unsigned now = Scene_World();
  const float sea = Scene_Sea();
  if (now == world && fabsf(at[0] - last[0]) < 100 && fabsf(at[2] - last[1]) < 100) return known;
  world = now;
  last[0] = at[0];
  last[1] = at[2];
  float nearest = 1e12f;
  known = sea;
  const int cx = (int)floorf(at[0] / kCell), cz = (int)floorf(at[2] / kCell);
  for (int i = cx - 2; i <= cx + 2; i++)
    for (int k = cz - 2; k <= cz + 2; k++) {
      const auto cell = g_waters.find(Key(i, k));
      if (cell != g_waters.end())
        for (zCPolygon* p : cell->second) {
          if (!Scene_IsSea(p)) continue;
          float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
          for (int n = 0; n < p->polyNumVert; n++)
            for (int a = 0; a < 3; a++) {
              const float v = p->vertex[n]->position[a];
              lo[a] = std::min(lo[a], v);
              hi[a] = std::max(hi[a], v);
            }
          if (hi[1] - lo[1] > 2) continue;
          const float dx = std::max({ lo[0] - at[0], at[0] - hi[0], 0.0f }), dz = std::max({ lo[2] - at[2], at[2] - hi[2], 0.0f }), away = dx * dx + dz * dz;
          if (away < nearest) {
            nearest = away;
            known = fabsf(lo[1] - sea) < 5 ? sea : lo[1];
          }
        }
    }
  return known;
}
float Scene_Lake(const float at[3], float sea, float* seaAway, float* lakeAway) {
  float lake = -1e6f, nearest = 3500, nearestSea = 1e6f;
  const int cx = (int)floorf(at[0] / kCell), cz = (int)floorf(at[2] / kCell);
  for (int i = cx - 2; i <= cx + 2; i++)
    for (int k = cz - 2; k <= cz + 2; k++) {
      const auto cell = g_waters.find(Key(i, k));
      if (cell != g_waters.end())
        for (zCPolygon* p : cell->second) {
          if (!p->vertex || fabsf(p->polyPlane.normal[1]) < 0.95f) continue;
          float away = 0;
          for (int c = 0; c < 2; c++) {
            float lo = 1e9f, hi = -1e9f;
            for (int n = 0; n < p->polyNumVert; n++) {
              const float v = p->vertex[n]->position[c * 2];
              lo = std::min(lo, v);
              hi = std::max(hi, v);
            }
            const float e = at[c * 2], d = std::max({ lo - e, e - hi, 0.0f });
            away += d * d;
          }
          away = sqrtf(away);
          const float y = p->vertex[0]->position[1];
          if (Scene_IsSea(p) || fabsf(y - sea) <= 100) nearestSea = std::min(nearestSea, away);
          else if (away < nearest) {
            nearest = away;
            lake = y;
          }
        }
    }
  *seaAway = nearestSea;
  *lakeAway = nearest;
  return lake;
}
// what people lay over the ground: bridges, piers, ramps
static bool IsBoards(zCMaterial* m) {
  static std::unordered_map<zCMaterial*, bool> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  const auto it = known.find(m);
  if (it != known.end()) return it->second;
  bool is = m->matGroup == zMAT_GROUP_WOOD || m->matGroup == zMAT_GROUP_METAL;
  if (m->texture) {
    const zSTRING name = m->texture->GetObjectName();
    for (const char* part : { "WOOD", "DIELEN", "PLANK", "HOLZ", "SHIP" }) is |= name.ToChar() && strstr(name.ToChar(), part) != nullptr;
  }
  return known[m] = is;
}
// Where the edge of the water can really come to. The plane of the sea goes on below the beach and below piers, so a hollow behind a dune and the boards
// of a ramp had surf as well. Water starts where the ground lies below it, and does not cross what is higher than its waves
static void Washed(const float corner[2], const float level[2], const float* water, float* far_, bool* deep) {
  static float ground[2][kWetSize * kWetSize], boards[2][kWetSize * kWetSize];
  const int all = kWetSize * kWetSize;
  std::fill(&ground[0][0], &ground[0][0] + 2 * all, -1e6f);
  std::fill(&boards[0][0], &boards[0][0] + 2 * all, -1e6f);
  const int cx = (int)floorf(corner[0] / kCell) - 1, cz = (int)floorf(corner[1] / kCell) - 1, more = (int)ceilf(kWetSize * kWetStep / kCell) + 2;
  for (int i = cx; i <= cx + more; i++)
    for (int k = cz; k <= cz + more; k++) {
      const auto cell = g_cells.find(Key(i, k));
      if (cell != g_cells.end())
        for (zCPolygon* p : cell->second) {
          const auto& plane = p->polyPlane;
          if (plane.normal[1] < 0.3f) continue;
          float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
          for (int v = 0; v < p->polyNumVert; v++)
            for (int a = 0; a < 3; a++) {
              const float f = p->vertex[v]->position[a];
              lo[a] = std::min(lo[a], f);
              hi[a] = std::max(hi[a], f);
            }
          if (lo[1] > std::max(level[0], level[1]) + 200) continue;
          const bool laid = IsBoards(p->material);
          // boards count a little beyond their edge: the map has steps of a metre
          const float wide = laid ? kWetStep * 0.75f : 0;
          const int x0 = std::max((int)floorf((lo[0] - wide - corner[0]) / kWetStep), 0),
                    x1 = std::min((int)floorf((hi[0] + wide - corner[0]) / kWetStep), kWetSize - 1);
          const int z0 = std::max((int)floorf((lo[2] - wide - corner[1]) / kWetStep), 0),
                    z1 = std::min((int)floorf((hi[2] + wide - corner[1]) / kWetStep), kWetSize - 1);
          for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) {
              const float px = corner[0] + (x + 0.5f) * kWetStep, pz = corner[1] + (z + 0.5f) * kWetStep;
              bool left = false, right = false;
              for (int v = 0; v < p->polyNumVert; v++) {
                const zVEC3 &a = p->vertex[v]->position, &b = p->vertex[(v + 1) % p->polyNumVert]->position;
                const float ex = b[0] - a[0], ez = b[2] - a[2], s = (ex * (pz - a[2]) - ez * (px - a[0])) / std::max(sqrtf(ex * ex + ez * ez), 0.01f);
                if (s < -wide) left = true;
                if (s > wide) right = true;
              }
              if (left && right) continue;
              const zVEC3& o = p->vertex[0]->position;
              const float y = std::clamp(o[1] - (plane.normal[0] * (px - o[0]) + plane.normal[2] * (pz - o[2])) / plane.normal[1], lo[1], hi[1]);
              for (int c = 0; c < 2; c++) {
                if (y > level[c] + 200) continue;
                float& to = laid ? boards[c][z * kWetSize + x] : ground[c][z * kWetSize + x];
                if (!laid || (y > level[c] - 12 && y < level[c] + 90)) to = std::max(to, y);
              }
            }
        }
    }
  for (int c = 0; c < 2; c++) {
    const float* const land = ground[c];
    float* const f = far_ + c * all;
    const float crest = level[c] + (c ? 8.0f : 26.0f);
    // no ground known: nothing is in the way
    for (int i = 0; i < all; i++) f[i] = fabsf(water[c * all + i] - level[c]) < 12 && land[i] < level[c] - 3 ? 0 : 1e6f;
    auto from = [&](int x, int z, int dx, int dz, float way) {
      const int i = x + dx, k = z + dz;
      if (i >= 0 && k >= 0 && i < kWetSize && k < kWetSize && land[k * kWetSize + i] < crest)
        f[z * kWetSize + x] = std::min(f[z * kWetSize + x], f[k * kWetSize + i] + way);
    };
    // around corners it takes more than one round
    for (int round = 0; round < 3; round++) {
      for (int z = 0; z < kWetSize; z++)
        for (int x = 0; x < kWetSize; x++) {
          from(x, z, -1, 0, 1);
          from(x, z, 0, -1, 1);
          from(x, z, -1, -1, 1.41f);
          from(x, z, 1, -1, 1.41f);
        }
      for (int z = kWetSize - 1; z >= 0; z--)
        for (int x = kWetSize - 1; x >= 0; x--) {
          from(x, z, 1, 0, 1);
          from(x, z, 0, 1, 1);
          from(x, z, 1, 1, 1.41f);
          from(x, z, -1, 1, 1.41f);
        }
    }
    for (int i = 0; i < all; i++) {
      if (boards[c][i] > land[i] + 20) f[i] = 1e6f;
      deep[c * all + i] = land[i] < level[c] - 22;
    }
  }
}
// The land has the height of the sea in many places far from it. Only the water itself says where a shore is
bool Scene_WetMap(const float at[3], float sea, float lake, unsigned char* out, float corner[2]) {
  static unsigned world = 0;
  static float last[4] = { 1e9f, 0, 0, 0 };
  const unsigned now = Scene_World();
  if (now == world && fabsf(at[0] - last[0]) < 1000 && fabsf(at[2] - last[1]) < 1000 && sea == last[2] && lake == last[3]) return false;
  world = now;
  last[0] = at[0];
  last[1] = at[2];
  last[2] = sea;
  last[3] = lake;
  for (int c = 0; c < 2; c++) corner[c] = (floorf(at[c * 2] / kWetStep) - kWetSize / 2) * kWetStep;
  // steps to the nearest water
  static float far_[2][kWetSize * kWetSize];
  std::fill(&far_[0][0], &far_[0][0] + 2 * kWetSize * kWetSize, 1e6f);
  // and how high it is there
  static float high[2][kWetSize * kWetSize];
  std::fill(&high[0][0], &high[0][0] + 2 * kWetSize * kWetSize, -1e6f);
  for (auto& cell : g_waters)
    for (zCPolygon* p : cell.second) {
      if (fabsf(p->polyPlane.normal[1]) < 0.95f) continue;
      const float y = p->vertex[0]->position[1];
      const bool is[2] = { Scene_IsSea(p) || fabsf(y - sea) < 100, fabsf(y - lake) < 15 };
      if (!is[0] && !is[1]) continue;
      float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
      for (int k = 0; k < p->polyNumVert; k++)
        for (int c = 0; c < 2; c++) {
          const float v = (p->vertex[k]->position[c * 2] - corner[c]) / kWetStep;
          lo[c] = std::min(lo[c], v);
          hi[c] = std::max(hi[c], v);
        }
      if (hi[0] < 0 || hi[1] < 0 || lo[0] > kWetSize || lo[1] > kWetSize) continue;
      const int x0 = std::max((int)floorf(lo[0]), 0), x1 = std::min((int)floorf(hi[0]), kWetSize - 1), z0 = std::max((int)floorf(lo[1]), 0),
                z1 = std::min((int)floorf(hi[1]), kWetSize - 1);
      for (int z = z0; z <= z1; z++)
        for (int x = x0; x <= x1; x++) {
          const float px = corner[0] + (x + 0.5f) * kWetStep, pz = corner[1] + (z + 0.5f) * kWetStep;
          bool left = false, right = false;
          for (int k = 0; k < p->polyNumVert; k++) {
            const zVEC3 &a = p->vertex[k]->position, &b = p->vertex[(k + 1) % p->polyNumVert]->position;
            const float s = (b[0] - a[0]) * (pz - a[2]) - (b[2] - a[2]) * (px - a[0]);
            (s < 0 ? left : right) = true;
          }
          if (left && right) continue;
          const zVEC3& o = p->vertex[0]->position;
          const float here = o[1] - (p->polyPlane.normal[0] * (px - o[0]) + p->polyPlane.normal[2] * (pz - o[2])) / p->polyPlane.normal[1];
          for (int c = 0; c < 2; c++)
            if (is[c]) {
              far_[c][z * kWetSize + x] = 0;
              high[c][z * kWetSize + x] = std::max(high[c][z * kWetSize + x], here);
            }
        }
    }
  static float washed[2][kWetSize * kWetSize];
  static bool deep[2][kWetSize * kWetSize];
  const float level[2] = { sea, lake };
  Washed(corner, level, high[0], washed[0], deep[0]);
  for (int c = 0; c < 2; c++) {
    float* f = far_[c];
    auto from = [&](int x, int z, int dx, int dz, float way) {
      const int i = x + dx, k = z + dz;
      if (i >= 0 && k >= 0 && i < kWetSize && k < kWetSize) f[z * kWetSize + x] = std::min(f[z * kWetSize + x], f[k * kWetSize + i] + way);
    };
    for (int z = 0; z < kWetSize; z++)
      for (int x = 0; x < kWetSize; x++) {
        from(x, z, -1, 0, 1);
        from(x, z, 0, -1, 1);
        from(x, z, -1, -1, 1.41f);
        from(x, z, 1, -1, 1.41f);
      }
    for (int z = kWetSize - 1; z >= 0; z--)
      for (int x = kWetSize - 1; x >= 0; x--) {
        from(x, z, 1, 0, 1);
        from(x, z, 0, 1, 1);
        from(x, z, 1, 1, 1.41f);
        from(x, z, -1, 1, 1.41f);
      }
    // the sea runs up a few metres of sand, a lake only wets its rim
    const float near_ = c ? 1.5f : 4.0f, gone = c ? 3.0f : 7.0f;
    for (int i = 0; i < kWetSize * kWetSize; i++) {
      out[i * 4 + c] = (unsigned char)(255 * std::clamp((gone - f[i]) / (gone - near_), 0.0f, 1.0f));
      // what lies as high as the water over a deep place swims or stands in it, like leaves of lilies: it gets wet, but no wave runs over it. That is the lower half
      out[i * 4 + 2 + c] = (unsigned char)((deep[c][i] ? 127 : 255) * std::clamp((gone - washed[c][i]) / (gone - near_), 0.0f, 1.0f));
    }
  }
  return true;
}
bool Scene_IsFall(void* polygon) {
  auto* p = (zCPolygon*)polygon;
  if (!p->material || !p->material->texture || fabsf(p->polyPlane.normal[1]) > 0.93f) return false;
  static std::unordered_map<zCTexture*, bool> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  const auto it = known.find(p->material->texture);
  if (it != known.end()) return it->second;
  const zSTRING name = p->material->texture->GetObjectName();
  const char* text = name.ToChar();
  // OWODWFALL_STONE: faint spray that flies off a stone or a mill wheel. As solid water it would be splinters that stick out
  return known[p->material->texture] = text && strstr(text, "WFALL") && !strstr(text, "SURFACE") && !strstr(text, "WFALL_STONE");
}
// The splashes of the game at the foot of a waterfall: steep pieces with a torn texture. Ours has foam and spray of its own
bool Scene_IsSplash(void* polygon) {
  const zCPolygon* p = (const zCPolygon*)polygon;
  if (!p->material || !p->material->texture || p->material->matGroup != zMAT_GROUP_WATER || fabsf(p->polyPlane.normal[1]) > 0.93f) return false;
  static std::unordered_map<zCTexture*, bool> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  const auto found = known.find(p->material->texture);
  if (found != known.end()) return found->second;
  const zSTRING name = p->material->texture->GetObjectName();
  return known[p->material->texture] = name.ToChar() && strstr(name.ToChar(), "WFALL_HITSURFACE");
}
const WaterPolygon& Scene_Water(void* polygon) {
  static std::vector<WaterPolygon> table(4096, WaterPolygon{});
  static size_t used = 0;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    used = 0;
    table.assign(4096, WaterPolygon{});
  }
  auto place = [&](const void* p) {
    size_t i = ((size_t)p >> 3) * 2654435761u >> 8 & (table.size() - 1);
    while (table[i].polygon && table[i].polygon != p) i = (i + 1) & (table.size() - 1);
    return i;
  };
  size_t at = place(polygon);
  if (table[at].polygon) return table[at];
  if (++used * 2 > table.size()) {
    std::vector<WaterPolygon> old(table.size() * 2, WaterPolygon{});
    old.swap(table);
    for (const WaterPolygon& w : old)
      if (w.polygon) table[place(w.polygon)] = w;
    at = place(polygon);
  }
  const auto* p = (const zCPolygon*)polygon;
  WaterPolygon w{ polygon };
  w.kind = !p->material || p->material->matGroup != zMAT_GROUP_WATER ? 0 : Scene_IsSea(p) ? 2 : 1;
  w.falls = Scene_IsFall(polygon) || Scene_IsSplash(polygon);
  w.flat = p->vertex && p->polyNumVert > 0 && fabsf(p->polyPlane.normal[1]) >= 0.95f;
  if (w.flat) {
    for (int c = 0; c < 2; c++) {
      w.lo[c] = 1e9f;
      w.hi[c] = -1e9f;
    }
    for (int k = 0; k < p->polyNumVert; k++)
      for (int c = 0; c < 2; c++) {
        const float v = p->vertex[k]->position[c * 2];
        w.lo[c] = std::min(w.lo[c], v);
        w.hi[c] = std::max(w.hi[c], v);
      }
    w.y = p->vertex[0]->position[1];
  }
  return table[at] = w;
}
int Scene_Shape(void* polygon) {
  auto* p = (zCPolygon*)polygon;
  return p->lightmap || !p->feature ? SHAPE_NONE : IsRock(p->material) ? SHAPE_ROCK : WallOf(p->material);
}

bool Scene_CopyRock(int x, int z, RockSource& out) {
  Watch watch("copy rock");
  out.polygons.clear();
  out.points.clear();
  const auto cell = g_cells.find(Key(x, z));
  if (cell == g_cells.end()) return false;
  bool any = false;
  for (zCPolygon* p : cell->second)
    if (Scene_Shape(p) || Scene_IsFall(p)) {
      any = true;
      break;
    }
  // in Gothic I water that falls belongs to the water, and that is not in the squares
  const auto wet = g_waters.find(Key(x, z));
  if (!any && wet != g_waters.end())
    for (zCPolygon* p : wet->second)
      if (Scene_IsFall(p)) {
        any = true;
        break;
      }
  if (!any) return false;
  bool mine = true;
  auto copy = [&](zCPolygon* p, bool water) {
    if (p->polyNumVert < 3) return;
    const int kind = Scene_Shape(p);
    const bool holes = HasHoles(p->material);
    if (!water && holes && p->material->texture) {
      const zSTRING name = p->material->texture->GetObjectName();
      water = name.ToChar() && strstr(name.ToChar(), "WFALL");
    }
    if (holes && !water) return;
    RockSource::Polygon q{ p->material->texture,
                           (int)out.points.size(),
                           p->polyNumVert,
                           { p->polyPlane.normal[0], p->polyPlane.normal[1], p->polyPlane.normal[2] },
                           kind ? p->GetArea() : 0,
                           kind,
                           water,
                           Scene_IsFall(p),
                           false };
    for (int i = 0; i < p->polyNumVert; i++) {
      RockPoint r{};
      for (int c = 0; c < 3; c++) r.at[c] = p->vertex[i]->position[c];
      if (p->feature) {
        r.u = p->feature[i]->texu;
        r.v = p->feature[i]->texv;
        r.light = p->feature[i]->lightStat.r / 255.0f;
      }
      out.points.push_back(r);
    }
    q.mine = mine;
    out.polygons.push_back(q);
  };
  for (zCPolygon* p : cell->second) copy(p, false);
  out.own = (int)out.polygons.size();
  mine = false;
  for (int i = x - 1; i <= x + 1; i++)
    for (int j = z - 1; j <= z + 1; j++) {
      const auto c = g_cells.find(Key(i, j)), w = g_waters.find(Key(i, j));
      if (c != g_cells.end() && (i != x || j != z))
        for (zCPolygon* p : c->second) copy(p, false);
      // water is not in the squares, because it throws no shadow
      if (w != g_waters.end())
        for (zCPolygon* p : w->second) {
          mine = i == x && j == z && Scene_IsFall(p);
          copy(p, true);
        }
      mine = false;
    }
  return true;
}

// ---- from here to the end of Scene_Rock nothing of the game may be used: it runs in another thread
namespace {
struct Vec {
  float x, y, z;
};
Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec operator*(Vec a, float s) { return { a.x * s, a.y * s, a.z * s }; }
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(Vec a) { return sqrtf(Dot(a, a)); }
Vec At(const RockPoint& p) { return { p.at[0], p.at[1], p.at[2] }; }
// a point is known by its place, to the mm
unsigned long long Spot(Vec v) {
  unsigned long long h = 14695981039346656037ull;
  for (float c : { v.x, v.y, v.z }) h = (h ^ (unsigned long long)(long long)floorf(c * 10 + 0.5f)) * 1099511628211ull;
  return h ^ h >> 29;
}
unsigned long long Between(unsigned long long a, unsigned long long b) { return a < b ? a * 31 + b : b * 31 + a; }
unsigned long long Box(Vec v, float size) {
  return (unsigned long long)((int)floorf(v.x / size) & 0xFFFFF) << 40 | (unsigned long long)((int)floorf(v.y / size) & 0xFFFFF) << 20 |
         (unsigned long long)((int)floorf(v.z / size) & 0xFFFFF);
}
}
// rock joins rock, and walls join walls
static void Shapes(const RockSource& from, std::vector<RockTriangle>& out, bool walls, std::vector<RockFoot>& feet) {
  auto ours = [&](const RockSource::Polygon& p) { return p.kind && (p.kind != SHAPE_ROCK) == walls; };
  bool any = false;
  for (int i = 0; i < from.own && !any; i++) any = ours(from.polygons[i]);
  if (!any) return;
  struct Edge {
    int rock = 0, ground = 0, other = 0;
  };
  std::unordered_map<unsigned long long, Vec> turned;
  std::unordered_map<unsigned long long, Edge> known;
  // the corners of rock, in boxes of two meters
  std::unordered_map<unsigned long long, std::vector<Vec>> boxes;
  for (const auto& p : from.polygons)
    if (ours(p))
      for (int i = 0; i < p.count; i++) {
        const Vec at = At(from.points[p.first + i]);
        const auto v = turned.emplace(Spot(at), Vec{});
        if (v.second) boxes[Box(at, 200)].push_back(at);
        v.first->second = v.first->second + Vec{ p.n[0], p.n[1], p.n[2] } * p.area;
      }
  // The triangles of the game do not always meet in corners: one long edge has two short ones beside it. The corner between them is put into
  // the long edge as well, or the rock would come apart there
  struct Spike {
    Vec at;
    float along;
  };
  std::vector<Spike> spikes;
  auto between = [&](Vec a, Vec b) {
    spikes.clear();
    const Vec way = b - a;
    const float l = Length(way);
    if (l < 8 || l > 12000) return;
    unsigned long long before[8] = {};
    for (float s = 0; s <= l; s += 60)
      for (int k = 0; k < 8; k++) {
        const unsigned long long key = Box(a + way * (s / l) + Vec{ k & 1 ? 1.0f : -1.0f, k & 2 ? 1.0f : -1.0f, k & 4 ? 1.0f : -1.0f }, 200);
        bool same = false;
        for (int m = 0; m < (s > 0 ? 8 : k); m++) same |= before[m] == key;
        before[k] = key;
        if (same) continue;
        const auto found = boxes.find(key);
        if (found == boxes.end()) continue;
        for (const Vec& v : found->second) {
          const Vec d = v - a;
          const float t = Dot(d, way) / l;
          if (t < 2 || t > l - 2 || Length(d - way * (t / l)) > 0.6f) continue;
          bool there = false;
          for (const Spike& q : spikes) there |= fabsf(q.along * l - t) < 0.5f;
          if (!there) spikes.push_back({ v, t / l });
        }
      }
    std::sort(spikes.begin(), spikes.end(), [](const Spike& a, const Spike& b) { return a.along < b.along; });
  };
  auto each = [&](const RockSource::Polygon& p, auto&& doit) {
    for (int i = 0; i < p.count; i++) {
      const Vec a = At(from.points[p.first + i]), b = At(from.points[p.first + (i + 1) % p.count]);
      between(a, b);
      Vec last = a;
      for (const Spike& k : spikes) {
        doit(last, k.at);
        last = k.at;
      }
      doit(last, b);
    }
  };
  for (const auto& p : from.polygons)
    if (ours(p)) each(p, [&](Vec a, Vec b) { known[Between(Spot(a), Spot(b))].rock++; });
  for (const auto& p : from.polygons)
    if (!ours(p) && !p.water) {
      bool near_ = false;
      for (int i = 0; i < p.count && !near_; i++) near_ = turned.count(Spot(At(from.points[p.first + i]))) > 0;
      if (near_)
        each(p, [&](Vec a, Vec b) {
          const auto e = known.find(Between(Spot(a), Spot(b)));
          if (e == known.end()) return;
          e->second.other++;
          if (fabsf(p.n[1]) > 0.5f) e->second.ground++;
        });
    }
  std::vector<RockPoint> points;
  std::vector<int> edges;
  for (int n = 0; n < from.own; n++) {
    const auto& p = from.polygons[n];
    if (!ours(p)) continue;
    points.clear();
    float middle = 0;
    for (int i = 0; i < p.count; i++) middle += from.points[p.first + i].at[1] / p.count;
    auto add = [&](Vec at, int i, float t) {
      const RockPoint &f = from.points[p.first + i], &g = from.points[p.first + (i + 1) % p.count];
      const Vec v = turned[Spot(at)];
      const float l = Length(v);
      RockPoint r{ { at.x, at.y, at.z }, f.u + (g.u - f.u) * t, f.v + (g.v - f.v) * t, { p.n[0], p.n[1], p.n[2] }, f.light + (g.light - f.light) * t, 0 };
      if (l > 1) {
        r.turned[0] = v.x / l;
        r.turned[1] = v.y / l;
        r.turned[2] = v.z / l;
      }
      points.push_back(r);
    };
    for (int i = 0; i < p.count; i++) {
      const Vec a = At(from.points[p.first + i]);
      add(a, i, 0);
      between(a, At(from.points[p.first + (i + 1) % p.count]));
      for (const Spike& k : spikes) add(k.at, i, k.along);
    }
    const int count = (int)points.size();
    edges.assign(count, 0);
    for (int i = 0; i < count; i++) {
      const int j = (i + 1) % count;
      const Edge& e = known[Between(Spot(At(points[i])), Spot(At(points[j])))];
      // the foot of a wall: there is ground, and the wall goes up from it
      const bool low = (points[i].at[1] + points[j].at[1]) / 2 < middle - 10,
                 level = fabsf(points[i].at[1] - points[j].at[1]) < 0.7f * Length(At(points[i]) - At(points[j]));
      // 3: it goes on as something else that is steep as well
      edges[i] = low && e.ground                        ? 2
                 : low && level && !walls && e.other    ? 3
                 : low && level && !walls && e.rock < 2 ? 2
                 : e.rock > 1 || (walls && !e.other)    ? 0
                                                        : 1;
    }
    // steep rock and even ground meet here: the place for rubble, ferns and grass
    if (!walls && fabsf(p.n[1]) < 0.75f)
      for (int i = 0; i < count; i++) {
        const Vec a = At(points[i]), b = At(points[(i + 1) % count]);
        const Edge& e = known[Between(Spot(a), Spot(b))];
        const float l = Length(b - a);
        if (!e.ground || l < 1) continue;
        const bool top = (a.y + b.y) / 2 > middle;
        const float h = std::max(sqrtf(p.n[0] * p.n[0] + p.n[2] * p.n[2]), 0.01f);
        for (float s = 12; s < l; s += 25) {
          const Vec at = a + (b - a) * (s / l);
          feet.push_back(
              { { at.x, at.y, at.z }, { p.n[0] / h, p.n[2] / h }, points[i].light + (points[(i + 1) % count].light - points[i].light) * (s / l), top });
        }
      }
    for (int i = 0; i < count; i++) {
      const int a = edges[i], b = edges[(i + count - 1) % count];
      points[i].rim = a == 1 || b == 1 ? 1 : a == 3 || b == 3 ? 3 : a == 2 || b == 2 ? 2 : 0;
    }
    RockTriangle t{};
    t.picture = p.picture;
    t.kind = p.kind;
    if (count == 3) {
      for (int i = 0; i < 3; i++) {
        t.p[i] = points[i];
        t.edge[i] = edges[i];
      }
      out.push_back(t);
      continue;
    }
    // from the middle, so that no triangle is only a line
    RockPoint m{};
    float l = 0;
    for (const RockPoint& r : points) {
      for (int c = 0; c < 3; c++) {
        m.at[c] += r.at[c] / count;
        m.turned[c] += r.turned[c];
      }
      m.u += r.u / count;
      m.v += r.v / count;
      m.light += r.light / count;
    }
    for (float c : m.turned) l += c * c;
    l = std::max(sqrtf(l), 0.001f);
    for (float& c : m.turned) c /= l;
    for (int i = 0; i < count; i++) {
      t.p[0] = points[i];
      t.p[1] = points[(i + 1) % count];
      t.p[2] = m;
      t.edge[0] = edges[i];
      t.edge[1] = t.edge[2] = 0;
      out.push_back(t);
    }
  }
}
// Water that falls in this square, in small triangles, so that it can bulge. Nine numbers for each corner: place, how far below the edge, how far
// above the foot, the place across the water, how far from its side, the direction out of it.
// mist: foam on the pool (last number 1) and spray over it (0)
static float ToLine(Vec p, Vec a, Vec b) {
  const Vec d = b - a;
  return Length(p - (a + d * std::clamp(Dot(p - a, d) / std::max(Dot(d, d), 0.01f), 0.0f, 1.0f)));
}
static void Falls(const RockSource& from, std::vector<float>& out, std::vector<float>& mist) {
  std::vector<const RockSource::Polygon*> all;
  auto corner = [&](const RockSource::Polygon& p, int i) { return At(from.points[p.first + i % p.count]); };
  // many have a second one for the other side
  auto same = [&](const RockSource::Polygon& p, const RockSource::Polygon& q) {
    if (p.count != q.count) return false;
    for (int i = 0; i < p.count; i++) {
      bool found = false;
      for (int k = 0; k < q.count && !found; k++) found = Length(corner(p, i) - corner(q, k)) < 2;
      if (!found) return false;
    }
    return true;
  };
  for (const auto& p : from.polygons)
    if (p.fall) {
      bool known = false;
      for (auto* q : all)
        if (same(p, *q)) {
          known = true;
          break;
        }
      if (!known) all.push_back(&p);
    }
  // pieces that touch are one waterfall, with one edge, one foot and one direction, or there would be seams between them
  std::vector<int> group(all.size());
  for (size_t i = 0; i < all.size(); i++) group[i] = (int)i;
  for (size_t i = 0; i < all.size(); i++)
    for (size_t k = 0; k < i; k++) {
      if (group[i] == group[k]) continue;
      bool touch = false;
      for (int a = 0; a < all[i]->count && !touch; a++)
        for (int b = 0; b < all[k]->count && !touch; b++)
          touch = Length(corner(*all[i], a) - corner(*all[k], b)) < 12 || ToLine(corner(*all[i], a), corner(*all[k], b), corner(*all[k], b + 1)) < 8;
      if (touch) {
        const int from_ = group[i], to = group[k];
        for (int& g : group)
          if (g == from_) g = to;
      }
    }
  // its sides: steep edges that no other polygon of it has
  struct Side {
    Vec a, b;
  };
  std::vector<Side> sides;
  for (auto* p : all)
    for (int i = 0; i < p->count; i++) {
      const Vec a = corner(*p, i), b = corner(*p, i + 1), m = (a + b) * 0.5f;
      if (fabsf(a.y - b.y) < Length(a - b) * 0.35f) continue;
      bool shared = false;
      for (auto* q : all)
        if (q != p)
          for (int k = 0; k < q->count && !shared; k++) shared = ToLine(m, corner(*q, k), corner(*q, k + 1)) < 8;
      if (!shared) sides.push_back({ a, b });
    }
  for (size_t number_ = 0; number_ < all.size(); number_++)
    if (all[number_]->mine) {
      const auto* p = all[number_];
      const Vec m = corner(*p, 0);
      float high = -1e9f, low = 1e9f, wx = 0, wz = 0, longest = 0;
      std::vector<const RockSource::Polygon*> pieces;
      for (size_t k = 0; k < all.size(); k++)
        if (group[k] == group[number_]) {
          const auto* q = all[k];
          pieces.push_back(q);
          const float s = q->n[1] < 0 ? -1.0f : 1.0f;
          wx += q->n[0] * s;
          wz += q->n[2] * s;
          for (int i = 0; i < q->count; i++) {
            const Vec v = corner(*q, i);
            high = std::max(high, v.y);
            low = std::min(low, v.y);
            longest = std::max({ longest, Length(v - corner(*q, i + 1)), Length(v - corner(*q, 0)) });
          }
        }
      const float angle = atan2f(wz, wx), ax = cosf(angle), az = sinf(angle);
      // the water it falls into may be higher than its lowest corner
      float pool = low;
      bool lands = false;
      for (const auto& q : from.polygons)
        if (q.water && !q.fall && fabsf(q.n[1]) > 0.95f) {
          float a[2] = { 1e9f, 1e9f }, b[2] = { -1e9f, -1e9f }, y = 0;
          for (int i = 0; i < q.count; i++) {
            const Vec v = corner(q, i);
            a[0] = std::min(a[0], v.x);
            a[1] = std::min(a[1], v.z);
            b[0] = std::max(b[0], v.x);
            b[1] = std::max(b[1], v.z);
            y = v.y;
          }
          if (m.x < a[0] - 500 || m.x > b[0] + 500 || m.z < a[1] - 500 || m.z > b[1] + 500 || y < low - 60 || y > low + (high - low) * 0.6f) continue;
          pool = std::max(pool, y);
          lands = true;
        }
      // out of the water, away from the rock: the side that looks up
      const float turn = p->n[1] < 0 ? -1.0f : 1.0f, flat = std::max(sqrtf(p->n[0] * p->n[0] + p->n[2] * p->n[2]), 0.001f), nx = p->n[0] / flat * turn,
                  nz = p->n[2] / flat * turn;
      const float size = std::clamp((high - pool) / 500, 0.25f, 1.6f);
      // a thin stream, as from a gutter: it bulges less, and its ragged sides may not eat it up
      float from_ = 1e9f, to_ = -1e9f;
      for (auto* q : pieces)
        for (int i = 0; i < q->count; i++) {
          const Vec v = corner(*q, i);
          const float across = v.x * az - v.z * ax;
          from_ = std::min(from_, across);
          to_ = std::max(to_, across);
        }
      const float slim = std::clamp((to_ - from_) / 300, 0.12f, 1.0f);
      auto put = [&](Vec v) {
        float side = 400;
        for (auto& s : sides) side = std::min(side, ToLine(v, s.a, s.b));
        float ox = 0, oz = 0;
        for (auto* q : pieces) {
          float d = 1e9f;
          for (int i = 0; i < q->count; i++) d = std::min(d, ToLine(v, corner(*q, i), corner(*q, i + 1)));
          const float s = (q->n[1] < 0 ? -1.0f : 1.0f) / (1 + d * d * 0.0004f);
          ox += q->n[0] * s;
          oz += q->n[2] * s;
        }
        const float l = std::max(sqrtf(ox * ox + oz * oz), 0.001f);
        for (float c : { v.x, v.y, v.z, high - v.y, v.y - pool, v.x * az - v.z * ax, side / std::max(slim, 0.35f), ox / l * slim, oz / l * slim })
          out.push_back(c);
      };
      for (int i = 2; i < p->count; i++) {
        const Vec a = corner(*p, 0), b = corner(*p, i - 1), c = corner(*p, i);
        const int n = std::clamp((int)(longest / 60) + 1, 1, 20);
        auto at = [&](int s, int t) { return a + (b - a) * ((float)s / n) + (c - a) * ((float)t / n); };
        auto piece = [&](Vec q, Vec r, Vec s) {
          put(q);
          put(r);
          put(s);
        };
        for (int s = 0; s < n; s++)
          for (int t = 0; t < n - s; t++) {
            piece(at(s, t), at(s + 1, t), at(s, t + 1));
            if (s + t < n - 1) piece(at(s + 1, t), at(s + 1, t + 1), at(s, t + 1));
          }
        if (!lands) continue;
        // the line where it meets the pool
        const float y = pool + 3;
        Vec ends[3];
        int found = 0;
        for (auto& e : { Side{ a, b }, Side{ b, c }, Side{ c, a } })
          if ((e.a.y < y) != (e.b.y < y) && found < 3) ends[found++] = e.a + (e.b - e.a) * ((y - e.a.y) / (e.b.y - e.a.y));
        if (found != 2) continue;
        const float wide = Length(ends[1] - ends[0]), reach = 320 * size;
        const Vec away{ nx * reach, 0, nz * reach };
        const int parts = std::clamp((int)(wide / 60) + 1, 1, 40);
        for (int k = 0; k < parts; k++) {
          const Vec q = ends[0] + (ends[1] - ends[0]) * ((float)k / parts), r = ends[0] + (ends[1] - ends[0]) * ((float)(k + 1) / parts), mid = (q + r) * 0.5f;
          auto foam = [&](Vec v, float far_) {
            for (float c : { v.x, v.y, v.z, far_, 0.0f, size, 1.0f, nx, nz }) mist.push_back(c);
          };
          // a thin stream lands in one spot: foam all around it, and not a ribbon
          if (slim < 0.5f) {
            const float round_ = 45 + (to_ - from_) * 0.7f;
            for (int j = 0; j < 12; j++) {
              foam(mid, 0);
              for (int e : { j, j + 1 }) foam(mid + Vec{ cosf(e * 0.5235988f) * round_, 0, sinf(e * 0.5235988f) * round_ }, 1);
            }
          } else {
            foam(q, 0);
            foam(r, 0);
            foam(q + away, 1);
            foam(r, 0);
            foam(r + away, 1);
            foam(q + away, 1);
          }
          if (wide < 8) continue;
          const float seed = mid.x * 0.0137f + mid.z * 0.0191f + k * 0.37f, number = seed - floorf(seed);
          for (int j : { 0, 1, 2, 1, 3, 2 })
            for (float c : { mid.x + nx * 15, mid.y, mid.z + nz * 15, j & 1 ? 1.0f : -1.0f, j & 2 ? 1.0f : -1.0f, size, 0.0f, number, 0.0f }) mist.push_back(c);
        }
      }
    }
}
void Scene_Rock(const RockSource& from, std::vector<RockTriangle>& out, std::vector<float>& obstacles, std::vector<float>& water, std::vector<RockFoot>& feet,
                std::vector<float>& falls, std::vector<float>& mist) {
  out.clear();
  obstacles.clear();
  water.clear();
  feet.clear();
  falls.clear();
  mist.clear();
  Shapes(from, out, false, feet);
  Shapes(from, out, true, feet);
  Falls(from, falls, mist);
  // what must stay free
  for (const auto& p : from.polygons) {
    // ground may lie in front of a wall
    if (p.kind == SHAPE_ROCK || (!p.water && fabsf(p.n[1]) > 0.7f)) continue;
    for (int i = 2; i < p.count; i++) {
      const Vec a = At(from.points[p.first]), b = At(from.points[p.first + i - 1]), c = At(from.points[p.first + i]);
      // water that falls: nothing grows near it, on no side
      const bool falls = p.water && fabsf(p.n[1]) < 0.7f;
      const int n = std::clamp((int)(std::max({ Length(b - a), Length(c - a), Length(c - b) }) / 170) + 1, 1, falls ? 40 : 14);
      for (int s = 0; s <= n; s++)
        for (int t = 0; t <= n - s; t++) {
          const Vec at = a + (b - a) * ((float)s / n) + (c - a) * ((float)t / n);
          auto& list = falls ? water : obstacles;
          list.push_back(at.x);
          list.push_back(at.y);
          list.push_back(at.z);
        }
    }
  }
}
// ---- the end of the part for the other thread

int Scene_Items(const float eye[3], float out[16][4]) {
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_items) return 0;
  struct Item {
    float way, x, y, z;
  };
  static std::vector<Item> all;
  static int found = 0;
  static float last[16][4] = {};
  static ULONGLONG looked = 0;
  const ULONGLONG time = GetTickCount64();
  // there are thousands of them, and they hardly ever move
  if (time - looked > 250) {
    looked = time;
    all.clear();
    int guard = 0;
    for (auto* l = ogame->GetGameWorld()->voblist_items->GetNextInList(); l && guard < 20000; l = l->GetNextInList(), guard++) {
      oCItem* i = l->GetData();
      if (!i || !i->homeWorld) continue;
      const float x = i->trafoObjToWorld[0][3], z = i->trafoObjToWorld[2][3], dx = x - eye[0], dz = z - eye[2], way = dx * dx + dz * dz;
      if (way < 1800.0f * 1800.0f) all.push_back({ way, x, i->trafoObjToWorld[1][3], z });
    }
    std::sort(all.begin(), all.end(), [](const Item& a, const Item& b) { return a.way < b.way; });
    found = std::min((int)all.size(), 16);
    memset(last, 0, sizeof(last));
    for (int i = 0; i < found; i++) {
      last[i][0] = all[i].x;
      last[i][1] = all[i].y;
      last[i][2] = all[i].z;
      last[i][3] = 62;
    }
  }
  memcpy(out, last, sizeof(last));
  return found;
}

// everybody near the eye: 8 middles as seen from the eye, 8 halves of the size, 8 ways since the last call. For the smoothing over time
void Scene_Movers(const float eye[3], float out[24][4]) {
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return;
  struct Near {
    float way;
    oCNpc* npc;
  };
  static std::vector<Near> all;
  static std::unordered_map<const void*, zVEC3> were, are;
  all.clear();
  are.clear();
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
    oCNpc* n = l->GetData();
    if (!n || !n->homeWorld) continue;
    const zVEC3 p = n->GetPositionWorld();
    const float way = (p[0] - eye[0]) * (p[0] - eye[0]) + (p[1] - eye[1]) * (p[1] - eye[1]) + (p[2] - eye[2]) * (p[2] - eye[2]);
    if (way < 3000.0f * 3000.0f) all.push_back({ way, n });
  }
  std::sort(all.begin(), all.end(), [](const Near& a, const Near& b) { return a.way < b.way; });
  for (size_t i = 0; i < all.size(); i++) {
    oCNpc* n = all[i].npc;
    const zVEC3 p = n->GetPositionWorld();
    are[n] = p;
    if (i >= 8) continue;
    const zTBBox3D& b = n->bbox3D;
    for (int k = 0; k < 3; k++) {
      // weapons and tails reach out of the box. The ground below the feet does not move
      const float low = b.mins[k] + (k == 1 ? 4.0f : -45.0f), high = b.maxs[k] + (k == 1 ? 60.0f : 45.0f);
      out[i][k] = (low + high) / 2 - eye[k];
      out[8 + i][k] = (high - low) / 2;
    }
    const auto it = were.find(n);
    if (it != were.end())
      for (int k = 0; k < 3; k++) {
        const float d = p[k] - it->second[k];
        out[16 + i][k] = fabsf(d) < 100 ? d : 0;
      }
  }
  were.swap(are);
}

static float g_slim[8] = {};
void Scene_Slim(float feet[][4]) {
  for (int i = 0; i < 8; i++) feet[i][3] = std::min(feet[i][3], g_slim[i]);
}
int Scene_Feet(const float eye[3], float out[8][4], float speed[8]) {
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return 0;
  struct Foot {
    float way, x, y, z, wide;
    const void* who;
    float slim;
  };
  static std::vector<Foot> all;
  all.clear();
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
    oCNpc* n = l->GetData();
    if (!n || !n->homeWorld) continue;
    const zTBBox3D& b = n->bbox3D;
    const float x = (b.mins[0] + b.maxs[0]) / 2, z = (b.mins[2] + b.maxs[2]) / 2, dx = x - eye[0], dz = z - eye[2], way = dx * dx + dz * dz;
    // Who leaps or bites reaches below the ground with a leg. The ground itself says where it is
    float low = b.mins[1];
    if (n->groundPoly) {
      const zTPlane& plane = n->groundPoly->polyPlane;
      const zVEC3& on = n->groundPoly->vertex[0]->position;
      if (fabsf(plane.normal[1]) > 0.5f) {
        const float y = on[1] - (plane.normal[0] * (x - on[0]) + plane.normal[2] * (z - on[2])) / plane.normal[1];
        if (y > low && y < low + 90) low = y;
      }
    }
    if (way < 2200.0f * 2200.0f)
      all.push_back({ way, x, low, z, std::clamp(std::max(b.maxs[0] - b.mins[0], b.maxs[2] - b.mins[2]) * 0.55f, 40.0f, 170.0f), n,
                      n->GetAttribute(0) > 0 ? 1000.0f : std::clamp(std::min(b.maxs[0] - b.mins[0], b.maxs[2] - b.mins[2]) * 0.38f, 20.0f, 60.0f) });
  }
  std::sort(all.begin(), all.end(), [](const Foot& a, const Foot& b) { return a.way < b.way; });
  const int count = std::min((int)all.size(), 8);
  for (int i = 0; i < count; i++) {
    out[i][0] = all[i].x;
    out[i][1] = all[i].y;
    out[i][2] = all[i].z;
    out[i][3] = all[i].wide;
  }
  for (int i = 0; i < 8; i++) g_slim[i] = i < count ? all[i].slim : 1000;
  // where they were a moment ago
  struct Trace {
    float x = 0, z = 0, speed = 0;
    ULONGLONG time = 0;
  };
  static std::unordered_map<const void*, Trace> traces;
  const ULONGLONG time = GetTickCount64();
  if (traces.size() > 200) traces.clear();
  for (int i = 0; i < count; i++) {
    Trace& t = traces[all[i].who];
    const float passed = (time - t.time) / 1000.0f;
    if (passed > 0.03f) {
      const float way = sqrtf((all[i].x - t.x) * (all[i].x - t.x) + (all[i].z - t.z) * (all[i].z - t.z)),
                  now = passed < 0.5f ? std::min(way / passed / 420, 1.0f) : 0;
      t.speed += (now - t.speed) * std::min(passed * 5, 1.0f);
      t.x = all[i].x;
      t.z = all[i].z;
      t.time = time;
    }
    speed[i] = t.speed;
  }
  return count;
}

static std::unordered_map<unsigned, std::vector<Trunk>> g_trunks;
static unsigned g_trunkWorld = 0;
const std::vector<Trunk>& Scene_Trunks(int x, int z) {
  static const std::vector<Trunk> none;
  const auto it = g_trunkWorld == Scene_Known() ? g_trunks.find(Key(x, z)) : g_trunks.end();
  return it == g_trunks.end() ? none : it->second;
}
bool Scene_CopyClutter(int x, int z, ClutterSource& out) {
  if (g_trunkWorld != Scene_Known()) {
    g_trunkWorld = Scene_Known();
    g_trunks.clear();
  }
  out = {};
  out.sea = Scene_Sea();
  const auto cell = g_cells.find(Key(x, z));
  auto add = [&](zCPolygon* p, int kind) {
    const zCOLOR color = p->material->color;
    SoilTriangle g{ {},
                    { p->polyPlane.normal[0], p->polyPlane.normal[1], p->polyPlane.normal[2] },
                    { 1, 1, 1 },
                    { color.r / 255.0f, color.g / 255.0f, color.b / 255.0f },
                    kind };
    for (int i = 2; i < p->polyNumVert; i++) {
      int n = 0;
      for (int k : { 0, i - 1, i }) {
        for (int c = 0; c < 3; c++) g.p[n][c] = p->vertex[k]->position[c];
        if (p->feature && p->feature[k]) g.light[n] = p->feature[k]->lightStat.r / 255.0f;
        n++;
      }
      out.all.push_back(g);
    }
  };
  if (cell != g_cells.end())
    for (zCPolygon* p : cell->second) {
      if (HasHoles(p->material)) continue;
      const float up = fabsf(p->polyPlane.normal[1]);
      const Growth grows = Dense(p->material);
      const Strewn s = Lies(p->material);
      const bool rock = IsRock(p->material);
      const int wall = WallOf(p->material);
      int kind = SOIL_COVER;
      if (up > 0.70f && !p->flags.sectorPoly && !rock && (s.leaves > 0.4f || grows.forest)) kind = SOIL_FOREST;
      else if (up > 0.70f && !p->flags.sectorPoly && !rock && grows.dense > 0.3f) kind = SOIL_GRASS;
      else if (up > 0.80f && !p->flags.sectorPoly && !rock && s.stones > 0) {
        const zSTRING name = p->material->texture->GetObjectName();
        const char* t = name.ToChar();
        kind = t && (strstr(t, "SAND") || strstr(t, "STRAND") || strstr(t, "BEACH")) ? SOIL_SAND : SOIL_OTHER;
      } else if (up < 0.45f && !p->flags.sectorPoly && wall != SHAPE_NONE && wall != SHAPE_ROOF) kind = SOIL_WALL;
      else if (rock || (wall == SHAPE_NONE && s.stones > 0.05f)) kind = SOIL_ROCK;
      if (kind == SOIL_COVER && up < 0.45f) continue;
      add(p, kind);
    }
  const auto water = g_waters.find(Key(x, z));
  if (water != g_waters.end())
    for (zCPolygon* p : water->second)
      if (fabsf(p->polyPlane.normal[1]) > 0.98f) add(p, SOIL_WATER);
  if (ogame && ogame->GetGameWorld() && ogame->GetGameWorld()->bspTree.bspRoot) {
    static zCArray<zCVob*> found;
    found.EmptyList();
    zTBBox3D box;
    box.mins = zVEC3(x * kCell, -1e6f, z * kCell);
    box.maxs = zVEC3((x + 1) * kCell, 1e6f, (z + 1) * kCell);
    ogame->GetGameWorld()->bspTree.bspRoot->CollectVobsInBBox3D(found, box);
    for (int i = 0; i < found.GetNum(); i++) {
      zCVob* v = found[i];
      if (!v || !v->visual || v->type == zVOB_TYPE_ITEM || v->type == zVOB_TYPE_NSC || v->bbox3D.maxs[1] - v->bbox3D.mins[1] < 450) continue;
      auto* mesh = zDYNAMIC_CAST<zCProgMeshProto>(v->visual);
      bool leaves = false;
      if (mesh)
        for (int s = 0; s < mesh->numSubMeshes; s++) leaves |= HasHoles(mesh->subMeshList[s].material);
      const zVEC3 at = v->GetPositionWorld();
      if (leaves && at[0] >= x * kCell && at[0] < (x + 1) * kCell && at[2] >= z * kCell && at[2] < (z + 1) * kCell)
        out.trunks.push_back({ at[0], v->bbox3D.mins[1], at[2], std::clamp((v->bbox3D.maxs[1] - v->bbox3D.mins[1]) * 0.025f, 12.0f, 45.0f) });
    }
  }
  g_trunks[Key(x, z)] = out.trunks;
  return !out.all.empty();
}
bool Scene_BestPlace(int kind, int number, float at[3]) {
  struct Found {
    float much;
    int x, z;
  };
  std::vector<Found> all;
  ClutterSource s;
  auto big = [](const SoilTriangle& t) {
    const float ax = t.p[1][0] - t.p[0][0], ay = t.p[1][1] - t.p[0][1], az = t.p[1][2] - t.p[0][2], bx = t.p[2][0] - t.p[0][0], by = t.p[2][1] - t.p[0][1],
                bz = t.p[2][2] - t.p[0][2];
    const float x = ay * bz - az * by, y = az * bx - ax * bz, z = ax * by - ay * bx;
    return sqrtf(x * x + y * y + z * z) / 20000;
  };
  for (auto& c : g_cells) {
    const int x = (int)(c.first >> 16) - 32768, z = (int)(c.first & 0xFFFF) - 32768;
    if (!Scene_CopyClutter(x, z, s)) continue;
    float much = 0, wet = 0;
    for (const auto& t : s.all) {
      if (t.kind == kind || (kind == SOIL_WATER && t.kind == SOIL_GRASS)) much += big(t);
      if (t.kind == SOIL_WATER && fabsf(t.p[0][1] - s.sea) > 5) wet += big(t);
    }
    if (kind == SOIL_FOREST) much *= 1 + 0.15f * s.trunks.size();
    if (kind == SOIL_WATER) much = std::min(much, wet);
    all.push_back({ much, x, z });
  }
  std::sort(all.begin(), all.end(), [](const Found& a, const Found& b) { return a.much > b.much; });
  if (number >= (int)all.size()) return false;
  Scene_CopyClutter(all[number].x, all[number].z, s);
  // on the ground, close to the middle, or in front of the wall
  const float mx = (all[number].x + 0.5f) * kCell, mz = (all[number].z + 0.5f) * kCell;
  float best = 1e18f;
  for (const auto& t : s.all) {
    if (kind == SOIL_WALL    ? t.kind == SOIL_WALL || t.kind == SOIL_COVER || t.kind == SOIL_WATER || t.kind == SOIL_ROCK
        : kind == SOIL_WATER ? t.kind != SOIL_GRASS && t.kind != SOIL_OTHER && t.kind != SOIL_SAND
                             : t.kind != kind)
      continue;
    float q[3] = {};
    for (int c = 0; c < 3; c++) q[c] = (t.p[0][c] + t.p[1][c] + t.p[2][c]) / 3;
    float d = (q[0] - mx) * (q[0] - mx) + (q[2] - mz) * (q[2] - mz);
    if (kind == SOIL_WATER) {
      d = 1e17f;
      for (const auto& w : s.all)
        if (w.kind == SOIL_WATER)
          for (auto& p : w.p)
            if (q[1] > p[1]) d = std::min(d, (q[0] - p[0]) * (q[0] - p[0]) + (q[2] - p[2]) * (q[2] - p[2]) + (q[1] - p[1]) * (q[1] - p[1]) * 9);
    }
    if (d < best) {
      best = d;
      memcpy(at, q, 12);
    }
  }
  Log("TEST place %d of kind %d: square %d %d, %.0f m2, %.0f %.0f %.0f", number, kind, all[number].x, all[number].z, all[number].much, at[0], at[1], at[2]);
  return best < 1e17f;
}
bool Scene_CopyGround(int x, int z, std::vector<GroundTriangle>& out) {
  out.clear();
  bool any = false;
  for (int i = x - 1; i <= x + 1; i++)
    for (int j = z - 1; j <= z + 1; j++) {
      const auto cell = g_cells.find(Key(i, j));
      if (cell == g_cells.end()) continue;
      const bool mine = i == x && j == z;
      for (zCPolygon* p : cell->second) {
        if (p->flags.sectorPoly || p->lightmap || !p->feature || !p->material || !p->material->texture || fabsf(p->polyPlane.normal[1]) < 0.62f ||
            HasHoles(p->material) || IsRock(p->material))
          continue;
        const Growth grows = Dense(p->material);
        const Strewn s = Lies(p->material);
        if (grows.dense <= 0 && s.stones <= 0 && s.leaves <= 0) continue;
        const int kind = grows.dense > 0 || s.leaves > 0.4f ? 0 : s.stones < 0.6f ? 1 : 2;
        any |= mine;
        for (int k = 2; k < p->polyNumVert; k++) {
          GroundTriangle t{};
          int n = 0;
          for (int v : { 0, k - 1, k }) {
            for (int c = 0; c < 3; c++) t.p[n][c] = p->vertex[v]->position[c];
            t.p[n][3] = p->feature[v]->texu;
            t.p[n][4] = p->feature[v]->texv;
            t.light[n++] = p->feature[v]->lightStat.r / 255.0f;
          }
          t.picture = p->material->texture;
          t.kind = kind;
          t.mine = mine;
          out.push_back(t);
        }
      }
    }
  return any;
}
float Scene_Low(const float at[3]) {
  // for each square once: the height below which a quarter of its ground lies
  static std::unordered_map<unsigned, float> known;
  static unsigned world = 0;
  static int lastX = 1 << 20, lastZ = 0;
  static float answer = 0;
  const int cx = (int)floorf(at[0] / kCell), cz = (int)floorf(at[2] / kCell);
  if (world != Scene_Known()) {
    known.clear();
    world = Scene_Known();
    lastX = 1 << 20;
  }
  if (cx == lastX && cz == lastZ) return answer;
  lastX = cx;
  lastZ = cz;
  std::vector<float> squares;
  for (int x = cx - 2; x <= cx + 2; x++)
    for (int z = cz - 2; z <= cz + 2; z++) {
      const unsigned key = Key(x, z);
      auto it = known.find(key);
      if (it == known.end()) {
        std::vector<float> heights;
        const auto cell = g_cells.find(key);
        if (cell != g_cells.end())
          for (zCPolygon* p : cell->second)
            if (fabsf(p->polyPlane.normal[1]) > 0.75f && !p->flags.sectorPoly && !p->lightmap)
              heights.push_back((p->vertex[0]->position[1] + p->vertex[1]->position[1] + p->vertex[2]->position[1]) / 3);
        float low = 1e9f;
        if (heights.size() > 8) {
          std::nth_element(heights.begin(), heights.begin() + heights.size() / 4, heights.end());
          low = heights[heights.size() / 4];
        }
        it = known.emplace(key, low).first;
      }
      if (it->second < 1e8f) squares.push_back(it->second);
    }
  if (squares.empty()) return answer = at[1] - 300;
  std::nth_element(squares.begin(), squares.begin() + squares.size() / 3, squares.end());
  return answer = std::max(squares[squares.size() / 3], g_sea);
}
void Scene_Steps(const float eye[3], std::vector<Step>& out) {
  out.clear();
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return;
  struct Trace {
    float x = 0, z = 0;
    bool left = false, known = false;
    float wornX = 0, wornZ = 0, aheadX = 0, aheadZ = 1;
  };
  static std::unordered_map<const void*, Trace> traces;
  if (traces.size() > 300) traces.clear();
  int guard = 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000; l = l->GetNextInList(), guard++) {
    oCNpc* n = l->GetData();
    if (!n || !n->homeWorld || !n->groundPoly || !n->groundPoly->material || !n->groundPoly->material->texture) continue;
    const zVEC3 at = n->GetPositionWorld(), ahead = n->GetAtVectorWorld();
    const float dx = at[0] - eye[0], dz = at[2] - eye[2];
    if (dx * dx + dz * dz > 2500.0f * 2500.0f) continue;
    Trace& t = traces[n];
    const zTBBox3D& b = n->bbox3D;
    const float large = std::max({ b.maxs[0] - b.mins[0], b.maxs[1] - b.mins[1], b.maxs[2] - b.mins[2] }), stride = std::clamp(large * 0.40f, 35.0f, 110.0f),
                mx = at[0] - t.x, mz = at[2] - t.z, way = mx * mx + mz * mz;
    if (!t.known || way > 400.0f * 400.0f) {
      t = { at[0], at[2], false, true, at[0], at[2], ahead[0], ahead[2] };
      continue;
    }
    // Who fights tramples the ground: with each step, and also when he only turns on the spot. Who walks through with a weapon in his hand does not
    if (n->GetWeaponMode() != 0 && Marks_Time() - Impact_LastBlow() < 10) {
      const float wx = at[0] - t.wornX, wz = at[2] - t.wornZ, turned = fabsf(ahead[0] * t.aheadZ - ahead[2] * t.aheadX);
      if (sqrtf(wx * wx + wz * wz) + turned * 35 > 26) {
        t.wornX = at[0];
        t.wornZ = at[2];
        t.aheadX = ahead[0];
        t.aheadZ = ahead[2];
        zCMaterial* const on = n->groundPoly->material;
        if (on->matGroup != zMAT_GROUP_WATER && !n->groundPoly->flags.sectorPoly && !IsRock(on) && (Dense(on).dense > 0 || Lies(on).stones > 0)) {
          const float here[3] = { at[0], b.mins[1], at[2] };
          Dents_Wear(here, 0.20f, std::clamp(large * 0.12f, 16.0f, 30.0f));
        }
      }
    } else {
      t.wornX = at[0];
      t.wornZ = at[2];
    }
    if (way < stride * stride) continue;
    t.x = at[0];
    t.z = at[2];
    t.left = !t.left;
    const zTPlane& plane = n->groundPoly->polyPlane;
    float up[3] = { plane.normal[0], plane.normal[1], plane.normal[2] };
    if (up[1] < 0)
      for (float& v : up) v = -v;
    if (up[1] < 0.6f || n->groundPoly->material->matGroup == zMAT_GROUP_WATER) continue;
    const float f = std::max(sqrtf(ahead[0] * ahead[0] + ahead[2] * ahead[2]), 0.01f), wx = ahead[0] / f, wz = ahead[2] / f,
                side = (t.left ? 1 : -1) * std::clamp(large * 0.055f, 5.0f, 16.0f);
    Step s{};
    s.at[0] = at[0] + wz * side;
    s.at[2] = at[2] - wx * side;
    // the plane of the ground says how high it is there
    const zVEC3& on = n->groundPoly->vertex[0]->position;
    s.at[1] = on[1] - (up[0] * (s.at[0] - on[0]) + up[2] * (s.at[2] - on[2])) / up[1];
    // swimming, falling or on something else
    if (fabsf(s.at[1] - b.mins[1]) > 45) continue;
    memcpy(s.n, up, 12);
    s.way[0] = wx;
    s.way[1] = wz;
    const Strewn lies = Lies(n->groundPoly->material);
    const Growth grows = Dense(n->groundPoly->material);
    const zSTRING name = n->groundPoly->material->texture->GetObjectName();
    const char* text = name.ToChar();
    if (IsRock(n->groundPoly->material) || n->groundPoly->flags.sectorPoly) s.soft = 0;
    else if (text &&
             (strstr(text, "SAND") || strstr(text, "STRAND") || strstr(text, "MUD") || strstr(text, "SNOW") || strstr(text, "SWAMP") || strstr(text, "MOOR")))
      s.soft = 1;
    else s.soft = grows.dense > 0 ? 0.35f : lies.stones > 0 ? 0.75f : 0;
    s.size = std::clamp(large * 0.075f, 5.0f, 20.0f);
    const zCOLOR color = n->groundPoly->material->color;
    s.color[0] = color.r / 255.0f;
    s.color[1] = color.g / 255.0f;
    s.color[2] = color.b / 255.0f;
    s.who = n;
    out.push_back(s);
  }
}
// what grows and lives on it, by the name of its picture
static int LandOf(zCMaterial* m, bool sector) {
  if (!m) return LAND_NONE;
  if (m->matGroup == zMAT_GROUP_WATER) return LAND_WATER;
  if (!m->texture) return LAND_NONE;
  static std::unordered_map<zCTexture*, int> known;
  static unsigned world = 0;
  if (world != Scene_Known()) {
    world = Scene_Known();
    known.clear();
  }
  int land;
  const auto it = known.find(m->texture);
  if (it != known.end()) land = it->second;
  else {
    const zSTRING name = m->texture->GetObjectName();
    const char* text = name.ToChar();
    auto has = [&](std::initializer_list<const char*> parts) {
      for (const char* p : parts)
        if (text && strstr(text, p)) return true;
      return false;
    };
    const Growth grows = Dense(m);
    const Strewn lies = Lies(m);
    if (has({ "SNOW", "SCHNEE", "ICE_", "_ICE", "EIS" })) land = LAND_SNOW;
    else if (has({ "SWAMP", "SUMPF", "MOOR", "MUD", "SCHLAMM" })) land = LAND_SWAMP;
    else if (has({ "SAND", "STRAND", "BEACH", "DESERT", "DUENE" })) land = LAND_SAND;
    else if (grows.forest || lies.leaves > 0.4f) land = LAND_FOREST;
    else if (grows.dense > 0) land = LAND_MEADOW;
    else if (has({ "WOOD", "HOLZ", "DIELE", "PLANK", "BARK", "BALKEN" })) land = LAND_WOOD;
    else if (IsRock(m)) land = LAND_ROCK;
    else if (lies.stones > 0) land = LAND_EARTH;
    else land = LAND_HOUSE;
    static const bool test = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
    static const char* const kLands[] = { "nothing", "meadow", "forest", "sand", "earth", "rock", "swamp", "snow", "house", "wood", "water" };
    if (test) Log("TEST land: %s is %s", text ? text : "?", kLands[land]);
    known[m->texture] = land;
  }
  return sector && land != LAND_WOOD && land != LAND_ROCK ? LAND_HOUSE : land;
}
bool Scene_Trace(const float from[3], const float way[3], SceneHit& out, bool water, bool things) {
  zCWorld* world = ogame ? ogame->GetGameWorld() : nullptr;
  const int how = zTRACERAY_STAT_POLY | zTRACERAY_POLY_NORMAL | (things ? 0 : zTRACERAY_VOB_IGNORE) | zTRACERAY_POLY_IGNORE_TRANSP |
                  (water ? zTRACERAY_POLY_TEST_WATER : 0);
  if (!world || !world->bspTree.bspRoot ||
      !world->TraceRayNearestHit(zVEC3(from[0], from[1], from[2]), zVEC3(way[0], way[1], way[2]), (zCVob*)nullptr,
                                 things ? how | zTRACERAY_VOB_IGNORE_CHARACTER : how))
    return false;
  const auto& r = world->traceRayReport;
  float l = 0, facing = 0;
  for (int i = 0; i < 3; i++) {
    out.at[i] = r.foundIntersection[i];
    out.n[i] = r.foundPolyNormal[i];
    l += out.n[i] * out.n[i];
    facing += out.n[i] * way[i];
  }
  l = l > 0.0001f ? (facing > 0 ? -1 : 1) / sqrtf(l) : 0;
  if (l == 0) {
    out.n[0] = out.n[2] = 0;
    out.n[1] = 1;
  } else
    for (float& v : out.n) v *= l;
  zCPolygon* const p = r.foundVob ? nullptr : r.foundPoly;
  out.light = 1;
  out.land = LAND_NONE;
  out.grassy = out.inside = false;
  out.color[0] = 0.35f;
  out.color[1] = 0.30f;
  out.color[2] = 0.24f;
  if (!p || !p->material) return true;
  out.inside = p->flags.sectorPoly != 0;
  out.land = LandOf(p->material, out.inside);
  out.grassy = out.n[1] > 0.55f && !out.inside && Dense(p->material).dense > 0;
  if (p->feature && p->feature[0]) out.light = p->feature[0]->lightStat.r / 255.0f;
  const zCOLOR c = p->material->color;
  out.color[0] = c.r / 255.0f;
  out.color[1] = c.g / 255.0f;
  out.color[2] = c.b / 255.0f;
  return true;
}
int Scene_Dead(const float eye[3], float (*out)[4], int most) {
  int count = 0, guard = 0;
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs) return 0;
  for (auto* l = ogame->GetGameWorld()->voblist_npcs->GetNextInList(); l && guard < 4000 && count < most; l = l->GetNextInList(), guard++) {
    oCNpc* n = l->GetData();
    if (!n || !n->homeWorld || n->GetAttribute(0) > 0) continue;
    const zTBBox3D& b = n->bbox3D;
    const float x = (b.mins[0] + b.maxs[0]) / 2, z = (b.mins[2] + b.maxs[2]) / 2, dx = x - eye[0], dz = z - eye[2];
    if (dx * dx + dz * dz > 1500.0f * 1500.0f) continue;
    out[count][0] = x;
    out[count][1] = b.maxs[1];
    out[count][2] = z;
    out[count][3] = std::clamp((b.maxs[0] - b.mins[0] + b.maxs[2] - b.mins[2]) * 0.25f, 20.0f, 120.0f);
    count++;
  }
  return count;
}

void Scene_Light(float dark[3], float bright[3]) {
  for (int i = 0; i < 3; i++) {
    dark[i] = 0.1f;
    bright[i] = 0.6f;
  }
  zCWorld* world = ogame ? ogame->GetGameWorld() : nullptr;
  auto* sky = world && world->activeSkyControler ? zDYNAMIC_CAST<zCSkyControler_Outdoor>(world->activeSkyControler) : nullptr;
  if (!sky) return;
  const zCOLOR &a = sky->polyLightCLUT[0], &b = sky->polyLightCLUT[255];
  dark[0] = a.r / 255.0f;
  dark[1] = a.g / 255.0f;
  dark[2] = a.b / 255.0f;
  bright[0] = b.r / 255.0f;
  bright[1] = b.g / 255.0f;
  bright[2] = b.b / 255.0f;
}

void Scene_Standing(int x, int z, std::vector<Standing>& out) {
  Watch watch("standing");
  out.clear();
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->bspTree.bspRoot) return;
  static zCArray<zCVob*> found;
  found.EmptyList();
  zTBBox3D box;
  box.mins = zVEC3(x * kCell, -1e6f, z * kCell);
  box.maxs = zVEC3((x + 1) * kCell, 1e6f, (z + 1) * kCell);
  ogame->GetGameWorld()->bspTree.bspRoot->CollectVobsInBBox3D(found, box);
  for (int i = 0; i < found.GetNum(); i++) {
    zCVob* v = found[i];
    if (!v || !v->visual || !v->showVisual || v->type == zVOB_TYPE_ITEM || v->type == zVOB_TYPE_NSC || v->visualCamAlign != 0) continue;
    const zTBBox3D& b = v->bbox3D;
    // trees, houses and fences are too large for a box
    if (b.maxs[0] - b.mins[0] > 300 || b.maxs[2] - b.mins[2] > 300) continue;
    if (auto* mesh = zDYNAMIC_CAST<zCProgMeshProto>(v->visual)) {
      bool leaves = false;
      for (int s = 0; s < mesh->numSubMeshes; s++) leaves |= HasHoles(mesh->subMeshList[s].material);
      if (leaves) continue;
    } else if (!zDYNAMIC_CAST<zCModel>(v->visual)) continue;
    out.push_back({ { b.mins[0], b.mins[1], b.mins[2] }, { b.maxs[0], b.maxs[1], b.maxs[2] } });
  }
}

void Scene_Forest(int x, int z, std::vector<ForestSpot>& out) {
  out.clear();
  std::vector<GrassGround> ground;
  Scene_Grass(x, z, ground);
  if (ground.empty() || !ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->bspTree.bspRoot) return;
  // trees: high things with leaves, and leaves that belong to the world itself
  const float kNear = 1300;
  struct Leaves {
    float x, y, z, much;
  };
  std::vector<Leaves> trees;
  static zCArray<zCVob*> found;
  found.EmptyList();
  const zVEC3 low(x * kCell - kNear, -1e6f, z * kCell - kNear), high((x + 1) * kCell + kNear, 1e6f, (z + 1) * kCell + kNear);
  zTBBox3D box;
  for (int i = 0; i < 3; i++) {
    box.mins[i] = low[i];
    box.maxs[i] = high[i];
  }
  ogame->GetGameWorld()->bspTree.bspRoot->CollectVobsInBBox3D(found, box);
  for (int i = 0; i < found.GetNum(); i++) {
    zCVob* v = found[i];
    if (!v || !v->visual || v->type == zVOB_TYPE_ITEM || v->type == zVOB_TYPE_NSC || v->bbox3D.maxs[1] - v->bbox3D.mins[1] < 450) continue;
    auto* mesh = zDYNAMIC_CAST<zCProgMeshProto>(v->visual);
    if (!mesh) continue;
    bool leaves = false;
    for (int s = 0; s < mesh->numSubMeshes; s++) leaves |= HasHoles(mesh->subMeshList[s].material);
    if (leaves) trees.push_back({ (v->bbox3D.mins[0] + v->bbox3D.maxs[0]) / 2, v->bbox3D.maxs[1], (v->bbox3D.mins[2] + v->bbox3D.maxs[2]) / 2, 1 });
  }
  for (int i = x - 1; i <= x + 1; i++)
    for (int j = z - 1; j <= z + 1; j++) {
      const auto cell = g_cells.find(Key(i, j));
      if (cell == g_cells.end()) continue;
      for (zCPolygon* p : cell->second)
        if (HasHoles(p->material)) {
          const zVEC3& at = p->vertex[0]->position;
          if (at[0] > low[0] && at[0] < high[0] && at[2] > low[2] && at[2] < high[2]) trees.push_back({ at[0], at[1], at[2], 0.1f });
        }
    }
  unsigned n = (unsigned)(x * 7919 + z * 104729) | 1;
  auto chance = [&] {
    n = n * 1664525u + 1013904223u;
    return (n >> 8) / 16777216.0f;
  };
  float rest = 0;
  for (const GrassGround& g : ground) {
    const float a[3] = { g.p[1][0] - g.p[0][0], g.p[1][1] - g.p[0][1], g.p[1][2] - g.p[0][2] },
                b[3] = { g.p[2][0] - g.p[0][0], g.p[2][1] - g.p[0][1], g.p[2][2] - g.p[0][2] };
    const float c[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    // one for nine square meters
    const float wanted = 0.5f * sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]) / 90000 + rest;
    const int count = (int)wanted;
    rest = wanted - count;
    for (int i = 0; i < count && out.size() < 250; i++) {
      float s = chance(), t = chance();
      if (s + t > 1) {
        s = 1 - s;
        t = 1 - t;
      }
      const ForestSpot at{ g.p[0][0] + a[0] * s + b[0] * t, g.p[0][1] + a[1] * s + b[1] * t, g.p[0][2] + a[2] * s + b[2] * t };
      if (at.y < Scene_Sea() + 250) continue;
      float around = 0;
      for (const Leaves& l : trees) {
        const float dx = l.x - at.x, dz = l.z - at.z;
        if (l.y > at.y + 300 && l.y < at.y + 4000 && dx * dx + dz * dz < kNear * kNear) around += l.much;
      }
      if (around >= 2.5f) out.push_back(at);
    }
  }
}

void Scene_Things(const float center[3], float range, std::vector<SceneThing>& out) {
  Watch watch("things");
  out.clear();
  if (!ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->bspTree.bspRoot) return;
  zTBBox3D box;
  for (int i = 0; i < 3; i++) {
    box.mins[i] = center[i] - range;
    box.maxs[i] = center[i] + range;
  }
  static zCArray<zCVob*> found;
  found.EmptyList();
  ogame->GetGameWorld()->bspTree.bspRoot->CollectVobsInBBox3D(found, box);
  for (int i = 0; i < found.GetNum(); i++) {
    zCVob* v = found[i];
    if (!v || !v->visual || !v->showVisual || v->type == zVOB_TYPE_ITEM || v->type == zVOB_TYPE_NSC || v->visualCamAlign != 0 ||
        (v->visualAlphaEnabled && v->visualAlpha < 0.6f))
      continue;
    auto* mesh = zDYNAMIC_CAST<zCProgMeshProto>(v->visual);
    if (!mesh || mesh->numSubMeshes <= 0) continue;
    const zTBBox3D& b = v->bbox3D;
    // small ones are not worth it
    if (std::max({ b.maxs[0] - b.mins[0], b.maxs[1] - b.mins[1], b.maxs[2] - b.mins[2] }) < 35) continue;
    SceneThing t{ mesh, {}, mesh->posList.numInArray, mesh->numSubMeshes };
    for (int r = 0; r < 3; r++)
      for (int c = 0; c < 4; c++) t.place[r][c] = v->trafoObjToWorld[r][c];
    out.push_back(t);
  }
}

void Scene_Mesh(const void* mesh, std::vector<ScenePoint>& out) {
  Watch watch("mesh");
  out.clear();
  auto* m = (zCProgMeshProto*)mesh;
  for (int s = 0; s < m->numSubMeshes; s++) {
    auto& sub = m->subMeshList[s];
    const float leaf = HasHoles(sub.material) ? 1.0f : 0.0f;
    for (int t = 0; t < sub.triList.numInArray; t++) {
      for (int k = 0; k < 3; k++) {
        const int w = sub.triList.array[t].wedge[k];
        if (w >= sub.wedgeList.numInArray) continue;
        const auto& wedge = sub.wedgeList.array[w];
        const zVEC3& at = m->posList.array[wedge.position];
        out.push_back({ at[0], at[1], at[2], wedge.texUV[0], wedge.texUV[1], leaf });
      }
    }
  }
}

}  // namespace ENGINE
