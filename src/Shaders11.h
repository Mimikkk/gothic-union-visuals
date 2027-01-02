#pragma once
#include "Source11.h"

// Which shaders there are for Direct3D 11, in the way in which each of them is needed there
struct Shader11 {
  const char* entry;
  bool vertex;
  Source11::Kind kind;
};
static const Shader11 kShaders11[] = {
  { "PS_Copy", false, Source11::PLAIN },          { "PS_Small", false, Source11::PLAIN },
  { "PS_Blur", false, Source11::PLAIN },          { "PS_Final", false, Source11::PLAIN },
  { "PS_Edges", false, Source11::PLAIN },         { "PS_Corner", false, Source11::PLAIN },
  { "PS_CornerBlur", false, Source11::PLAIN },    { "PS_Early", false, Source11::PLAIN },
  { "PS_RayStart", false, Source11::PLAIN },      { "PS_Ray", false, Source11::PLAIN },
  { "PS_Ground", false, Source11::PLAIN },        { "PS_Water", false, Source11::PLAIN },
  { "PS_Cloud", false, Source11::PLAIN },         { "PS_Height", false, Source11::PLAIN },
  { "PS_Shadow", false, Source11::PLAIN },        { "PS_Half", false, Source11::PLAIN },
  { "PS_Dist", false, Source11::PLAIN },          { "PS_NoiseMap", false, Source11::PLAIN },
  { "PS_Air", false, Source11::PLAIN },           { "PS_Fire", false, Source11::PLAIN },
  { "PS_Spark", false, Source11::PLAIN },         { "PS_Meter", false, Source11::PLAIN },
  { "PS_Steady", false, Source11::PLAIN },        { "PS_Fall", false, Source11::PLAIN },
  { "PS_Around", false, Source11::PLAIN },        { "PS_Mist", false, Source11::PLAIN },
  { "PS_Fog", false, Source11::PLAIN },           { "PS_Larger", false, Source11::PLAIN },
  { "PS_Crisp", false, Source11::PLAIN },         { "PS_Shade", false, Source11::PLAIN },
  { "PS_Mark", false, Source11::PLAIN },          { "PS_Glow", false, Source11::PLAIN },
  { "PS_Dent", false, Source11::PLAIN },          { "PS_Soil", false, Source11::PLAIN },
  { "PS_Grass", false, Source11::SOLID },         { "PS_Litter", false, Source11::SOLID },
  { "PS_Clutter", false, Source11::SOLID },       { "PS_ReliefFast", false, Source11::SOLID },
  { "PS_Wall", false, Source11::SOLID },          { "PS_Piece", false, Source11::SOLID },
  { "PS_Crystal", false, Source11::SOLID },       { "PS_ReliefFast", false, Source11::GAME },
  { "PS_ReliefFast", false, Source11::GAME_CUT }, { "PS_Skin", false, Source11::GAME },
  { "PS_Body", false, Source11::GAME },           { "VS", true, Source11::PLAIN },
  { "VS_Shadow", true, Source11::PLAIN },         { "VS_Grass", true, Source11::PLAIN },
  { "VS_Spark", true, Source11::PLAIN },          { "VS_Litter", true, Source11::PLAIN },
  { "VS_Falling", true, Source11::PLAIN },        { "VS_Rock", true, Source11::PLAIN },
  { "VS_Wall", true, Source11::PLAIN },           { "VS_Fall", true, Source11::PLAIN },
  { "VS_Mist", true, Source11::PLAIN },           { "VS_Clutter", true, Source11::PLAIN },
  { "VS_Ground", true, Source11::PLAIN },         { "VS_Piece", true, Source11::PLAIN },
  { "VS_Mark", true, Source11::PLAIN },           { "VS_Glow", true, Source11::PLAIN },
  { "VS_Dent", true, Source11::PLAIN },
};
