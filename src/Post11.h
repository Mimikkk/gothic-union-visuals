#pragma once
#include "Engine.h"
#include <unordered_map>
#include <unordered_set>
#include "Visuals.h"
struct IDirect3DDevice9; struct IDirect3DTexture9; struct IDirect3DPixelShader9;

namespace ENGINE {
  // Post11.cpp: GD3D11. Is it there?
  bool Post11_Here();
  // when the DLL is loaded
  void Post11_Start();
  // the device of Direct3D 9 that draws through it. nullptr = there is no way
  IDirect3DDevice9* Post11_Device();
  // around the picture of the world
  void Post11_Begin();
  void Post11_End();
  // near, far, half width and half height of the view, as GD3D11 has them. nullptr = not known yet
  const float* Post11_Projection();
  // draws into what is drawn into now
  void Post11_Now(void (*draw)());

  // Post.cpp: how a picture of the game is drawn. false = as GD3D11 wants it
  struct Material11 { float numbers[4][4]; IDirect3DTexture9* heights, *detail; IDirect3DPixelShader9* shader; };
  // body: 0 = no, 1 = healthy, 2 = hurt. picture: zCTexture, if known
  bool Post_Material11(const void* picture, IDirect3DTexture9* texture, bool cut, int body, Material11& out);
  // the same material, but with holes or without
  void Post_Material11Shader(bool cut, int body, Material11& out);
  // what is the same for all of them: the numbers, and the textures for the slots 5, 9, 10, 14 and 15
  void Post_Surfaces11(const Place& place, IDirect3DTexture9* (&out)[5]);
  void Post_BodyNumbers11(float (*out)[4]);
  // Plugin.cpp: the numbers of Post_Relief for a picture, and Post_Detail, Post_Stuff
  bool Post11_MadeOf(const void* picture, bool body, float* relief);
  // the place where all of this is seen from
  Place Post11_Place();
  // which textures of Direct3D 11 belong to which pictures of the game
  void Post11_Names(const std::unordered_set<void*>& wanted, std::unordered_map<void*, const void*>& out);
  // solid things of the world are drawn now
  bool Post11_Solids();
  // the last model has been drawn
  void Post11_ModelsEnd();
  // a model is drawn next. body as above
  void Post11_Body(int body);

  // Plugin.cpp: called in between. Our own things, into the pictures of GD3D11 before it has calculated the light
  void Post11_Solid();
  // the light is done, water is not there yet
  void Post11_Early();
  // after the water of GD3D11
  void Post11_Water();
  // after everything of the world
  void Post11_Last();
}
