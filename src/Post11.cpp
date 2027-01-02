// GD3D11 draws with Direct3D 11 and in its own order, and the engine hardly draws anything itself any more. So the moments for our own drawing are found in what
// it tells Direct3D: first all things without light into three pictures (color, direction, gloss), then the light, then water, then smoke and glass. Its shaders
// are told apart by the names of their numbers. The drawing itself is the same as with Direct3D 9, by way of Device11.cpp.

#include <Windows.h>
#include <Union/Hook.h>
#include <d3d11_1.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>
#include "Device11.h"
#include "Hang11.h"
#include "Post11.h"
#include "Source11.h"
#include "Visuals.h"

namespace ENGINE {

template <class T> static void Drop(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}
template <class T> static void Keep(T*& at, T* now) {
  if (now) now->AddRef();
  Drop(at);
  at = now;
}

static ID3D11DeviceContext* g_context = nullptr;
static ID3D11Device* g_device = nullptr;
static DWORD g_thread = 0;

bool Post11_Here() {
  for (const char* name : { "g2a_avx2.dll", "g2a_avx.dll", "g2a.dll", "g1.dll", "g1_avx.dll", "g1_avx2.dll", "g1a.dll", "g1a_avx.dll", "g1a_avx2.dll" })
    if (GetModuleHandleA(name)) return true;
  return false;
}

// ================================================================ what a shader of GD3D11 is for
enum Purpose { OTHER, SUNLIGHT, WATER, LAMPLIGHT, MATERIAL, MATERIAL_CUT, BODY_VS, NODE_VS };
static std::unordered_map<void*, Purpose> g_purpose;
static CRITICAL_SECTION g_lock;
static bool Has(const BYTE* p, size_t n, const char* word) {
  const size_t l = strlen(word);
  for (size_t i = 0; i + l <= n; i++)
    if (p[i] == (BYTE)word[0] && !memcmp(p + i, word, l)) return true;
  return false;
}
static Purpose PurposeOf(const void* code, size_t size) {
  const BYTE* p = (const BYTE*)code;
  if (size < 32 || memcmp(p, "DXBC", 4)) return OTHER;
  const UINT* head = (const UINT*)p;
  for (UINT i = 0; i < head[7] && 32 + i * 4 + 4 <= size; i++) {
    const UINT at = head[8 + i];
    if (at + 8 > size || memcmp(p + at, "RDEF", 4)) continue;
    const size_t n = std::min<size_t>(*(const UINT*)(p + at + 4), size - at - 8);
    const BYTE* names = p + at + 8;
    if (Has(names, n, "SQ_ShadowView")) return SUNLIGHT;
    if (Has(names, n, "RI_ViewportSize")) return WATER;
    if (Has(names, n, "BT_Transforms")) return BODY_VS;
    if (Has(names, n, "M_Fatness")) return NODE_VS;
    if (Has(names, n, "MI_SpecularIntensity") && Has(names, n, "TX_Texture0")) return Has(names, n, "DIST_DrawDistance") ? MATERIAL_CUT : MATERIAL;
    if (Has(names, n, "PL_InvProj") || Has(names, n, "Pl_Color") || Has(names, n, "PL_Color")) return LAMPLIGHT;
  }
  return OTHER;
}
// The device on which GD3D11 makes the shaders that are known: the one that draws the game. Others make one too, only to look at it, zInventory 0.1.1 for
// example, and that came last
static std::atomic<ID3D11Device*> g_draws{ nullptr };
typedef HRESULT(WINAPI* CreatePsFn)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11PixelShader**);
static CreatePsFn Hook_CreatePs = nullptr;
static HRESULT WINAPI CreatePs_h(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* link, ID3D11PixelShader** out) {
  const HRESULT hr = Hook_CreatePs(device, code, size, link, out);
  if (SUCCEEDED(hr) && out && *out && !Device11::Busy()) {
    const Purpose what = PurposeOf(code, size);
    if (what != OTHER) g_draws = device;
    EnterCriticalSection(&g_lock);
    if (what != OTHER) g_purpose[*out] = what;
    else g_purpose.erase(*out);
    LeaveCriticalSection(&g_lock);
  }
  return hr;
}

typedef HRESULT(WINAPI* CreateVsFn)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11VertexShader**);
static CreateVsFn Hook_CreateVs = nullptr;
static HRESULT WINAPI CreateVs_h(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* link, ID3D11VertexShader** out) {
  const HRESULT hr = Hook_CreateVs(device, code, size, link, out);
  if (SUCCEEDED(hr) && out && *out && !Device11::Busy()) {
    const Purpose what = PurposeOf(code, size);
    if (what != OTHER) g_draws = device;
    EnterCriticalSection(&g_lock);
    if (what == BODY_VS || what == NODE_VS) g_purpose[*out] = what;
    else g_purpose.erase(*out);
    LeaveCriticalSection(&g_lock);
  }
  return hr;
}
static Purpose What(void* shader) {
  if (!shader) return OTHER;
  EnterCriticalSection(&g_lock);
  const auto it = g_purpose.find(shader);
  const Purpose what = it != g_purpose.end() ? it->second : OTHER;
  LeaveCriticalSection(&g_lock);
  return what;
}

// ================================================================ the picture of GD3D11, step by step
enum Step { OUTSIDE, WAITING, SOLID, LIGHT, LIT, DONE };
static Step g_step = OUTSIDE;
static void Watch11(const char* where);
static bool g_swapping = false;
static ID3D11RenderTargetView *g_solid[3] = {}, *g_picture = nullptr;
static ID3D11DepthStencilView* g_depth = nullptr;
static ID3D11Texture2D* g_depthTexture = nullptr;
static D3D11_VIEWPORT g_view{};
static UINT g_width = 0, g_height = 0;
static bool g_waterNow = false, g_solidDone = false, g_earlyDone = false, g_lateDone = false;
static Purpose g_shaderNow = OTHER;
static float g_projection[4] = {};  // near, far, half width, half height
static unsigned g_frame = 0;

// ZVISUALS_TRACE11=n: writes down everything that happens in the n-th picture
static int g_trace = -1;
static bool Tracing() { return g_trace > 0 && (int)g_frame == g_trace && g_step != OUTSIDE; }
static std::string Name(ID3D11View* v) {
  if (!v) return "-";
  ID3D11Resource* r = nullptr;
  ID3D11Texture2D* t = nullptr;
  v->GetResource(&r);
  char s[80] = "?";
  if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t))) {
    D3D11_TEXTURE2D_DESC d{};
    t->GetDesc(&d);
    sprintf(s, "%p(%ux%u f%d)", (void*)t, d.Width, d.Height, d.Format);
    t->Release();
  }
  Drop(r);
  return s;
}
static ID3D11Texture2D* TextureOf(ID3D11View* v) {
  ID3D11Resource* r = nullptr;
  ID3D11Texture2D* t = nullptr;
  if (v) v->GetResource(&r);
  if (r) r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t);
  Drop(r);
  // the view keeps it alive
  if (t) t->Release();
  return t;
}
static bool Mine(ID3D11DeviceContext* c) { return g_step != OUTSIDE && !g_swapping && c == g_context && !Device11::Busy() && GetCurrentThreadId() == g_thread; }

// Near and far, as GD3D11 has them: they are in the numbers of its vertex shaders. The last two rows of a projection are 0 0 a b and 0 0 1 0
static bool FindProjection(const float* m, size_t count) {
  for (size_t i = 0; i + 16 <= count; i += 4) {
    const float* p = m + i;
    for (int turned = 0; turned < 2; turned++) {
      auto at = [&](int r, int c) { return turned ? p[c * 4 + r] : p[r * 4 + c]; };
      if (at(3, 0) == 0 && at(3, 1) == 0 && at(3, 2) == 1 && at(3, 3) == 0 && at(2, 0) == 0 && at(2, 1) == 0 && at(0, 0) > 0.1f && at(1, 1) > 0.1f &&
          at(1, 0) == 0 && at(0, 1) == 0 && at(0, 3) == 0 && at(1, 3) == 0) {
        const float a = at(2, 2), b = at(2, 3);
        if (a == 0 || b <= 0) continue;
        // z = a + b / distance: 1 at the near end, 0 at the far one
        const float far_ = -b / a, near_ = b / (1 - a);
        if (!(far_ > 1000) || !(near_ > 0) || near_ > 100) continue;
        const float now[4] = { near_, far_, 1 / at(0, 0), 1 / at(1, 1) };
        if (fabsf(now[1] - g_projection[1]) > 1) Log("GD3D11: near %.2f, far %.0f, view %.3f x %.3f", now[0], now[1], now[2], now[3]);
        memcpy(g_projection, now, 16);
        return true;
      }
    }
  }
  return false;
}
static void ReadProjection() {
  // later only now and then, or the processor would wait for the graphics card in each picture
  if (g_projection[1] > 0 && g_frame % 64) return;
  ID3D11Buffer* b[4] = {};
  g_context->VSGetConstantBuffers(0, 4, b);
  for (int i = 0; i < 4; i++) {
    if (!b[i]) continue;
    D3D11_BUFFER_DESC d{};
    b[i]->GetDesc(&d);
    if (d.ByteWidth < 64 || d.ByteWidth > 4096) continue;
    D3D11_BUFFER_DESC s{ d.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0 };
    ID3D11Buffer* stage = nullptr;
    if (FAILED(g_device->CreateBuffer(&s, nullptr, &stage))) continue;
    g_context->CopyResource(stage, b[i]);
    D3D11_MAPPED_SUBRESOURCE m{};
    bool found = false;
    if (SUCCEEDED(g_context->Map(stage, 0, D3D11_MAP_READ, 0, &m))) {
      found = FindProjection((const float*)m.pData, d.ByteWidth / 4);
      g_context->Unmap(stage, 0);
    }
    stage->Release();
    if (found) break;
  }
  for (auto*& x : b) Drop(x);
}
const float* Post11_Projection() { return g_projection[1] > 0 ? g_projection : nullptr; }

// ---------------------------------------------------------------- materials: our shader instead of that of GD3D11, while it draws the world and the people
// each picture has its numbers in a buffer of its own: thousands of changes to one buffer in a single picture are too much for some drivers
struct Known {
  IDirect3DTexture9* texture = nullptr;
  const void* picture = nullptr;
  unsigned seen = 0;
  ID3D11Buffer* buffer[2] = {};
  float numbers[2][4][4] = {};
};
static std::unordered_map<ID3D11ShaderResourceView*, Known> g_known;
static std::unordered_set<void*> g_unknown;
static ID3D11PixelShader* g_theirs = nullptr;
static ID3D11ShaderResourceView* g_base = nullptr;
static Purpose g_theirsIs = OTHER, g_vsIs = OTHER;
static int g_body = 0, g_swapOff = 0;
static bool g_ready = false;
static ID3D11Buffer* g_bodyNumbers = nullptr;
static ID3D11SamplerState *g_samplers[5] = {}, *g_theirSamplers[3] = {};
// a detail texture that is always there
static ID3D11ShaderResourceView* g_plain = nullptr;
static void Fill(ID3D11Buffer*& b, const void* data, UINT size) {
  if (!b) {
    D3D11_BUFFER_DESC d{ size, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    if (FAILED(g_device->CreateBuffer(&d, nullptr, &b))) return;
  }
  D3D11_MAPPED_SUBRESOURCE m{};
  if (SUCCEEDED(g_context->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
    memcpy(m.pData, data, size);
    g_context->Unmap(b, 0);
  }
}
// once in each picture, before the first of them
static void PrepareMaterials() {
  g_ready = true;
  IDirect3DTexture9* all[5] = {};
  Post_Surfaces11(Post11_Place(), all);
  if (!g_samplers[0])
    for (int i = 0; i < 5; i++) {
      D3D11_SAMPLER_DESC d{};
      d.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
      d.ComparisonFunc = D3D11_COMPARISON_NEVER;
      d.MaxLOD = D3D11_FLOAT32_MAX;
      d.MaxAnisotropy = 1;
      d.AddressU = i < 3 ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_MIRROR;
      d.AddressV = i == 2 ? D3D11_TEXTURE_ADDRESS_CLAMP : d.AddressU;
      d.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
      if (i == 2) d.MaxLOD = 0;
      g_device->CreateSamplerState(&d, &g_samplers[i]);
    }
  ID3D11ShaderResourceView* const noise = Device11::Read(all[1]);
  ID3D11ShaderResourceView* const v[3] = { Device11::Read(all[2]), Device11::Read(all[3]), Device11::Read(all[4]) };
  g_plain = Device11::Read(all[0]);
  ID3D11SamplerState* const s[3] = { g_samplers[0], g_samplers[2], g_samplers[3] };
  ID3D11Buffer* const b = Device11::PixelNumbers();
  g_swapping = true;
  g_context->PSGetSamplers(5, 3, g_theirSamplers);
  g_context->PSSetShaderResources(3, 1, &noise);
  g_context->PSSetShaderResources(5, 3, v);
  g_context->PSSetSamplers(5, 3, s);
  g_context->PSSetConstantBuffers(Source11::SLOT_WORLD, 1, &b);
  g_swapping = false;
  // which pictures the new textures are
  if (!g_unknown.empty()) {
    static unsigned last = 0;
    if (g_frame - last > 20 || g_unknown.size() > 20) {
      last = g_frame;
      std::unordered_map<void*, const void*> names;
      Post11_Names(g_unknown, names);
      for (void* v : g_unknown) {
        const auto n = names.find(v);
        const auto k = g_known.find((ID3D11ShaderResourceView*)v);
        if (n != names.end() && k != g_known.end()) k->second.picture = n->second;
      }
      g_unknown.clear();
    }
  }
  if (g_frame % 300 == 0)
    for (auto it = g_known.begin(); it != g_known.end();)
      if (g_frame - it->second.seen > 1800) {
        Drop(it->second.texture);
        Drop(it->second.buffer[0]);
        Drop(it->second.buffer[1]);
        it = g_known.erase(it);
      } else ++it;
}
// GD3D11 binds three textures, a shader and a buffer for each material. Ours take their places in the same calls
static ID3D11PixelShader* g_actual = nullptr;
static ID3D11ShaderResourceView* g_theirViews[3] = {};
static ID3D11Buffer *g_theirBuffer = nullptr, *g_actualBuffer = nullptr;
static Material11 g_material;
static ID3D11Buffer* g_materialBuffer = nullptr;
static bool g_have = false, g_viewsOurs = false;
static int g_materialBody = 0;
static unsigned g_changes = 0, g_extra = 0;
static int BodyNow() { return g_vsIs == BODY_VS || g_vsIs == NODE_VS ? g_body : 0; }
// what belongs to the texture that is bound as the first
static bool Find(bool cut) {
  g_have = false;
  g_materialBody = BodyNow();
  if (g_swapOff == 1 || !g_base || (g_swapOff == 4 && g_materialBody)) return false;
  if (!g_ready) PrepareMaterials();
  Known& k = g_known[g_base];
  if (!k.texture) {
    k.texture = Device11::Wrap(g_base);
    g_unknown.insert(g_base);
  }
  k.seen = g_frame;
  const int n = g_materialBody ? 1 : 0;
  if (!Post_Material11(k.picture, k.texture, cut, g_materialBody, g_material)) return false;
  if (!k.buffer[n] || memcmp(k.numbers[n], g_material.numbers, sizeof(g_material.numbers))) {
    memcpy(k.numbers[n], g_material.numbers, sizeof(g_material.numbers));
    Fill(k.buffer[n], g_material.numbers, sizeof(g_material.numbers));
  }
  g_materialBuffer = k.buffer[n];
  return g_have = true;
}
static bool IsMaterial() { return g_theirsIs == MATERIAL || g_theirsIs == MATERIAL_CUT; }
static void SetViews() {
  ID3D11ShaderResourceView* v[2] = { g_theirViews[1], g_theirViews[2] };
  if (g_have) {
    v[0] = Device11::Read(g_material.heights);
    v[1] = g_material.detail ? Device11::Read(g_material.detail) : g_plain;
  }
  g_swapping = true;
  g_context->PSSetShaderResources(1, 2, v);
  g_swapping = false;
  g_viewsOurs = g_have;
  g_extra++;
}
static void SetBuffer(ID3D11Buffer* b) {
  if (b == g_actualBuffer) return;
  g_swapping = true;
  g_context->PSSetConstantBuffers(Source11::SLOT_MATERIAL, 1, &b);
  g_swapping = false;
  g_actualBuffer = b;
  g_changes++;
}
// which shader draws now. What it needs is there afterwards
static ID3D11PixelShader* Choose() {
  if (!IsMaterial()) return g_theirs;
  if (g_have && g_materialBody != BodyNow()) Find(g_theirsIs == MATERIAL_CUT);
  // the same material with another shader
  if (g_have) Post_Material11Shader(g_theirsIs == MATERIAL_CUT, g_materialBody, g_material);
  if (g_have != g_viewsOurs) SetViews();
  SetBuffer(g_have ? g_materialBuffer : g_theirBuffer);
  return g_have ? Device11::Shader(g_material.shader) : g_theirs;
}
static void Swap() {
  ID3D11PixelShader* const p = Choose();
  if (p == g_actual) return;
  g_swapping = true;
  g_context->PSSetShader(p, nullptr, 0);
  g_swapping = false;
  g_actual = p;
  g_changes++;
}
bool Post11_Solids() { return g_step == SOLID && !Device11::Busy(); }
void Post11_Body(int body) {
  g_body = body;
  if (!body) return;
  float n[27][4];
  Post_BodyNumbers11(n);
  Fill(g_bodyNumbers, n, sizeof(n));
  g_swapping = true;
  g_context->PSSetConstantBuffers(Source11::SLOT_BODY, 1, &g_bodyNumbers);
  g_swapping = false;
}
static void EndMaterials() {
  if (g_theirs && g_actual != g_theirs) {
    g_swapping = true;
    g_context->PSSetShader(g_theirs, nullptr, 0);
    g_swapping = false;
    g_actual = g_theirs;
  }
  if (g_frame == 100 || g_frame == 1000) Log("GD3D11: %u changes and %u more for %u materials", g_changes, g_extra, (unsigned)g_known.size());
  g_changes = g_extra = 0;
  // nothing of ours stays there: some of these pictures are painted anew later on
  if (g_ready) {
    g_swapping = true;
    ID3D11ShaderResourceView* const none[8] = {};
    ID3D11Buffer* const no[2] = {};
    g_context->PSSetShaderResources(0, 8, none);
    g_context->PSSetConstantBuffers(4, 2, no);
    if (g_actualBuffer != g_theirBuffer) g_context->PSSetConstantBuffers(Source11::SLOT_MATERIAL, 1, &g_theirBuffer);
    g_context->PSSetSamplers(5, 3, g_theirSamplers);
    for (auto*& s : g_theirSamplers) Drop(s);
    g_swapping = false;
  }
  Post11_ModelsEnd();
}

// our drawing, between two calls of GD3D11
extern bool g_debug;
static void TellErrors();
static void Inside(ID3D11RenderTargetView* const* targets, int count, void (*draw)(), const char* before, const char* after) {
  if (g_debug) TellErrors();
  Hang11_Mark(before);
  Device11::Enter(targets, count, g_depth, g_view);
  draw();
  if (g_debug) TellErrors();
  Device11::Leave();
  Hang11_Mark(after);
}
// for tests: ZVISUALS_SKIP11 = 1 nothing of ours among the solid things, 2 no early part, 4 no water, 8 no late part
static bool Skip11(int part) {
  static const int skip = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_SKIP11", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  return (skip & part) != 0;
}
static void EndSolid() {
  if (g_step != SOLID) return;
  Watch11("solid");
  EndMaterials();
  ReadProjection();
  g_step = LIGHT;
  if (!g_solidDone && g_projection[1] > 0) {
    g_solidDone = true;
    if (Skip11(1)) return;
    if (Tracing()) Log("TRACE ==== our things");
    Inside(g_solid, 3, Post11_Solid, "the world with our materials", "end of our solid things");
  }
}
static void Early() {
  if (g_earlyDone || !g_picture) return;
  g_earlyDone = true;
  if (Tracing()) Log("TRACE ==== early");
  if (g_projection[1] > 0 && !Skip11(2)) Inside(&g_picture, 1, Post11_Early, "GD3D11: shadows and light", "end of our early part");
}
static void EndWater() {
  if (!g_waterNow) return;
  g_waterNow = false;
  if (Tracing()) Log("TRACE ==== water");
  if (g_projection[1] > 0 && g_picture && !Skip11(4)) Inside(&g_picture, 1, Post11_Water, "GD3D11: water", "end of our water");
}
static void Late() {
  if (g_lateDone || !g_picture || !g_earlyDone) return;
  g_lateDone = true;
  g_step = DONE;
  if (Tracing()) Log("TRACE ==== late");
  if (g_projection[1] > 0 && !Skip11(8)) Inside(&g_picture, 1, Post11_Last, "GD3D11: smoke, glass and lamps", "end of our late part");
}

static void OnTargets(UINT n, ID3D11RenderTargetView* const* t, ID3D11DepthStencilView* depth) {
  EndWater();
  if (Tracing()) {
    std::string s;
    for (UINT i = 0; i < n && t; i++) s += " " + Name(t[i]);
    Log("TRACE targets %u:%s, depth %s", n, s.c_str(), Name(depth).c_str());
  }
  if (n >= 3 && t && t[0] && t[1] && t[2] && depth && (g_step == WAITING || g_step == SOLID)) {
    ID3D11Texture2D* first = TextureOf(t[0]);
    D3D11_TEXTURE2D_DESC d{};
    if (first) first->GetDesc(&d);
    if (d.Width < 320) return;
    for (int i = 0; i < 3; i++) Keep(g_solid[i], t[i]);
    Keep(g_depth, depth);
    g_depthTexture = TextureOf(depth);
    g_width = d.Width;
    g_height = d.Height;
    g_view = { 0, 0, (float)d.Width, (float)d.Height, 0, 1 };
    if (g_step == WAITING) Hang11_Mark("GD3D11: end of the last picture");
    g_step = SOLID;
  }
}
static void OnShader(ID3D11PixelShader* s) {
  const Purpose what = What(s);
  if (what != WATER) EndWater();
  if (Tracing() && what != OTHER)
    Log("TRACE shader %s", what == SUNLIGHT ? "SUN" : what == WATER ? "WATER" : what == LAMPLIGHT ? "LAMP" : what == MATERIAL ? "MATERIAL" : "MATERIAL CUT");
  g_shaderNow = what;
}
static void AfterDraw(const char* how, UINT count) {
  if (Tracing()) {
    static UINT calls = 0;
    static Step last = OUTSIDE;
    if (g_step != SOLID || last != g_step || ++calls % 200 == 0) Log("TRACE %s %u, shader %d", how, count, g_shaderNow);
    last = g_step;
  }
  if (g_shaderNow == SUNLIGHT && !g_earlyDone) {
    // the picture with its light is what is drawn into now
    ID3D11RenderTargetView* t = nullptr;
    g_context->OMGetRenderTargets(1, &t, nullptr);
    ID3D11Texture2D* texture = TextureOf(t);
    D3D11_TEXTURE2D_DESC d{};
    if (texture) texture->GetDesc(&d);
    if (d.Width == g_width && d.Height == g_height) {
      Keep(g_picture, t);
      g_step = LIT;
      Early();
    }
    Drop(t);
  } else if (g_shaderNow == WATER && g_step == LIT) g_waterNow = true;
}

typedef void(WINAPI* SetTargetsFn)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*, ID3D11DepthStencilView*);
typedef void(WINAPI* SetPsFn)(ID3D11DeviceContext*, ID3D11PixelShader*, ID3D11ClassInstance* const*, UINT);
typedef void(WINAPI* DrawIndexedFn)(ID3D11DeviceContext*, UINT, UINT, INT);
typedef void(WINAPI* DrawFn)(ID3D11DeviceContext*, UINT, UINT);
typedef void(WINAPI* ClearDepthFn)(ID3D11DeviceContext*, ID3D11DepthStencilView*, UINT, FLOAT, UINT8);
typedef void(WINAPI* CopyFn)(ID3D11DeviceContext*, ID3D11Resource*, ID3D11Resource*);
// Direct3D 11 changes the functions behind its context while it runs. Each of them gets a hook when it is seen
static const int kWays = 4;
static SetTargetsFn g_setTargets[kWays];
static SetPsFn g_setPs[kWays];
static DrawIndexedFn g_drawIndexed[kWays];
static DrawFn g_draw[kWays];
static ClearDepthFn g_clearDepth[kWays];
static CopyFn g_copy[kWays];
template <int W> static void WINAPI SetTargets_h(ID3D11DeviceContext* c, UINT n, ID3D11RenderTargetView* const* t, ID3D11DepthStencilView* d) {
  if (Mine(c)) OnTargets(n, t, d);
  g_setTargets[W](c, n, t, d);
}
template <int W> static void WINAPI SetPs_h(ID3D11DeviceContext* c, ID3D11PixelShader* s, ID3D11ClassInstance* const* i, UINT n) {
  const bool mine = Mine(c);
  if (mine) OnShader(s);
  if (mine && g_step == SOLID) {
    g_theirs = s;
    g_theirsIs = g_shaderNow;
    ID3D11PixelShader* const p = Choose();
    if (p != s) {
      if (p != g_actual) g_setPs[W](c, p, nullptr, 0);
      g_actual = p;
      return;
    }
    g_actual = s;
  }
  g_setPs[W](c, s, i, n);
}
typedef void(WINAPI* SetVsFn)(ID3D11DeviceContext*, ID3D11VertexShader*, ID3D11ClassInstance* const*, UINT);
typedef void(WINAPI* SetViewsFn)(ID3D11DeviceContext*, UINT, UINT, ID3D11ShaderResourceView* const*);
static SetVsFn g_setVs[kWays];
static SetViewsFn g_setViews[kWays];
template <int W> static void WINAPI SetVs_h(ID3D11DeviceContext* c, ID3D11VertexShader* s, ID3D11ClassInstance* const* i, UINT n) {
  g_setVs[W](c, s, i, n);
  if (!Mine(c)) return;
  const Purpose was = g_vsIs;
  g_vsIs = What(s);
  if (g_step == SOLID && g_body && was != g_vsIs) Swap();
}
template <int W> static void WINAPI SetViews_h(ID3D11DeviceContext* c, UINT first, UINT n, ID3D11ShaderResourceView* const* v) {
  if (first != 0 || !n || !v || !Mine(c) || g_step != SOLID) return g_setViews[W](c, first, n, v);
  g_base = v[0];
  for (UINT i = 0; i < 3 && i < n; i++) g_theirViews[i] = v[i];
  ID3D11ShaderResourceView* ours[16];
  if (n <= 16 && Find(g_theirsIs == MATERIAL_CUT)) {
    for (UINT i = 0; i < n; i++) ours[i] = v[i];
    ours[1] = Device11::Read(g_material.heights);
    ours[2] = g_material.detail ? Device11::Read(g_material.detail) : g_plain;
    g_setViews[W](c, 0, std::max(n, 3u), ours);
    g_viewsOurs = true;
  } else {
    g_setViews[W](c, 0, n, v);
    if (n >= 3) g_viewsOurs = false;
  }
  // the shader may stay as it is
  if (IsMaterial()) Swap();
}
typedef void(WINAPI* SetBuffersFn)(ID3D11DeviceContext*, UINT, UINT, ID3D11Buffer* const*);
static SetBuffersFn g_setBuffers[kWays];
template <int W> static void WINAPI SetBuffers_h(ID3D11DeviceContext* c, UINT first, UINT n, ID3D11Buffer* const* b) {
  if (first == Source11::SLOT_MATERIAL && n == 1 && b && Mine(c) && g_step == SOLID) {
    g_theirBuffer = *b;
    if (g_have && IsMaterial() && g_actualBuffer == g_materialBuffer) return;
    g_actualBuffer = *b;
  }
  g_setBuffers[W](c, first, n, b);
}
template <int W> static void WINAPI DrawIndexed_h(ID3D11DeviceContext* c, UINT n, UINT s, INT b) {
  g_drawIndexed[W](c, n, s, b);
  if (Mine(c)) AfterDraw("indexed", n);
}
template <int W> static void WINAPI Draw_h(ID3D11DeviceContext* c, UINT n, UINT s) {
  g_draw[W](c, n, s);
  if (Mine(c)) AfterDraw("draw", n);
}
template <int W> static void WINAPI ClearDepth_h(ID3D11DeviceContext* c, ID3D11DepthStencilView* d, UINT flags, FLOAT z, UINT8 s) {
  if (Mine(c)) {
    if (Tracing()) Log("TRACE clear depth %s to %.1f", Name(d).c_str(), z);
    if (g_earlyDone && d && TextureOf(d) == g_depthTexture) {
      EndWater();
      Late();
    }
  }
  g_clearDepth[W](c, d, flags, z, s);
}
template <int W> static void WINAPI Copy_h(ID3D11DeviceContext* c, ID3D11Resource* to, ID3D11Resource* from) {
  if (Mine(c)) {
    if (Tracing()) Log("TRACE copy %p to %p%s", (void*)from, (void*)to, from == (ID3D11Resource*)g_depthTexture ? " (depth)" : "");
    // the depth is copied when all solid things have been drawn, and the light comes next
    if (from == (ID3D11Resource*)g_depthTexture) EndSolid();
  }
  g_copy[W](c, to, from);
}
struct Place11 {
  int at;
  void* to[kWays];
  void** old;
  std::vector<void*> known;
};
template <class F, class... T> static Place11 Ways(int at, F* old, T... to) { return { at, { (void*)to... }, (void**)old, {} }; }
static std::vector<Place11> g_places;
static void Attach() {
  if (g_places.empty())
    g_places = { Ways(33, g_setTargets, &SetTargets_h<0>, &SetTargets_h<1>, &SetTargets_h<2>, &SetTargets_h<3>),
                 Ways(11, g_setVs, &SetVs_h<0>, &SetVs_h<1>, &SetVs_h<2>, &SetVs_h<3>),
                 Ways(16, g_setBuffers, &SetBuffers_h<0>, &SetBuffers_h<1>, &SetBuffers_h<2>, &SetBuffers_h<3>),
                 Ways(8, g_setViews, &SetViews_h<0>, &SetViews_h<1>, &SetViews_h<2>, &SetViews_h<3>),
                 Ways(9, g_setPs, &SetPs_h<0>, &SetPs_h<1>, &SetPs_h<2>, &SetPs_h<3>),
                 Ways(12, g_drawIndexed, &DrawIndexed_h<0>, &DrawIndexed_h<1>, &DrawIndexed_h<2>, &DrawIndexed_h<3>),
                 Ways(13, g_draw, &Draw_h<0>, &Draw_h<1>, &Draw_h<2>, &Draw_h<3>),
                 Ways(53, g_clearDepth, &ClearDepth_h<0>, &ClearDepth_h<1>, &ClearDepth_h<2>, &ClearDepth_h<3>),
                 Ways(47, g_copy, &Copy_h<0>, &Copy_h<1>, &Copy_h<2>, &Copy_h<3>) };
  void** table = *(void***)g_context;
  for (Place11& p : g_places) {
    void* const f = table[p.at];
    if (std::find(p.known.begin(), p.known.end(), f) != p.known.end() || p.known.size() >= kWays) continue;
    const size_t way = p.known.size();
    p.known.push_back(f);
    p.old[way] = (void*)*Union::CreateHook(f, (void (*)())p.to[way], Union::HookType::Hook_Detours);
    if (way) Log("GD3D11: function %d of the context has another way (%u)", p.at, (unsigned)way);
  }
}

// ================================================================ how it begins
typedef HRESULT(WINAPI* CreateDeviceFn)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*,
                                        ID3D11DeviceContext**);
static CreateDeviceFn Hook_CreateDevice = nullptr;
static void Take(ID3D11Device* device) {
  Drop(g_context);
  Drop(g_device);
  g_device = device;
  g_device->AddRef();
  g_device->GetImmediateContext(&g_context);
}
static void Found(ID3D11Device* device) {
  if (!device || g_device) return;
  Take(device);
  Hook_CreateVs = *Union::CreateHook((*(void***)device)[12], &CreateVs_h, Union::HookType::Hook_Detours);
  Hook_CreatePs = *Union::CreateHook((*(void***)device)[15], &CreatePs_h, Union::HookType::Hook_Detours);
}
bool g_debug = false;
static void TellErrors() {
  static ID3D11InfoQueue* queue = nullptr;
  if (!queue && FAILED(g_device->QueryInterface(__uuidof(ID3D11InfoQueue), (void**)&queue))) {
    g_debug = false;
    return;
  }
  static std::unordered_map<int, int> told;
  static std::vector<char> room(65536);
  const UINT64 n = queue->GetNumStoredMessages();
  for (UINT64 i = 0; i < n; i++) {
    SIZE_T size = 0;
    queue->GetMessage(i, nullptr, &size);
    if (size > room.size()) room.resize(size);
    auto* m = (D3D11_MESSAGE*)room.data();
    if (SUCCEEDED(queue->GetMessage(i, m, &size)) && m->Severity <= D3D11_MESSAGE_SEVERITY_WARNING && told[m->ID]++ < 3)
      Log("D3D11 says (step %d, %s) %d: %.700s", g_step, Device11::Busy() ? "ours" : "theirs", m->ID, m->pDescription);
  }
  queue->ClearStoredMessages();
}
// May the driver work on several threads of its own? That of AMD must not: with our materials in between it gave up after some seconds
// (DXGI_ERROR_DRIVER_INTERNAL_ERROR, the card was "removed"). That of NVIDIA needs them: without, a picture took 18 instead of 12 ms on an RTX 4070.
// [VISUALS] DriverThreads=0 or 1 in Gothic.ini decides it for any card. The settings of the game are not there yet, so the file is read directly
static bool DriverThreads(IDXGIAdapter* adapter) {
  if (GetEnvironmentVariableA("ZVISUALS_THREADS11", nullptr, 0)) return true;
  char ini[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, ini, MAX_PATH);
  if (char* const end = strrchr(ini, '\\')) strcpy_s(end + 1, MAX_PATH - (end + 1 - ini), "Gothic.ini");
  const int wanted = (int)GetPrivateProfileIntA("VISUALS", "DriverThreads", -1, ini);
  if (wanted >= 0) return wanted != 0;
  DXGI_ADAPTER_DESC d{};
  return adapter && SUCCEEDED(adapter->GetDesc(&d)) && d.VendorId == 0x10DE;
}
static HRESULT WINAPI CreateDevice_h(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE m, UINT f, const D3D_FEATURE_LEVEL* l, UINT n, UINT v, ID3D11Device** d,
                                     D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** c) {
  if (!DriverThreads(a)) f |= D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
  // for tests: ZVISUALS_DEBUG11 writes down what Direct3D has to say
  g_debug = GetEnvironmentVariableA("ZVISUALS_DEBUG11", nullptr, 0) > 0;
  if (g_debug) f |= D3D11_CREATE_DEVICE_DEBUG;
  HRESULT hr = Hook_CreateDevice(a, t, m, f, l, n, v, d, got, c);
  if (FAILED(hr) && g_debug) {
    g_debug = false;
    hr = Hook_CreateDevice(a, t, m, f & ~D3D11_CREATE_DEVICE_DEBUG, l, n, v, d, got, c);
    Log("GD3D11: no debugging (%08lX)", hr);
  }
  // the last one counts, until one of them is at work: a device may be made only to see what the card can do
  if (SUCCEEDED(hr) && d && *d && !g_draws) {
    if (g_device) Take(*d);
    else Found(*d);
  }
  return hr;
}
// when the DLL is loaded, before there is a device
void Post11_Start() {
  InitializeCriticalSection(&g_lock);
  if (!Post11_Here()) return;
  HMODULE dll = LoadLibraryA("d3d11.dll");
  void* create = dll ? (void*)GetProcAddress(dll, "D3D11CreateDevice") : nullptr;
  if (create) Hook_CreateDevice = *Union::CreateHook(create, &CreateDevice_h, Union::HookType::Hook_Detours);
}
// nullptr = there is no way
IDirect3DDevice9* Post11_Device() {
  g_thread = GetCurrentThreadId();
  char v[8] = {};
  if (GetEnvironmentVariableA("ZVISUALS_TRACE11", v, sizeof(v)) > 0) g_trace = atoi(v);
  // for tests: 1 = no materials, 2 = none with holes, 3 = only those, 4 = no bodies
  if (GetEnvironmentVariableA("ZVISUALS_NOSWAP11", v, sizeof(v)) > 0) g_swapOff = atoi(v);
  if (ID3D11Device* const draws = g_draws; draws && draws != g_device) Take(draws);
  if (!g_device) {
    Log("GD3D11: its device was made before this plugin came, no shader");
    return nullptr;
  }
  int sun = 0, water = 0;
  for (auto& p : g_purpose) {
    sun += p.second == SUNLIGHT;
    water += p.second == WATER;
  }
  Log("GD3D11: %d shaders for the sun, %d for water", sun, water);
  {
    int n[12] = {};
    for (auto& p : g_purpose) n[p.second]++;
    Log("GD3D11: %d + %d for materials, %d for bodies, %d for what they carry", n[MATERIAL], n[MATERIAL_CUT], n[BODY_VS], n[NODE_VS]);
  }
  if (!sun) {
    Log("!!! this GD3D11 is not known: no shader");
    return nullptr;
  }
  Attach();
  Hang11_Start(g_device, g_context);
  return Device11::Make(g_device, g_context);
}

static void Watch11(const char* where) {
  static const bool on = GetEnvironmentVariableA("ZVISUALS_WATCH11", nullptr, 0) > 0;
  static bool dead = false;
  if (!on || dead) return;
  const HRESULT hr = g_device->GetDeviceRemovedReason();
  if (hr != S_OK) dead = true;
  if (hr != S_OK || g_frame % 30 == 0) {
    size_t free_ = 0, largest = 0;
    MEMORY_BASIC_INFORMATION m{};
    for (char* p = nullptr; VirtualQuery(p, &m, sizeof(m)); p = (char*)m.BaseAddress + m.RegionSize) {
      if (m.State == MEM_FREE) {
        free_ += m.RegionSize;
        largest = std::max(largest, (size_t)m.RegionSize);
      }
      if ((size_t)m.BaseAddress + m.RegionSize < (size_t)p) break;
    }
    Log("WATCH %s picture %u: %08lX, %u MB free, largest %u, %u materials, %u changes, %u more", where, g_frame, hr, (unsigned)(free_ >> 20),
        (unsigned)(largest >> 20), (unsigned)g_known.size(), g_changes, g_extra);
  }
}
void Post11_Begin() {
  if (!g_context) return;
  Watch11("begin");
  g_frame++;
  Hang11_Picture(g_frame, g_width, g_height);
  Attach();
  g_step = WAITING;
  g_solidDone = g_earlyDone = g_lateDone = g_waterNow = false;
  g_shaderNow = g_theirsIs = g_vsIs = OTHER;
  g_theirs = nullptr;
  g_base = nullptr;
  g_ready = false;
  g_actual = nullptr;
  g_theirBuffer = g_actualBuffer = nullptr;
  for (auto*& v : g_theirViews) v = nullptr;
  g_have = g_viewsOurs = false;
}
void Post11_End() {
  if (g_step == OUTSIDE) return;
  Watch11("end");
  EndWater();
  Late();
  g_step = OUTSIDE;
  static int told = 0;
  if (told < 3 && g_frame > 60) {
    told++;
    Log("GD3D11 picture %u: solid %d, light %d, end %d%s", g_frame, g_solidDone, g_earlyDone, g_lateDone,
        told == 3 && !g_solidDone && !g_lateDone ? " !!! nothing of this plugin can be seen" : "");
  }
  for (auto*& t : g_solid) Drop(t);
  Drop(g_picture);
  Drop(g_depth);
  g_depthTexture = nullptr;
  if (g_debug) TellErrors();
  // or its pictures could not change their size
  Device11::Forget();
}
void Post11_Now(void (*draw)()) {
  if (!g_context) return;
  ID3D11RenderTargetView* t = nullptr;
  g_context->OMGetRenderTargets(1, &t, nullptr);
  if (!t) return;
  D3D11_TEXTURE2D_DESC d{};
  if (ID3D11Texture2D* p = TextureOf(t)) p->GetDesc(&d);
  Device11::Enter(&t, 1, nullptr, { 0, 0, (float)d.Width, (float)d.Height, 0, 1 });
  draw();
  Device11::Leave();
  t->Release();
  Device11::Forget();
}

}  // namespace ENGINE
