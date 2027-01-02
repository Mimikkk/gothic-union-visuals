#pragma once
#define ZV_VERSION "0.15.0"
#include "Engine.h"
// The world as plain triangles, for things that the renderer of the game cannot do: shadows and grass. Scene.cpp reads the game,
// Shadow.cpp draws, and neither knows the headers of the other

#include <string>
#include <vector>

namespace ENGINE {
  // leaf: 1 = the texture has holes
  struct ScenePoint { float x, y, z, u, v, leaf; };
  // a thing that stands in the world: its mesh and where it is (three rows, world = row * (x, y, z, 1))
  // points, parts: to recognise a mesh, because the game uses addresses again
  struct SceneThing { const void* mesh; float place[3][4]; int points, parts; };

  // cells of the world are squares of this many cm
  const float kCell = 3000;
  // changes with every world. 0 = none
  unsigned Scene_World();
  // the answer that Scene_World gave last, at the beginning of this picture. For what is asked for each polygon: looking takes a while
  unsigned Scene_Known();
  // height of the sea: where most of the water is
  float Scene_Sea();
  float Scene_SeaNear(const float at[3]);
  // for tests: the nearest place where land goes below the sea, and the direction to the water
  bool Scene_Shore(const float near_[3], float at[3], float out[2]);
  // the triangles of one cell. Three points each
  void Scene_Cell(int x, int z, std::vector<ScenePoint>& out);
  // ground where grass grows, one triangle. dense: 1 = a meadow
  // light: how much light the world has put on each corner, 0 to 1. color: of its picture, 0 to 1
  struct GrassGround { float p[3][3]; float dense; bool forest; float light[3], color[3]; };
  void Scene_Grass(int x, int z, std::vector<GrassGround>& out);
  // ground where stones and leaves lie. stones: 1 = gravel, leaves: 1 = the floor of a forest
  struct LitterGround { float p[3][3]; float stones, leaves, light[3], color[3]; };
  void Scene_Litter(int x, int z, std::vector<LitterGround>& out);
  // Rock, one triangle. turned: direction, the same for all triangles that meet in a point. rim, edge: 0 = more rock, 1 = something else, 2 = the ground
  struct RockPoint { float at[3], u, v, turned[3], light; int rim; };
  struct RockTriangle { RockPoint p[3]; int edge[3]; const void* picture; int kind; };
  // what gets a shape: rock, walls of stone, dark beams with pale plaster between them, roofs, planks
  enum { SHAPE_NONE, SHAPE_ROCK, SHAPE_STONE, SHAPE_BEAMS, SHAPE_ROOF, SHAPE_PLANKS };
  // A square of the world and those around it, copied, so that another thread can work on it while the game does what it wants
  struct RockSource {
    struct Polygon { const void* picture; int first, count; float n[3], area; int kind; bool water, fall, mine; };
    std::vector<Polygon> polygons;
    std::vector<RockPoint> points;
    // so many of the polygons, the first ones, belong to the square itself
    int own = 0;
  };
  // everything that clutter needs of a square, copied for another thread
  enum { SOIL_FOREST, SOIL_GRASS, SOIL_SAND, SOIL_OTHER, SOIL_WALL, SOIL_ROCK, SOIL_WATER, SOIL_COVER };
  struct SoilTriangle { float p[3][3], n[3], light[3], color[3]; int kind; };
  struct Trunk { float x, y, z, wide; };
  struct ClutterSource { std::vector<SoilTriangle> all; std::vector<Trunk> trunks; float sea = -1e6f; };
  bool Scene_CopyClutter(int x, int z, ClutterSource& out);
  // ground outdoors with its picture: a square and, for the borders, what lies around it (mine = false). kind: 0 grass and forest, 1 sand and earth, 2 paths
  struct GroundTriangle { float p[3][5], light[3]; const void* picture; int kind; bool mine; };
  bool Scene_CopyGround(int x, int z, std::vector<GroundTriangle>& out);
  // A ray through the world: place, direction out of the surface, what is there. water: water stops it as well, things: also what stands in the world
  enum { LAND_NONE, LAND_MEADOW, LAND_FOREST, LAND_SAND, LAND_EARTH, LAND_ROCK, LAND_SWAMP, LAND_SNOW, LAND_HOUSE, LAND_WOOD, LAND_WATER };
  struct SceneHit { float at[3], n[3], light, color[3]; int land; bool grassy, inside; };
  bool Scene_Trace(const float from[3], const float way[3], SceneHit& out, bool water = false, bool things = false);
  // the trees of a square, once its clutter has been made
  const std::vector<Trunk>& Scene_Trunks(int x, int z);
  // Wounds.cpp: blood on its way or on the ground, and limbs that are cut off
  struct BloodSpot { float at[3], n[3], v[3], size, age; bool lies; };
  const std::vector<BloodSpot>& Wounds_Blood();
  struct PieceCorner { float at[3], u, v, n[3]; DWORD set; };
  struct PieceNow { const void* name; const PieceCorner* corners; int count; };
  const std::vector<PieceNow>& Wounds_Pieces();
  const std::vector<PieceCorner>& Wounds_Crystals();
  // a picture that comes with the game, as it is in its files
  bool Game_Picture(const char* name, std::vector<unsigned char>& all);
  // the name of a picture of the game (zCTexture)
  std::string Game_PictureName(const void* picture);
  // Post.cpp: from now on Post_TextureOf(name) is the picture with this number of the body that was drawn last
  void Post_NameBody(const void* name, int order, const void* picture = nullptr);
  // Plugin.cpp: the surface that the game draws with now (not with GD3D11), and whether it belongs to this picture
  const void* Scene_SurfaceNow();
  bool Scene_IsOf(const void* picture, const void* surface);
  bool Post_Knows(const void* name);
  // for tests: a place with much of one kind of soil (the number-th best square)
  bool Scene_BestPlace(int kind, int number, float at[3]);
  // the height of the low land around a place: where fog collects
  float Scene_Low(const float at[3]);
  // where people and animals have just put their feet: place, direction, how soft the ground is (0 = stone), size
  struct Step { float at[3], n[3], way[2], soft, size, color[3]; bool wet; const void* who; };
  void Scene_Steps(const float eye[3], std::vector<Step>& out);
  // the dead near the camera
  int Scene_Dead(const float eye[3], float (*out)[4], int most);
  // where a rock comes out of the ground, or its upper edge (top): a place every 25 cm, the direction out of the rock, the light there
  struct RockFoot { float at[3], out[2], light; bool top; };
  // false: there is no rock
  // falls: triangles of water that falls. mist: foam and spray at their feet. Nine numbers for each corner
  bool Scene_CopyRock(int x, int z, RockSource& out);
  // rock as triangles, and places on what it must not grow into: water, bridges, houses. Three numbers each
  void Scene_Rock(const RockSource& from, std::vector<RockTriangle>& out, std::vector<float>& obstacles, std::vector<float>& water, std::vector<RockFoot>& feet, std::vector<float>& falls, std::vector<float>& mist);
  // is this polygon (zCPolygon) drawn once more with a shape
  int Scene_Shape(void* polygon);
  // is there water within some 60 m
  bool Scene_WaterNear(float x, float z);
  // is this picture (zCTexture) on the world itself, or only on things in it
  bool Scene_InWorld(const void* picture);
  // height of the nearest lake, -1e6 = there is none within some 35 m. sea: how far the sea is
  float Scene_Lake(const float at[3], float sea, float* seaAway, float* lakeAway);
  // Where even water of these two heights lies around a place, in steps of kWetStep cm: 255 = there or close by, 0 = far from it. False: as before.
  // Four numbers: sea, lake, and both once more for the ground that their waves can reach
  const int kWetSize = 128;
  const float kWetStep = 100;
  bool Scene_WetMap(const float at[3], float sea, float lake, unsigned char* out, float corner[2]);
  // Is this water (zCPolygon) the sea? It need not be flat: around Archolos it goes down more than a metre from the shore. What hangs together with it is the sea
  bool Scene_IsSea(const void* polygon);
  // is this water that falls
  bool Scene_IsFall(void* polygon);
  bool Scene_IsSplash(void* polygon);
// what does not change in a polygon that the game draws as water. kind: 0 = no water, 1 = a lake, a pond or a river, 2 = the sea. Worked out once for each world
struct WaterPolygon { const void* polygon; unsigned char kind, falls, flat; float lo[2], hi[2], y; };
const WaterPolygon& Scene_Water(void* polygon);
  // who treads on it: the nearest people and animals, place and radius. Returns how many
  // speed: 0 = stands, 1 = runs
  int Scene_Feet(const float eye[3], float out[8][4], float speed[8]);
  // the same for grass, right after it: whoever lies dead is narrow, and the meadow around him stands
  void Scene_Slim(float feet[][4]);
  void Scene_Movers(const float eye[3], float out[24][4]);
  // things that lie on the ground near the camera: grass must not hide them
  int Scene_Items(const float eye[3], float out[16][4]);
  // the light outdoors at this hour, for places with no and with all of it
  void Scene_Light(float dark[3], float bright[3]);
  // places on the ground of a forest, for fireflies: grass or moss with trees around, not a beach
  struct ForestSpot { float x, y, z; };
  // things that stand in a square: grass must not grow through them. low, high = their box
  struct Standing { float low[3], high[3]; };
  void Scene_Standing(int x, int z, std::vector<Standing>& out);
  void Scene_Forest(int x, int z, std::vector<ForestSpot>& out);
  void Scene_Things(const float center[3], float range, std::vector<SceneThing>& out);
  void Scene_Mesh(const void* mesh, std::vector<ScenePoint>& out);
}
