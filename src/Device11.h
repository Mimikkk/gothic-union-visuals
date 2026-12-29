#pragma once
#include <d3d11_1.h>
#include <d3d9.h>

// All drawing of this plugin is written for Direct3D 9. GD3D11 draws with Direct3D 11, so this is a device of Direct3D 9 that does its work there: only the
// parts that are used here, and nothing of the fixed way. Its shaders are those of Source11.cpp
namespace Device11 {
  // one for the whole game. nullptr = Direct3D 11.1 is missing
  IDirect3DDevice9* Make(ID3D11Device* device, ID3D11DeviceContext* context);
  // Between these two the context has our settings and not those of the game. The targets of the game are what is drawn into
  void Enter(ID3D11RenderTargetView* const* targets, int count, ID3D11DepthStencilView* depth, const D3D11_VIEWPORT& view);
  void Leave();
  // inside of our drawing: hooks have nothing to do
  bool Busy();
  // a texture of the game. Belongs to the caller
  IDirect3DTexture9* Wrap(ID3D11ShaderResourceView* view);
  ID3D11ShaderResourceView* Read(IDirect3DTexture9* texture);
  ID3D11PixelShader* Shader(IDirect3DPixelShader9* shader);
  // what the pixel shaders see in their numbers, as a buffer
  ID3D11Buffer* PixelNumbers();
  // nothing of the game's targets is kept
  void Forget();
}
