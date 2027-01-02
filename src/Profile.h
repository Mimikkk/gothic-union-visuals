#pragma once
#include "Engine.h"
struct IDirect3DDevice9;
#include <vector>
namespace ENGINE {
  // What a picture costs, for the processor and for the graphics card. It is measured while the panel (F7) is open, or for tests with ZVISUALS_PROFILE=1
  enum CostRow {
    // the game itself
    COST_WORLD, COST_WATERGAME, COST_SMOKE, COST_INTERFACE, COST_LOGIC,
    // ours: drawn
    COST_ROCK, COST_GROUND, COST_GRASS, COST_LITTER, COST_CLUTTER, COST_PIECES, COST_COPY, COST_HEIGHTS, COST_DENTS, COST_MARKS, COST_SUN, COST_HALF, COST_FIRE, COST_CORNER, COST_WET, COST_CLOUDS,
    COST_LIGHT, COST_WATER, COST_AROUND, COST_MIST, COST_EDGES, COST_GLOW, COST_RAYS, COST_AIR, COST_FOG, COST_FINAL, COST_SPARKS, COST_LARGER,
    // ours: only work for the processor
    COST_SURFACES, COST_ROUND, COST_BODIES, COST_LIFE, COST_LAMPS, COST_FIGHT, COST_WATERLIST,
    // neither: waiting for the other one, and the panel
    COST_WAIT, COST_PANEL,
    COSTS
  };
  struct CostName { const char* mark; const wchar_t* name[2]; };
  extern const CostName kCosts[COSTS];
  inline bool Cost_Game(int row) { return row <= COST_LOGIC; }
  inline bool Cost_Counts(int row) { return row < COST_WAIT; }

  struct CostNumbers { float gpu = 0, cpu = 0, gpuMean = 0, cpuMean = 0; };
  struct Costs {
    CostNumbers row[COSTS];
    // the whole picture, from one to the next
    float picture = 0, pictureMean = 0;
    int pictures = 0;
  };
  const Costs& Profile_Costs();
  // the mean begins again
  void Profile_Again();
  // the panel is open
  void Profile_Watch(bool on);
  bool Profile_On();
  void Profile_Start(IDirect3DDevice9* device);
  // everything since the mark before counts for this one
  void Profile_Mark(const char* name);
  void Profile_Send();
  // drops what belongs to the device
  void Profile_Drop();

  // Each picture has a number that says what was switched off in it. What such a picture took, as soon as the graphics card has told
  void Profile_Tag(int tag);
  struct Probe { int tag; float gpu, cpu; };
  std::vector<Probe>& Profile_Probes();

  // Work of the processor that is spread over the picture: as long as this exists, the time counts for its row. -1 = for the mark again, which means the game
  extern bool g_costing;
  int Cost_Switch(int row);
  struct Cost {
    int before = -2;
    explicit Cost(int row) { if (g_costing) before = Cost_Switch(row); }
    ~Cost() { if (before != -2 && g_costing) Cost_Switch(before); }
    Cost(const Cost&) = delete;
  };
}
