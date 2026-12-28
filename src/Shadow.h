#pragma once
#include "Engine.h"
#include <d3d9.h>
#include "Scene.h"
#include "Visuals.h"

namespace ENGINE {
  struct ShadowMaps {
    // world -> map: x and y from -1 to 1, z = depth
    float near_[3][4], far_[3][4];
    IDirect3DTexture9* nearMap, * farMap, * people;
    // people are drawn before the near map moves on: how far their map is from it
    float people_[4];
  };
  // draws what has changed. Inside of a session. false = no shadows
  bool Shadow_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const Place& place, const float sun[3], ShadowMaps& out);
  // once more what has just been drawn, a part of a person, seen from the sun
  bool Shadow_PersonBegin(IDirect3DDevice9* device, const Place& place);
  void Shadow_PersonEnd(IDirect3DDevice9* device);
  void Shadow_ClearPeople(IDirect3DDevice9* device);
  void Shadow_Drop();

  // Post.cpp: one of the pictures that are painted by the scripts in art and lie in the DLL as DXT5. nullptr = something is wrong
  IDirect3DTexture9* Painted(IDirect3DDevice9* device, const char* name);

  // Grass.cpp. True: there is some near the camera
  bool Grass_Near(IDirect3DDevice9* device, const Place& place);
  void Grass_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float strength);
  void Grass_Drop();

  // Post.cpp: the numbers for the shader of cliffs, and what the others need after it
  void Post_Cliff(const Place& place);
  void Post_CliffEnd(const View& eye);
  // Rock.cpp: cliffs and walls with a shape
  bool Rock_Near(IDirect3DDevice9* device, const Place& place);
  void Rock_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, IDirect3DVertexShader9* wallVs, IDirect3DPixelShader9* wallPs, IDirect3DTexture9* noise, const View& eye, const Place& place, float strength, int height);
  void Rock_Drop();
  // water that falls, instead of that of the game
  bool Falls_Any();
  void Falls_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, IDirect3DTexture9* noise, const View& eye, const Place& place, int height, bool mist);
  // the feet of the rocks in a square, nullptr = none are known. When they are, grass and stones have to be made again
  const std::vector<RockFoot>* Rock_Feet(unsigned key);
  void Grass_Again(unsigned key);
  void Litter_Again(unsigned key);
  // Post.cpp: the grain for a wall. Returns how many pixels its height map has
  float Post_WallPicture(IDirect3DTexture9* picture, bool turned, int grain);
  // Post.cpp: what Direct3D has for a picture of the game (zCTexture), if it has been drawn lately
  IDirect3DTexture9* Post_TextureOf(const void* picture, IDirect3DTexture9** heights);

  // Litter.cpp: stones and leaves on the ground
  bool Litter_Near(IDirect3DDevice9* device, const Place& place);
  void Litter_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place);
  // after Litter_Draw, with its pixel shader: leaves on their way down
  void Litter_Fall(IDirect3DDevice9* device, IDirect3DVertexShader9* vs);
  void Litter_Drop();

  // Ground.cpp: bumps and hollows close to the camera
  bool Ground_Near(IDirect3DDevice9* device, const Place& place);
  void Ground_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float strength);
  void Ground_Drop();

  // Pieces.cpp: limbs that are cut off
  void Pieces_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, const std::vector<PieceNow>& pieces);
  void Crystals_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, const std::vector<PieceCorner>& corners);
  void Pieces_Drop();

  // Round.cpp: rounder people, animals and trunks
  int Round_Level();
bool Round_Torn();
  // the rows of Wounds_Begin, for the body that is drawn next
  void Round_Wounds(int count, const float (*rows)[4]);
  bool Round_Make(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, bool indexed, INT base, UINT start, UINT count, const void** points, const void** corners, UINT* pointCount, UINT* triangles);

  // Waves.cpp: open water, and rings around whoever is in it
  struct WaterSplash { float at[3], own, age, much; };
  void Waves_Update(IDirect3DDevice9* device, const Place& place, float sea, float lake, float rain);
  void Waves_Bind(IDirect3DDevice9* device, float strength);
  const std::vector<WaterSplash>& Waves_Splashes();
  void Waves_Drop();

  // Clutter.cpp: plants, mushrooms, sticks, what lives there and what it leaves behind
  bool Clutter_Near(IDirect3DDevice9* device, const Place& place);
  void Clutter_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float much, float life);
  void Clutter_Drop();

  // Sparks.cpp
  void Sparks_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, const Lamps& lamps, const float strength[3], int height);
  void Sparks_Drop();
}
