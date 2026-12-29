#pragma once
#include <string>
#include <vector>

// The shaders are written for Direct3D 9 (Shader.hlsl). This makes the text for Direct3D 11 out of them, one shader at a time and with nothing in it that the
// shader does not use: there two numbers must not share a place, and Shader.hlsl uses many places twice
namespace Source11 {
  enum Kind {
    PLAIN,    // a picture goes in and comes out, or something that is drawn over the finished picture
    SOLID,    // our own things, written into the buffers of GD3D11 before it calculates its light
    GAME,     // instead of the shader with which GD3D11 draws the world and everything in it
    GAME_CUT, // the same for pictures with holes
  };
  // 8.. = registers of constants in a buffer of their own (GAME: what differs from one material to the next, and the wounds of a body)
  // for GAME: what GD3D11 binds for each material is replaced, not added to. Textures: 1 heights, 2 detail, 3 noise, 5 surroundings, 6 ice, 7 stains
  enum { SLOT_ALL = 13, SLOT_MATERIAL = 2, SLOT_WORLD = 4, SLOT_BODY = 5 };
  void Read(const std::string& source);
  std::string Make(const char* entry, bool vertex, Kind kind);
}
