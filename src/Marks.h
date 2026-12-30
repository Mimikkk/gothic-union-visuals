#pragma once
#include "Engine.h"
// What a fight leaves behind on the ground, on grass and walls: blood, soot, frost, the figures of lightning. Each is a box in the world, and
// whatever the picture shows inside of it is painted (VS_Mark, PS_Mark, then PS_Early). Knows nothing of the game

struct IDirect3DDevice9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;
namespace ENGINE {
  struct View;
  struct Place;
  // SPLAT: a drop that has burst, POOL: grows, RUN: blood that runs down a wall, SCORCH: soot with embers, RIME: frost, BOLT: where lightning went
  // into the ground, NICK: a scratch in stone, FOOT: a red footprint, SMEAR: blood on a blade, only for this picture, WET: water
  enum MarkKind { MARK_SPLAT, MARK_POOL, MARK_RUN, MARK_SCORCH, MARK_RIME, MARK_BOLT, MARK_NICK, MARK_FOOT, MARK_SMEAR, MARK_WET };
  // along: where to, wide, long_: half of its size in cm, high: how far it reaches up and down (high grass), life: seconds
  struct Mark { int kind; float at[3], n[3], along[3], wide, long_, high, strong, life; };
  void Marks_Add(const Mark& mark);
  // for this picture only
  void Marks_Now(const Mark& mark);
  void Marks_Clear();
  // for tests: everything is so many seconds older
  void Marks_Age(float seconds);
  // how many of a kind there are, where the first one is, and away with them
  int Marks_Near(int kind, const float at[3], float radius, float* where, bool remove);
  // is there fresh blood at this place
  bool Marks_Bloody(const float at[3], float* strong);
  // Something burnt or trodden down for a moment, for the grass: place and radius, then: how much of it is gone, how much it is pushed aside
  void Marks_Press(const float at[3], float radius, float much);
  int Marks_Grass(float (*place)[4], float (*much)[4], int most);
  // Post.cpp: draws them into the picture of the marks. feet: people stand on blood, they are not painted. false: there are none
  bool Marks_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float strength);
  void Marks_Drop();
  // seconds since the start, the same for everything that ages
  double Marks_Time();
  void Marks_Tick();
}
