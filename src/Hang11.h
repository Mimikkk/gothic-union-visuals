#pragma once
#include <string>
#include "Engine.h"
struct ID3D11Device; struct ID3D11DeviceContext;
namespace ENGINE {
  // Hang11.cpp: with GD3D11 the graphics card can stop working ("Device Removed"). This writes down what it was doing: System\zVisuals-hang.txt
  void Hang11_Start(ID3D11Device* device, ID3D11DeviceContext* context);
  // everything since the mark before belongs to this one. The name has to stay where it is
  void Hang11_Mark(const char* name);
  // the same with a name that does not stay
  void Hang11_Mark(const std::string& name);
  void Hang11_Picture(unsigned number, unsigned width, unsigned height);
  void Hang11_World(const char* name);
  // who is looked at
  void Hang11_Looking(const char* name);
  // the card stopped the last time: this time each part is waited for, which is slower but says exactly which one it is
  bool Hang11_Careful();
}
