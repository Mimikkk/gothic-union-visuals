// The shader over the world. Gothic draws with Direct3D 7, and most renderers of today translate that to Direct3D 9. This finds that
// device, copies the picture that has been drawn so far and draws it back through the shader. The interface comes later and stays as it is.
//
// The device is found by its functions: a small second device shows where BeginScene and Reset are, and the first call of the game's
// device gives it away. GD3D11 has its own way in Post11.cpp. With the original renderer
// there is no shader, and the game goes on without it.

#include <Windows.h>
#include <Union/Hook.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include <fstream>
#include <iterator>
#include <string>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>
#include <tlhelp32.h>
#include "Shadow.h"
#include "Scene.h"
#include "Post11.h"
#include "Profile.h"
#include "Shaders11.h"
#include "Visuals.h"
#include "Marks.h"
#include "Dents.h"
#include "Impact.h"

namespace ENGINE {

template <class T> static void Drop(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}

static IDirect3DDevice9* g_device = nullptr;
static bool g_searched = false, g_broken = false, g_is11 = false;
bool Post_Is11() { return g_is11; }
static bool Ready();

static IDirect3DTexture9 *g_wet = nullptr, *g_marksMap = nullptr;
static IDirect3DTexture9 *g_copy = nullptr, *g_smooth = nullptr, *g_small[2] = {}, *g_corner[2] = {}, *g_ground = nullptr, *g_bottom = nullptr,
                         *g_dist = nullptr, *g_clouds = nullptr, *g_half = nullptr, *g_noise = nullptr, *g_air = nullptr, *g_fire[2] = {}, *g_meter[2] = {};
// which of the two was written last, and when
static int g_meterNow = 0;
// the pictures so far, one after the other
static IDirect3DTexture9* g_steady[2] = {};
static int g_steadyNow = 0;
static bool g_steadyFull = false;
static ULONGLONG g_meterTime = 0;
// The depth map. A normal one cannot be read, so the game draws into this one instead of its own
static IDirect3DTexture9* g_depth = nullptr;
static IDirect3DSurface9 *g_depthSurface = nullptr, *g_gameDepth = nullptr;
static bool g_noDepth = false;
static float g_reverse[4] = {};
// the shadow map of the sun, for the dust. Belongs to Shadow.cpp
static IDirect3DTexture9 *g_sunMap = nullptr, *g_sunMapFar = nullptr;
// With MSAA the game keeps its own depth map, and a copy with one sample for each pixel is made whenever the shaders need it
static IDirect3DSurface9* g_manySamples = nullptr;
static bool IsOurDepth(IDirect3DSurface9* s) { return s && (g_is11 || s == (g_manySamples ? g_manySamples : g_depthSurface)); }
static IDirect3DVertexShader9* g_vs = nullptr;
// the others besides VS
static const char* const kVertexShaders[] = { "VS",         "VS_Shadow", "VS_Grass",     "VS_Spark", "VS_Litter", "VS_Falling",
                                              "VS_Rock",    "VS_Plant",  "VS_WorldLeaf", "VS_Wall",  "VS_Fall",   "VS_Mist",
                                              "VS_Clutter", "VS_Ground", "VS_Piece",     "VS_Mark",  "VS_Glow",   "VS_Dent" };
enum {
  VS_SHADOW,
  VS_GRASS,
  VS_SPARK,
  VS_LITTER,
  VS_FALLING,
  VS_ROCK,
  VS_PLANT,
  VS_WORLDLEAF,
  VS_WALL,
  VS_FALL,
  VS_MIST,
  VS_CLUTTER,
  VS_GROUND,
  VS_PIECE,
  VS_MARK,
  VS_GLOW,
  VS_DENT,
  MORE_VS
};
static IDirect3DVertexShader9* g_moreVs[MORE_VS] = {};
static const char* const kPixelShaders[] = { "PS_Small",    "PS_Blur",   "PS_Final",  "PS_Edges",   "PS_Corner",     "PS_CornerBlur", "PS_Early",
                                             "PS_RayStart", "PS_Ray",    "PS_Shade",  "PS_Ground",  "PS_Water",      "PS_Cloud",      "PS_Height",
                                             "PS_Relief",   "PS_Shadow", "PS_Grass",  "PS_Half",    "PS_ReliefFast", "PS_NoiseMap",   "PS_ReliefLit",
                                             "PS_Air",      "PS_Fire",   "PS_Spark",  "PS_Meter",   "PS_Steady",     "PS_Leaf",       "PS_Litter",
                                             "PS_Fall",     "PS_Wall",   "PS_Around", "PS_Mist",    "PS_Body",       "PS_Clutter",    "PS_Fog",
                                             "PS_Larger",   "PS_Crisp",  "PS_Piece",  "PS_Crystal", "PS_Skin",       "PS_Mark",       "PS_Glow",
                                             "PS_Dent",     "PS_Soil",   "PS_Dist" };
enum {
  SMALL,
  BLUR,
  FINAL,
  EDGES,
  CORNER,
  CORNERBLUR,
  EARLY,
  RAYSTART,
  RAY,
  SHADE,
  GROUND,
  WATER,
  CLOUD,
  HEIGHT,
  RELIEF,
  SHADOW,
  GRASS,
  HALF,
  RELIEFFAST,
  NOISEMAP,
  RELIEFLIT,
  AIR,
  FIRE,
  SPARK,
  METER,
  STEADY,
  LEAF,
  LITTER,
  FALL,
  WALL,
  AROUND,
  MIST,
  BODY,
  CLUTTER,
  FOG,
  LARGER,
  CRISP,
  PIECE,
  CRYSTAL,
  SKIN,
  MARK,
  GLOW,
  DENT,
  SOIL,
  DIST,
  SHADERS
};
static IDirect3DPixelShader9* g_ps[SHADERS] = {};
static IDirect3DVertexDeclaration9* g_layout = nullptr;
static D3DSURFACE_DESC g_size{};

// Other plugins draw small things in the middle of our picture and clear the depth for them: Hedin's Quick Loot does it for the items that were
// just taken. Then everything seemed to be endlessly far away, and lay behind haze until the message was gone. So the depth of the world is
// kept before that. watch: from our first look at it to the last one. elsewhere: what is drawn now has the depth buffer of the game itself
static bool g_depthFresh = false, g_lateNow = false;
// nothing has been drawn into the depth since it was last copied. All drawing comes past Touched
static bool g_sameDepth = false;
static void Touched(IDirect3DDevice9* device) {
  if (!g_sameDepth || device != g_device) return;
  DWORD tests = FALSE, writes = FALSE;
  device->GetRenderState(D3DRS_ZENABLE, &tests);
  device->GetRenderState(D3DRS_ZWRITEENABLE, &writes);
  if (tests && writes) g_sameDepth = false;
}
static bool g_watchDepth = false, g_depthKept = false, g_elsewhere = false;
typedef HRESULT(WINAPI* ClearFn)(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD);
static ClearFn Hook_Clear = nullptr;
static void KeepDepth();
static HRESULT WINAPI Clear_h(IDirect3DDevice9* device, DWORD count, const D3DRECT* rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil) {
  if (g_watchDepth && device == g_device && (flags & D3DCLEAR_ZBUFFER)) KeepDepth();
  if (device == g_device && (flags & D3DCLEAR_ZBUFFER)) g_sameDepth = false;
  return Hook_Clear(device, count, rects, flags, color, z, stencil);
}
typedef HRESULT(WINAPI* SetDepthFn)(IDirect3DDevice9*, IDirect3DSurface9*);
static SetDepthFn Hook_SetDepth = nullptr;
static HRESULT WINAPI SetDepth_h(IDirect3DDevice9* device, IDirect3DSurface9* s) {
  return Hook_SetDepth(device, s && s == g_gameDepth && g_depthSurface && !g_elsewhere ? g_depthSurface : s);
}

// the game draws water without a trace in the depth map. While this is on, it leaves one
typedef HRESULT(WINAPI* SetStateFn)(IDirect3DDevice9*, D3DRENDERSTATETYPE, DWORD);
static SetStateFn Hook_SetState = nullptr;
static bool g_leaveDepth = false;
static DWORD g_wantedWrite = 0;
static DWORD GoldenColor(DWORD c);
// Rain leaves no trace in the depth map. Otherwise the shaders take each drop for a thing that hides the light behind it
static bool g_rainNow = false;
static DWORD g_rainWrite = 0;
// The air of the game is as blue as paint. By day it gets the color of real haze, in the evening and at night it stays
void PaleFog(float c[3]) {
  const float l = c[0] * 0.30f + c[1] * 0.59f + c[2] * 0.11f, blue = std::clamp((c[2] - c[0]) / std::max(c[2], 0.02f) * 1.6f, 0.0f, 1.0f),
              much = 0.62f * blue * std::clamp((l - 0.12f) / 0.15f, 0.0f, 1.0f);
  const float haze[3] = { l * 1.00f, l * 1.08f, l * 1.24f };
  for (int i = 0; i < 3; i++) c[i] = std::min(c[i] + (haze[i] - c[i]) * much, 1.0f);
}
static HRESULT WINAPI SetState_h(IDirect3DDevice9* device, D3DRENDERSTATETYPE state, DWORD value) {
  if (g_rainNow && device == g_device && state == D3DRS_ZWRITEENABLE) {
    g_rainWrite = value;
    value = FALSE;
  }
  if (g_leaveDepth && state == D3DRS_ZWRITEENABLE) {
    g_wantedWrite = value;
    value = TRUE;
  }
  if (state == D3DRS_AMBIENT && device == g_device && g_set.shader && g_set.lamps > 0) value = GoldenColor(value);
  if (state == D3DRS_FOGCOLOR && device == g_device && g_set.shader && !g_is11) {
    float c[3] = { (value >> 16 & 255) / 255.0f, (value >> 8 & 255) / 255.0f, (value & 255) / 255.0f };
    PaleFog(c);
    value = (value & 0xFF000000) | (DWORD)(c[0] * 255 + 0.5f) << 16 | (DWORD)(c[1] * 255 + 0.5f) << 8 | (DWORD)(c[2] * 255 + 0.5f);
  }
  return Hook_SetState(device, state, value);
}

// ================================================================ smoothing over time: each picture is moved by a part of a pixel
typedef HRESULT(WINAPI* SetTransformFn)(IDirect3DDevice9*, D3DTRANSFORMSTATETYPE, const D3DMATRIX*);
static SetTransformFn Hook_SetTransform = nullptr;
static bool g_moving = false;
// while the shadow of a person is drawn
bool g_ownProjection = false;
// in parts of the screen from -1 to 1
static float g_move[2] = {};
static D3DMATRIX g_moved{};
// as the game has set it last
static D3DMATRIX g_plain{};
static bool g_havePlain = false;
static HRESULT WINAPI SetTransform_h(IDirect3DDevice9* device, D3DTRANSFORMSTATETYPE state, const D3DMATRIX* m) {
  // only a camera, and not one that has been read back after it was moved
  if (device != g_device || state != D3DTS_PROJECTION || !m || !memcmp(m, &g_moved, sizeof(g_moved))) return Hook_SetTransform(device, state, m);
  if (m->m[2][3] != 1.0f || m->m[3][3] != 0.0f) {
    if (!g_ownProjection) g_havePlain = false;
    return Hook_SetTransform(device, state, m);
  }
  g_plain = *m;
  g_havePlain = true;
  if (!g_moving) return Hook_SetTransform(device, state, m);
  g_moved = *m;
  g_moved.m[2][0] += g_move[0];
  g_moved.m[2][1] += g_move[1];
  return Hook_SetTransform(device, state, &g_moved);
}
static float Halton(int i, int base) {
  float f = 1, r = 0;
  for (; i > 0; i /= base) {
    f /= base;
    r += f * (i % base);
  }
  return r;
}
// the camera of the last picture
static float g_earlier[3][4] = {};
static bool g_steadyOn = false;
static int g_turn = 0;

// ================================================================ relief
// The heights of a texture are made on the graphics card when it is seen for the first time. The renderer may put another picture into
// the same texture later, so they are made again from time to time, one texture in each picture
// source: the texture of the game itself, held as long as its heights are, or its address could belong to something else
struct Heights {
  unsigned madeAt = 0;
  int times = 0;
  IDirect3DTexture9 *source = nullptr, *texture = nullptr;
  UINT width = 0, height = 0;
  D3DFORMAT format = D3DFMT_UNKNOWN;
  unsigned seen = 0;
  bool useless = false;
};
static std::unordered_map<IDirect3DTexture9*, Heights> g_heights;
static std::vector<IDirect3DTexture9*> g_asked;
static unsigned g_picture = 0;
// DXVK takes a new pixel shader together with the fixed way for the vertices. Real Direct3D 9 does not
static bool g_fastRelief = false;
// what a surface looks like from close by: stone, soil, wood, plaster and cloth
static IDirect3DTexture9* g_detail[4] = {};
static bool g_noDetail = false;
static int g_detailKind = -1;
// 1 = the pictures lie in the world, 0 = on the thing
static float g_detailWorld = 0;
// the crown of a tree: its middle, seen from the camera, and its size. Then: a number of its own
static float g_crown[8] = {};
static float g_reliefRows[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
static float g_reliefDepth = 0, g_reliefSun[4] = { 0, 1, 0, 0 }, g_reliefLamp[4] = { 0, 0, 0, 1 }, g_reliefUp[4] = { 0, 1, 0, 0 };

// which texture of Direct3D belongs to which one of the game
static std::unordered_map<const void*, IDirect3DTexture9*> g_pictures;
static const void* g_pictureNow = nullptr;
static bool g_covered = false, g_turned = false;
void Post_Picture(const void* picture, bool covered, bool turned) {
  g_pictureNow = picture;
  g_covered = covered;
  g_turned = turned;
}
bool Post_HasRock() { return g_fastRelief && !g_is11 && !g_broken && g_device && g_vs && g_noise && g_depthSurface && g_set.rocks > 0; }
static IDirect3DTexture9* Loaded(const void* picture);
IDirect3DTexture9* Post_TextureOf(const void* picture, IDirect3DTexture9** heights) {
  const auto it = g_pictures.find(picture);
  // a part of a body without a known skin has a number instead of a picture (see g_keys in Wounds.cpp). There is nothing at that address
  if (it == g_pictures.end()) {
    *heights = nullptr;
    return g_is11 && (size_t)picture > 0xFFFF ? Loaded(picture) : nullptr;
  }
  // the heights keep a reference on it. Without them it may be gone
  const auto h = g_heights.find(it->second);
  if (h == g_heights.end() || !h->second.source) {
    g_pictures.erase(it);
    return nullptr;
  }
  h->second.seen = g_picture;
  *heights = h->second.texture;
  return it->second;
}
static IDirect3DTexture9* g_flat = nullptr;
// heights of something that has none (see PS_Height)
static IDirect3DTexture9* Even(IDirect3DTexture9*& one, DWORD color) {
  if (one || !g_device) return one;
  IDirect3DTexture9* memory = nullptr;
  if (FAILED(g_device->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &memory, nullptr))) return nullptr;
  D3DLOCKED_RECT r{};
  if (SUCCEEDED(memory->LockRect(0, &r, nullptr, 0))) {
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++) ((DWORD*)((BYTE*)r.pBits + y * r.Pitch))[x] = color;
    memory->UnlockRect(0);
  }
  if (SUCCEEDED(g_device->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &one, nullptr)) && FAILED(g_device->UpdateTexture(memory, one)))
    Drop(one);
  Drop(memory);
  return one;
}
IDirect3DTexture9* Post_Flat() { return Even(g_flat, 0x80808080); }
// For each set of slots that are empty DXVK builds all shaders again, and the game stands still for that long: with the first blow it was a second. So no slot is
// ever empty. Black is what an empty one gives as well
static IDirect3DTexture9* g_black = nullptr;
IDirect3DTexture9* Post_Blank() { return g_is11 ? nullptr : Even(g_black, 0xFF000000); }
static void FillSlots(DWORD last) {
  IDirect3DTexture9* const black = Post_Blank();
  if (!black) return;
  auto fill = [&](DWORD s) {
    IDirect3DBaseTexture9* t = nullptr;
    g_device->GetTexture(s, &t);
    if (t) t->Release();
    else g_device->SetTexture(s, black);
  };
  for (DWORD s = 1; s <= last; s++) fill(s);
  if (last == 15)
    for (DWORD s = D3DVERTEXTEXTURESAMPLER0; s <= D3DVERTEXTEXTURESAMPLER3; s++) fill(s);
}
static void DropHeights() {
  Drop(g_flat);
  Drop(g_black);
  g_pictures.clear();
  for (auto& h : g_heights) {
    Drop(h.second.texture);
    Drop(h.second.source);
  }
  g_heights.clear();
  for (auto*& t : g_asked) Drop(t);
  g_asked.clear();
}

typedef HRESULT(WINAPI* DrawFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT(WINAPI* DrawIndexedFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
static DrawFn Hook_Draw = nullptr;
static DrawIndexedFn Hook_DrawIndexed = nullptr;

// ================================================================ fewer pixels
// The world is drawn into a smaller picture, which is made large again at the end, in the way of FidelityFX Super Resolution 1 by AMD: along edges, not
// across them, and then sharpened. Texts and the bars of the game are drawn afterwards, in full size
typedef HRESULT(WINAPI* SetViewFn)(IDirect3DDevice9*, const D3DVIEWPORT9*);
typedef HRESULT(WINAPI* DrawUpFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
typedef HRESULT(WINAPI* DrawIndexedUpFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);
static SetViewFn Hook_SetView = nullptr;
static DrawUpFn Hook_DrawUp = nullptr;
static DrawIndexedUpFn Hook_DrawIndexedUp = nullptr;
static IDirect3DTexture9 *g_low = nullptr, *g_large = nullptr;
static IDirect3DSurface9 *g_lowSurface = nullptr, *g_lowDepth = nullptr, *g_fullTarget = nullptr, *g_fullDepth = nullptr;
static UINT g_lowSize[2] = {}, g_fullSize[2] = {};
static D3DFORMAT g_lowFormat = D3DFMT_UNKNOWN;
static bool g_scaled = false;
static void DropLow() {
  Drop(g_lowSurface);
  Drop(g_low);
  Drop(g_large);
  Drop(g_lowDepth);
  g_lowSize[0] = 0;
}
static HRESULT WINAPI SetView_h(IDirect3DDevice9* device, const D3DVIEWPORT9* v) {
  if (!g_scaled || !v || device != g_device || (v->X + v->Width <= g_lowSize[0] && v->Y + v->Height <= g_lowSize[1])) return Hook_SetView(device, v);
  IDirect3DSurface9* now = nullptr;
  device->GetRenderTarget(0, &now);
  const bool low = now == g_lowSurface;
  Drop(now);
  if (!low) return Hook_SetView(device, v);
  D3DVIEWPORT9 less = *v;
  auto fit = [](DWORD a, int i) { return (DWORD)((unsigned long long)a * g_lowSize[i] / g_fullSize[i]); };
  less.X = fit(v->X, 0);
  less.Y = fit(v->Y, 1);
  less.Width = std::max<DWORD>(fit(v->X + v->Width, 0) - less.X, 1);
  less.Height = std::max<DWORD>(fit(v->Y + v->Height, 1) - less.Y, 1);
  return Hook_SetView(device, &less);
}
// corners that the game has already put on the screen: their numbers are pixels of the full size
static bool OnScreenNow(IDirect3DDevice9* device) {
  DWORD fvf = 0;
  if (!g_scaled || device != g_device) return false;
  device->GetFVF(&fvf);
  return (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
}
static std::vector<BYTE> g_less;
static const void* Less(const void* from, UINT count, UINT stride) {
  g_less.resize(count * stride);
  memcpy(g_less.data(), from, g_less.size());
  const float sx = (float)g_lowSize[0] / g_fullSize[0], sy = (float)g_lowSize[1] / g_fullSize[1];
  for (UINT i = 0; i < count; i++) {
    float* p = (float*)&g_less[i * stride];
    p[0] = (p[0] + 0.5f) * sx - 0.5f;
    p[1] = (p[1] + 0.5f) * sy - 0.5f;
  }
  return g_less.data();
}
static UINT CornersOf(D3DPRIMITIVETYPE type, UINT count) {
  return type == D3DPT_TRIANGLELIST ? count * 3
         : type == D3DPT_LINELIST   ? count * 2
         : type == D3DPT_POINTLIST  ? count
         : type == D3DPT_LINESTRIP  ? count + 1
                                    : count + 2;
}
static HRESULT WINAPI DrawUp_h(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, UINT count, const void* points, UINT stride) {
  Touched(device);
  if (OnScreenNow(device)) points = Less(points, CornersOf(type, count), stride);
  // Numbers over the heads (other plugins draw them) are see-through and still write how far away they are: the mist would leave out a box around them
  if (device == g_device && count <= 2) {
    DWORD blend = 0, write = 0, fvf = 0;
    device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
    device->GetRenderState(D3DRS_ZWRITEENABLE, &write);
    device->GetFVF(&fvf);
    if (blend && write && (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW) {
      device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
      const HRESULT hr = Hook_DrawUp(device, type, count, points, stride);
      device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
      return hr;
    }
  }
  return Hook_DrawUp(device, type, count, points, stride);
}
static HRESULT WINAPI DrawIndexedUp_h(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, UINT lowest, UINT vertices, UINT count, const void* corners,
                                      D3DFORMAT format, const void* points, UINT stride) {
  Touched(device);
  if (OnScreenNow(device)) points = Less(points, lowest + vertices, stride);
  return Hook_DrawIndexedUp(device, type, lowest, vertices, count, corners, format, points, stride);
}
// the same from a buffer. False: draw it as it is
static bool DrawLess(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, bool indexed, INT base, UINT lowest, UINT vertices, UINT start, UINT count) {
  if (!OnScreenNow(device)) return false;
  IDirect3DVertexBuffer9* vb = nullptr;
  IDirect3DIndexBuffer9* ib = nullptr;
  UINT offset = 0, stride = 0;
  device->GetStreamSource(0, &vb, &offset, &stride);
  if (indexed) device->GetIndices(&ib);
  const UINT first = indexed ? base + lowest : start, many = indexed ? vertices : CornersOf(type, count);
  bool fine = vb && stride >= 16 && (!indexed || ib) && many > 0;
  void* p = nullptr;
  if (fine)
    fine = SUCCEEDED(vb->Lock(offset + first * stride, many * stride, &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) ||
           SUCCEEDED(vb->Lock(offset + first * stride, many * stride, &p, D3DLOCK_READONLY));
  if (fine) {
    const void* points = Less(p, many, stride);
    vb->Unlock();
    if (!indexed) fine = SUCCEEDED(Hook_DrawUp(device, type, count, points, stride));
    else {
      D3DINDEXBUFFER_DESC d{};
      ib->GetDesc(&d);
      const UINT wide = d.Format == D3DFMT_INDEX32 ? 4 : 2, all = CornersOf(type, count);
      static std::vector<DWORD> corners;
      corners.resize(all);
      fine = SUCCEEDED(ib->Lock(start * wide, all * wide, &p, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)) ||
             SUCCEEDED(ib->Lock(start * wide, all * wide, &p, D3DLOCK_READONLY));
      if (fine) {
        for (UINT i = 0; i < all; i++) corners[i] = (wide == 4 ? ((DWORD*)p)[i] : ((WORD*)p)[i]) - lowest;
        ib->Unlock();
        fine = SUCCEEDED(Hook_DrawIndexedUp(device, type, 0, many, count, corners.data(), D3DFMT_INDEX32, points, stride));
      }
    }
    device->SetStreamSource(0, vb, offset, stride);
    if (indexed) device->SetIndices(ib);
  }
  Drop(vb);
  Drop(ib);
  return fine;
}

// What the relief needs differs with the way in which a wall is drawn, and what is drawn without relief needs none of it.
// 0 = as the game wants it, 3 = only sharper, 1 = one texture, 2 = a texture and a light map: walls of caves and houses
struct Change {
  bool sampler;
  DWORD slot, state, before;
};
static std::vector<Change> g_changes;
static int g_kind = 0;
static void Kind(int kind);
// If the game changes such a setting itself, ours go away first. Or its new value would be replaced by an old one later
typedef HRESULT(WINAPI* SetStageFn)(IDirect3DDevice9*, DWORD, D3DTEXTURESTAGESTATETYPE, DWORD);
typedef HRESULT(WINAPI* SetSamplerFn)(IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD);
static SetStageFn Hook_SetStage = nullptr;
static SetSamplerFn Hook_SetSampler = nullptr;
static bool g_ownChange = false;
static HRESULT WINAPI SetStage_h(IDirect3DDevice9* device, DWORD slot, D3DTEXTURESTAGESTATETYPE state, DWORD value) {
  if (g_kind && !g_ownChange && device == g_device) Kind(0);
  return Hook_SetStage(device, slot, state, value);
}
static HRESULT WINAPI SetSampler_h(IDirect3DDevice9* device, DWORD slot, D3DSAMPLERSTATETYPE state, DWORD value) {
  if (g_kind && !g_ownChange && device == g_device) Kind(0);
  return Hook_SetSampler(device, slot, state, value);
}
static void Set(bool sampler, DWORD slot, DWORD state, DWORD value) {
  Change c{ sampler, slot, state, 0 };
  if (sampler) {
    g_device->GetSamplerState(slot, (D3DSAMPLERSTATETYPE)state, &c.before);
    if (c.before != value) g_device->SetSamplerState(slot, (D3DSAMPLERSTATETYPE)state, value);
  } else {
    g_device->GetTextureStageState(slot, (D3DTEXTURESTAGESTATETYPE)state, &c.before);
    if (c.before != value) g_device->SetTextureStageState(slot, (D3DTEXTURESTAGESTATETYPE)state, value);
  }
  if (c.before != value) g_changes.push_back(c);
}
static void Kind(int kind) {
  if (kind == g_kind) return;
  struct Own {
    Own() { g_ownChange = true; }
    ~Own() { g_ownChange = false; }
  } own;
  for (auto c = g_changes.rbegin(); c != g_changes.rend(); ++c) {
    if (c->sampler) g_device->SetSamplerState(c->slot, (D3DSAMPLERSTATETYPE)c->state, c->before);
    else g_device->SetTextureStageState(c->slot, (D3DTEXTURESTAGESTATETYPE)c->state, c->before);
  }
  g_changes.clear();
  g_kind = kind;
  if (!kind) return;
  // the game reads its textures in the simplest way, and ground that is seen at a flat angle turns into streaks
  // with fewer pixels the pictures would be read too coarsely
  const float closer = -0.35f + (g_scaled ? log2f((float)g_lowSize[0] / g_fullSize[0]) : 0);
  Set(true, 0, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC);
  Set(true, 0, D3DSAMP_MAXANISOTROPY, 16);
  Set(true, 0, D3DSAMP_MIPMAPLODBIAS, *(const DWORD*)&closer);
  if (kind == 3) return;
  // the place seen from the camera and the normal come as coordinates of textures that are not there
  const DWORD place = kind;
  Set(false, place, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEPOSITION | place);
  Set(false, place, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
  if (kind == 1) {
    Set(false, 2, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACENORMAL | 2);
    Set(false, 2, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
  }
  for (DWORD s : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) {
    Set(true, 0, s, D3DTADDRESS_WRAP);
    Set(true, 1, s, D3DTADDRESS_WRAP);
    if (kind == 2) Set(true, 2, s, D3DTADDRESS_CLAMP);
  }
  for (DWORD s : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER }) {
    Set(true, 1, s, D3DTEXF_LINEAR);
    if (kind == 2) Set(true, 2, s, s == D3DSAMP_MIPFILTER ? D3DTEXF_NONE : D3DTEXF_LINEAR);
  }
  Set(true, 1, D3DSAMP_MIPMAPLODBIAS, 0);
}

// the golden ratio: the noise of the next picture lies between that of the ones before
static void SetFrame() {
  const float frame[4] = { g_steadyOn ? fmodf(g_turn * 0.618034f, 1.0f) : 0, g_steadyOn ? 1.0f : 0.0f, 0, 0 };
  g_device->SetPixelShaderConstantF(71, frame, 1);
}
// The shader of the relief has to add the fog by itself. The game changes it between one thing and the next, so it is asked for each drawing:
// with the numbers of an earlier moment, rocks in the distance were black in the red sky of the evening
static void ReliefFog() {
  DWORD fog = 0, color = 0, start = 0, end = 0, way = 0;
  g_device->GetRenderState(D3DRS_RANGEFOGENABLE, &way);
  g_device->GetRenderState(D3DRS_FOGENABLE, &fog);
  g_device->GetRenderState(D3DRS_FOGCOLOR, &color);
  g_device->GetRenderState(D3DRS_FOGSTART, &start);
  g_device->GetRenderState(D3DRS_FOGEND, &end);
  const float numbers[8] = {
    (color >> 16 & 255) / 255.0f, (color >> 8 & 255) / 255.0f, (color & 255) / 255.0f, fog ? 1.0f : 0.0f, *(float*)&start, *(float*)&end, way ? 1.0f : 0.0f, 0
  };
  g_device->SetPixelShaderConstantF(60, numbers, 2);
  SetFrame();
}

static float g_stuff = 3;
void Post_Stuff(float kind) { g_stuff = kind; }
static void SetDetail(bool lit) {
  IDirect3DTexture9* const picture = g_detailKind >= 0 ? g_detail[g_detailKind] : nullptr;
  const float strength[4] = { picture ? g_set.detail : 0, g_detailWorld, 0, g_turned ? 1.0f : 0.0f };
  g_device->SetPixelShaderConstantF(74, strength, 1);
  if (picture) g_device->SetTexture(5, picture);
  // no moss on things that people carry or live with, and none on walls with a light map: those are inside
  const bool grows = (g_stuff == 0 || g_stuff == 5) && !lit;
  const float stuff[4] = { (float)g_stuff, g_set.materials, grows ? g_set.clutter * (g_detailWorld > 0 ? 1.0f : 0.8f) : 0, std::min(g_set.relief, 1.5f) };
  g_device->SetPixelShaderConstantF(89, stuff, 1);
}

// Plants get their corners moved by the wind. Direct3D would do the light, so the shader has to do that as well
static bool g_plant = false;
static float g_plantNumbers[8] = {};
bool Post_OwnWind() { return g_fastRelief && !g_is11 && !g_broken && g_device && g_vs && g_noise; }
void Post_Plant(const float at[4], float much, bool tree) {
  g_plant = at && Post_OwnWind();
  if (!g_plant) return;
  memcpy(g_plantNumbers, at, 16);
  g_plantNumbers[4] = std::min(g_set.wind, 2.0f);
  g_plantNumbers[5] = much;
  g_plantNumbers[6] = tree ? 1.0f : 0.0f;
  g_plantNumbers[7] = 0;
}
// once in each picture, before the world is drawn
static void PreparePlants(const Place& place) {
  g_device->SetTexture(D3DVERTEXTEXTURESAMPLER0, g_noise);
  for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(D3DVERTEXTEXTURESAMPLER0, a, D3DTADDRESS_WRAP);
  for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(D3DVERTEXTEXTURESAMPLER0, a, D3DTEXF_LINEAR);
  g_device->SetSamplerState(D3DVERTEXTEXTURESAMPLER0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  g_device->SetVertexShaderConstantF(33, place.world[0], 8);
  float feet[8][4] = {}, speed[8] = {};
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  Scene_Feet(at, feet, speed);
  g_device->SetVertexShaderConstantF(100, feet[0], 8);
  float light[2][4] = {};
  Scene_Light(light[0], light[1]);
  g_device->SetVertexShaderConstantF(124, light[0], 2);
}
static bool PlantShader(DWORD fvf, bool leaf) {
  const bool thing = fvf == (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
  if (!thing && fvf != (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1)) return false;
  D3DMATRIX w, v, p;
  g_device->GetTransform(D3DTS_WORLD, &w);
  g_device->GetTransform(D3DTS_VIEW, &v);
  g_device->GetTransform(D3DTS_PROJECTION, &p);
  float n[22][4] = {};
  memcpy(n[0], g_plantNumbers, 32);
  n[1][3] = leaf ? 1.0f : 0.0f;
  for (int c = 0; c < 3; c++)
    for (int r = 0; r < 4; r++)
      for (int k = 0; k < 4; k++) n[2 + c][r] += w.m[r][k] * v.m[k][c];
  for (int c = 0; c < 4; c++)
    for (int r = 0; r < 4; r++) n[5 + c][r] = p.m[r][c];
  UINT count = 9;
  if (thing) {
    count = 22;
    DWORD ambient = 0;
    D3DMATERIAL9 m{};
    g_device->GetRenderState(D3DRS_AMBIENT, &ambient);
    g_device->GetMaterial(&m);
    const float dark[3] = { (ambient >> 16 & 255) / 255.0f, (ambient >> 8 & 255) / 255.0f, (ambient & 255) / 255.0f };
    float sum[3] = { m.Emissive.r + m.Ambient.r * dark[0], m.Emissive.g + m.Ambient.g * dark[1], m.Emissive.b + m.Ambient.b * dark[2] };
    for (int i = 0; i < 4; i++) n[10 + i * 3][3] = -1;
    int used = 0;
    for (DWORD i = 0; i < 8 && used < 4; i++) {
      BOOL on = FALSE;
      D3DLIGHT9 l{};
      if (FAILED(g_device->GetLightEnable(i, &on)) || !on || FAILED(g_device->GetLight(i, &l))) continue;
      float *a = n[10 + used * 3], *b = n[11 + used * 3], *c = n[12 + used * 3];
      const bool far_ = l.Type == D3DLIGHT_DIRECTIONAL;
      const D3DVECTOR& at = far_ ? l.Direction : l.Position;
      // lights are given in the world of Direct3D, which is not that of the game
      const float length_ = far_ ? std::max(sqrtf(at.x * at.x + at.y * at.y + at.z * at.z), 0.001f) : 1;
      const float q[4] = { at.x / length_, at.y / length_, at.z / length_, far_ ? 0.0f : 1.0f };
      for (int k = 0; k < 3; k++) a[k] = q[0] * v.m[0][k] + q[1] * v.m[1][k] + q[2] * v.m[2][k] + q[3] * v.m[3][k];
      a[3] = far_ ? 1.0f : 0.0f;
      b[0] = l.Diffuse.r * m.Diffuse.r;
      b[1] = l.Diffuse.g * m.Diffuse.g;
      b[2] = l.Diffuse.b * m.Diffuse.b;
      b[3] = l.Range;
      c[0] = l.Attenuation0;
      c[1] = l.Attenuation1;
      c[2] = l.Attenuation2;
      sum[0] += l.Ambient.r * m.Ambient.r;
      sum[1] += l.Ambient.g * m.Ambient.g;
      sum[2] += l.Ambient.b * m.Ambient.b;
      used++;
    }
    for (int k = 0; k < 3; k++) n[9][k] = sum[k];
    n[9][3] = m.Diffuse.a;
  }
  g_device->SetVertexShaderConstantF(150, n[0], count);
  g_device->SetVertexShader(g_moreVs[thing ? VS_PLANT : VS_WORLDLEAF]);
  return true;
}

static bool g_body = false;
static void BindNoise();
// the pictures of the body that is drawn now, in their order
// what was drawn of this body so far, and which surface of the game that was
static std::vector<std::pair<IDirect3DTexture9*, const void*>> g_bodySeen;
void Post_NameBody(const void* name, int order, const void* picture) {
  if (g_bodySeen.empty()) return;
  // people are drawn with their head and their weapons, in any order. So the picture is found by its surface, and only without one by its number
  if (picture && !g_is11)
    for (const auto& s : g_bodySeen)
      if (s.second && Scene_IsOf(picture, s.second)) {
        g_pictures[name] = s.first;
        return;
      }
  static int told = 0;
  if (picture && !g_is11 && told++ < 5) Log("the picture %d of a body was not among the %d that were drawn", order, (int)g_bodySeen.size());
  if (order >= 1000) return;  // a head with the picture of a sword would be worse than one that waits
  g_pictures[name] = g_bodySeen[std::min<size_t>(order, g_bodySeen.size() - 1)].first;
}
bool Post_Knows(const void* name) { return g_pictures.count(name) != 0; }
// Ice and stains of blood as the painters of the game have made them. Not every game has all of them. mean: how light it is
static IDirect3DTexture9 *g_iceMap = nullptr, *g_stainMap = nullptr, *g_furMap = nullptr, *g_featherMap = nullptr;
static float g_gameMaps[4] = {}, g_furMeans[4] = {};
static bool g_gameMapsTried = false;
static IDirect3DTexture9* GameMap(const char* name, float* mean) {
  std::vector<unsigned char> all;
  if (!Game_Picture(name, all)) return nullptr;
  unsigned h[9];
  memcpy(h, all.data(), 36);
  const UINT kind = h[2], w = h[3], high = h[4], levels = h[5], block = kind == 10 ? 8 : 16;
  const D3DFORMAT format = kind == 10 ? D3DFMT_DXT1 : kind == 12 ? D3DFMT_DXT3 : kind == 14 ? D3DFMT_DXT5 : D3DFMT_UNKNOWN;
  if (format == D3DFMT_UNKNOWN || !levels || levels > 12 || w > 4096 || high > 4096) return nullptr;
  auto wide = [&](UINT size, UINT level) { return std::max((size >> level) + 3, 4u) / 4; };
  size_t need = 36;
  for (UINT l = 0; l < levels; l++) need += wide(w, l) * wide(high, l) * block;
  if (all.size() < need) return nullptr;
  IDirect3DTexture9 *memory = nullptr, *texture = nullptr;
  if (FAILED(g_device->CreateTexture(w, high, levels, 0, format, D3DPOOL_SYSTEMMEM, &memory, nullptr))) return nullptr;
  const BYTE* from = all.data() + 36;
  for (int l = (int)levels - 1; l >= 0; l--) {
    const UINT row = wide(w, l) * block, rows = wide(high, l);
    D3DLOCKED_RECT r{};
    if (SUCCEEDED(memory->LockRect(l, &r, nullptr, 0))) {
      for (UINT y = 0; y < rows; y++) memcpy((BYTE*)r.pBits + y * r.Pitch, from + y * row, row);
      memory->UnlockRect(l);
    }
    if (l == 0) {
      double sum = 0;
      for (UINT i = 0; i < row * rows; i += block)
        for (int k = 0; k < 2; k++) {
          WORD c;
          memcpy(&c, from + i + block - 8 + k * 2, 2);
          sum += (c >> 11) / 31.0 * 0.3 + (c >> 5 & 63) / 63.0 * 0.59 + (c & 31) / 31.0 * 0.11;
        }
      *mean = std::max((float)(sum / (row * rows / block * 2)), 0.05f);
    }
    from += row * rows;
  }
  if (SUCCEEDED(g_device->CreateTexture(w, high, levels, 0, format, D3DPOOL_DEFAULT, &texture, nullptr)) && FAILED(g_device->UpdateTexture(memory, texture)))
    Drop(texture);
  Drop(memory);
  Log("the picture %s of the game: %u x %u, mean %.2f", name, w, high, *mean);
  return texture;
}
// GD3D11 does not tell which of its textures belongs to which picture of the game. So the pictures of ground and rock are read from the files of the game,
// one at a time
static IDirect3DTexture9* Loaded(const void* picture) {
  static std::unordered_map<const void*, unsigned> tried;
  static unsigned last = 0;
  const auto t = tried.find(picture);
  if (last == g_picture || !picture || (t != tried.end() && g_picture - t->second < 3000)) return nullptr;
  last = g_picture;
  tried[picture] = g_picture;
  std::string name = Game_PictureName(picture);
  name = name.substr(0, name.find('.'));
  float mean = 0;
  IDirect3DTexture9* const texture = name.empty() ? nullptr : GameMap(name.c_str(), &mean);
  if (!texture) return nullptr;
  // belongs to its heights from now on
  Heights& h = g_heights[texture];
  h.source = texture;
  h.seen = g_picture;
  g_pictures[picture] = texture;
  texture->AddRef();
  g_asked.push_back(texture);
  return texture;
}
static void BindGameMaps() {
  if (!g_gameMapsTried) {
    g_gameMapsTried = true;
    float none = 0;
    for (const char* name : { "OW_ICEDRAGON_ICECAVEWALL_01", "GOL_ICE_BODY_V0" })
      if (!g_iceMap) g_iceMap = GameMap(name, &g_gameMaps[0]);
    g_stainMap = GameMap("OTDEBLOOD", &none);
    g_furMap = GameMap("WOL_BODY_V0", &g_furMeans[0]);
    g_featherMap = GameMap("HAR_WINGS_V0", &g_furMeans[1]);
    g_gameMaps[1] = g_iceMap ? 1.0f : 0.0f;
    g_gameMaps[2] = g_stainMap ? 1.0f : 0.0f;
  }
  for (DWORD s : { 14, 15 }) {
    g_device->SetTexture(s, s == 14 ? g_iceMap : g_stainMap);
    // turned around at its edge, or that would be a straight line across a body
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(s, a, D3DTADDRESS_MIRROR);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER }) g_device->SetSamplerState(s, a, D3DTEXF_LINEAR);
  }
  g_device->SetPixelShaderConstantF(125, g_gameMaps, 1);
}
// fur of the wolf and feathers of the harpy: all three games have them, and small animals look as if the same hand had painted them
bool Post_HasFur() { return g_furMap && g_featherMap; }
static void BindFur() {
  BindGameMaps();
  if (!Post_HasFur()) return;
  g_device->SetTexture(14, g_furMap);
  g_device->SetTexture(15, g_featherMap);
}
// The shader with the wounds is only for the hurt. After a world was loaded all bodies get it for a while: the picture is the same, and the driver
// prepares it then and not at the first blow of a fight
static int g_bodyHurt = 0, g_warm = 0;
static unsigned g_warmWorld = 0;
// the same for GD3D11, where the bodies ask before they are drawn
bool Post_BodyWarm11() {
  if (!g_is11) return false;
  if (g_warmWorld != Scene_Known()) {
    g_warmWorld = Scene_Known();
    g_warm = 300;
  }
  if (g_warm > 0) {
    g_warm--;
    return true;
  }
  return false;
}
static int BodyShader() {
  // The driver makes another version of a shader for each set of pictures that are there. So something is always there
  for (DWORD s : { 5, 9, 10 }) {
    IDirect3DBaseTexture9* t = nullptr;
    g_device->GetTexture(s, &t);
    if (t) t->Release();
    else g_device->SetTexture(s, g_noise);
  }
  FillSlots(8);
  // one shader for all of them: the other one was built when the first wound was there, in the middle of the blow
  static const bool two = GetEnvironmentVariableA("ZVISUALS_SKIN", nullptr, 0) > 0;
  if (!two) return BODY;
  if (g_warmWorld != Scene_Known()) {
    g_warmWorld = Scene_Known();
    g_warm = 300;
  }
  if (g_warm > 0) {
    g_warm--;
    return BODY;
  }
  return g_bodyHurt > 0 ? BODY : SKIN;
}
void Post_Body(int count, const float (*wounds)[4], bool dry, float person, const float* sky) {
  if (count >= 0) g_bodySeen.clear();
  Round_Wounds(count, wounds);
  g_body = count >= 0 && (Post_OwnWind() || (g_is11 && Ready() && g_noise));
  g_bodyHurt = count;
  if (!g_body) return;
  float n[25][4] = {};
  if (count > 0) memcpy(n[0], wounds, count * 48);
  // out of reach
  for (int i = count; i < 8; i++) n[i * 3][2] = -1e6f;
  n[24][0] = (float)count;
  n[24][1] = std::min(g_set.skin, 2.0f);
  n[24][2] = dry ? 1.0f : 0.0f;
  n[24][3] = person;
  g_device->SetPixelShaderConstantF(100, n[0], 25);
  const float none[4] = {};
  g_device->SetPixelShaderConstantF(126, sky ? sky : none, 1);
  // the driver makes another version of a shader when a picture is missing, so they are there from the start
  if (count > 0 || g_warm > 0) BindGameMaps();
  BindNoise();
}
float Post_WallPicture(IDirect3DTexture9* picture, bool turned, int grain) {
  D3DSURFACE_DESC d{};
  picture->GetLevelDesc(0, &d);
  const float size[4] = { (float)std::clamp<UINT>(std::max(d.Width, d.Height), 16, 512), 0, 0, 0 },
              detail[4] = { g_detail[grain] ? g_set.detail : 0, grain == 2 ? 2.0f : 1.0f, 0, turned ? 1.0f : 0.0f };
  g_device->SetPixelShaderConstantF(62, size, 1);
  g_device->SetPixelShaderConstantF(74, detail, 1);
  if (g_detail[grain]) g_device->SetTexture(5, g_detail[grain]);
  const float stuff[4] = { (float)grain, g_set.materials, grain == 0 ? g_set.clutter : 0, std::min(g_set.relief, 1.5f) };
  g_device->SetPixelShaderConstantF(89, stuff, 1);
  return size[0];
}
// Cliffs are drawn by the shader of the relief, with the numbers that the ground of the world had in this picture
static float g_worldGloss = 0, g_worldWet = 0;
void Post_Cliff(const Place& place) {
  if (g_is11) {
    float r[4];
    Post11_MadeOf(nullptr, false, r);
    g_worldGloss = r[2];
    g_worldWet = r[3];
  }
  float numbers[16] = { 1.9f * g_set.relief, 2600, g_worldGloss, g_worldWet };
  memcpy(numbers + 4, g_reliefSun, 16);
  memcpy(numbers + 8, g_reliefLamp, 16);
  memcpy(numbers + 12, g_reliefUp, 12);
  const float fog[8] = { place.above[0], place.above[1], place.above[2], 1, place.sea[1], place.sea[2], 1, 0 };
  g_device->SetPixelShaderConstantF(0, numbers, 4);
  g_device->SetPixelShaderConstantF(60, fog, 2);
  g_device->SetPixelShaderConstantF(72, g_crown, 2);
}
void Post_CliffEnd(const View& eye) { g_device->SetPixelShaderConstantF(3, &eye.nearest, 1); }
// true: the shader is set, and the drawing has to be followed by ReliefOff
static bool g_putPlant = false;
// what the game wanted: does it write distances
static DWORD g_putDepth = TRUE;
static IDirect3DTexture9 *g_around[2] = {}, *g_fogMap = nullptr;
static int g_aroundNow = 0;
static float g_aroundCenter[4] = {};
static IDirect3DBaseTexture9* g_put[3] = {};
static int g_putCount = 0;
static bool g_leafNow = false;
static bool ReliefOn() {
  DWORD blend = 0, test = 0, op = 0, next = 0, last = 0, fvf = 0;
  g_device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
  g_device->GetRenderState(D3DRS_ALPHATESTENABLE, &test);
  g_device->GetTextureStageState(0, D3DTSS_COLOROP, &op);
  g_device->GetTextureStageState(1, D3DTSS_COLOROP, &next);
  g_device->GetTextureStageState(2, D3DTSS_COLOROP, &last);
  g_device->GetFVF(&fvf);
  // solid, and one of two ways: picture x light, or (light map + light) x picture
  int kind = 0;
  bool leaf = false;
  if (test && g_fastRelief && (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZ && op == D3DTOP_MODULATE && next == D3DTOP_DISABLE) {
    kind = 1;
    leaf = true;
  }
  if (!blend && !test && (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZ) {
    if (op == D3DTOP_MODULATE && next == D3DTOP_DISABLE) kind = 1;
    else if (g_fastRelief && op == D3DTOP_ADD && next == D3DTOP_MODULATE && last == D3DTOP_DISABLE && (fvf & D3DFVF_TEXCOUNT_MASK) == D3DFVF_TEX2) kind = 2;
  }
  IDirect3DPixelShader9* shader = nullptr;
  if (kind) g_device->GetPixelShader(&shader);
  if (shader) {
    shader->Release();
    kind = 0;
  }
  IDirect3DBaseTexture9* base = nullptr;
  if (kind) g_device->GetTexture(kind - 1, &base);
  bool on = false;
  if (base && base->GetType() == D3DRTYPE_TEXTURE) {
    auto* texture = (IDirect3DTexture9*)base;
    g_leafNow = leaf;
    if (leaf) {
      Kind(1);
      g_putCount = 0;
      g_device->SetPixelShader(g_ps[LEAF]);
      ReliefFog();
      // trees are mixed with what is behind them: their edges are soft already
      const float edge[4] = { 0, 0, blend ? 0.0f : 1.0f, 0 };
      g_device->SetPixelShaderConstantF(74, edge, 1);
      g_putPlant = g_plant && PlantShader(fvf, true);
      if (g_plant) {
        g_device->GetRenderState(D3DRS_ZWRITEENABLE, &g_putDepth);
        if (!g_putDepth) Hook_SetState(g_device, D3DRS_ZWRITEENABLE, TRUE);
      }
      base->Release();
      return true;
    }
    D3DSURFACE_DESC d{};
    texture->GetLevelDesc(0, &d);
    Heights& h = g_heights[texture];
    if (!h.source) {
      texture->AddRef();
      h.source = texture;
    }
    if (g_pictureNow) g_pictures[g_pictureNow] = texture;
    if (g_body && g_bodySeen.size() < 16) g_bodySeen.push_back({ texture, g_is11 ? nullptr : Scene_SurfaceNow() });
    if (!h.texture || h.width != d.Width || h.height != d.Height || h.format != d.Format) {
      if (!h.useless && g_asked.size() < 64) {
        bool waits = false;
        for (auto* t : g_asked) waits |= t == texture;
        if (!waits) {
          texture->AddRef();
          g_asked.push_back(texture);
        }
      }
    } else if (g_covered) h.seen = g_picture;
    else {
      on = true;
      Kind(kind);
      g_putCount = kind + 1;
      for (int i = 0; i < g_putCount; i++) g_device->GetTexture(i, &g_put[i]);
      if (kind == 2) {
        g_device->SetTexture(2, g_put[0]);
        g_device->SetTexture(0, texture);
      }
      g_device->SetTexture(1, h.texture);
      g_device->SetPixelShader(g_ps[kind == 2 ? RELIEFLIT : g_fastRelief ? (g_body ? BodyShader() : RELIEFFAST) : RELIEF]);
      const float size[4] = { (float)std::clamp<UINT>(std::max(d.Width, d.Height), 16, 512), 0, 0, 0 };
      if (g_fastRelief) {
        g_device->SetPixelShaderConstantF(62, size, 1);
        ReliefFog();
        SetDetail(kind == 2);
      }
      // the trunk of a tree leans with it
      g_putPlant = g_plant && kind == 1 && (fvf & D3DFVF_NORMAL) && PlantShader(fvf, false);
    }
    h.seen = g_picture;
  }
  if (base) base->Release();
  if (!on) Kind(3);
  return on;
}
static void ReliefOff() {
  if (!g_putDepth) {
    Hook_SetState(g_device, D3DRS_ZWRITEENABLE, FALSE);
    g_putDepth = TRUE;
  }
  if (g_putPlant) {
    g_device->SetVertexShader(nullptr);
    g_putPlant = false;
  }
  g_device->SetPixelShader(nullptr);
  for (int i = 0; i < g_putCount; i++) {
    g_device->SetTexture(i, g_put[i]);
    if (g_put[i]) g_put[i]->Release();
    g_put[i] = nullptr;
  }
  g_putCount = 0;
}
// the same with finer triangles
static bool Rounded(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, bool indexed, INT base, UINT start, UINT count) {
  if (Round_Level() <= 0 || g_leafNow) return false;
  Cost work(COST_ROUND);
  const void *points = nullptr, *corners = nullptr;
  UINT many = 0, triangles = 0;
  if (!Round_Make(device, type, indexed, base, start, count, &points, &corners, &many, &triangles)) return false;
  // drawing from memory takes away what the game has set
  IDirect3DVertexBuffer9* vb = nullptr;
  IDirect3DIndexBuffer9* ib = nullptr;
  UINT offset = 0, stride = 0;
  device->GetStreamSource(0, &vb, &offset, &stride);
  device->GetIndices(&ib);
  // the inside of a torn body can be seen
  static const bool two_ = GetEnvironmentVariableA("ZVISUALS_SKIN", nullptr, 0) > 0;
  const bool torn = Round_Torn() || (two_ && g_body && (g_warm & 1));
  DWORD cull = D3DCULL_CCW;
  if (torn) {
    device->GetRenderState(D3DRS_CULLMODE, &cull);
    Hook_SetState(device, D3DRS_CULLMODE, D3DCULL_NONE);
  }
  const HRESULT hr = device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, many, triangles, corners, D3DFMT_INDEX32, points, 32);
  if (torn) Hook_SetState(device, D3DRS_CULLMODE, cull);
  // now and then once more as if it were torn, where nobody can see it: DXVK builds the shader for that now, and not in the middle of the first blow
  else if (g_body && !g_is11 && g_picture % 16 == 3) {
    RECT was{};
    const RECT none = { 0, 0, 0, 0 };
    DWORD scissor = FALSE;
    device->GetScissorRect(&was);
    device->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissor);
    device->GetRenderState(D3DRS_CULLMODE, &cull);
    device->SetScissorRect(&none);
    Hook_SetState(device, D3DRS_SCISSORTESTENABLE, TRUE);
    Hook_SetState(device, D3DRS_CULLMODE, D3DCULL_NONE);
    device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, many, triangles, corners, D3DFMT_INDEX32, points, 32);
    Hook_SetState(device, D3DRS_CULLMODE, cull);
    Hook_SetState(device, D3DRS_SCISSORTESTENABLE, scissor);
    device->SetScissorRect(&was);
  }
  device->SetStreamSource(0, vb, offset, stride);
  device->SetIndices(ib);
  Drop(vb);
  Drop(ib);
  return SUCCEEDED(hr);
}
static const Place* g_person = nullptr;

void Post_Person(bool on, const Place* place) { g_person = on && !g_is11 && !g_broken && g_device && g_vs ? place : nullptr; }
static HRESULT WINAPI Draw_h(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, UINT start, UINT count) {
  Touched(device);
  const bool world = device == g_device && (g_reliefDepth > 0 || g_person);
  Cost work(world ? COST_SURFACES : -1);
  const bool on = g_reliefDepth > 0 && device == g_device && ReliefOn();
  HRESULT hr = S_OK;
  if ((!on || !Rounded(device, type, false, 0, start, count)) && !DrawLess(device, type, false, 0, 0, 0, start, count)) {
    Cost game(-1);
    hr = Hook_Draw(device, type, start, count);
  }
  if (on) ReliefOff();
  if (g_person && device == g_device) {
    Cost sun(COST_SUN);
    if (Shadow_PersonBegin(device, *g_person)) {
      Hook_Draw(device, type, start, count);
      Shadow_PersonEnd(device);
    }
  }
  return hr;
}
static HRESULT WINAPI DrawIndexed_h(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, INT base, UINT lowest, UINT vertices, UINT start, UINT count) {
  Touched(device);
  const bool world = device == g_device && (g_reliefDepth > 0 || g_person);
  Cost work(world ? COST_SURFACES : -1);
  const bool on = g_reliefDepth > 0 && device == g_device && ReliefOn();
  HRESULT hr = S_OK;
  if ((!on || !Rounded(device, type, true, base, start, count)) && !DrawLess(device, type, true, base, lowest, vertices, start, count)) {
    Cost game(-1);
    hr = Hook_DrawIndexed(device, type, base, lowest, vertices, start, count);
  }
  if (on) ReliefOff();
  if (g_person && device == g_device) {
    Cost sun(COST_SUN);
    if (Shadow_PersonBegin(device, *g_person)) {
      Hook_DrawIndexed(device, type, base, lowest, vertices, start, count);
      Shadow_PersonEnd(device);
    }
  }
  return hr;
}
void Post_ReliefLight(const float sun[4], const float lamp[4], const float up[4]) {
  memcpy(g_reliefUp, up, 16);
  memcpy(g_reliefSun, sun, 16);
  memcpy(g_reliefLamp, lamp, 16);
}
static void PrepareSurfaces(const Place& place);
void Post_World(const Place& place) {
  if (Post_OwnWind()) PreparePlants(place);
  memcpy(g_reliefRows, place.world, 48);
  PrepareSurfaces(place);
  if (g_device && !g_broken && g_vs && g_set.detail > 0)
    for (int i = 0; i < 4; i++)
      if (!g_detail[i] && !g_noDetail) {
        const char name[] = { 'D', 'E', 'T', 'A', 'I', 'L', (char)('0' + i), 0 };
        g_detail[i] = Painted(g_device, name);
        g_noDetail |= !g_detail[i];
      }
}
// what the world needs for things that shine and for moss: the noise, and what has been seen around the camera
static void PrepareSurfaces(const Place& place) {
  if (!g_device || g_broken || !g_vs || !g_noise) return;
  FillSlots(15);
  BindNoise();
  const bool known = g_around[0] && g_aroundCenter[3] > 0;
  g_device->SetTexture(10, known ? g_around[g_aroundNow] : Post_Blank());
  g_device->SetSamplerState(10, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
  g_device->SetSamplerState(10, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
  for (auto f : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(10, f, D3DTEXF_LINEAR);
  g_device->SetSamplerState(10, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  const float at[4] = { g_aroundCenter[0], g_aroundCenter[1], g_aroundCenter[2], known ? 1.0f : 0.0f };
  g_device->SetPixelShaderConstantF(90, at, 1);
  g_device->SetPixelShaderConstantF(36, place.above, 1);
}
void Post_Surfaces11(const Place& place, IDirect3DTexture9* (&out)[5]) {
  memset(out, 0, sizeof(out));
  if (!Ready() || !g_noise) return;
  Post_World(place);
  const float light[12] = { g_reliefSun[0],  g_reliefSun[1],  g_reliefSun[2], g_reliefSun[3], g_reliefLamp[0], g_reliefLamp[1],
                            g_reliefLamp[2], g_reliefLamp[3], g_reliefUp[0],  g_reliefUp[1],  g_reliefUp[2],   0 };
  g_device->SetPixelShaderConstantF(1, light, 3);
  g_device->SetPixelShaderConstantF(33, g_reliefRows[0], 3);
  BindGameMaps();
  out[0] = g_detail[0] ? g_detail[0] : g_noise;
  out[1] = g_noise;
  out[2] = g_aroundCenter[3] > 0 ? g_around[g_aroundNow] : nullptr;
  out[3] = g_iceMap;
  out[4] = g_stainMap;
}
void Post_BodyNumbers11(float (*out)[4]) { g_device->GetPixelShaderConstantF(100, out[0], 27); }
bool Post_Material11(const void* picture, IDirect3DTexture9* texture, bool cut, int body, Material11& out) {
  if (g_set.relief <= 0 || !texture) return false;
  D3DSURFACE_DESC d{};
  texture->GetLevelDesc(0, &d);
  Heights& h = g_heights[texture];
  if (!h.source) {
    texture->AddRef();
    h.source = texture;
  }
  h.seen = g_picture;
  if (picture) g_pictures[picture] = texture;
  if (body && g_bodySeen.size() < 16) g_bodySeen.push_back({ texture, g_is11 ? nullptr : Scene_SurfaceNow() });
  if (!h.texture) {
    if (!h.useless && g_asked.size() < 64 && std::find(g_asked.begin(), g_asked.end(), texture) == g_asked.end()) {
      texture->AddRef();
      g_asked.push_back(texture);
    }
    return false;
  }
  // leaves and the like stay as GD3D11 draws them
  if (!Post11_MadeOf(picture, body != 0, out.numbers[3])) return false;
  out.detail = g_detailKind >= 0 ? g_detail[g_detailKind] : nullptr;
  out.heights = h.texture;
  const float size[4] = { (float)std::clamp<UINT>(std::max(d.Width, d.Height), 16, 512), 0, 0, 0 },
              detail[4] = { out.detail ? g_set.detail : 0, g_detailWorld, 0, 0 };
  const float stuff[4] = { g_stuff, g_set.materials, g_stuff == 0 || g_stuff == 5 ? g_set.clutter * (g_detailWorld > 0 ? 1.0f : 0.8f) : 0,
                           std::min(g_set.relief, 1.5f) };
  memcpy(out.numbers[0], size, 16);
  memcpy(out.numbers[1], detail, 16);
  memcpy(out.numbers[2], stuff, 16);
  Post_Material11Shader(cut, body, out);
  return out.shader != nullptr;
}
void Post_Material11Shader(bool cut, int body, Material11& out) { out.shader = g_ps[body == 2 ? BODY : body ? SKIN : cut ? RELIEFLIT : RELIEF]; }
void Post_Detail(int kind, bool world) {
  g_detailKind = kind;
  g_detailWorld = kind == 2 ? 2.0f : world ? 1.0f : 0.0f;
}
void Post_Crown(const float* crown) {
  if (crown) memcpy(g_crown, crown, 32);
  else memset(g_crown, 0, 32);
}
void Post_Relief(float depth, float gloss, float wet) {
  if (g_is11 || g_broken || !g_device || !g_vs || !g_depthSurface) depth = 0;
  const bool was = g_reliefDepth > 0, on = depth > 0;
  g_reliefDepth = depth;
  // only the world has pictures
  if (on && g_pictureNow) {
    g_worldGloss = gloss;
    g_worldWet = wet;
  }
  if (on) {
    const float numbers[16] = { depth,           2600,
                                gloss,           wet,
                                g_reliefSun[0],  g_reliefSun[1],
                                g_reliefSun[2],  g_reliefSun[3],
                                g_reliefLamp[0], g_reliefLamp[1],
                                g_reliefLamp[2], g_reliefLamp[3],
                                g_reliefUp[0],   g_reliefUp[1],
                                g_reliefUp[2],   0 };
    g_device->SetPixelShaderConstantF(0, numbers, 4);
    g_device->SetPixelShaderConstantF(33, g_reliefRows[0], 3);
    g_device->SetPixelShaderConstantF(72, g_crown, 2);
    if (!was) {
      for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(5, a, D3DTADDRESS_WRAP);
      for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER }) g_device->SetSamplerState(5, a, D3DTEXF_LINEAR);
    }
  }
  if (!on && was) Kind(0);
}

// People and things get their light from Direct3D, partly without our shader. Red lamps are made golden there as well (see Golden in the shader)
typedef HRESULT(WINAPI* SetLightFn)(IDirect3DDevice9*, DWORD, const D3DLIGHT9*);
typedef HRESULT(WINAPI* SetMaterialFn)(IDirect3DDevice9*, const D3DMATERIAL9*);
static SetLightFn Hook_SetLight = nullptr;
static SetMaterialFn Hook_SetMaterial = nullptr;
static void Golden(D3DCOLORVALUE& c) {
  const float red = std::clamp((c.r - 3 * std::max(c.b, c.g * 0.45f)) / std::max(c.r, 0.02f) * 2.5f, 0.0f, 1.0f);
  c.g += (std::max(c.g, c.r * 0.52f) - c.g) * red;
  c.b += (std::max(c.b, c.r * 0.17f) - c.b) * red;
  c.r *= 1 - 0.10f * red;
}
static DWORD GoldenColor(DWORD c) {
  D3DCOLORVALUE v{ (c >> 16 & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c & 255) / 255.0f, 1 };
  Golden(v);
  return (c & 0xFF000000) | (DWORD)(v.r * 255 + 0.5f) << 16 | (DWORD)(v.g * 255 + 0.5f) << 8 | (DWORD)(v.b * 255 + 0.5f);
}
static bool IsGolden(IDirect3DDevice9* device) { return device == g_device && g_set.shader && g_set.lamps > 0; }
static HRESULT WINAPI SetLight_h(IDirect3DDevice9* device, DWORD index, const D3DLIGHT9* light) {
  if (!light || !IsGolden(device)) return Hook_SetLight(device, index, light);
  D3DLIGHT9 l = *light;
  Golden(l.Diffuse);
  Golden(l.Ambient);
  return Hook_SetLight(device, index, &l);
}
static HRESULT WINAPI SetMaterial_h(IDirect3DDevice9* device, const D3DMATERIAL9* material) {
  if (!material || !IsGolden(device)) return Hook_SetMaterial(device, material);
  D3DMATERIAL9 m = *material;
  Golden(m.Ambient);
  Golden(m.Emissive);
  return Hook_SetMaterial(device, &m);
}

// the game gets its own picture back, without ours
static void ScaleOff() {
  if (!g_scaled) return;
  g_scaled = false;
  if (g_device) {
    g_device->SetRenderTarget(0, g_fullTarget);
    g_device->SetDepthStencilSurface(g_fullDepth);
  }
  Drop(g_fullTarget);
  Drop(g_fullDepth);
}
// Everything that the device is set to, kept aside. Making such a block anew several times in each picture takes the processor longer than filling one that is there
static IDirect3DStateBlock9* g_kept = nullptr;
static bool g_keptBusy = false;
static bool Keep(IDirect3DStateBlock9** out) {
  if (g_is11 || g_keptBusy) return SUCCEEDED(g_device->CreateStateBlock(D3DSBT_ALL, out));
  if (!g_kept ? FAILED(g_device->CreateStateBlock(D3DSBT_ALL, &g_kept)) : FAILED(g_kept->Capture())) {
    Drop(g_kept);
    return SUCCEEDED(g_device->CreateStateBlock(D3DSBT_ALL, out));
  }
  g_keptBusy = true;
  *out = g_kept;
  return true;
}
static void Back(IDirect3DStateBlock9*& block) {
  if (!block) return;
  block->Apply();
  if (block == g_kept) {
    g_keptBusy = false;
    block = nullptr;
  } else Drop(block);
}
static void DropAsks();
static void DropTextures() {
  if (!g_keptBusy) Drop(g_kept);
  DropAsks();
  g_sameDepth = false;
  if (g_depthSurface && g_device) {
    IDirect3DSurface9* now = nullptr;
    g_device->GetDepthStencilSurface(&now);
    if (now == g_depthSurface) Hook_SetDepth(g_device, g_gameDepth);
    Drop(now);
  }
  g_depthFresh = false;
  g_watchDepth = g_depthKept = g_elsewhere = false;
  Drop(g_depthSurface);
  Drop(g_depth);
  Drop(g_gameDepth);
  Drop(g_manySamples);
  for (auto t :
       { &g_wet,     &g_marksMap, &g_around[0], &g_around[1], &g_copy,      &g_smooth,    &g_small[0],  &g_small[1],   &g_corner[0], &g_corner[1], &g_ground,
         &g_bottom,  &g_dist,     &g_clouds,    &g_half,      &g_iceMap,    &g_stainMap,  &g_furMap,    &g_featherMap, &g_noise,     &g_air,       &g_fire[0],
         &g_fire[1], &g_meter[0], &g_meter[1],  &g_steady[0], &g_steady[1], &g_detail[0], &g_detail[1], &g_detail[2],  &g_detail[3] })
    Drop(*t);
  g_gameMapsTried = false;
  g_size = {};
  DropHeights();
  Shadow_Drop();
  Grass_Drop();
  Litter_Drop();
  Clutter_Drop();
  Marks_Drop();
  Dents_Drop();
  Waves_Drop();
  Ground_Drop();
  Pieces_Drop();
  Drop(g_fogMap);
  Rock_Drop();
  Buffers_Drop();
  Sparks_Drop();
  g_sunMap = g_sunMapFar = nullptr;
  Profile_Drop();
}

void Post_Free() { DropTextures(); }

typedef HRESULT(WINAPI* SceneFn)(IDirect3DDevice9*);
typedef HRESULT(WINAPI* ResetFn)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
typedef HRESULT(WINAPI* ResetExFn)(IDirect3DDevice9Ex*, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*);
static SceneFn Hook_BeginScene = nullptr;
static ResetFn Hook_Reset = nullptr;
static ResetExFn Hook_ResetEx = nullptr;

static HRESULT WINAPI BeginScene_h(IDirect3DDevice9* device) {
  if (g_device != device) {
    ScaleOff();
    DropTextures();
    DropLow();
    Drop(g_vs);
    for (auto& v : g_moreVs) Drop(v);
    Drop(g_layout);
    for (auto& p : g_ps) Drop(p);
    g_device = device;
  }
  return Hook_BeginScene(device);
}
// textures in video memory have to be gone before the device can change its size
static HRESULT WINAPI Reset_h(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* p) {
  if (device == g_device) {
    ScaleOff();
    DropTextures();
    DropLow();
  }
  return Hook_Reset(device, p);
}
static HRESULT WINAPI ResetEx_h(IDirect3DDevice9Ex* device, D3DPRESENT_PARAMETERS* p, D3DDISPLAYMODEEX* m) {
  if (device == g_device) {
    ScaleOff();
    DropTextures();
    DropLow();
  }
  return Hook_ResetEx(device, p, m);
}

// the picture is finished: what comes until the next one begins is waiting, and then the game thinks. One way of showing it may call another
typedef HRESULT(WINAPI* PresentFn)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT(WINAPI* PresentExFn)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
typedef HRESULT(WINAPI* PresentChainFn)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
static PresentFn Hook_Present = nullptr;
static PresentExFn Hook_PresentEx = nullptr;
static PresentChainFn Hook_PresentChain = nullptr;
static int g_presenting = 0;
struct Presenting {
  Presenting() {
    if (!g_presenting++ && g_costing) Profile_Mark("interface");
  }
  ~Presenting() {
    if (!--g_presenting && g_costing) Profile_Mark("wait");
  }
};
static HRESULT WINAPI Present_h(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) {
  Presenting p;
  return Hook_Present(d, a, b, w, r);
}
static HRESULT WINAPI PresentEx_h(IDirect3DDevice9Ex* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r, DWORD f) {
  Presenting p;
  return Hook_PresentEx(d, a, b, w, r, f);
}
static HRESULT WINAPI PresentChain_h(IDirect3DSwapChain9* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r, DWORD f) {
  Presenting p;
  return Hook_PresentChain(d, a, b, w, r, f);
}

static void FindDevice() {
  g_searched = true;
  if ((g_is11 = Post11_Here())) {
    g_device = Post11_Device();
    if (!g_device) return;
    // this device is nobody else's: what would be hooked is called directly
    void** f = *(void***)g_device;
    Hook_BeginScene = (SceneFn)f[41];
    Hook_SetDepth = (SetDepthFn)f[39];
    Hook_Clear = (ClearFn)f[43];
    Hook_SetState = (SetStateFn)f[57];
    g_fastRelief = true;
    g_reverse[0] = g_reverse[1] = 1;
    return;
  }
  HMODULE owner = nullptr;
  std::string name;
  HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
  MODULEENTRY32 m{ sizeof(m) };
  // the renderer's own one before the one of Windows
  for (BOOL ok = Module32First(list, &m); ok; ok = Module32Next(list, &m)) {
    if (!GetProcAddress(m.hModule, "Direct3DCreate9")) continue;
    if (!owner || _stricmp(m.szModule, "d3d9.dll") != 0) {
      owner = m.hModule;
      name = m.szModule;
    }
  }
  CloseHandle(list);
  if (!owner) {
    Log("no Direct3D 9 here: no shader. The light of the nights works anyway");
    return;
  }

  auto create = (IDirect3D9 * (WINAPI*)(UINT)) GetProcAddress(owner, "Direct3DCreate9");
  IDirect3D9* d3d = create(D3D_SDK_VERSION);
  HWND window = CreateWindowExA(0, "STATIC", "", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, nullptr, nullptr);
  D3DPRESENT_PARAMETERS p{};
  p.Windowed = TRUE;
  p.SwapEffect = D3DSWAPEFFECT_DISCARD;
  p.hDeviceWindow = window;
  p.BackBufferWidth = p.BackBufferHeight = 16;
  p.BackBufferFormat = D3DFMT_X8R8G8B8;
  IDirect3DDevice9* device = nullptr;
  HRESULT hr =
      d3d ? d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE | D3DCREATE_NOWINDOWCHANGES, &p, &device)
          : E_FAIL;
  if (SUCCEEDED(hr)) {
    void** f = *(void***)device;
    auto hook = [](void* at, auto* to) { return *Union::CreateHook(at, to, Union::HookType::Hook_Detours); };
    Hook_Reset = hook(f[16], &Reset_h);
    Hook_BeginScene = hook(f[41], &BeginScene_h);
    Hook_SetDepth = hook(f[39], &SetDepth_h);
    Hook_Clear = hook(f[43], &Clear_h);
    Hook_SetState = hook(f[57], &SetState_h);
    Hook_SetTransform = hook(f[44], &SetTransform_h);
    Hook_Draw = hook(f[81], &Draw_h);
    Hook_SetView = hook(f[47], &SetView_h);
    Hook_DrawUp = hook(f[83], &DrawUp_h);
    Hook_DrawIndexedUp = hook(f[84], &DrawIndexedUp_h);
    Hook_SetLight = hook(f[51], &SetLight_h);
    Hook_SetMaterial = hook(f[49], &SetMaterial_h);
    Hook_SetStage = hook(f[67], &SetStage_h);
    Hook_SetSampler = hook(f[69], &SetSampler_h);
    Hook_DrawIndexed = hook(f[82], &DrawIndexed_h);
    Hook_Present = hook(f[17], &Present_h);
    IDirect3DSwapChain9* chain = nullptr;
    if (SUCCEEDED(device->GetSwapChain(0, &chain)) && chain) {
      Hook_PresentChain = hook((*(void***)chain)[3], &PresentChain_h);
      chain->Release();
    }
    IDirect3DDevice9Ex* ex = nullptr;
    if (SUCCEEDED(device->QueryInterface(__uuidof(IDirect3DDevice9Ex), (void**)&ex))) {
      Hook_ResetEx = hook((*(void***)ex)[132], &ResetEx_h);
      Hook_PresentEx = hook((*(void***)ex)[121], &PresentEx_h);
      ex->Release();
    }
  }
  Log("Direct3D 9 is in %s, second device: %08lX", name.c_str(), hr);
  g_fastRelief = _strnicmp(name.c_str(), "dxvk", 4) == 0 && GetEnvironmentVariableA("ZVISUALS_SLOW", nullptr, 0) == 0;
  Drop(device);
  Drop(d3d);
  DestroyWindow(window);
}

static bool Fail(const char* what, HRESULT hr) {
  Log("!!! the shader is off: %s (%08lX)", what, hr);
  g_broken = true;
  return false;
}

std::string ShaderSource() {
  char exe[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  HMODULE module = nullptr;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&ShaderSource, &module);
  // 10 = RT_RCDATA
  const HRSRC found = FindResourceA(module, "SHADER", MAKEINTRESOURCEA(10));
  const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
  std::string path = exe, source;
  if (loaded) source.assign((const char*)LockResource(loaded), SizeofResource(module, found));
  path = path.substr(0, path.find_last_of("/\\") + 1) + "zVisuals.hlsl";
  std::ifstream file(path, std::ios::binary);
  if (file) {
    source.assign(std::istreambuf_iterator<char>(file), {});
    Log("shader from %s", path.c_str());
  }
  return source;
}

// Compiling takes up to fifteen seconds on one core. Several threads do it while the game starts, and the result is kept in a file, so that
// from the second start on nothing has to be compiled at all
struct Code {
  std::vector<BYTE> bytes;
  HRESULT hr = E_FAIL;
  std::string errors;
};
static const int kAll = SHADERS + 1 + MORE_VS;
static Code g_code[kAll];
static HANDLE g_compiler = nullptr;
static std::string g_vertexSource;
static std::string g_source;
static pD3DCompile g_compile = nullptr;
static volatile LONG g_nextCode = -1;

static std::string CachePath() {
  char exe[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  const std::string s = exe;
  return s.substr(0, s.find_last_of("/\\") + 1) + "zVisuals.cache";
}
// What one shader is made of: itself and everything that it uses, and what that uses. The source is cut into its functions and declarations. So a change of
// one shader does not compile the others again. The version is a part of the key: a new one never takes anything from an old file
struct Part {
  std::vector<std::string> names, words;
  unsigned long long hash;
};
static std::vector<Part> g_parts;
static unsigned long long g_common = 0;
static unsigned long long Fnv(unsigned long long h, const char* p, size_t n) {
  for (size_t i = 0; i < n; i++) h = (h ^ (BYTE)p[i]) * 1099511628211ull;
  return h;
}
static void CutSource() {
  const std::string& s = g_source;
  g_parts.clear();
  g_common = Fnv(14695981039346656037ull, ZV_VERSION, strlen(ZV_VERSION));
  Part part{ {}, {}, 14695981039346656037ull };
  int braces = 0, round_ = 0;
  // in a value, up to the next comma: there nothing gets a name
  bool value = false, any = false;
  auto done = [&] {
    if (any) g_parts.push_back(part);
    part = { {}, {}, 14695981039346656037ull };
    value = false;
    any = false;
    round_ = 0;
  };
  auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  for (size_t i = 0; i < s.size();) {
    const char c = s[i];
    if (space(c)) {
      i++;
      continue;
    }
    if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
      while (i < s.size() && s[i] != '\n') i++;
      continue;
    }
    if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
      i = s.find("*/", i);
      i = i == std::string::npos ? s.size() : i + 2;
      continue;
    }
    // conditions and macros count for all
    if (c == '#') {
      const size_t from = i;
      while (i < s.size() && s[i] != '\n') i++;
      g_common = Fnv(g_common, s.data() + from, i - from);
      continue;
    }
    any = true;
    if (isalpha((BYTE)c) || c == '_') {
      const size_t from = i;
      while (i < s.size() && (isalnum((BYTE)s[i]) || s[i] == '_')) i++;
      std::string word = s.substr(from, i - from);
      part.hash = Fnv(part.hash, word.c_str(), word.size() + 1);
      size_t k = i;
      while (k < s.size() && space(s[k])) k++;
      const char next = k < s.size() ? s[k] : 0;
      if (!braces && !round_ && !value && word != "register" &&
          (strchr("([:;,=", next) || (next == '{' && !part.words.empty() && part.words.back() == "struct")))
        part.names.push_back(word);
      part.words.push_back(std::move(word));
      continue;
    }
    part.hash = Fnv(part.hash, &c, 1);
    i++;
    if (c == '{') braces++;
    else if (c == '}') {
      if (--braces <= 0) {
        braces = 0;
        done();
      }
    } else if (c == '(' || c == '[') round_++;
    else if (c == ')' || c == ']') round_--;
    else if (c == '=' && !braces && !round_) value = true;
    else if (c == ',' && !braces && !round_) value = false;
    else if (c == ';' && !braces) done();
  }
  done();
}
static unsigned long long Fingerprint(int code) {
  const char* name = code < SHADERS ? kPixelShaders[code] : kVertexShaders[code - SHADERS];
  static std::unordered_map<std::string, std::vector<int>> where;
  if (where.empty())
    for (size_t i = 0; i < g_parts.size(); i++)
      for (const std::string& n : g_parts[i].names) where[n].push_back((int)i);
  std::vector<char> in(g_parts.size(), 0);
  std::vector<int> open;
  auto use = [&](const std::string& word) {
    const auto it = where.find(word);
    if (it != where.end())
      for (int i : it->second)
        if (!in[i]) {
          in[i] = 1;
          open.push_back(i);
        }
  };
  use(name);
  while (!open.empty()) {
    const int i = open.back();
    open.pop_back();
    for (const std::string& w : g_parts[i].words) use(w);
  }
  unsigned long long h = Fnv(g_common, name, strlen(name) + 1);
  h = Fnv(h, code < SHADERS ? "p" : "v", 1);
  for (size_t i = 0; i < in.size(); i++)
    if (in[i]) h = Fnv(h, (const char*)&g_parts[i].hash, 8);
  return h;
}
static unsigned long long g_keys[kAll];
// For Direct3D 11 the text of each shader is made anew. Two of the numbers mean something else there: the shaders that take the place of those of GD3D11
static bool g_code11 = false;
static std::string g_text11[kAll];
static const char* EntryOf(int i) {
  return g_code11 && (i == RELIEF || i == RELIEFLIT) ? "PS_ReliefFast" : i < SHADERS ? kPixelShaders[i] : kVertexShaders[i - SHADERS];
}
static bool Needed(int i) { return !g_code11 || (i != LEAF && i != SHADERS + 1 + VS_PLANT && i != SHADERS + 1 + VS_WORLDLEAF); }
static Source11::Kind KindOf(int i) {
  switch (i) {
    case GRASS:
    case LITTER:
    case CLUTTER:
    case RELIEFFAST:
    case WALL:
    case PIECE:
    case CRYSTAL: return Source11::SOLID;
    case RELIEF:
    case BODY:
    case SKIN: return Source11::GAME;
    case RELIEFLIT: return Source11::GAME_CUT;
  }
  return Source11::PLAIN;
}
static const char kCacheHead[8] = { 'z', 'V', 'i', 's', 'u', 'a', 'l', '2' };
// how many are still missing
static int ReadCache() {
  std::unordered_map<unsigned long long, int> wanted;
  int needed = 0;
  for (int i = 0; i < kAll; i++)
    if (Needed(i)) {
      wanted[g_keys[i]] = i;
      needed++;
    }
  std::ifstream in(CachePath(), std::ios::binary);
  char head[8] = {};
  int found = 0;
  if (in.read(head, 8) && !memcmp(head, kCacheHead, 8))
    for (;;) {
      unsigned long long key = 0;
      unsigned size = 0;
      if (!in.read((char*)&key, 8) || !in.read((char*)&size, 4) || size < 8 || size > 1 << 20) break;
      std::vector<BYTE> bytes(size);
      if (!in.read((char*)bytes.data(), size)) break;
      const auto it = wanted.find(key);
      if (it == wanted.end() || SUCCEEDED(g_code[it->second].hr)) continue;
      g_code[it->second].bytes = std::move(bytes);
      g_code[it->second].hr = S_OK;
      found++;
    }
  return needed - found;
}
static void WriteCache() {
  for (int i = 0; i < kAll; i++)
    if (Needed(i) && FAILED(g_code[i].hr)) return;
  std::ofstream out(CachePath(), std::ios::binary | std::ios::trunc);
  out.write(kCacheHead, 8);
  for (int i = 0; i < kAll; i++)
    if (Needed(i)) {
      const unsigned size = (unsigned)g_code[i].bytes.size();
      out.write((const char*)&g_keys[i], 8);
      out.write((const char*)&size, 4);
      out.write((const char*)g_code[i].bytes.data(), size);
    }
}
static DWORD WINAPI CompileSome(void*) {
  for (LONG i; (i = InterlockedIncrement(&g_nextCode)) < kAll;) {
    Code& c = g_code[i];
    if (SUCCEEDED(c.hr) || !Needed(i)) continue;
    // level 3 needs more registers for the wounds than there are
    ID3DBlob *blob = nullptr, *errors = nullptr;
    const std::string& source = i < SHADERS ? g_source : g_vertexSource;
    if (g_code11)
      c.hr = g_compile(g_text11[i].data(), g_text11[i].size(), "zVisuals.hlsl", nullptr, nullptr, EntryOf(i), i < SHADERS ? "ps_5_0" : "vs_5_0",
                       D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
    else
      c.hr = g_compile(source.data(), source.size(), "zVisuals.hlsl", nullptr, nullptr, i < SHADERS ? kPixelShaders[i] : kVertexShaders[i - SHADERS],
                       i == RELIEF   ? "ps_2_a"
                       : i < SHADERS ? "ps_3_0"
                                     : "vs_3_0",
                       i == BODY ? D3DCOMPILE_OPTIMIZATION_LEVEL1 : D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
    if (SUCCEEDED(c.hr) && blob) c.bytes.assign((BYTE*)blob->GetBufferPointer(), (BYTE*)blob->GetBufferPointer() + blob->GetBufferSize());
    if (FAILED(c.hr) && errors) c.errors = (const char*)errors->GetBufferPointer();
    Drop(blob);
    Drop(errors);
  }
  return 0;
}
static DWORD WINAPI CompileAll(void*) {
  const ULONGLONG start = GetTickCount64();
  g_code11 = Post11_Here();
  g_source = ShaderSource();
  // the first four textures of a vertex shader have other numbers
  g_vertexSource = "#define VERTEX\n" + g_source;
  if (g_code11) {
    Source11::Read(g_source);
    for (int i = 0; i < kAll; i++)
      if (Needed(i)) {
        g_text11[i] = Source11::Make(EntryOf(i), i >= SHADERS, KindOf(i));
        g_keys[i] = Fnv(Fnv(11, ZV_VERSION, strlen(ZV_VERSION)), g_text11[i].data(), g_text11[i].size());
      }
  } else {
    CutSource();
    for (int i = 0; i < kAll; i++) g_keys[i] = Fingerprint(i);
  }
  const int missing = ReadCache();
  if (!missing) {
    Log("shaders: from the file, %u ms", (unsigned)(GetTickCount64() - start));
    return 0;
  }
  HMODULE dll = LoadLibraryA("d3dcompiler_47.dll");
  g_compile = dll ? (pD3DCompile)GetProcAddress(dll, "D3DCompile") : nullptr;
  if (!g_compile) {
    for (Code& c : g_code)
      if (FAILED(c.hr)) { c.errors = "d3dcompiler_47.dll is missing"; }
    return 0;
  }
  SYSTEM_INFO info{};
  GetSystemInfo(&info);
  // not more: each one needs tens of MB while the world is being loaded, and what lies between them breaks the 2 or 4 GB into small pieces
  const int count = std::clamp((int)info.dwNumberOfProcessors - 2, 1, 4);
  HANDLE threads[8] = {};
  for (int i = 0; i < count; i++) threads[i] = CreateThread(nullptr, 16 << 20, CompileSome, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
  for (int i = 0; i < count; i++)
    if (threads[i]) {
      WaitForSingleObject(threads[i], INFINITE);
      CloseHandle(threads[i]);
    }
  // what no thread could be made for
  CompileSome(nullptr);
  WriteCache();
  // give back what the compiler had
  g_compile = nullptr;
  FreeLibrary(dll);
  HeapCompact(GetProcessHeap(), 0);
  Log("shaders: %d of %d compiled by %d threads, %u ms", missing, kAll, count, (unsigned)(GetTickCount64() - start));
  return 0;
}
void Post_Start() { g_compiler = CreateThread(nullptr, 16 << 20, CompileAll, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr); }

static bool Compile() {
  if (g_compiler) {
    WaitForSingleObject(g_compiler, INFINITE);
    CloseHandle(g_compiler);
    g_compiler = nullptr;
  }
  // the renderer came later than this plugin
  if (g_code11 != g_is11) {
    for (Code& c : g_code) c = {};
    g_nextCode = -1;
    CompileAll(nullptr);
  }
  for (int i = 0; i < kAll; i++)
    if (Needed(i)) {
      Code& c = g_code[i];
      HRESULT hr = c.hr;
      // ZVISUALS_SALT=n: the same shaders with other numbers behind the comma, so that the card driver has never seen them. As on the first start of a player
      static const int salt = [] {
        char v[8] = {};
        return GetEnvironmentVariableA("ZVISUALS_SALT", v, sizeof(v)) > 0 ? atoi(v) : 0;
      }();
      if (salt && !g_is11 && SUCCEEDED(hr) && c.bytes.size() > 8) {
        DWORD* w = (DWORD*)c.bytes.data();
        const size_t all = c.bytes.size() / 4;
        int changed = 0;
        for (size_t k = 1; k < all && w[k] != 0xFFFF;) {
          const DWORD op = w[k] & 0xFFFF, length = op == 0xFFFE ? w[k] >> 16 & 0x7FFF : w[k] >> 24 & 15;
          if (op == 0x51)
            for (size_t j = k + 2; j < k + 6 && j < all; j++) {
              float f;
              memcpy(&f, &w[j], 4);
              if (f != floorf(f) && fabsf(f) > 1e-3f && fabsf(f) != 0.5f) {
                w[j] ^= (DWORD)(salt & 7);
                changed++;
              }
            }
          k += 1 + length;
        }
        if (char dir[MAX_PATH] = {}; GetEnvironmentVariableA("ZVISUALS_SHADERS", dir, sizeof(dir)) > 0) {
          const std::string to = std::string(dir) + "/" + (i < SHADERS ? kPixelShaders[i] : kVertexShaders[i - SHADERS]) + ".bin";
          if (FILE* f = fopen(to.c_str(), "wb")) {
            fwrite(c.bytes.data(), 1, c.bytes.size(), f);
            fclose(f);
          }
        }
      }
      if (FAILED(hr)) Log("%s: %s", i < SHADERS ? kPixelShaders[i] : kVertexShaders[i - SHADERS], c.errors.c_str());
      else if (i < SHADERS) hr = g_device->CreatePixelShader((const DWORD*)c.bytes.data(), &g_ps[i]);
      else hr = g_device->CreateVertexShader((const DWORD*)c.bytes.data(), i == SHADERS ? &g_vs : &g_moreVs[i - SHADERS - 1]);
      if (FAILED(hr)) return Fail("compile", hr);
    }
  const D3DVERTEXELEMENT9 layout[] = { { 0, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0 },
                                       { 0, 16, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0 },
                                       D3DDECL_END() };
  const HRESULT hr = g_device->CreateVertexDeclaration(layout, &g_layout);
  return SUCCEEDED(hr) || Fail("vertex layout", hr);
}

static bool Ready();
// the picture of a texture. Its texture keeps it alive
static IDirect3DSurface9* Top(IDirect3DTexture9* t) {
  IDirect3DSurface9* s = nullptr;
  if (SUCCEEDED(t->GetSurfaceLevel(0, &s))) s->Release();
  return s;
}

static bool MakeTextures(const D3DSURFACE_DESC& d) {
  if (g_copy && d.Width == g_size.Width && d.Height == g_size.Height && d.Format == g_size.Format) return true;
  DropTextures();
  HRESULT hr = g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g_copy, nullptr);
  if (FAILED(hr)) return Fail("copy of the picture", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g_smooth, nullptr)))
    return Fail("picture with smooth edges", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g_bottom, nullptr)))
    return Fail("ground under water", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &g_ground, nullptr)))
    return Fail("distances", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width / 2, d.Height / 2, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &g_air, nullptr)))
    return Fail("air", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width / 2, d.Height / 2, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &g_half, nullptr)))
    return Fail("half size", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width / 2, d.Height / 2, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R16F, D3DPOOL_DEFAULT, &g_dist, nullptr)))
    return Fail("small distances", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width / 2, d.Height / 2, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &g_clouds, nullptr)))
    return Fail("clouds", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width / 2, d.Height / 2, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &g_fogMap, nullptr)))
    return Fail("fog", hr);
  if (FAILED(hr = g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_marksMap, nullptr)))
    return Fail("traces of fights", hr);
  for (auto& t : g_fire)
    if (FAILED(hr = g_device->CreateTexture(d.Width / 2, d.Height / 2, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t, nullptr)))
      return Fail("shadows of fires", hr);
  for (auto& t : g_steady)
    if (FAILED(hr = g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &t, nullptr)))
      return Fail("smoothing over time", hr);
  g_steadyFull = false;
  for (auto& t : g_meter)
    if (FAILED(hr = g_device->CreateTexture(1, 1, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &t, nullptr))) return Fail("meter", hr);
    else g_device->ColorFill(Top(t), nullptr, 0);
  for (auto& t : g_corner)
    if (FAILED(hr = g_device->CreateTexture(d.Width / 2, d.Height / 2, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &t, nullptr)))
      return Fail("shade", hr);
  for (auto& t : g_small)
    if (FAILED(hr = g_device->CreateTexture(d.Width / 4, d.Height / 4, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t, nullptr)))
      return Fail("small picture", hr);
  g_size = d;
  Log("picture: %u x %u, format %d, samples %d", d.Width, d.Height, d.Format, d.MultiSampleType);
  return true;
}

// width, height, number of levels, then all levels as DXT5
IDirect3DTexture9* Painted(IDirect3DDevice9* device, const char* name) {
  HMODULE module = nullptr;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Painted, &module);
  // 10 = RT_RCDATA
  const HRSRC found = FindResourceA(module, name, MAKEINTRESOURCEA(10));
  const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
  const unsigned* head = loaded ? (const unsigned*)LockResource(loaded) : nullptr;
  // by way of a texture in memory: one in video memory cannot be written directly
  IDirect3DTexture9 *memory = nullptr, *texture = nullptr;
  if (head && SUCCEEDED(device->CreateTexture(head[0], head[1], head[2], 0, D3DFMT_DXT5, D3DPOOL_SYSTEMMEM, &memory, nullptr))) {
    const BYTE* from = (const BYTE*)(head + 3);
    for (UINT level = 0; level < head[2]; level++) {
      const UINT row = (head[0] >> level) * 4, rows = (head[1] >> level) / 4;
      D3DLOCKED_RECT r{};
      if (SUCCEEDED(memory->LockRect(level, &r, nullptr, 0))) {
        for (UINT y = 0; y < rows; y++) memcpy((BYTE*)r.pBits + y * r.Pitch, from + y * row, row);
        memory->UnlockRect(level);
      }
      from += row * rows;
    }
    if (SUCCEEDED(device->CreateTexture(head[0], head[1], head[2], 0, D3DFMT_DXT5, D3DPOOL_DEFAULT, &texture, nullptr)) &&
        FAILED(device->UpdateTexture(memory, texture)))
      Drop(texture);
    Drop(memory);
  }
  if (!texture) Log("the picture %s could not be made", name);
  return texture;
}

// Which way the depth goes. The renderer may turn it around, and then "nearer" is a greater number. How the game's own things are compared
// tells it. x: the depth map is turned around, y: our corners have to be as well (not if the viewport does it)
static void SeeDepth() {
  DWORD compare = 0;
  D3DVIEWPORT9 view{};
  g_device->GetRenderState(D3DRS_ZFUNC, &compare);
  g_device->GetViewport(&view);
  // anything else (always, equal) says nothing: it stays as it was
  if (compare == D3DCMP_GREATER || compare == D3DCMP_GREATEREQUAL) g_reverse[0] = 1;
  else if (compare == D3DCMP_LESS || compare == D3DCMP_LESSEQUAL) g_reverse[0] = 0;
  g_reverse[1] = g_reverse[0] > 0 && view.MinZ <= view.MaxZ ? 1.0f : 0.0f;
  static int told = -1;
  const int now = (int)g_reverse[0] * 2 + (int)g_reverse[1];
  if (told != now) {
    told = now;
    Log("depth: %s (compare %lu, viewport %.0f to %.0f)", g_reverse[0] > 0 ? "turned around, near is 1" : "near is 0", compare, view.MinZ, view.MaxZ);
  }
  g_device->SetPixelShaderConstantF(86, g_reverse, 1);
  g_device->SetVertexShaderConstantF(86, g_reverse, 1);
}

// draws "from" through a shader over the whole of "to"
static void Pass(IDirect3DPixelShader9* shader, IDirect3DTexture9* from, IDirect3DSurface9* to, float stepX, float stepY) {
  D3DSURFACE_DESC in{}, out{};
  from->GetLevelDesc(0, &in);
  to->GetDesc(&out);
  g_device->SetRenderTarget(0, to);
  const D3DVIEWPORT9 view = { 0, 0, out.Width, out.Height, 0, 1 };
  g_device->SetViewport(&view);
  g_device->SetTexture(0, from);
  g_device->SetPixelShader(shader);
  const float pixel[4] = { 1.0f / in.Width, 1.0f / in.Height, stepX, stepY };
  g_device->SetPixelShaderConstantF(0, pixel, 1);
  // Direct3D 9 counts from the corner of a pixel, textures from its middle
  const float x = g_is11 ? 0 : 1.0f / out.Width, y = g_is11 ? 0 : 1.0f / out.Height;
  const float quad[4][6] = { { -1 - x, 1 + y, 0, 1, 0, 0 }, { 1 - x, 1 + y, 0, 1, 1, 0 }, { -1 - x, -1 + y, 0, 1, 0, 1 }, { 1 - x, -1 + y, 0, 1, 1, 1 } };
  g_device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
}

// an old trick of ATI that DXVK knows as well: this value resolves the depth map in use into the texture in slot 0
// for tests: ZVISUALS_LATE = 1 nothing but the copy, 2 the end is a plain copy, 4 no meter, 8 no sparks, 16 no small pictures, 32 copies the depth again
static int LateTest() {
  static const int k = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_LATE", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  return k;
}
static void ResolveDepth() {
  g_depthFresh = true;
  g_sameDepth = !g_is11;
  g_device->SetTexture(0, g_depth);
  Hook_SetState(g_device, D3DRS_POINTSIZE, 0x7FA05000);
  g_device->SetTexture(0, nullptr);
}
static void KeepDepth() {
  // the second item in the same picture: what is there now is only the first one
  if (g_depthKept) {
    g_watchDepth = false;
    return;
  }
  IDirect3DSurface9* now = nullptr;
  g_device->GetDepthStencilSurface(&now);
  // shadow maps have a depth of their own
  if (IsOurDepth(now)) {
    g_watchDepth = false;
    g_depthKept = true;
    if (g_manySamples) {
      IDirect3DBaseTexture9* picture = nullptr;
      DWORD size = 0;
      g_device->GetRenderState(D3DRS_POINTSIZE, &size);
      g_device->GetTexture(0, &picture);
      ResolveDepth();
      // or whoever puts all states back later would resolve once more, into whatever is there then
      Hook_SetState(g_device, D3DRS_POINTSIZE, size);
      g_device->SetTexture(0, picture);
      Drop(picture);
    }
    // ours stays as it is, and the rest of this picture gets the one that the game made
    else {
      g_elsewhere = true;
      Hook_SetDepth(g_device, g_gameDepth);
    }
    static bool told = false;
    if (!told) {
      told = true;
      Log("depth: something else clears it in the middle of the picture, it is kept");
    }
  }
  Drop(now);
}
// a new picture
static void DepthAgain() {
  g_watchDepth = g_depthKept = false;
  if (!g_elsewhere) return;
  g_elsewhere = false;
  IDirect3DSurface9* now = nullptr;
  g_device->GetDepthStencilSurface(&now);
  if (now && now == g_gameDepth && g_depthSurface) Hook_SetDepth(g_device, g_depthSurface);
  Drop(now);
}

// from the next picture on the game draws its depth into a texture. The first picture has none yet
static bool HaveDepth(IDirect3DSurface9* depth, const D3DSURFACE_DESC& picture) {
  if (g_noDepth || !depth) return false;
  if (g_depthKept && g_depth) return true;
  if (IsOurDepth(depth)) {
    if (g_is11 && !g_depth) {
      D3DSURFACE_DESC z{};
      depth->GetDesc(&z);
      const HRESULT hr =
          g_device->CreateTexture(z.Width, z.Height, 1, D3DUSAGE_DEPTHSTENCIL, (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z'), D3DPOOL_DEFAULT, &g_depth, nullptr);
      if (FAILED(hr)) {
        Log("no depth map (%08lX)", hr);
        g_noDepth = true;
        return false;
      }
      g_depth->GetSurfaceLevel(0, &g_depthSurface);
    }
    // GD3D11 clears its depth right after the end of our work. A copy just before that left 8 x 8 blocks behind (Radeon) that the next picture took for
    // empty: it painted the sky there. The copy from the start of this picture, or from the water, is as good
    if (g_is11 && g_lateNow && g_depthFresh && !(LateTest() & 32)) return true;
    if ((g_manySamples && !g_sameDepth) || g_is11) ResolveDepth();
    return true;
  }
  D3DSURFACE_DESC d{};
  depth->GetDesc(&d);
  if (g_depth || d.Width != picture.Width || d.Height != picture.Height) return false;
  const HRESULT hr =
      g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_DEPTHSTENCIL, (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z'), D3DPOOL_DEFAULT, &g_depth, nullptr);
  if (FAILED(hr)) {
    Log("no depth map (%08lX): no ambient occlusion and no soft sky", hr);
    g_noDepth = true;
    return false;
  }
  g_depth->GetSurfaceLevel(0, &g_depthSurface);
  if (d.MultiSampleType != D3DMULTISAMPLE_NONE) {
    g_manySamples = depth;
    g_manySamples->AddRef();
    Log("depth map: format %d with %d samples, copied", d.Format, d.MultiSampleType);
    return false;
  }
  g_gameDepth = depth;
  g_gameDepth->AddRef();
  Log("depth map: format %d replaced", d.Format);
  return false;
}

// Everything that the shaders change is put back at the end
struct Session {
  IDirect3DSurface9 *target = nullptr, *depth = nullptr, *copy = nullptr;
  IDirect3DStateBlock9* before = nullptr;
  D3DVIEWPORT9 view{};
  bool ready = false, deep = false, began = false;

  Session(const View& eye, const Sun& sun, const Place& place) {
    if (FAILED(g_device->GetRenderTarget(0, &target)) || !target) return;
    D3DSURFACE_DESC d{};
    target->GetDesc(&d);
    if (d.Width < 320 || !MakeTextures(d) || !Keep(&before)) return;
    g_device->GetDepthStencilSurface(&depth);
    g_device->GetViewport(&view);
    g_copy->GetSurfaceLevel(0, &copy);
    deep = HaveDepth(depth, d);
    const HRESULT copied = g_device->StretchRect(target, nullptr, copy, nullptr, D3DTEXF_NONE);
    if (FAILED(copied)) {
      Fail("StretchRect", copied);
      return;
    }
    ready = true;
    FillSlots(15);
    began = SUCCEEDED(Hook_BeginScene(g_device));
    SeeDepth();
    g_device->SetDepthStencilSurface(nullptr);
    const DWORD states[][2] = { { D3DRS_ZENABLE, FALSE },         { D3DRS_ZWRITEENABLE, FALSE },      { D3DRS_ALPHABLENDENABLE, FALSE },
                                { D3DRS_ALPHATESTENABLE, FALSE }, { D3DRS_STENCILENABLE, FALSE },     { D3DRS_CULLMODE, D3DCULL_NONE },
                                { D3DRS_FOGENABLE, FALSE },       { D3DRS_SCISSORTESTENABLE, FALSE }, { D3DRS_FILLMODE, D3DFILL_SOLID },
                                { D3DRS_SRGBWRITEENABLE, FALSE }, { D3DRS_CLIPPLANEENABLE, 0 },       { D3DRS_COLORWRITEENABLE, 15 } };
    for (auto& s : states) g_device->SetRenderState((D3DRENDERSTATETYPE)s[0], s[1]);
    Post_Opaque(g_device);
    for (int i = 0; i < 6; i++) {
      const D3DTEXTUREFILTERTYPE filter = i == 2 || i == 4 ? D3DTEXF_POINT : D3DTEXF_LINEAR;
      g_device->SetSamplerState(i, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
      g_device->SetSamplerState(i, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
      g_device->SetSamplerState(i, D3DSAMP_MINFILTER, filter);
      g_device->SetSamplerState(i, D3DSAMP_MAGFILTER, filter);
      g_device->SetSamplerState(i, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
      g_device->SetSamplerState(i, D3DSAMP_SRGBTEXTURE, FALSE);
    }
    g_device->SetVertexDeclaration(g_layout);
    g_device->SetVertexShader(g_vs);
    const float amount[8] = { g_set.shadows, g_set.clarity, g_set.sharpness, g_set.colors, g_set.glow, (float)(GetTickCount() / 16 % 64),
                              g_set.sky,     g_set.corners };
    g_device->SetPixelShaderConstantF(1, amount, 2);
    g_device->SetPixelShaderConstantF(3, &eye.nearest, 1);
    SetFrame();
    const float none[4] = {};
    g_device->SetPixelShaderConstantF(4, none, 1);
    g_device->SetPixelShaderConstantF(5, &sun.x, 3);
    g_device->SetPixelShaderConstantF(33, place.world[0], 8);
  }
  ~Session() {
    if (ready) {
      if (began) g_device->EndScene();
      for (int i = 0; i < 6; i++) g_device->SetTexture(i, i ? Post_Blank() : nullptr);
      g_device->SetRenderTarget(0, target);
    }
    if (before) {
      g_device->SetDepthStencilSurface(depth);
      Back(before);
      g_device->SetViewport(&view);
    }
    Drop(copy);
    Drop(depth);
    Drop(target);
  }
  // the alpha of the game's picture stays as it is
  void Finish(int shader, IDirect3DTexture9* from) {
    g_device->SetRenderState(D3DRS_COLORWRITEENABLE, 7);
    Pass(g_ps[shader], from, target, 0, 0);
  }
};
static void PassTo(int shader, IDirect3DTexture9* from, IDirect3DTexture9* to, float stepX = 0, float stepY = 0) {
  IDirect3DSurface9* s = nullptr;
  if (FAILED(to->GetSurfaceLevel(0, &s))) return;
  Pass(g_ps[shader], from, s, stepX, stepY);
  s->Release();
}
// across and down, but not over edges. from ends up smooth, through is only used on the way
static void Smooth(IDirect3DTexture9* from, IDirect3DTexture9* through, float step) {
  g_device->SetTexture(2, g_dist);
  PassTo(CORNERBLUR, from, through, step, 0);
  PassTo(CORNERBLUR, through, from, 0, step);
  g_device->SetTexture(2, g_depth);
}
// inside of a session: heights for new textures, a few in each picture
static void MakeHeights() {
  Watch watch("heights");
  g_picture++;
  static size_t turn = 0;
  // Away with what has not been seen for long. All of them at once: each one holds a texture of the game, and who walks through the world sees over a thousand
  if (const unsigned patience = Memory_Scarce() ? 400 : 1500; g_picture % 200 == 0)
    for (auto it = g_heights.begin(); it != g_heights.end();) {
      if (g_picture - it->second.seen > patience) {
        Drop(it->second.texture);
        Drop(it->second.source);
        it = g_heights.erase(it);
      } else ++it;
    }
  if (g_picture % 12 == 0 && g_asked.empty() && !g_heights.empty()) {
    // once more for one of them
    auto it = g_heights.begin();
    std::advance(it, turn++ % g_heights.size());
    if (it->second.texture && it->second.seen + 1 >= g_picture) {
      it->first->AddRef();
      g_asked.push_back(it->first);
    }
  }
  // The game loads its textures while it runs, and a new one may still show what was in its memory before: the ground had the relief of a wall for a minute.
  // So each of them is made again soon, three times
  if (g_picture % 3 == 0 && g_asked.empty()) {
    static const unsigned kAgain[3] = { 25, 120, 500 };
    int count = 0;
    for (auto& h : g_heights)
      if (h.second.texture && h.second.times < 4 && h.second.times > 0 && h.second.seen + 1 >= g_picture &&
          g_picture - h.second.madeAt > kAgain[h.second.times - 1]) {
        h.first->AddRef();
        g_asked.push_back(h.first);
        if (++count == 2) break;
      }
  }
  // few in each picture, or a new place makes the game stutter
  for (int n = 0; n < 2 && !g_asked.empty(); n++) {
    IDirect3DTexture9* from = g_asked.back();
    g_asked.pop_back();
    D3DSURFACE_DESC d{};
    from->GetLevelDesc(0, &d);
    Heights& h = g_heights[from];
    const UINT w = std::clamp<UINT>(d.Width, 16, 512), t = std::clamp<UINT>(d.Height, 16, 512);
    if (h.texture && (h.width != d.Width || h.height != d.Height)) Drop(h.texture);
    // tiny ones have nothing to show
    if (d.Width < 32 || d.Height < 32 ||
        (!h.texture &&
         FAILED(g_device->CreateTexture(w, t, 0, D3DUSAGE_RENDERTARGET | D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &h.texture, nullptr))))
      h.useless = true;
    else {
      h.width = d.Width;
      h.height = d.Height;
      h.format = d.Format;
      h.madeAt = g_picture;
      h.times = std::min(h.times + 1, 4);
      for (auto s : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(0, s, D3DTADDRESS_WRAP);
      g_device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
      PassTo(HEIGHT, from, h.texture, std::max(0.0f, log2f(d.Width / 256.0f)), 0);
      h.texture->GenerateMipSubLevels();
      for (auto s : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(0, s, D3DTADDRESS_CLAMP);
      g_device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    }
    from->Release();
  }
  static size_t told = 0;
  if (g_heights.size() > told + 100) {
    told = g_heights.size();
    Log("heights of %u textures", (unsigned)told);
  }
}
bool Post_ShowShade();
static bool Ready() {
  if (!g_searched) FindDevice();
  return g_device && !g_broken && (g_vs || Compile());
}

static unsigned g_wavesAt = 0;
static float g_shore[4] = { -1e6f, -1e6f, 0, 0 };
// where there is water around the camera: s13, and its place in c88
static void BindWet(const Place& place) {
  static float where_[4] = {};
  static std::vector<unsigned char> map(kWetSize * kWetSize * 4);
  static bool fresh = false;
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  if (Scene_WetMap(at, g_shore[0], g_shore[1], map.data(), where_)) fresh = true;
  if (!g_wet) fresh = true;
  if (fresh) {
    IDirect3DTexture9* memory = nullptr;
    if (SUCCEEDED(g_device->CreateTexture(kWetSize, kWetSize, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &memory, nullptr))) {
      D3DLOCKED_RECT r{};
      if (SUCCEEDED(memory->LockRect(0, &r, nullptr, 0))) {
        for (int z = 0; z < kWetSize; z++)
          for (int x = 0; x < kWetSize; x++)
            ((DWORD*)((BYTE*)r.pBits + z * r.Pitch))[x] = [&] {
              const unsigned char* m = &map[(z * kWetSize + x) * 4];
              return D3DCOLOR_ARGB(m[3], m[0], m[1], m[2]);
            }();
        memory->UnlockRect(0);
        if (g_wet || SUCCEEDED(g_device->CreateTexture(kWetSize, kWetSize, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_wet, nullptr))) {
          if (FAILED(g_device->UpdateTexture(memory, g_wet))) Drop(g_wet);
          else fresh = false;
        }
      }
      Drop(memory);
    }
  }
  const float set[4] = { where_[0], where_[1], 1 / (kWetSize * kWetStep), g_wet ? 1.0f : 0.0f };
  g_device->SetPixelShaderConstantF(88, set, 1);
  g_device->SetTexture(13, g_wet);
  for (auto s : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(13, s, D3DTADDRESS_CLAMP);
  for (auto s : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(13, s, D3DTEXF_LINEAR);
  g_device->SetSamplerState(13, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
}

// What stands around the camera, in all directions, remembered from earlier pictures: a mirror needs what is beside the screen as well

static unsigned g_aroundAt = 0, g_aroundWorld = 0;
static float g_aroundLight = 0;
static Lamps g_waterLamps{};
static float g_sunNumbers[7][4] = {};
static float g_inside[4] = {};
static const float none7[28] = {};
static bool g_groundLifted = false;
static void BindNoise() {
  g_device->SetTexture(9, g_noise);  // see also PrepareSurfaces
  for (auto s : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(9, s, D3DTADDRESS_WRAP);
  for (auto s : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(9, s, D3DTEXF_LINEAR);
  g_device->SetSamplerState(9, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
}
// Before everything else: for the light of the shaders it is a part of the world
static bool Grows() {
  return g_set.grass > 0 || g_set.litter > 0 || g_set.rocks > 0 || g_set.clutter > 0 || g_set.life > 0 || g_set.ground > 0 || g_set.impact > 0 ||
         g_set.wounds > 0;
}
static void DrawGrass(const View& eye, const Sun& sun, const Place& place) {
  Watch watch("grass, litter, rock");
  // caves have clutter too, but nothing else of this
  const bool outdoors = place.rain[3] >= 0.02f;
  if (!Grows() || Post_ShowShade() || !g_depthSurface) return;
  IDirect3DSurface9* depth = nullptr;
  g_device->GetDepthStencilSurface(&depth);
  const bool ours = IsOurDepth(depth);
  Drop(depth);
  IDirect3DStateBlock9* before = nullptr;
  Buffers_Next();
  const bool grass = ours && outdoors && g_set.grass > 0 && Grass_Near(g_device, place),
             litter = ours && outdoors && g_set.litter > 0 && Litter_Near(g_device, place);
  const bool clutter = ours && g_noise && (g_set.clutter > 0 || g_set.life > 0 || g_set.impact > 0 || g_set.marks > 0 || g_set.wounds > 0);
  if (clutter && (g_set.clutter > 0 || g_set.life > 0)) Clutter_Near(g_device, place);
  // the noise is made by the first picture
  const bool rock = ours && outdoors && g_fastRelief && g_noise && g_set.rocks > 0 && Rock_Near(g_device, place);
  const bool ground = ours && outdoors && g_fastRelief && g_noise && g_set.ground > 0 && g_set.relief > 0 && Ground_Near(g_device, place);
  static const std::vector<PieceNow> kNoPieces;
  const std::vector<PieceNow>& pieces = ours && g_fastRelief && g_noise && g_set.wounds > 0 ? Wounds_Pieces() : kNoPieces;
  static const std::vector<PieceCorner> kNoIce;
  const std::vector<PieceCorner>& ice = ours && g_noise && g_set.wounds > 0 ? Wounds_Crystals() : kNoIce;
  if ((!grass && !litter && !rock && !clutter && !ground && pieces.empty() && ice.empty()) || !Keep(&before)) return;
  const bool began = SUCCEEDED(Hook_BeginScene(g_device));
  SeeDepth();
  const DWORD states[][2] = { { D3DRS_ZENABLE, TRUE },
                              { D3DRS_ZWRITEENABLE, TRUE },
                              { D3DRS_ZFUNC, (DWORD)(g_reverse[0] > 0 ? D3DCMP_GREATEREQUAL : D3DCMP_LESSEQUAL) },
                              { D3DRS_ALPHABLENDENABLE, FALSE },
                              { D3DRS_ALPHATESTENABLE, FALSE },
                              { D3DRS_STENCILENABLE, FALSE },
                              { D3DRS_CULLMODE, D3DCULL_NONE },
                              { D3DRS_FOGENABLE, FALSE },
                              { D3DRS_SCISSORTESTENABLE, FALSE },
                              { D3DRS_FILLMODE, D3DFILL_SOLID },
                              { D3DRS_SRGBWRITEENABLE, FALSE },
                              { D3DRS_CLIPPLANEENABLE, 0 },
                              { D3DRS_COLORWRITEENABLE, (DWORD)(g_is11 ? 15 : 7) } };
  for (auto& s : states) g_device->SetRenderState((D3DRENDERSTATETYPE)s[0], s[1]);
  Post_Opaque(g_device);
  g_device->SetPixelShaderConstantF(3, &eye.nearest, 1);
  g_device->SetPixelShaderConstantF(5, &sun.x, 3);
  g_device->SetPixelShaderConstantF(33, place.world[0], 8);
  SetFrame();
  if (g_detail[0]) {
    g_device->SetTexture(5, g_detail[0]);
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(5, a, D3DTADDRESS_WRAP);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER }) g_device->SetSamplerState(5, a, D3DTEXF_LINEAR);
  }
  Profile_Mark("before");
  if (rock) {
    D3DVIEWPORT9 view{};
    g_device->GetViewport(&view);
    Rock_Draw(g_device, g_moreVs[VS_ROCK], g_ps[RELIEFFAST], g_moreVs[VS_WALL], g_ps[WALL], g_noise, eye, place, std::min(g_set.rocks, 1.5f), (int)view.Height);
    Profile_Mark("rock");
    g_device->SetTexture(5, g_detail[0]);
  }
  g_groundLifted = ground;
  Dents_ForCorners(g_device);
  if (ground) {
    Post_Cliff(place);
    g_device->SetTexture(D3DVERTEXTEXTURESAMPLER0, g_noise);
    Ground_Draw(g_device, g_moreVs[VS_GROUND], g_ps[RELIEFFAST], eye, place, std::min(g_set.ground, 1.6f));
    g_device->SetPixelShaderConstantF(3, &eye.nearest, 1);
    Profile_Mark("ground");
    if (g_detail[0]) g_device->SetTexture(5, g_detail[0]);
  }
  {
    static int warm = 0;
    static unsigned warmIn = 0;
    if (warmIn != Scene_Known()) {
      warmIn = Scene_Known();
      warm = 0;
    }  // for a while: the first pictures of a world are drawn onto something else than the later ones
    if (warm < 400 && ours && g_fastRelief && g_noise && g_set.wounds > 0) {
      warm++;
      Post_Cliff(place);
      Pieces_Warm(g_device, g_moreVs[VS_PIECE], g_ps[PIECE], g_ps[CRYSTAL], eye, place, g_noise);
      // and once the same way as the real ones, with the picture of a body
      // (asking for one may take it off the list)
      std::vector<const void*> names;
      for (auto& p : g_pictures) {
        names.push_back(p.first);
        if (names.size() > 7) break;
      }
      for (const void* name : names) {
        IDirect3DTexture9* high = nullptr;
        if (!Post_TextureOf(name, &high) || !high) continue;
        PieceCorner one[3] = {};
        for (int i = 0; i < 3; i++) {
          one[i].at[0] = place.world[0][3] + place.world[0][2] * 300 + (i == 1 ? 0.3f : 0);
          one[i].at[1] = place.world[1][3] + place.world[1][2] * 300 - 400 + (i == 2 ? 0.3f : 0);
          one[i].at[2] = place.world[2][3] + place.world[2][2] * 300;
          one[i].n[1] = 1;
          one[i].set = 0x99000000;
        }
        Post_Cliff(place);
        Pieces_Draw(g_device, g_moreVs[VS_PIECE], g_ps[PIECE], eye, place, { { name, one, 3 } });
        break;
      }
      g_device->SetPixelShaderConstantF(3, &eye.nearest, 1);
      if (g_detail[0]) g_device->SetTexture(5, g_detail[0]);
    }
  }
  if (!pieces.empty()) {
    Post_Cliff(place);
    Pieces_Draw(g_device, g_moreVs[VS_PIECE], g_ps[PIECE], eye, place, pieces);
    g_device->SetPixelShaderConstantF(3, &eye.nearest, 1);
    if (g_detail[0]) g_device->SetTexture(5, g_detail[0]);
  }
  if (!ice.empty()) {
    Post_Cliff(place);
    BindNoise();
    BindGameMaps();
    Crystals_Draw(g_device, g_moreVs[VS_PIECE], g_ps[CRYSTAL], eye, place, ice);
  }
  if (!pieces.empty() || !ice.empty()) Profile_Mark("pieces");
  // how far the ground is lifted
  const float lifted[4] = { ground ? std::min(g_set.ground, 1.6f) : 0, 0, 0, 0 };
  g_device->SetVertexShaderConstantF(93, lifted, 1);
  if (litter) {
    Litter_Draw(g_device, g_moreVs[VS_LITTER], g_ps[LITTER], eye, place);
    Litter_Fall(g_device, g_moreVs[VS_FALLING]);
    Profile_Mark("litter");
  }
  g_device->SetTexture(D3DVERTEXTEXTURESAMPLER0, g_noise);
  if (clutter) {
    BindNoise();
    BindFur();
    Clutter_Draw(g_device, g_moreVs[VS_CLUTTER], g_ps[CLUTTER], eye, place, g_set.clutter, g_set.life);
    Profile_Mark("clutter");
  }
  if (grass) {
    Grass_Draw(g_device, g_moreVs[VS_GRASS], g_ps[GRASS], eye, place, std::min(g_set.grass, 1.6f) * place.rain[3]);
    Profile_Mark("grass");
  }
  if (clutter) {
    if (g_detail[0]) g_device->SetTexture(5, g_detail[0]);
    BindNoise();
    BindFur();
    Clutter_Veil(g_device, g_moreVs[VS_CLUTTER], g_ps[CLUTTER], eye, place, g_set.clutter, g_set.life);
    Profile_Mark("clutter");
  }
  if (rock && !g_is11 && Falls_Any()) {
    D3DVIEWPORT9 view{};
    g_device->GetViewport(&view);
    Falls_Draw(g_device, g_moreVs[VS_FALL], g_ps[FALL], g_noise, eye, place, (int)view.Height, false);
    Profile_Mark("rock");
  }
  if (began) g_device->EndScene();
  Back(before);
}

void Post_Ready() {
  if (!g_searched && Post11_Here()) Ready();
}
void Post_Solid(const View& eye, const Sun& sun, const Place& place) {
  if (Ready() && g_noise) DrawGrass(eye, sun, place);
}
void Post_Early(const View& eye, const Sun& sun, const Lamps& lamps, const Place& place) {
  Watch watch("early");
  // what grows is drawn from here as well, and needs nothing of the others: with grass alone there was none
  const bool none = g_set.corners <= 0 && g_set.sky <= 0 && sun.air <= 0 && g_set.lamps <= 0 && g_set.bounce <= 0 && place.weather[0] <= 0 &&
                    place.weather[1] <= 0 && place.clouds[0] <= 0 && g_set.sunShadows <= 0 && g_set.marks <= 0 && g_set.dents <= 0;
  if (!Ready() || (none && !Grows())) return;
  Profile_Mark("world");
  if (!g_is11) DrawGrass(eye, sun, place);
  Profile_Mark("copy");
  Session s(eye, sun, place);
  if (!s.ready || !s.deep) return;
  g_watchDepth = true;
  Profile_Mark("copy");
  MakeHeights();
  Profile_Mark("heights");
  if (!g_noise && SUCCEEDED(g_device->CreateTexture(256, 256, 1, D3DUSAGE_RENDERTARGET, D3DFMT_G16R16F, D3DPOOL_DEFAULT, &g_noise, nullptr)))
    PassTo(NOISEMAP, g_copy, g_noise);
  // the pass below changes the colors a little even when all its effects are off
  if (none) return;
  BindNoise();
  // the shape of the ground, for the next picture, and its light in this one
  // and a few times without any, so that the first blow does not have to wait for the shader. It leaves everything as it is then
  static unsigned soilWorld = 0, soilAt = 0;
  if (soilWorld != Scene_Known()) {
    soilWorld = Scene_Known();
    soilAt = 0;
  }
  soilAt++;
  if (Dents_Draw(g_device, g_moreVs[VS_DENT], g_ps[DENT], place, g_is11) || (!g_is11 && g_set.dents > 0 && (soilAt == 2 || soilAt == 60 || soilAt == 200))) {
    g_device->SetVertexDeclaration(g_layout);
    g_device->SetVertexShader(g_vs);
    Dents_ForPixels(g_device, g_groundLifted);
    float feet[8][4] = {}, speed[8] = {};
    const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
    Scene_Feet(at, feet, speed);
    g_device->SetPixelShaderConstantF(110, feet[0], 8);
    g_device->SetTexture(2, g_depth);
    Pass(g_ps[SOIL], g_copy, s.target, 0, 0);
    // what comes next begins with the ground as it is now
    g_device->StretchRect(s.target, nullptr, s.copy, nullptr, D3DTEXF_NONE);
    for (DWORD slot : { 6, 7, 8 }) g_device->SetTexture(slot, Post_Blank());
  }
  Profile_Mark("dents");
  // what fights have left behind, as a picture of its own
  {
    bool any = false;
    if (g_set.marks > 0 && g_marksMap) {
      g_device->SetRenderTarget(0, Top(g_marksMap));
      const D3DVIEWPORT9 all = { 0, 0, g_size.Width, g_size.Height, 0, 1 };
      g_device->SetViewport(&all);
      g_device->SetTexture(2, g_depth);
      g_device->ColorFill(Top(g_marksMap), nullptr, 0);
      any = g_set.marks > 0 && Marks_Draw(g_device, g_moreVs[VS_MARK], g_ps[MARK], eye, place, std::min(g_set.marks, 1.5f));
      g_device->SetVertexDeclaration(g_layout);
      g_device->SetVertexShader(g_vs);
    }
    // Never empty, also before the first blood: DXVK makes another program for a slot without a picture, and the first wound would wait 0.4 s for it
    g_device->SetTexture(10, g_marksMap);
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(10, a, D3DTADDRESS_CLAMP);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(10, a, D3DTEXF_LINEAR);
    g_device->SetSamplerState(10, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    // GD3D11 has its own sky, and the color that the game had for it is black there
    const float above = 0.3f * place.above[0] + 0.59f * place.above[1] + 0.11f * place.above[2];
    const float set[4] = { any ? 1.0f : 0.0f, 0, above > 0.02f ? above : 0.03f + 0.33f * (1 - std::clamp(sun.night, 0.0f, 1.0f)), 0 };
    g_device->SetPixelShaderConstantF(97, set, 1);
    Profile_Mark("marks");
  }
  // shadows of the sun. A very low one is taken a little higher, or they would be endless
  float numbers[7][4] = {};
  const float way[3] = { g_sunWay[0], std::max(g_sunWay[1], 0.13f), g_sunWay[2] }, l = sqrtf(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]),
              high[3] = { way[0] / l, way[1] / l, way[2] / l };
  const float strong =
      place.rain[3] * std::min(place.clouds[3], 1.0f) * (1 - 0.9f * place.clouds[1]) * std::clamp((g_sunWay[1] - 0.02f) / 0.12f, 0.0f, 1.0f) * g_set.sunShadows;
  ShadowMaps maps{};
  if (strong > 0.01f && Shadow_Draw(g_device, g_moreVs[VS_SHADOW], g_ps[SHADOW], place, high, maps)) {
    memcpy(numbers[0], maps.near_, 48);
    memcpy(numbers[3], maps.far_, 48);
    numbers[6][0] = std::min(strong, 1.3f);
    g_device->SetPixelShaderConstantF(87, maps.people_, 1);
    int slot = 6;
    for (auto* map : { maps.nearMap, maps.farMap, maps.people }) {
      g_device->SetTexture(slot, map);
      for (auto s : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(slot, s, D3DTADDRESS_CLAMP);
      for (auto s : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(slot, s, D3DTEXF_POINT);
      g_device->SetSamplerState(slot++, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    }
    g_device->SetVertexDeclaration(g_layout);
    g_device->SetVertexShader(g_vs);
  }
  g_device->SetPixelShaderConstantF(41, numbers[0], 7);
  g_device->SetTexture(2, g_depth);
  g_device->SetPixelShaderConstantF(8, lamps.light, 25);
  g_waterLamps = lamps;
  g_device->SetPixelShaderConstantF(63, g_shore, 1);
  BindWet(place);
  g_inside[0] = g_set.inside * (1 - place.rain[3]);
  g_inside[1] = g_set.glowAir;
  g_device->SetPixelShaderConstantF(64, g_inside, 1);
  Profile_Mark("sun");
  // the nearest three fires throw shadows
  const int fireCount = g_set.fireShadows > 0 && !g_is11 ? (int)lamps.light[3] : 0;
  const float fires[4] = { (float)fireCount, 0, 0, fireCount ? g_set.fireShadows : 0 };
  g_device->SetPixelShaderConstantF(65, fires, 1);
  const float contact[4] = { g_set.contact, g_set.water, 0, 0 };
  g_device->SetPixelShaderConstantF(91, contact, 1);
  if (g_set.corners > 0 || g_set.bounce > 0 || fireCount) {
    // the picture before, for light that goes on
    float numbers2[4][4] = {};
    memcpy(numbers2[0], g_earlier, 48);
    float far_ = 0;
    for (int i = 0; i < 3; i++) far_ += (place.world[i][3] - g_earlier[i][3]) * (place.world[i][3] - g_earlier[i][3]);
    numbers2[3][2] = g_steadyOn && g_steadyFull && g_set.bounce > 0 && far_ < 150.0f * 150.0f ? 1.0f : 0.0f;
    g_device->SetPixelShaderConstantF(67, numbers2[0], 4);
    g_device->SetTexture(1, g_steady[g_steadyNow]);
    PassTo(HALF, g_copy, g_half);
    PassTo(DIST, g_copy, g_dist);
    g_device->SetTexture(4, g_dist);
    Profile_Mark("half");
    g_device->SetTexture(1, Post_Blank());
  }
  if (fireCount) {
    PassTo(FIRE, g_half, g_fire[0]);
    Smooth(g_fire[0], g_fire[1], 1);
  }
  {
    g_device->SetTexture(11, g_fire[0]);
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(11, a, D3DTADDRESS_CLAMP);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(11, a, D3DTEXF_LINEAR);
  }
  Profile_Mark("fire");
  if (g_set.corners > 0 || g_set.bounce > 0) {
    PassTo(CORNER, g_half, g_corner[0]);
    Profile_Mark("corner");
    Smooth(g_corner[0], g_corner[1], 1);
    // once more with wider steps, for the noise in the reflected light
    Smooth(g_corner[0], g_corner[1], 2);
  }
  // no shade: white
  else
    g_device->ColorFill(Top(g_corner[0]), nullptr, D3DCOLOR_ARGB(255, 0, 0, 0));
  Profile_Mark("corner blur");
  g_device->SetTexture(3, g_corner[0]);
  // wet ground mirrors what is around it
  if (place.weather[1] > 0) {
    PassTo(GROUND, g_copy, g_ground);
    g_device->SetTexture(4, g_ground);
    Profile_Mark("wet");
  }
  if (place.clouds[0] > 0) {
    PassTo(CLOUD, g_copy, g_clouds);
    g_device->SetTexture(1, g_clouds);
  }
  Profile_Mark("clouds");
  // GD3D11 has put the light of the sun and of lamps on everything already, with shadows
  if (g_is11) {
    const float no[4] = {}, own[4] = { 0, lamps.light[1], lamps.light[2], 0 };
    g_device->SetPixelShaderConstantF(47, no, 1);
    g_device->SetPixelShaderConstantF(8, own, 1);
  }
  // only the shade, for tests
  if (Post_ShowShade()) s.Finish(SHADE, g_corner[0]);
  else s.Finish(EARLY, g_copy);
  Profile_Mark("light");
  Profile_Send();
  for (int i : { 6, 7, 8, 11 }) g_device->SetTexture(i, Post_Blank());
  // for the dust in the sun
  memcpy(g_sunNumbers, numbers, sizeof(numbers));
  g_sunMap = numbers[6][0] > 0 ? maps.nearMap : nullptr;
  g_sunMapFar = numbers[6][0] > 0 ? maps.farMap : nullptr;
  if (strong > 0.01f) Shadow_ClearPeople(g_device);
}

void Post_Shore(float sea, float lake) {
  g_shore[0] = sea;
  g_shore[1] = lake;
#if defined(__G1)
  // the magic barrier
  g_shore[2] = 1;
  g_shore[3] = g_set.valley ? 1.0f : 0.0f;
#endif
}
// before the world is drawn: from here on into the smaller picture
static void ScaleOn() {
  static bool failed = false;
  const float part = std::clamp(g_set.scale, 0.5f, 1.0f);
  if (g_scaled || failed || !g_device || g_broken || !g_vs || !g_set.shader || part > 0.99f || !Hook_SetView || !g_fastRelief) return;
  IDirect3DSurface9 *target = nullptr, *depth = nullptr;
  g_device->GetRenderTarget(0, &target);
  g_device->GetDepthStencilSurface(&depth);
  D3DSURFACE_DESC d{}, z{};
  if (target) target->GetDesc(&d);
  if (depth) depth->GetDesc(&z);
  const UINT w = (UINT)(d.Width * part) & ~1u, h = (UINT)(d.Height * part) & ~1u;
  bool fine = target && depth && d.MultiSampleType == z.MultiSampleType && w >= 320 && h >= 200;
  static D3DMULTISAMPLE_TYPE samples = D3DMULTISAMPLE_NONE;
  if (fine && (samples != d.MultiSampleType || g_lowSize[0] != w || g_lowSize[1] != h || g_lowFormat != d.Format || g_fullSize[0] != d.Width ||
               g_fullSize[1] != d.Height)) {
    DropTextures();
    DropLow();
    g_noDepth = false;
    const D3DFORMAT plain = z.Format == (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z') ? D3DFMT_D24S8 : z.Format;
    samples = d.MultiSampleType;
    // with smooth edges the game draws into a surface of its own, which is put together in the texture at the end
    if (FAILED(g_device->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g_low, nullptr)) ||
        FAILED(samples ? g_device->CreateRenderTarget(w, h, d.Format, samples, d.MultiSampleQuality, FALSE, &g_lowSurface, nullptr)
                       : g_low->GetSurfaceLevel(0, &g_lowSurface)) ||
        FAILED(g_device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g_large, nullptr)) ||
        FAILED(g_device->CreateDepthStencilSurface(w, h, plain, samples, z.MultiSampleQuality, FALSE, &g_lowDepth, nullptr))) {
      Log("fewer pixels: not possible");
      DropLow();
      failed = true;
      fine = false;
    } else {
      g_lowSize[0] = w;
      g_lowSize[1] = h;
      g_fullSize[0] = d.Width;
      g_fullSize[1] = d.Height;
      g_lowFormat = d.Format;
      Log("the world is drawn in %u x %u, the screen has %u x %u", w, h, d.Width, d.Height);
    }
  }
  if (fine) {
    D3DVIEWPORT9 view{};
    g_device->GetViewport(&view);
    g_fullTarget = target;
    g_fullDepth = depth;
    target = depth = nullptr;
    g_device->SetRenderTarget(0, g_lowSurface);
    g_device->SetDepthStencilSurface(g_lowDepth);
    g_scaled = true;
    // what the game has cleared before is cleared here as well
    DWORD fog = 0;
    g_device->GetRenderState(D3DRS_FOGCOLOR, &fog);
    Hook_Clear(g_device, 0, nullptr,
               D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | (z.Format == D3DFMT_D24S8 || z.Format == (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z') ? D3DCLEAR_STENCIL : 0),
               fog, g_reverse[0] > 0 ? 0.0f : 1.0f, 0);
    g_device->SetViewport(&view);
  }
  Drop(target);
  Drop(depth);
}
// after everything of ours: large again
static void ScaleBack() {
  if (!g_scaled) return;
  IDirect3DStateBlock9* before = nullptr;
  D3DVIEWPORT9 view{};
  IDirect3DSurface9 *large = nullptr, *full = g_fullTarget, *depth = g_fullDepth;
  g_fullTarget = g_fullDepth = nullptr;
  g_scaled = false;
  if (Keep(&before) && SUCCEEDED(g_large->GetSurfaceLevel(0, &large))) {
    const bool began = SUCCEEDED(Hook_BeginScene(g_device));
    g_device->SetDepthStencilSurface(nullptr);
    const DWORD states[][2] = { { D3DRS_ZENABLE, FALSE },         { D3DRS_ZWRITEENABLE, FALSE },      { D3DRS_ALPHABLENDENABLE, FALSE },
                                { D3DRS_ALPHATESTENABLE, FALSE }, { D3DRS_STENCILENABLE, FALSE },     { D3DRS_CULLMODE, D3DCULL_NONE },
                                { D3DRS_FOGENABLE, FALSE },       { D3DRS_SCISSORTESTENABLE, FALSE }, { D3DRS_FILLMODE, D3DFILL_SOLID },
                                { D3DRS_SRGBWRITEENABLE, FALSE }, { D3DRS_CLIPPLANEENABLE, 0 },       { D3DRS_COLORWRITEENABLE, 15 } };
    for (auto& s : states) g_device->SetRenderState((D3DRENDERSTATETYPE)s[0], s[1]);
    Post_Opaque(g_device);
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(0, a, D3DTADDRESS_CLAMP);
    for (auto f : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(0, f, D3DTEXF_POINT);
    g_device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    g_device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
    g_device->SetVertexDeclaration(g_layout);
    g_device->SetVertexShader(g_vs);
    IDirect3DSurface9* whole = nullptr;
    if (SUCCEEDED(g_low->GetSurfaceLevel(0, &whole)) && whole != g_lowSurface) g_device->StretchRect(g_lowSurface, nullptr, whole, nullptr, D3DTEXF_NONE);
    Drop(whole);
    Pass(g_ps[LARGER], g_low, large, 0, 0);
    Pass(g_ps[CRISP], g_large, full, 0.85f, 0);
    if (began) g_device->EndScene();
    Back(before);
  }
  g_device->SetRenderTarget(0, full);
  g_device->SetDepthStencilSurface(depth);
  const D3DVIEWPORT9 all = { 0, 0, g_fullSize[0], g_fullSize[1], 0, 1 };
  g_device->SetViewport(&all);
  Drop(large);
  if (before) Back(before);
  Drop(full);
  Drop(depth);
  Profile_Mark("larger");
}
void Post_Begin() {
  if (g_is11) {
    g_steadyOn = g_moving = false;
    Post11_Begin();
    Profile_Start(g_device);
    return;
  }
  ScaleOn();
  if (g_device) DepthAgain();
  Profile_Start(g_device);
  g_steadyOn = g_set.steady > 0 && !g_broken && g_device && g_vs && g_depthSurface && Hook_SetTransform && g_size.Width;
  g_moving = g_steadyOn;
  if (!g_moving) {
    g_steadyFull = false;
    return;
  }
  g_turn = (g_turn + 1) % 64;
  const int turn = g_turn % 8 + 1;
  g_move[0] = (Halton(turn, 2) - 0.5f) * 2 / g_size.Width;
  g_move[1] = (Halton(turn, 3) - 0.5f) * 2 / g_size.Height;
  // the game sets its camera only when it has changed
  if (g_havePlain) {
    const D3DMATRIX m = g_plain;
    g_device->SetTransform(D3DTS_PROJECTION, &m);
  }
}
// Something else is drawn in the middle of the picture, with a camera of its own. The smoothing over time waits, and goes on afterwards
void Post_Measure(bool done) {
  if (!g_device) return;
  if (done) Profile_Mark("world");
  else Profile_Start(g_device);
}
void Post_Aside(bool begin) {
  static bool moving = false, steady = false, havePlain = false, was = false;
  static D3DMATRIX plain{}, now{};
  if (!g_device || g_is11) return;
  if (begin) {
    moving = g_moving;
    steady = g_steadyOn;
    plain = g_plain;
    havePlain = g_havePlain;
    was = SUCCEEDED(g_device->GetTransform(D3DTS_PROJECTION, &now));
    g_moving = g_steadyOn = false;
    return;
  }
  g_moving = moving;
  g_steadyOn = steady;
  g_plain = plain;
  g_havePlain = havePlain;
  if (was && Hook_SetTransform) Hook_SetTransform(g_device, D3DTS_PROJECTION, &now);
}
void Post_End() {
  if (g_is11) {
    Post11_End();
    return;
  }
  // the picture was not finished by us
  ScaleBack();
  if (!g_moving && !g_steadyOn) return;
  g_moving = false;
  g_steadyOn = false;
  if (g_havePlain) {
    const D3DMATRIX m = g_plain;
    Hook_SetTransform(g_device, D3DTS_PROJECTION, &m);
  }
}

bool Post_HasClouds() { return !g_set.valley && g_set.shader && g_set.clouds > 0 && !g_broken && g_depthSurface && g_vs; }
// the sky of the valley keeps its own clouds, but not those that come with rain: they are one flat sheet, like water above the head
bool Post_HasStorm() { return g_set.valley && g_set.shader && g_set.clouds > 0 && !g_broken && g_depthSurface && g_vs; }

// ================================================================ water
// inside of a session, before water is drawn
static bool g_aroundLater = false;
static void LookAround(const Place& place, IDirect3DTexture9* picture) {
  if (g_aroundAt == g_picture && g_around[0]) return;
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] }, light = place.above[0] + place.above[1] + place.above[2] + 0.05f;
  if (!g_around[0]) {
    for (auto& t : g_around)
      if (FAILED(g_device->CreateTexture(1024, 384, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &t, nullptr))) {
        Drop(g_around[0]);
        Drop(g_around[1]);
        return;
      }
    g_aroundCenter[3] = 0;
  }
  float way = 0;
  for (int i = 0; i < 3; i++) way += (at[i] - g_aroundCenter[i]) * (at[i] - g_aroundCenter[i]);
  // another place, another world or another time of the day: nothing of it is true any more
  if (g_aroundWorld != Scene_Known() || way > 2500.0f * 2500.0f || light > g_aroundLight * 1.4f || light < g_aroundLight / 1.4f) {
    g_aroundCenter[3] = 0;
    g_aroundLight = light;
    g_aroundWorld = Scene_Known();
  }
  g_aroundLight += (light - g_aroundLight) * 0.004f;
  g_aroundAt = g_picture;
  float centers[2][4];
  memcpy(centers[1], g_aroundCenter, 16);
  if (way > 60.0f * 60.0f || g_aroundCenter[3] == 0) memcpy(g_aroundCenter, at, 12);
  memcpy(centers[0], g_aroundCenter, 16);
  centers[0][3] = 1;
  g_device->SetPixelShaderConstantF(72, centers[0], 2);
  g_device->SetTexture(2, g_depth);
  g_device->SetTexture(3, g_around[g_aroundNow]);
  g_device->SetSamplerState(3, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
  for (auto f : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(3, f, D3DTEXF_POINT);
  PassTo(AROUND, picture, g_around[1 - g_aroundNow]);
  g_aroundNow = 1 - g_aroundNow;
  g_aroundCenter[3] = 1;
}
// water is near, but not on the screen: when the player turns to it, the mirror has to know what was here
void Post_LookAround(const View& eye, const Place& place) {
  if ((g_set.water <= 0 && g_set.materials <= 0) || Post_ShowShade() || !Ready() || !g_depthSurface || (g_aroundAt == g_picture && g_around[0])) return;
  IDirect3DSurface9* depth = nullptr;
  g_device->GetDepthStencilSurface(&depth);
  const bool ours = IsOurDepth(depth);
  Drop(depth);
  if (!ours) return;
  // the last look at the picture has it as well, and needs no copy of its own
  // and now and then is enough
  if (!g_is11) {
    static unsigned turn = 0;
    g_aroundLater = turn++ % 4 == 0;
    return;
  }
  Session s(eye, Sun{}, place);
  if (s.ready && s.deep) LookAround(place, g_copy);
  Profile_Mark("around");
}
// foam and spray where water lands, over the water
void Post_Mist(const View& eye, const Place& place) {
  if (g_set.water <= 0 || !g_noise || g_set.rocks <= 0 || Post_ShowShade() || !Ready() || !g_depthSurface || !Falls_Any()) return;
  IDirect3DSurface9* depth = nullptr;
  g_device->GetDepthStencilSurface(&depth);
  const bool ours = IsOurDepth(depth);
  Drop(depth);
  IDirect3DStateBlock9* before = nullptr;
  if (!ours || !Keep(&before)) return;
  const bool began = SUCCEEDED(Hook_BeginScene(g_device));
  SeeDepth();
  const DWORD states[][2] = {
    { D3DRS_ZENABLE, TRUE },          { D3DRS_ZWRITEENABLE, FALSE },      { D3DRS_ZFUNC, (DWORD)(g_reverse[0] > 0 ? D3DCMP_GREATEREQUAL : D3DCMP_LESSEQUAL) },
    { D3DRS_ALPHATESTENABLE, FALSE }, { D3DRS_STENCILENABLE, FALSE },     { D3DRS_CULLMODE, D3DCULL_NONE },
    { D3DRS_FOGENABLE, FALSE },       { D3DRS_SCISSORTESTENABLE, FALSE }, { D3DRS_FILLMODE, D3DFILL_SOLID },
    { D3DRS_SRGBWRITEENABLE, FALSE }, { D3DRS_CLIPPLANEENABLE, 0 },       { D3DRS_COLORWRITEENABLE, 7 }
  };
  for (auto& s : states) g_device->SetRenderState((D3DRENDERSTATETYPE)s[0], s[1]);
  Post_Opaque(g_device);
  g_device->SetPixelShaderConstantF(3, &eye.nearest, 1);
  g_device->SetPixelShaderConstantF(33, place.world[0], 8);
  SetFrame();
  D3DVIEWPORT9 view{};
  g_device->GetViewport(&view);
  Falls_Draw(g_device, g_moreVs[VS_MIST], g_ps[MIST], g_noise, eye, place, (int)view.Height, true);
  if (began) g_device->EndScene();
  Back(before);
  Profile_Mark("mist");
}

bool Post_WaterBegin(const View& eye, const Place& place) {
  if (g_set.water <= 0 || Post_ShowShade() || !Ready() || !g_depthSurface || !g_ground) return false;
  IDirect3DSurface9* depth = nullptr;
  g_device->GetDepthStencilSurface(&depth);
  const bool ours = IsOurDepth(depth);
  Drop(depth);
  if (!ours) return false;
  {
    // the picture and the distances without water
    Session s(eye, Sun{}, place);
    if (!s.ready || !s.deep) return false;
    // the copy stays as it is, the next one goes into the other texture
    std::swap(g_copy, g_bottom);
    g_device->SetTexture(2, g_depth);
    PassTo(GROUND, g_bottom, g_ground);
    Profile_Mark("water copy");
    LookAround(place, g_bottom);
    Profile_Mark("around");
  }
  Profile_Mark("water copy");
  if (g_is11) return true;
  g_device->GetRenderState(D3DRS_ZWRITEENABLE, &g_wantedWrite);
  g_leaveDepth = true;
  Hook_SetState(g_device, D3DRS_ZWRITEENABLE, TRUE);
  return true;
}
void Post_WaterEnd(const View& eye, const Sun& sun, const Place& place) {
  Profile_Mark("water polygons");
  g_leaveDepth = false;
  Hook_SetState(g_device, D3DRS_ZWRITEENABLE, g_wantedWrite);
  Session s(eye, sun, place);
  if (!s.ready || !s.deep) return;
  g_watchDepth = true;
  g_device->SetTexture(2, g_depth);
  g_device->SetTexture(4, g_ground);
  g_device->SetTexture(5, g_bottom);
  g_device->SetPixelShaderConstantF(8, g_waterLamps.light, 25);
  // who wades through it
  float feet[8][4] = {}, speed[8] = {};
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  Scene_Feet(at, feet, speed);
  for (int i = 0; i < 8; i++) feet[i][3] = feet[i][3] > 0 ? 0.12f + 0.88f * speed[i] : 0;
  g_device->SetPixelShaderConstantF(76, feet[0], 8);
  BindNoise();
  if (g_around[0]) {
    g_device->SetPixelShaderConstantF(72, g_aroundCenter, 1);
    g_device->SetTexture(3, g_around[g_aroundNow]);
    g_device->SetSamplerState(3, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
  }
  if (g_wavesAt != g_picture) {
    g_wavesAt = g_picture;
    Waves_Update(g_device, place, g_shore[0], g_shore[1], place.weather[1] > 0 ? place.rain[2] : 0);
  }
  Waves_Bind(g_device, g_set.waves);
  s.Finish(WATER, g_copy);
  for (int slot : { 8, 14, 15 }) g_device->SetTexture(slot, Post_Blank());
  Profile_Mark("water");
  Profile_Send();
}
// The game gives its water to the card also where a wall is in front of all of it, in a closed house for example. The card says how much of it was to be seen, a few
// pictures later. Where nothing was, the copies and the shader would be for nothing. What has just come into view, or after a jump of the camera, counts as seen
namespace {
struct Ask {
  IDirect3DQuery9* query = nullptr;
  bool open = false;
  unsigned at = 0;
};
Ask g_asks[2][5];
bool g_hidden[2] = {};
unsigned g_waterTurn = 100, g_answerAt[2] = {}, g_askedAt[2] = {}, g_surelyUntil = 0;
float g_waterEye[3][4] = {};
Ask* g_asking = nullptr;
}
static void DropAsks() {
  for (auto& k : g_asks)
    for (auto& a : k) {
      Drop(a.query);
      a = {};
    }
  g_hidden[0] = g_hidden[1] = false;
  g_asking = nullptr;
}
void Post_WaterTurn(const Place& place) {
  g_waterTurn++;
  if (!g_device || g_is11) return;
  float far_ = 0, turned = 0;
  for (int i = 0; i < 3; i++) {
    const float d = place.world[i][3] - g_waterEye[i][3];
    far_ += d * d;
    turned += place.world[i][2] * g_waterEye[i][2];
  }
  if (far_ > 100.0f * 100.0f || turned < 0.97f) g_surelyUntil = g_waterTurn + 5;
  memcpy(g_waterEye, place.world, sizeof(g_waterEye));
  for (int k = 0; k < 2; k++)
    for (auto& a : g_asks[k])
      if (a.open) {
        DWORD pixels = 0;
        const HRESULT hr = a.query->GetData(&pixels, sizeof(pixels), 0);
        if (hr == S_FALSE) continue;
        a.open = false;
        if (hr == S_OK && (int)(a.at - g_answerAt[k]) > 0) {
          g_answerAt[k] = a.at;
          g_hidden[k] = pixels == 0;
        }
      }
}
bool Post_WaterHidden(int kind) {
  static const bool never = GetEnvironmentVariableA("ZVISUALS_WATERALL", nullptr, 0) > 0;
  const int k = kind - 1;
  return !never && !g_is11 && g_hidden[k] && g_askedAt[k] == g_waterTurn - 1 && g_waterTurn - g_answerAt[k] <= 6 && g_waterTurn > g_surelyUntil;
}
void Post_WaterAsk(int kind, bool begin) {
  if (!g_device || g_is11) return;
  if (!begin) {
    if (g_asking) {
      g_asking->query->Issue(D3DISSUE_END);
      g_asking->open = true;
      g_asking = nullptr;
    }
    return;
  }
  const int k = kind - 1;
  for (auto& a : g_asks[k])
    if (!a.open) {
      if (!a.query && FAILED(g_device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &a.query))) return;
      if (FAILED(a.query->Issue(D3DISSUE_BEGIN))) return;
      a.at = g_askedAt[k] = g_waterTurn;
      g_asking = &a;
      return;
    }
}
// drawn without our shader: nothing to be seen of it
void Post_WaterPlain() {
  Profile_Mark("water polygons");
  Profile_Send();
}
bool Post_WaterCan() { return g_set.water > 0 && !Post_ShowShade() && !g_broken && g_device && g_depthSurface && g_ground; }

void Post_Late(const View& eye, const Sun& sun, const Place& place) {
  Watch watch("late");
  struct Large {
    ~Large() { ScaleBack(); }
  } large;
  const bool ready = Ready();
  if (!ready) return;
  if (Post_ShowShade()) return;
  Sun seen = sun;
  if (!g_depthSurface || g_is11) seen.rays = 0;
  Profile_Mark("smoke etc.");
  g_lateNow = true;
  Session s(eye, seen, place);
  g_lateNow = false;
  if (!s.ready) return;
  if (LateTest() & 1) return;
  if (!s.deep && (seen.rays > 0 || place.weather[2] > 0)) return;
  g_watchDepth = false;
  if (s.deep) g_device->SetTexture(2, g_depth);
  Profile_Mark("late copy");
  if (g_aroundLater) {
    g_aroundLater = false;
    if (s.deep && g_set.water + g_set.materials > 0) {
      LookAround(place, g_copy);
      g_device->SetTexture(3, Post_Blank());
      g_device->SetSamplerState(3, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
      for (auto f : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(3, f, D3DTEXF_LINEAR);
      Profile_Mark("around");
    }
  }
  if (g_is11) {
    const float moon[4] = { NightNow() };
    g_device->SetPixelShaderConstantF(4, moon, 1);
  }
  IDirect3DTexture9* picture = g_copy;
  g_moving = false;
  if (g_steadyOn && s.deep) {
    float numbers[4][4];
    memcpy(numbers[0], g_earlier, 48);
    // a jump of the camera is a new view
    float far_ = 0, turned = 0;
    for (int i = 0; i < 3; i++) {
      far_ += (place.world[i][3] - g_earlier[i][3]) * (place.world[i][3] - g_earlier[i][3]);
      turned += place.world[i][2] * g_earlier[i][2];
    }
    const bool go = g_steadyFull && far_ < 150.0f * 150.0f && turned > 0.90f;
    numbers[3][0] = g_move[0] * 0.5f;
    numbers[3][1] = -g_move[1] * 0.5f;
    numbers[3][2] = go ? 0.90f * std::min(g_set.steady, 1.07f) : 0;
    numbers[3][3] = 0;
    g_device->SetPixelShaderConstantF(67, numbers[0], 4);
    float movers[24][4] = {};
    const float eyeAt[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
    Scene_Movers(eyeAt, movers);
    g_device->SetPixelShaderConstantF(200, movers[0], 24);
    g_device->SetTexture(1, g_steady[g_steadyNow]);
    g_steadyNow ^= 1;
    PassTo(STEADY, g_copy, g_steady[g_steadyNow]);
    picture = g_steady[g_steadyNow];
    g_steadyFull = true;
    memcpy(g_earlier, place.world, 48);
  } else {
    g_steadyFull = false;
    if (g_set.edges > 0) {
      PassTo(EDGES, g_copy, g_smooth);
      picture = g_smooth;
    }
  }
  Profile_Mark("edges");
  if (!(LateTest() & 16)) PassTo(SMALL, picture, g_small[0]);
  if (!(LateTest() & 16))
    for (float step : { 1.0f, 2.0f, 3.0f }) {
      PassTo(BLUR, g_small[0], g_small[1], step, 0);
      PassTo(BLUR, g_small[1], g_small[0], 0, step);
    }
  Profile_Mark("glow");
  if (seen.rays > 0) {
    PassTo(RAYSTART, picture, g_corner[0]);
    PassTo(RAY, g_corner[0], g_corner[1], 0.85f, 1);
    PassTo(RAY, g_corner[1], g_corner[0], 0.12f, 1);
    g_device->SetTexture(3, g_corner[0]);
  }
  Profile_Mark("rays");
  // how bright it is: a second until the eye has got used to it
  if (g_set.daylight > 0 && s.deep && !(LateTest() & 4)) {
    const ULONGLONG time = GetTickCount64();
    const float passed = std::min((time - g_meterTime) / 1000.0f, 5.0f);
    g_meterTime = time;
    g_device->SetTexture(12, g_meter[g_meterNow]);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(12, a, D3DTEXF_POINT);
    g_meterNow ^= 1;
    PassTo(METER, g_small[0], g_meter[g_meterNow], 1 - expf(-passed * 1.6f), 0);
    g_device->SetTexture(12, g_meter[g_meterNow]);
  }
  g_inside[3] = s.deep ? g_set.daylight : 0;
  // the small distances once more: now there is water in them
  bool made = false;
  auto dist = [&] {
    if (!made) PassTo(DIST, picture, g_dist);
    made = true;
  };
  // the air around lamps. Without a texture there it would be black, which means nothing
  g_inside[2] = 0;
  const bool beams = g_sunMap && g_sunMapFar && g_set.beams > 0;
  if (s.deep && (((g_inside[1] > 0 || g_set.haze > 0) && g_waterLamps.light[2] > 0) || beams) && g_noise) {
    g_inside[2] = g_set.haze;
    // the air glows around the flame, not around the light of the game
    const Lamps flames = g_waterLamps.AtSource(false);
    g_device->SetPixelShaderConstantF(8, flames.light, 25);
    g_device->SetPixelShaderConstantF(64, g_inside, 1);
    BindNoise();
    float sunNumbers[7][4];
    memcpy(sunNumbers, g_sunNumbers, sizeof(sunNumbers));
    sunNumbers[6][1] = beams ? g_set.beams : 0;
    if (!beams) sunNumbers[6][0] = 0;
    g_device->SetPixelShaderConstantF(41, sunNumbers[0], 7);
    g_device->SetTexture(6, g_sunMap);
    g_device->SetTexture(7, g_sunMapFar);
    for (int slot : { 6, 7 }) {
      for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(slot, a, D3DTADDRESS_CLAMP);
      for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(slot, a, D3DTEXF_POINT);
    }
    PassTo(AIR, picture, g_air);
    if (beams) {
      dist();
      // the steps begin at another place in each pixel. Smoothed, but not across edges
      Smooth(g_air, g_half, 1);
    }
    g_device->SetTexture(7, Post_Blank());
    g_device->SetTexture(10, g_air);
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(10, a, D3DTADDRESS_CLAMP);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(10, a, D3DTEXF_LINEAR);
  } else g_device->SetTexture(10, Post_Blank());
  Profile_Mark("air");
  // fog in the valleys, smoke in rooms
  float fog[4] = {};
  if (s.deep && g_set.fog > 0 && g_noise) {
    const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
    static float base = 0;
    static unsigned known = 0;
    const float low = Scene_Low(at);
    // it does not jump when the camera comes to another square
    if (known != Scene_Known()) {
      known = Scene_Known();
      base = low;
    }
    base += (low - base) * 0.01f;
    const float hour = place.hour, morning = std::clamp(1 - fabsf(hour - 6.0f) / 3.5f, 0.0f, 1.0f),
                evening = std::clamp(1 - fabsf(hour - 21.0f) / 3.0f, 0.0f, 1.0f), night = hour < 5 || hour > 21 ? 1.0f : 0.0f;
    const float much = 0.40f + 0.95f * morning + 0.55f * evening + 0.35f * night + 0.65f * place.weather[1] + 0.35f * place.clouds[1];
    fog[0] = base;
    fog[1] = 230 + 160 * std::min(much, 1.5f);
    fog[2] = place.rain[3] * g_set.fog * much / 5200;
    fog[3] = (0.05f * place.rain[3] + 0.55f * (1 - place.rain[3])) * g_set.fog / 5200;
    g_device->SetPixelShaderConstantF(92, fog, 1);
    const Lamps flames = g_waterLamps.AtSource(false);
    g_device->SetPixelShaderConstantF(8, flames.light, 25);
    g_device->SetPixelShaderConstantF(41, g_sunMap && g_sunMapFar ? g_sunNumbers[0] : none7, 7);
    BindNoise();
    g_device->SetTexture(6, g_sunMap);
    g_device->SetTexture(7, g_sunMapFar);
    for (int slot : { 6, 7 }) {
      for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(slot, a, D3DTADDRESS_CLAMP);
      for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(slot, a, D3DTEXF_POINT);
    }
    PassTo(FOG, picture, g_half);
    dist();
    Smooth(g_half, g_fogMap, 1);
    g_device->SetTexture(6, Post_Blank());
    g_device->SetTexture(7, Post_Blank());
    g_device->SetTexture(8, g_half);
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) g_device->SetSamplerState(8, a, D3DTADDRESS_CLAMP);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(8, a, D3DTEXF_LINEAR);
    g_device->SetSamplerState(8, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  } else g_device->SetPixelShaderConstantF(92, fog, 1);
  Profile_Mark("fog");
  g_device->SetTexture(1, g_small[0]);
  g_device->SetPixelShaderConstantF(64, g_inside, 1);
  s.Finish(LateTest() & 2 ? HALF : FINAL, picture);
  g_device->SetTexture(8, Post_Blank());
  g_device->SetTexture(10, Post_Blank());
  g_device->SetTexture(12, Post_Blank());
  Profile_Mark("final");
  if (s.deep && !(LateTest() & 8)) {
    const float night = std::min(1 - std::clamp((std::max({ place.above[0], place.above[1], place.above[2] }) - 0.14f) / 0.20f, 0.0f, 1.0f), sun.night);
    const float strength[3] = { g_set.sparks, g_set.dust, g_set.fireflies * night * place.rain[3] * (1 - place.clouds[1]) };
    g_device->SetPixelShaderConstantF(41, g_sunNumbers[0], 7);
    g_device->SetTexture(6, g_sunMap);
    for (auto a : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) g_device->SetSamplerState(6, a, D3DTEXF_POINT);
    D3DSURFACE_DESC d{};
    s.target->GetDesc(&d);
    Sparks_Draw(g_device, g_moreVs[VS_SPARK], g_ps[SPARK], eye, place, g_waterLamps, strength, d.Height);
    Profile_Mark("sparks");
    BindNoise();
    Glow_Draw(g_device, g_moreVs[VS_GLOW], g_ps[GLOW], eye, place, d.Width, d.Height);
    g_device->SetTexture(6, Post_Blank());
  }
  Profile_Mark("sparks");
}

// The things in the bags are drawn over the finished picture, and the game compares their depth with that of the world: leaves or a shoulder right
// before the camera cut pieces out of them in a trade. Nothing needs the world any more by then
void Post_Interface() {
  if (!g_device || g_is11 || g_broken || !g_vs || !g_depthSurface || !Hook_Clear) return;
  IDirect3DSurface9* depth = nullptr;
  if (FAILED(g_device->GetDepthStencilSurface(&depth)) || !depth) return;
  Drop(depth);
  D3DVIEWPORT9 was{};
  IDirect3DSurface9* target = nullptr;
  D3DSURFACE_DESC d{};
  g_device->GetViewport(&was);
  if (SUCCEEDED(g_device->GetRenderTarget(0, &target)) && target) target->GetDesc(&d);
  Drop(target);
  if (!d.Width) return;
  const D3DVIEWPORT9 all = { 0, 0, d.Width, d.Height, 0, 1 };
  g_device->SetViewport(&all);
  Hook_Clear(g_device, 0, nullptr, D3DCLEAR_ZBUFFER, 0, g_reverse[0] > 0 ? 0.0f : 1.0f, 0);
  g_device->SetViewport(&was);
}

void Post_Rain(bool on) {
  if (!g_device || !Hook_SetState || on == g_rainNow) return;
  if (on) {
    g_device->GetRenderState(D3DRS_ZWRITEENABLE, &g_rainWrite);
    static bool told = false;
    if (!told) {
      told = true;
      Log("rain: writes depth %lu", g_rainWrite);
    }
    Hook_SetState(g_device, D3DRS_ZWRITEENABLE, FALSE);
    g_rainNow = true;
  } else {
    g_rainNow = false;
    Hook_SetState(g_device, D3DRS_ZWRITEENABLE, g_rainWrite);
  }
}

bool Post_ShowShade() {
  static const bool show = GetEnvironmentVariableA("ZVISUALS_SHADE", nullptr, 0) > 0;
  return show;
}
static const char* g_savePath = nullptr;
static bool g_saveQuarter = false;
static void SaveNow(const char* path, bool quarter);
void Post_Save(const char* path, bool quarter) {
  if (!g_searched) FindDevice();
  if (!g_device) return;
  g_savePath = path;
  g_saveQuarter = quarter;
  if (g_is11) Post11_Now([] { SaveNow(g_savePath, g_saveQuarter); });
  else SaveNow(path, quarter);
}
static void SaveNow(const char* path, bool quarter) {
  IDirect3DSurface9 *target = nullptr, *plain = nullptr;
  if (FAILED(g_device->GetRenderTarget(0, &target)) || !target) return;
  D3DSURFACE_DESC d{};
  target->GetDesc(&d);
  // with MSAA there are several samples for each pixel, so first a plain copy
  IDirect3DSurface9* flat = nullptr;
  if (g_is11) d.Format = D3DFMT_A8R8G8B8;
  if ((g_is11 || d.MultiSampleType != D3DMULTISAMPLE_NONE) &&
      SUCCEEDED(g_device->CreateRenderTarget(d.Width, d.Height, d.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &flat, nullptr))) {
    g_device->StretchRect(target, nullptr, flat, nullptr, D3DTEXF_NONE);
    Drop(target);
    target = flat;
  }
  // a quarter of the size, for films of single pictures
  IDirect3DSurface9* less = nullptr;
  if (quarter && SUCCEEDED(g_device->CreateRenderTarget(d.Width / 4, d.Height / 4, d.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &less, nullptr))) {
    g_device->StretchRect(target, nullptr, less, nullptr, D3DTEXF_LINEAR);
    Drop(target);
    target = less;
    d.Width /= 4;
    d.Height /= 4;
  }
  D3DLOCKED_RECT r{};
  if (SUCCEEDED(g_device->CreateOffscreenPlainSurface(d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &plain, nullptr)) &&
      SUCCEEDED(g_device->GetRenderTargetData(target, plain)) && SUCCEEDED(plain->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
    BITMAPFILEHEADER f{ 0x4D42, 54 + d.Width * d.Height * 4, 0, 0, 54 };
    BITMAPINFOHEADER b{ 40, (LONG)d.Width, -(LONG)d.Height, 1, 32 };
    std::ofstream out(path, std::ios::binary);
    out.write((const char*)&f, sizeof(f));
    out.write((const char*)&b, sizeof(b));
    for (UINT y = 0; y < d.Height; y++) out.write((const char*)r.pBits + y * r.Pitch, d.Width * 4);
    plain->UnlockRect();
  }
  Drop(plain);
  Drop(target);
}

}  // namespace ENGINE
