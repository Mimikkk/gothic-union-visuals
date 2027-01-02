#pragma once
#include "Engine.h"
// Small animals around the camera, see Life.cpp
namespace ENGINE {
  struct Place;
  struct Lamps;
  // once in each picture, before the world is drawn
  void Life_Frame(const Place& place, const Lamps& lamps);
  // they stay where they are, and nothing of them is drawn: what do they cost
  extern bool g_lifeRests;
  // something loud or bright: everything within so many cm flees
  void Life_Flock(const float at[3]);
  void Life_Scare(const float at[3], float range);
  // for tests, ZVISUALS_ZOO: rows of all animals in front of the camera, one row for each view
  void Life_Zoo(const float at[3], const float ahead[3], const float side[3]);
}
