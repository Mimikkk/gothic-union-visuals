// Limbs that were cut off, see Wounds.cpp. They are drawn with the picture of the body that they come from

#include <Windows.h>
#include "Scene.h"
#include "Shadow.h"

namespace ENGINE {

static IDirect3DVertexDeclaration9* g_pieceLayout = nullptr;
void Pieces_Drop() { if (g_pieceLayout) { g_pieceLayout->Release(); g_pieceLayout = nullptr; } }
static bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place) {
  if (!g_pieceLayout) {
    const D3DVERTEXELEMENT9 e[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 }, { 0, 12, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0 }, { 0, 20, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_NORMAL, 0 }, { 0, 32, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0 }, D3DDECL_END() };
    if (FAILED(device->CreateVertexDeclaration(e, &g_pieceLayout))) return false;
  }
  device->SetVertexDeclaration(g_pieceLayout);
  device->SetVertexShader(vs);
  device->SetPixelShader(ps);
  device->SetVertexShaderConstantF(3, &eye.nearest, 1);
  device->SetVertexShaderConstantF(33, place.world[0], 8);
  float light[2][4] = {};
  Scene_Light(light[0], light[1]);
  device->SetVertexShaderConstantF(124, light[0], 2);
  return true;
}
// ice on frozen bodies, see Wounds_Crystals
void Crystals_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, const std::vector<PieceCorner>& corners) {
  if (!Begin(device, vs, ps, eye, place)) return;
  // one looks into ice, and sees the wound below
  const DWORD blend[][2] = { { D3DRS_ALPHABLENDENABLE, TRUE }, { D3DRS_SRCBLEND, D3DBLEND_SRCALPHA }, { D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA }, { D3DRS_BLENDOP, D3DBLENDOP_ADD } };
  for (auto& s : blend) device->SetRenderState((D3DRENDERSTATETYPE)s[0], s[1]);
  device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)corners.size() / 3, corners.data(), sizeof(PieceCorner));
  device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
}
void Pieces_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, const std::vector<PieceNow>& pieces) {
  if (!Begin(device, vs, ps, eye, place)) return;
  for (DWORD s : { 0, 1 }) {
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) device->SetSamplerState(s, a, D3DTADDRESS_WRAP);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER }) device->SetSamplerState(s, a, D3DTEXF_LINEAR);
  }
  for (const PieceNow& p : pieces) {
    IDirect3DTexture9* heights = nullptr, * picture = Post_TextureOf(p.name, &heights);
    if (!picture || !heights) continue;
    device->SetTexture(0, picture);
    device->SetTexture(1, heights);
    Post_WallPicture(picture, false, 3);
    device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, p.count / 3, p.corners, sizeof(PieceCorner));
  }
}

} // namespace ENGINE
