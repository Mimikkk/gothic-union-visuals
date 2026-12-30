#pragma once
#include "Engine.h"
#include <vector>
// What a blow, a parry or a spell does to its surroundings: sparks, embers, splinters, dust, grass that bends, light, a short stop of the time.
// See Impact.cpp

namespace ENGINE {
  // the same numbers as the wounds have
  enum { HIT_SLASH, HIT_PIERCE, HIT_BLUNT, HIT_BURN, HIT_FROST, HIT_CLAW, HIT_SHOCK, HIT_FORCE = 20, HIT_ARCANE = 21 };
  // what was hit: flesh, bones, stone, ice, fire, a body in iron
  enum { STUFF_FLESH, STUFF_BONE, STUFF_STONE, STUFF_ICE, STUFF_FIRE, STUFF_IRON };
  double Impact_LastBlow(); // for tests: when the last blow landed
  void Impact_Blow(const float at[3], const float out[3], const float move[3], int kind, int stuff, float share, bool byPlayer, bool onPlayer, bool deadly = false, const void* who = nullptr, const void* by = nullptr);
  // how fast somebody moves now: 1 = as always, less while a blow holds them
  float Impact_Pace(const void* npc);
  // two blades meet
  // stage -1: the blow is stopped, 0: the blades meet, 1: they rub, 2: they part
  void Impact_Parry(int stage, const float at[3], const float way[3], bool player, bool heavy, const void* who, const void* by);
  // a blade meets the world. land: LAND_...
  struct SceneHit;
  void Impact_Clash(const SceneHit& hit, const float move[3], bool thing, bool player);
  // a blade goes through grass
  void Impact_Mow(const SceneHit& ground, const float tip[3], const float move[3]);
  // way: where it flew to
  void Impact_Spell(const float at[3], const float way[3], int kind, float power);
  void Impact_Fall(const float at[3], float size, float alongX, float alongZ);
  void Impact_Smoke(const float at[3], float heat, float rain);
  // at: whoever stops a blow, way: where the blow pushes
  void Impact_Heels(const float at[3], const float way[3]);
  // how far the picture of somebody who was hit is off its place
  // for the picture: whoever was just hit is pushed and tilted. i: 0, 1, 2... until it returns false. axis goes through the feet
  bool Impact_Shift(int i, const void*& who, float off[3], float axis[3], float& tilt);
  // frozen grass: x, z, radius, how much
  void Impact_Cold(float (*out)[4], int most);
  struct Step;
  void Impact_Step(const Step& step);

  // once in each picture, before the world
  void Impact_Frame();
  // 0 to 1: the player has just been hurt
  // how hard it rains on the player
  float Impact_Rain();
  // what shines, for Sparks.cpp. along: half of its length, for a light: nothing. kind: 1 = a flame, along is where to it rises
  struct GlowBit { float at[3], wide, along[3], kind, color[4]; };
  const std::vector<GlowBit>& Impact_Glow(bool lights);
  // where the eye was in the picture before
  const float* Impact_Eye();
  // half: from the middle of a glowing line to its end
  void Impact_Line(const float at[3], const float half[3], float wide, float r, float g, float b);
  void Impact_Dot(const float at[3], float r, float g, float b);
}
