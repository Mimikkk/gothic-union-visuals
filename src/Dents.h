#pragma once
#include "Engine.h"
#include <vector>
// Ground that changes its shape, and grass that burns. A list of stamps (craters, furrows, footprints, where a body fell, mown grass) is the truth.
// From it two maps around the camera are drawn: one moves the ground, grass and stones, the other has what is too small for that and only gets light
// and shadow. A third one is the fire. Nothing goes below the ground of the game: what looks like a hole has a rim around it

struct IDirect3DDevice9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;
namespace ENGINE {
  struct Place;
  struct GlowBit;
  enum DentKind { DENT_CRATER, DENT_FURROW, DENT_FOOT, DENT_BODY, DENT_MOW, DENT_RING, DENT_BLOOD };
  // DENT_BLOOD: only reddens the grass that stands there
  // along: x and z of its direction, wide, long_: half of the size, rise, press: cm above and below, life: seconds
  struct Dent { int kind; float at[3], along[2], wide, long_, rise, press, life; };
  void Dents_Add(const Dent& dent);
  void Dents_Clear();
  // a step of somebody who fights. They add up: see g_worn
  void Dents_Wear(const float at[3], float much, float size);
  // Post.cpp: draws the maps if something has changed. true: there is something to be seen. meshes: the ground itself can be lifted
  bool Dents_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const Place& place, bool elevens);
  // for vertex shaders: slots 2 and 3, and where the maps are
  void Dents_ForCorners(IDirect3DDevice9* device);
  // for the pass that gives them light: slots 6, 7, 8
  void Dents_ForPixels(IDirect3DDevice9* device, bool lifted);
  void Dents_Drop();
  // for Ground.cpp: where a square needs small triangles. Returns a number that changes with them
  struct LargeDent { float x, z, reach; };
  unsigned Dents_Large(float lowX, float lowZ, float highX, float highZ, std::vector<LargeDent>* out);

  // sets grass on fire, or only blackens the ground
  void Fire_Start(const float at[3], float radius);
  void Fire_Char(const float at[3], float radius, float much, bool hot = true);
  // water, ice: true if there was a fire
  bool Fire_Out(const float at[3], float radius);
  // force drives it outwards: in the middle it goes out, and at its rim it jumps on. torn: from where embers fly, and which way
  struct Torn { float at[3], way[3]; };
  void Fire_Blow(const float at[3], float radius, std::vector<Torn>& torn);
  // a blade goes through flames and takes some of them along
  bool Fire_Drag(const float at[3]);
  bool Fire_Light(const float at[3]);
  // nothing there can burn any more: mown, or bare earth
  void Fire_Bare(const float at[3], float radius);
  void Fire_Frame(float seconds);
  void Fire_Glow(std::vector<GlowBit>& to, bool lights);
}
