#include "Device11.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

#undef min
#undef max

namespace Device11 {

template <class T> static void Drop(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}
static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
struct Clock11 : IDirect3DQuery9 {
  ID3D11Query* q;
  D3DQUERYTYPE type;
  ULONG refs = 1;
  // the one that measures the clock itself runs from one picture to the next
  static Clock11*& Open() {
    static Clock11* o = nullptr;
    return o;
  }
  Clock11(ID3D11Query* made, D3DQUERYTYPE t) : q(made), type(t) {}
  HRESULT WINAPI QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
  ULONG WINAPI AddRef() override { return ++refs; }
  ULONG WINAPI Release() override {
    if (--refs) return refs;
    if (Open() == this) {
      g_ctx->End(q);
      Open() = nullptr;
    }
    q->Release();
    delete this;
    return 0;
  }
  HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
    if (d) *d = nullptr;
    return D3DERR_NOTAVAILABLE;
  }
  D3DQUERYTYPE WINAPI GetType() override { return type; }
  DWORD WINAPI GetDataSize() override { return 8; }
  HRESULT WINAPI Issue(DWORD) override {
    if (type == D3DQUERYTYPE_TIMESTAMP) {
      g_ctx->End(q);
      return S_OK;
    }
    if (Open()) g_ctx->End(Open()->q);
    Open() = this;
    g_ctx->Begin(q);
    return S_OK;
  }
  HRESULT WINAPI GetData(void* to, DWORD, DWORD) override {
    if (type == D3DQUERYTYPE_TIMESTAMP) return g_ctx->GetData(q, to, 8, 0) == S_OK ? S_OK : S_FALSE;
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};
    if (Open() == this || g_ctx->GetData(q, &d, sizeof(d), 0) != S_OK) return S_FALSE;
    *(UINT64*)to = d.Disjoint ? 0 : d.Frequency;
    return S_OK;
  }
};
static bool g_busy = false;
bool Busy() { return g_busy; }

// formats that Direct3D 9 does not know keep their number behind this
static const DWORD kOwnFormat = 0x44580000;
static const D3DFORMAT kIntz = (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z'), kNull = (D3DFORMAT)MAKEFOURCC('N', 'U', 'L', 'L');
static DXGI_FORMAT To11(D3DFORMAT f) {
  if (((DWORD)f & 0xFFFF0000) == kOwnFormat) return (DXGI_FORMAT)((DWORD)f & 0xFFFF);
  switch ((DWORD)f) {
    case D3DFMT_A8R8G8B8: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case D3DFMT_X8R8G8B8: return DXGI_FORMAT_B8G8R8X8_UNORM;
    case D3DFMT_A16B16G16R16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case D3DFMT_A16B16G16R16: return DXGI_FORMAT_R16G16B16A16_UNORM;
    case D3DFMT_R32F: return DXGI_FORMAT_R32_FLOAT;
    case D3DFMT_R16F: return DXGI_FORMAT_R16_FLOAT;
    case D3DFMT_G16R16F: return DXGI_FORMAT_R16G16_FLOAT;
    case D3DFMT_DXT1: return DXGI_FORMAT_BC1_UNORM;
    case D3DFMT_DXT3: return DXGI_FORMAT_BC2_UNORM;
    case D3DFMT_DXT5: return DXGI_FORMAT_BC3_UNORM;
  }
  return DXGI_FORMAT_UNKNOWN;
}
static D3DFORMAT To9(DXGI_FORMAT f) {
  switch (f) {
    case DXGI_FORMAT_B8G8R8A8_UNORM: return D3DFMT_A8R8G8B8;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return D3DFMT_A16B16G16R16F;
    case DXGI_FORMAT_BC1_UNORM: return D3DFMT_DXT1;
    case DXGI_FORMAT_BC2_UNORM: return D3DFMT_DXT3;
    case DXGI_FORMAT_BC3_UNORM: return D3DFMT_DXT5;
    default: return (D3DFORMAT)(kOwnFormat | (DWORD)f);
  }
}
static UINT Bytes(DXGI_FORMAT f) {
  switch (f) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM: return 8;
    case DXGI_FORMAT_BC1_UNORM: return 8;
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC3_UNORM: return 16;
    default: return 4;
  }
}
static bool Blocks(DXGI_FORMAT f) { return f == DXGI_FORMAT_BC1_UNORM || f == DXGI_FORMAT_BC2_UNORM || f == DXGI_FORMAT_BC3_UNORM; }
// a depth map can only be read as something else than it is
static DXGI_FORMAT DepthFamily(DXGI_FORMAT f) {
  switch (f) {
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: return DXGI_FORMAT_R24G8_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: return DXGI_FORMAT_R32G8X24_TYPELESS;
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_R16_UNORM: return DXGI_FORMAT_R16_TYPELESS;
    default: return DXGI_FORMAT_R32_TYPELESS;
  }
}
static DXGI_FORMAT DepthRead(DXGI_FORMAT family) {
  return family == DXGI_FORMAT_R24G8_TYPELESS      ? DXGI_FORMAT_R24_UNORM_X8_TYPELESS
         : family == DXGI_FORMAT_R32G8X24_TYPELESS ? DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS
         : family == DXGI_FORMAT_R16_TYPELESS      ? DXGI_FORMAT_R16_UNORM
                                                   : DXGI_FORMAT_R32_FLOAT;
}
static DXGI_FORMAT DepthWrite(DXGI_FORMAT family) {
  return family == DXGI_FORMAT_R24G8_TYPELESS      ? DXGI_FORMAT_D24_UNORM_S8_UINT
         : family == DXGI_FORMAT_R32G8X24_TYPELESS ? DXGI_FORMAT_D32_FLOAT_S8X24_UINT
         : family == DXGI_FORMAT_R16_TYPELESS      ? DXGI_FORMAT_D16_UNORM
                                                   : DXGI_FORMAT_D32_FLOAT;
}

// ================================================================ things
static unsigned g_nextId = 1;
template <class I> struct Counted : I {
  ULONG refs = 1;
  const unsigned id = g_nextId++;
  virtual ~Counted() {}
  HRESULT WINAPI QueryInterface(REFIID, void** p) override {
    if (p) *p = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return ++refs; }
  ULONG WINAPI Release() override {
    const ULONG r = --refs;
    if (!r) delete this;
    return r;
  }
};
static IDirect3DDevice9* g_self = nullptr;
template <class I> struct Resource : Counted<I> {
  HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
    if (d) {
      *d = g_self;
      g_self->AddRef();
    }
    return D3D_OK;
  }
  HRESULT WINAPI SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return E_NOTIMPL; }
  HRESULT WINAPI GetPrivateData(REFGUID, void*, DWORD*) override { return E_NOTIMPL; }
  HRESULT WINAPI FreePrivateData(REFGUID) override { return E_NOTIMPL; }
  DWORD WINAPI SetPriority(DWORD) override { return 0; }
  DWORD WINAPI GetPriority() override { return 0; }
  void WINAPI PreLoad() override {}
};
struct Tex;
// one level of a texture, or a target of the game
struct Surf : Resource<IDirect3DSurface9> {
  Tex* owner = nullptr;
  UINT level = 0, w = 0, h = 0;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  D3DFORMAT told = D3DFMT_UNKNOWN;
  bool foreign = false, nothing = false;
  ID3D11Texture2D* texture = nullptr;
  ID3D11RenderTargetView* write = nullptr;
  ID3D11DepthStencilView* deep = nullptr;
  std::vector<BYTE> memory;
  bool plain = false;  // only in memory
  ~Surf() {
    Drop(write);
    Drop(deep);
    Drop(texture);
  }
  ULONG WINAPI AddRef() override;
  ULONG WINAPI Release() override;
  D3DRESOURCETYPE WINAPI GetType() override { return D3DRTYPE_SURFACE; }
  HRESULT WINAPI GetContainer(REFIID, void**) override { return E_NOTIMPL; }
  HRESULT WINAPI GetDesc(D3DSURFACE_DESC* d) override {
    *d = {};
    d->Format = told;
    d->Type = D3DRTYPE_SURFACE;
    d->Width = w;
    d->Height = h;
    d->Pool = plain ? D3DPOOL_SYSTEMMEM : D3DPOOL_DEFAULT;
    // the depth of the game cannot be used as a texture. This makes Post.cpp copy it, as it does with MSAA
    d->MultiSampleType = foreign && deep ? D3DMULTISAMPLE_2_SAMPLES : D3DMULTISAMPLE_NONE;
    return D3D_OK;
  }
  UINT Pitch() const { return Blocks(format) ? std::max((w + 3) / 4, 1u) * Bytes(format) : w * Bytes(format); }
  UINT Rows() const { return Blocks(format) ? std::max((h + 3) / 4, 1u) : h; }
  HRESULT WINAPI LockRect(D3DLOCKED_RECT* r, const RECT*, DWORD) override {
    memory.resize(Pitch() * Rows());
    r->Pitch = Pitch();
    r->pBits = memory.data();
    return D3D_OK;
  }
  HRESULT WINAPI UnlockRect() override;
  HRESULT WINAPI GetDC(HDC*) override { return E_NOTIMPL; }
  HRESULT WINAPI ReleaseDC(HDC) override { return E_NOTIMPL; }
  ID3D11RenderTargetView* Write() {
    if (!write && texture) {
      D3D11_RENDER_TARGET_VIEW_DESC v{};
      v.Format = format;
      v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
      v.Texture2D.MipSlice = level;
      g_dev->CreateRenderTargetView(texture, &v, &write);
    }
    return write;
  }
};
struct Tex : Resource<IDirect3DTexture9> {
  ID3D11Texture2D* texture = nullptr;
  ID3D11ShaderResourceView* read = nullptr;
  std::vector<Surf*> levels;
  UINT w = 0, h = 0;
  D3DFORMAT told = D3DFMT_UNKNOWN;
  bool memory = false, mips = false;
  ~Tex() {
    for (Surf* s : levels) delete s;
    Drop(read);
    Drop(texture);
  }
  D3DRESOURCETYPE WINAPI GetType() override { return D3DRTYPE_TEXTURE; }
  DWORD WINAPI SetLOD(DWORD) override { return 0; }
  DWORD WINAPI GetLOD() override { return 0; }
  DWORD WINAPI GetLevelCount() override { return (DWORD)levels.size(); }
  HRESULT WINAPI SetAutoGenFilterType(D3DTEXTUREFILTERTYPE) override { return D3D_OK; }
  D3DTEXTUREFILTERTYPE WINAPI GetAutoGenFilterType() override { return D3DTEXF_LINEAR; }
  void WINAPI GenerateMipSubLevels() override {
    if (read && mips) g_ctx->GenerateMips(read);
  }
  HRESULT WINAPI GetLevelDesc(UINT level, D3DSURFACE_DESC* d) override {
    if (level < levels.size()) return levels[level]->GetDesc(d);
    *d = {};
    d->Format = told;
    d->Type = D3DRTYPE_SURFACE;
    d->Width = std::max(w >> level, 1u);
    d->Height = std::max(h >> level, 1u);
    return D3D_OK;
  }
  HRESULT WINAPI GetSurfaceLevel(UINT level, IDirect3DSurface9** s) override {
    if (level >= levels.size()) return D3DERR_INVALIDCALL;
    *s = levels[level];
    (*s)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI LockRect(UINT level, D3DLOCKED_RECT* r, const RECT* p, DWORD flags) override {
    return level < levels.size() ? levels[level]->LockRect(r, p, flags) : D3DERR_INVALIDCALL;
  }
  HRESULT WINAPI UnlockRect(UINT level) override { return level < levels.size() ? levels[level]->UnlockRect() : D3DERR_INVALIDCALL; }
  HRESULT WINAPI AddDirtyRect(const RECT*) override { return D3D_OK; }
};
// a level lives as long as its texture
ULONG Surf::AddRef() { return owner ? owner->AddRef() : Counted::AddRef(); }
ULONG Surf::Release() { return owner ? owner->Release() : Counted::Release(); }
HRESULT Surf::UnlockRect() {
  // textures that are written directly: small ones, once in each picture
  if (owner && !owner->memory && texture) g_ctx->UpdateSubresource(texture, level, nullptr, memory.data(), Pitch(), 0);
  return D3D_OK;
}

struct Buf {
  ID3D11Buffer* buffer = nullptr;
  std::vector<BYTE> memory;
  UINT size = 0, from = 0;
  bool Make(UINT bytes, UINT bind) {
    size = bytes;
    D3D11_BUFFER_DESC b{ bytes, D3D11_USAGE_DEFAULT, bind, 0, 0, 0 };
    return SUCCEEDED(g_dev->CreateBuffer(&b, nullptr, &buffer));
  }
  HRESULT Lock(UINT at, UINT bytes, void** p) {
    if (!bytes) bytes = size - at;
    if (at + bytes > size) return D3DERR_INVALIDCALL;
    from = at;
    memory.resize(bytes);
    *p = memory.data();
    return D3D_OK;
  }
  void Unlock() {
    if (memory.empty()) return;
    const D3D11_BOX box = { from, 0, 0, from + (UINT)memory.size(), 1, 1 };
    g_ctx->UpdateSubresource(buffer, 0, &box, memory.data(), 0, 0);
    std::vector<BYTE>().swap(memory);
  }
};
struct Points : Resource<IDirect3DVertexBuffer9> {
  Buf b;
  ~Points() { Drop(b.buffer); }
  D3DRESOURCETYPE WINAPI GetType() override { return D3DRTYPE_VERTEXBUFFER; }
  HRESULT WINAPI Lock(UINT at, UINT bytes, void** p, DWORD) override { return b.Lock(at, bytes, p); }
  HRESULT WINAPI Unlock() override {
    b.Unlock();
    return D3D_OK;
  }
  HRESULT WINAPI GetDesc(D3DVERTEXBUFFER_DESC* d) override {
    *d = {};
    d->Size = b.size;
    return D3D_OK;
  }
};
struct Corners : Resource<IDirect3DIndexBuffer9> {
  Buf b;
  D3DFORMAT format = D3DFMT_INDEX16;
  ~Corners() { Drop(b.buffer); }
  D3DRESOURCETYPE WINAPI GetType() override { return D3DRTYPE_INDEXBUFFER; }
  HRESULT WINAPI Lock(UINT at, UINT bytes, void** p, DWORD) override { return b.Lock(at, bytes, p); }
  HRESULT WINAPI Unlock() override {
    b.Unlock();
    return D3D_OK;
  }
  HRESULT WINAPI GetDesc(D3DINDEXBUFFER_DESC* d) override {
    *d = {};
    d->Size = b.size;
    d->Format = format;
    return D3D_OK;
  }
};
struct Layout : Counted<IDirect3DVertexDeclaration9> {
  std::vector<D3DVERTEXELEMENT9> all;
  HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
    *d = g_self;
    g_self->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI GetDeclaration(D3DVERTEXELEMENT9*, UINT*) override { return E_NOTIMPL; }
};
struct Vs : Counted<IDirect3DVertexShader9> {
  ID3D11VertexShader* shader = nullptr;
  std::vector<BYTE> code;
  ~Vs() { Drop(shader); }
  HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
    *d = g_self;
    g_self->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI GetFunction(void*, UINT*) override { return E_NOTIMPL; }
};
struct Ps : Counted<IDirect3DPixelShader9> {
  ID3D11PixelShader* shader = nullptr;
  ~Ps() { Drop(shader); }
  HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
    *d = g_self;
    g_self->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI GetFunction(void*, UINT*) override { return E_NOTIMPL; }
};

// ================================================================ settings
// textures 0..15 belong to the pixels, 16..19 to the corners
static const int kSlots = 20;
struct Stream {
  Points* from = nullptr;
  UINT offset = 0, stride = 0, often = 1;
};
struct State {
  Surf *target[4] = {}, *depth = nullptr;
  D3DVIEWPORT9 view{};
  Tex* picture[kSlots] = {};
  DWORD sampler[kSlots][16] = {};
  DWORD render[256] = {};
  Vs* vs = nullptr;
  Ps* ps = nullptr;
  Layout* layout = nullptr;
  Stream stream[2];
  Corners* corners = nullptr;
  float vertex[256][4] = {}, pixel[224][4] = {};
  template <class F> void Each(F f) {
    for (auto*& t : target) f(t);
    f(depth);
    for (auto*& p : picture) f(p);
    f(vs);
    f(ps);
    f(layout);
    f(corners);
    for (auto& s : stream) f(s.from);
  }
};
static State g_now;
static bool g_newTargets, g_newView, g_newPictures, g_newSamplers, g_newShaders, g_newLayout, g_newStreams, g_newStates, g_newVertex, g_newPixel;
static void AllNew() {
  g_newTargets = g_newView = g_newPictures = g_newSamplers = g_newShaders = g_newLayout = g_newStreams = g_newStates = g_newVertex = g_newPixel = true;
}
static ID3D11Buffer *g_vertexNumbers = nullptr, *g_pixelNumbers = nullptr, *g_ring = nullptr;
static const UINT kRing = 4 << 20;
static UINT g_ringAt = 0;

struct Block : Counted<IDirect3DStateBlock9> {
  State s;
  Block() : s(g_now) {
    s.Each([](auto*& p) {
      if (p) p->AddRef();
    });
  }
  ~Block() {
    s.Each([](auto*& p) {
      if (p) p->Release();
    });
  }
  HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
    *d = g_self;
    g_self->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI Capture() override { return E_NOTIMPL; }
  HRESULT WINAPI Apply() override {
    s.Each([](auto*& p) {
      if (p) p->AddRef();
    });
    State old = g_now;
    // as in Direct3D 9: targets are no part of it
    Surf* targets[4];
    memcpy(targets, g_now.target, sizeof(targets));
    Surf* const depth = g_now.depth;
    g_now = s;
    for (int i = 0; i < 4; i++) std::swap(g_now.target[i], targets[i]);
    Surf* mine = g_now.depth;
    g_now.depth = depth;
    memcpy(old.target, targets, sizeof(targets));
    old.depth = mine;
    old.Each([](auto*& p) {
      if (p) p->Release();
    });
    AllNew();
    return D3D_OK;
  }
};
template <class T> static bool Put(T*& at, T* now) {
  if (at == now) return false;
  if (now) now->AddRef();
  T* const old = at;
  at = now;
  if (old) old->Release();
  return true;
}

static D3D11_BLEND Blend11(DWORD b) {
  switch (b) {
    case D3DBLEND_ZERO: return D3D11_BLEND_ZERO;
    case D3DBLEND_ONE: return D3D11_BLEND_ONE;
    case D3DBLEND_SRCCOLOR: return D3D11_BLEND_SRC_COLOR;
    case D3DBLEND_INVSRCCOLOR: return D3D11_BLEND_INV_SRC_COLOR;
    case D3DBLEND_SRCALPHA: return D3D11_BLEND_SRC_ALPHA;
    case D3DBLEND_INVSRCALPHA: return D3D11_BLEND_INV_SRC_ALPHA;
    case D3DBLEND_DESTALPHA: return D3D11_BLEND_DEST_ALPHA;
    case D3DBLEND_INVDESTALPHA: return D3D11_BLEND_INV_DEST_ALPHA;
    case D3DBLEND_DESTCOLOR: return D3D11_BLEND_DEST_COLOR;
    case D3DBLEND_INVDESTCOLOR: return D3D11_BLEND_INV_DEST_COLOR;
  }
  return D3D11_BLEND_ONE;
}
static bool g_failedOnce = false;
static void ApplyStates() {
  const DWORD* r = g_now.render;
  const bool several = g_now.target[1] != nullptr;
  static std::map<std::vector<DWORD>, ID3D11BlendState*> blends;
  static std::map<std::vector<DWORD>, ID3D11DepthStencilState*> depths;
  static std::map<std::vector<DWORD>, ID3D11RasterizerState*> rasters;
  const DWORD on = r[D3DRS_ALPHABLENDENABLE] ? 1 : 0;
  ID3D11BlendState*& b =
      blends[{ on, on ? r[D3DRS_SRCBLEND] : 0, on ? r[D3DRS_DESTBLEND] : 0, on ? r[D3DRS_BLENDOP] : 0, r[D3DRS_COLORWRITEENABLE], several ? 1ul : 0ul }];
  if (!b) {
    D3D11_BLEND_DESC d{};
    d.IndependentBlendEnable = several;
    for (int i = 0; i < 4; i++) {
      auto& t = d.RenderTarget[i];
      t.BlendEnable = on;
      t.SrcBlend = Blend11(r[D3DRS_SRCBLEND]);
      t.DestBlend = Blend11(r[D3DRS_DESTBLEND]);
      t.BlendOp = on ? (D3D11_BLEND_OP)std::clamp<DWORD>(r[D3DRS_BLENDOP], 1, 5) : D3D11_BLEND_OP_ADD;
      t.SrcBlendAlpha = D3D11_BLEND_ONE;
      t.DestBlendAlpha = D3D11_BLEND_ONE;
      t.BlendOpAlpha = on && r[D3DRS_BLENDOP] == D3DBLENDOP_MAX ? D3D11_BLEND_OP_MAX : D3D11_BLEND_OP_ADD;
      t.RenderTargetWriteMask = (UINT8)(r[D3DRS_COLORWRITEENABLE] & 15);
      // what only lies over a thing leaves its direction and its light alone
      if (several && on) t.RenderTargetWriteMask = i ? 0 : 7;
    }
    if (FAILED(g_dev->CreateBlendState(&d, &b))) b = nullptr;
  }
  g_ctx->OMSetBlendState(b, nullptr, 0xFFFFFFFF);
  ID3D11DepthStencilState*& z = depths[{ r[D3DRS_ZENABLE], r[D3DRS_ZWRITEENABLE], r[D3DRS_ZFUNC] }];
  if (!z) {
    D3D11_DEPTH_STENCIL_DESC d{};
    d.DepthEnable = r[D3DRS_ZENABLE] != 0;
    d.DepthWriteMask = r[D3DRS_ZWRITEENABLE] ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    d.DepthFunc = (D3D11_COMPARISON_FUNC)std::clamp<DWORD>(r[D3DRS_ZFUNC], 1, 8);
    if (FAILED(g_dev->CreateDepthStencilState(&d, &z))) z = nullptr;
  }
  g_ctx->OMSetDepthStencilState(z, 0);
  ID3D11RasterizerState*& a = rasters[{ r[D3DRS_CULLMODE], r[D3DRS_FILLMODE] }];
  if (!a) {
    D3D11_RASTERIZER_DESC d{};
    d.FillMode = r[D3DRS_FILLMODE] == D3DFILL_WIREFRAME ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
    d.CullMode = r[D3DRS_CULLMODE] == D3DCULL_CW ? D3D11_CULL_FRONT : r[D3DRS_CULLMODE] == D3DCULL_CCW ? D3D11_CULL_BACK : D3D11_CULL_NONE;
    d.DepthClipEnable = TRUE;
    if (FAILED(g_dev->CreateRasterizerState(&d, &a))) a = nullptr;
  }
  g_ctx->RSSetState(a);
}
static ID3D11SamplerState* SamplerOf(const DWORD* s) {
  static std::map<std::vector<DWORD>, ID3D11SamplerState*> all;
  ID3D11SamplerState*& p = all[{ s[D3DSAMP_ADDRESSU], s[D3DSAMP_ADDRESSV], s[D3DSAMP_MINFILTER], s[D3DSAMP_MAGFILTER], s[D3DSAMP_MIPFILTER],
                                 s[D3DSAMP_MIPMAPLODBIAS], s[D3DSAMP_MAXANISOTROPY] }];
  if (!p) {
    D3D11_SAMPLER_DESC d{};
    auto way = [](DWORD a) { return a >= 1 && a <= 5 ? (D3D11_TEXTURE_ADDRESS_MODE)a : D3D11_TEXTURE_ADDRESS_WRAP; };
    const bool many = s[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC;
    d.AddressU = way(s[D3DSAMP_ADDRESSU]);
    d.AddressV = way(s[D3DSAMP_ADDRESSV]);
    d.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    d.Filter = many ? D3D11_FILTER_ANISOTROPIC
                    : (D3D11_FILTER)((s[D3DSAMP_MINFILTER] >= D3DTEXF_LINEAR ? 0x10 : 0) | (s[D3DSAMP_MAGFILTER] >= D3DTEXF_LINEAR ? 0x4 : 0) |
                                     (s[D3DSAMP_MIPFILTER] == D3DTEXF_LINEAR ? 0x1 : 0));
    d.MaxAnisotropy = std::clamp<DWORD>(s[D3DSAMP_MAXANISOTROPY], 1, 16);
    memcpy(&d.MipLODBias, &s[D3DSAMP_MIPMAPLODBIAS], 4);
    d.ComparisonFunc = D3D11_COMPARISON_NEVER;
    d.MaxLOD = s[D3DSAMP_MIPFILTER] == D3DTEXF_NONE ? 0 : D3D11_FLOAT32_MAX;
    if (FAILED(g_dev->CreateSamplerState(&d, &p))) p = nullptr;
  }
  return p;
}
static ID3D11InputLayout* LayoutOf(Layout* l, Vs* v) {
  static std::unordered_map<unsigned long long, ID3D11InputLayout*> all;
  const unsigned long long key = (unsigned long long)l->id << 32 | v->id;
  const auto known = all.find(key);
  if (known != all.end()) return known->second;
  static const char* const names[] = { "POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL",    "PSIZE", "TEXCOORD",
                                       "TANGENT",  "BINORMAL",    "TESSFACTOR",   "POSITIONT", "COLOR" };
  static const DXGI_FORMAT formats[] = { DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         DXGI_FORMAT_B8G8R8A8_UNORM };
  std::vector<D3D11_INPUT_ELEMENT_DESC> d;
  for (const D3DVERTEXELEMENT9& e : l->all) {
    if (e.Usage > 10 || e.Type > 4) continue;
    // the second stream has one row for each piece
    d.push_back({ names[e.Usage], e.UsageIndex, formats[e.Type], e.Stream, e.Offset, e.Stream ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA,
                  e.Stream ? 1u : 0u });
  }
  ID3D11InputLayout* made = nullptr;
  if (FAILED(g_dev->CreateInputLayout(d.data(), (UINT)d.size(), v->code.data(), v->code.size(), &made))) made = nullptr;
  return all[key] = made;
}
static void Upload(ID3D11Buffer* b, const void* from, UINT bytes) {
  D3D11_MAPPED_SUBRESOURCE m{};
  if (SUCCEEDED(g_ctx->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
    memcpy(m.pData, from, bytes);
    g_ctx->Unmap(b, 0);
  }
}
static bool Apply(D3DPRIMITIVETYPE type) {
  if (!g_busy || !g_now.vs || !g_now.layout) return false;
  if (g_newTargets) {
    // a picture that is written cannot be read at the same time
    ID3D11ShaderResourceView* none[16] = {};
    g_ctx->PSSetShaderResources(0, 16, none);
    g_ctx->VSSetShaderResources(0, 4, none);
    ID3D11RenderTargetView* t[4] = {};
    for (int i = 0; i < 4; i++)
      if (g_now.target[i] && !g_now.target[i]->nothing) t[i] = g_now.target[i]->Write();
    g_ctx->OMSetRenderTargets(4, t, g_now.depth ? g_now.depth->deep : nullptr);
    g_newTargets = false;
    g_newPictures = g_newStates = true;
  }
  if (g_newView) {
    const D3DVIEWPORT9& v = g_now.view;
    const D3D11_VIEWPORT w = { (float)v.X, (float)v.Y, (float)v.Width, (float)v.Height, v.MinZ, v.MaxZ };
    g_ctx->RSSetViewports(1, &w);
    g_newView = false;
  }
  if (g_newPictures) {
    ID3D11ShaderResourceView* v[kSlots] = {};
    for (int i = 0; i < kSlots; i++) v[i] = g_now.picture[i] ? g_now.picture[i]->read : nullptr;
    g_ctx->PSSetShaderResources(0, 16, v);
    g_ctx->VSSetShaderResources(0, 4, v + 16);
    g_newPictures = false;
  }
  if (g_newSamplers) {
    ID3D11SamplerState* s[kSlots] = {};
    for (int i = 0; i < kSlots; i++) s[i] = SamplerOf(g_now.sampler[i]);
    g_ctx->PSSetSamplers(0, 16, s);
    g_ctx->VSSetSamplers(0, 4, s + 16);
    g_newSamplers = false;
  }
  if (g_newShaders) {
    g_ctx->VSSetShader(g_now.vs->shader, nullptr, 0);
    g_ctx->PSSetShader(g_now.ps ? g_now.ps->shader : nullptr, nullptr, 0);
    g_newShaders = false;
    g_newLayout = true;
  }
  if (g_newLayout) {
    ID3D11InputLayout* const l = LayoutOf(g_now.layout, g_now.vs);
    if (!l) return false;
    g_ctx->IASetInputLayout(l);
    g_newLayout = false;
  }
  if (g_newStates) {
    ApplyStates();
    g_newStates = false;
  }
  if (g_newVertex) {
    Upload(g_vertexNumbers, g_now.vertex, sizeof(g_now.vertex));
    g_newVertex = false;
  }
  if (g_newPixel) {
    Upload(g_pixelNumbers, g_now.pixel, sizeof(g_now.pixel));
    g_newPixel = false;
  }
  if (g_newStreams) {
    ID3D11Buffer* b[2] = {};
    UINT stride[2] = {}, offset[2] = {};
    for (int i = 0; i < 2; i++)
      if (g_now.stream[i].from) {
        b[i] = g_now.stream[i].from->b.buffer;
        stride[i] = g_now.stream[i].stride;
        offset[i] = g_now.stream[i].offset;
      }
    g_ctx->IASetVertexBuffers(0, 2, b, stride, offset);
    if (g_now.corners)
      g_ctx->IASetIndexBuffer(g_now.corners->b.buffer, g_now.corners->format == D3DFMT_INDEX32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, 0);
    g_newStreams = false;
  }
  g_ctx->VSSetConstantBuffers(13, 1, &g_vertexNumbers);
  g_ctx->PSSetConstantBuffers(13, 1, &g_pixelNumbers);
  g_ctx->IASetPrimitiveTopology(type == D3DPT_TRIANGLESTRIP ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  return true;
}

// a picture into another one of another size or format
static ID3D11VertexShader* g_blitVs = nullptr;
static ID3D11PixelShader* g_blitPs = nullptr;
static bool Blit(Surf* from, Surf* to, bool smooth) {
  if (!g_busy) return false;
  if (!g_blitVs) {
    static const char text[] =
        "Texture2D T : register(t0); SamplerState S : register(s0);\nvoid V(uint i : SV_VertexID, out float2 t : TEXCOORD0, out float4 p : SV_Position) { t = float2(i & 1, i >> 1); p = float4(t.x * 2 - 1, 1 - t.y * 2, 0, 1); }\nfloat4 P(float2 t : TEXCOORD0) : SV_Target { return T.SampleLevel(S, t, 0); }\n";
    HMODULE dll = LoadLibraryA("d3dcompiler_47.dll");
    auto compile = dll ? (pD3DCompile)GetProcAddress(dll, "D3DCompile") : nullptr;
    ID3DBlob *v = nullptr, *p = nullptr;
    if (compile && SUCCEEDED(compile(text, sizeof(text) - 1, "copy", nullptr, nullptr, "V", "vs_4_0", 0, 0, &v, nullptr)) &&
        SUCCEEDED(compile(text, sizeof(text) - 1, "copy", nullptr, nullptr, "P", "ps_4_0", 0, 0, &p, nullptr))) {
      g_dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &g_blitVs);
      g_dev->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &g_blitPs);
    }
    Drop(v);
    Drop(p);
    if (!g_blitVs || !g_blitPs) return false;
  }
  ID3D11ShaderResourceView* read = from->owner ? from->owner->read : nullptr;
  bool own = false;
  if (!read) {
    D3D11_SHADER_RESOURCE_VIEW_DESC v{};
    v.Format = from->format;
    v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    v.Texture2D.MipLevels = 1;
    v.Texture2D.MostDetailedMip = from->level;
    if (FAILED(g_dev->CreateShaderResourceView(from->texture, &v, &read))) return false;
    own = true;
  }
  ID3D11RenderTargetView* write = to->Write();
  ID3D11ShaderResourceView* none[16] = {};
  g_ctx->PSSetShaderResources(0, 16, none);
  g_ctx->OMSetRenderTargets(1, &write, nullptr);
  const D3D11_VIEWPORT w = { 0, 0, (float)to->w, (float)to->h, 0, 1 };
  g_ctx->RSSetViewports(1, &w);
  g_ctx->RSSetState(nullptr);
  g_ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  g_ctx->OMSetDepthStencilState(nullptr, 0);
  g_ctx->IASetInputLayout(nullptr);
  g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  g_ctx->VSSetShader(g_blitVs, nullptr, 0);
  g_ctx->PSSetShader(g_blitPs, nullptr, 0);
  DWORD s[16] = {};
  s[D3DSAMP_ADDRESSU] = s[D3DSAMP_ADDRESSV] = D3DTADDRESS_CLAMP;
  s[D3DSAMP_MINFILTER] = s[D3DSAMP_MAGFILTER] = smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT;
  s[D3DSAMP_MAXANISOTROPY] = 1;
  ID3D11SamplerState* sampler = SamplerOf(s);
  g_ctx->PSSetSamplers(0, 1, &sampler);
  g_ctx->PSSetShaderResources(0, 1, &read);
  g_ctx->Draw(4, 0);
  g_ctx->PSSetShaderResources(0, 1, none);
  if (own) read->Release();
  AllNew();
  return true;
}

// ================================================================ the device
#define NOT_HERE \
  override { return D3DERR_NOTAVAILABLE; }
struct Device : Counted<IDirect3DDevice9> {
  HRESULT WINAPI TestCooperativeLevel() override { return D3D_OK; }
  UINT WINAPI GetAvailableTextureMem() override { return 1u << 30; }
  HRESULT WINAPI EvictManagedResources() override { return D3D_OK; }
  HRESULT WINAPI GetDirect3D(IDirect3D9**) NOT_HERE HRESULT WINAPI GetDeviceCaps(D3DCAPS9* c) override {
    *c = {};
    return D3DERR_NOTAVAILABLE;
  }
  HRESULT WINAPI GetDisplayMode(UINT, D3DDISPLAYMODE*) NOT_HERE HRESULT WINAPI GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS*) NOT_HERE HRESULT WINAPI
      SetCursorProperties(UINT, UINT, IDirect3DSurface9*) NOT_HERE void WINAPI SetCursorPosition(int, int, DWORD) override {}
  BOOL WINAPI ShowCursor(BOOL) override { return FALSE; }
  HRESULT WINAPI CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS*, IDirect3DSwapChain9**) NOT_HERE HRESULT WINAPI
      GetSwapChain(UINT, IDirect3DSwapChain9**) NOT_HERE UINT WINAPI GetNumberOfSwapChains() override {
    return 0;
  }
  HRESULT WINAPI Reset(D3DPRESENT_PARAMETERS*) NOT_HERE HRESULT WINAPI Present(const RECT*, const RECT*, HWND, const RGNDATA*) NOT_HERE HRESULT WINAPI
      GetBackBuffer(UINT, UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9**) NOT_HERE HRESULT WINAPI
      GetRasterStatus(UINT, D3DRASTER_STATUS*) NOT_HERE HRESULT WINAPI SetDialogBoxMode(BOOL) NOT_HERE void WINAPI
      SetGammaRamp(UINT, DWORD, const D3DGAMMARAMP*) override {}
  void WINAPI GetGammaRamp(UINT, D3DGAMMARAMP*) override {}
  HRESULT WINAPI CreateTexture(UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9** out, HANDLE*) override {
    *out = nullptr;
    const bool depth = format == kIntz || (usage & D3DUSAGE_DEPTHSTENCIL) != 0, memory = pool == D3DPOOL_SYSTEMMEM,
               mips = (usage & D3DUSAGE_AUTOGENMIPMAP) != 0;
    DXGI_FORMAT f = To11(format);
    if (depth) {
      // the depth of the game is copied into one of its size
      f = DXGI_FORMAT_R32_TYPELESS;
      if (g_now.depth && g_now.depth->foreign && g_now.depth->w == w && g_now.depth->h == h) {
        D3D11_TEXTURE2D_DESC d{};
        g_now.depth->texture->GetDesc(&d);
        f = DepthFamily(d.Format);
      }
    }
    if (f == DXGI_FORMAT_UNKNOWN) return D3DERR_NOTAVAILABLE;
    UINT all = 1;
    while (w >> all || h >> all) all++;
    const UINT count = mips ? all : levels ? std::min(levels, all) : all;
    Tex* t = new Tex;
    t->w = w;
    t->h = h;
    t->told = format;
    t->memory = memory;
    t->mips = mips;
    if (!memory) {
      D3D11_TEXTURE2D_DESC d{};
      d.Width = w;
      d.Height = h;
      d.MipLevels = count;
      d.ArraySize = 1;
      d.Format = f;
      d.SampleDesc.Count = 1;
      d.Usage = D3D11_USAGE_DEFAULT;
      d.BindFlags = D3D11_BIND_SHADER_RESOURCE | (depth ? D3D11_BIND_DEPTH_STENCIL : usage & D3DUSAGE_RENDERTARGET ? D3D11_BIND_RENDER_TARGET : 0);
      d.MiscFlags = mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
      HRESULT hr = g_dev->CreateTexture2D(&d, nullptr, &t->texture);
      D3D11_SHADER_RESOURCE_VIEW_DESC v{};
      v.Format = depth ? DepthRead(f) : f;
      v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
      v.Texture2D.MipLevels = count;
      if (SUCCEEDED(hr)) hr = g_dev->CreateShaderResourceView(t->texture, &v, &t->read);
      if (FAILED(hr)) {
        t->Release();
        return hr;
      }
    }
    for (UINT i = 0; i < count; i++) {
      Surf* s = new Surf;
      s->owner = t;
      s->level = i;
      s->w = std::max(w >> i, 1u);
      s->h = std::max(h >> i, 1u);
      s->format = f;
      s->told = format;
      s->plain = memory;
      if (t->texture) {
        s->texture = t->texture;
        s->texture->AddRef();
      }
      if (depth && t->texture) {
        D3D11_DEPTH_STENCIL_VIEW_DESC z{};
        z.Format = DepthWrite(f);
        z.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        z.Texture2D.MipSlice = i;
        g_dev->CreateDepthStencilView(t->texture, &z, &s->deep);
      }
      t->levels.push_back(s);
    }
    *out = t;
    return D3D_OK;
  }
  HRESULT WINAPI CreateVolumeTexture(UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9**, HANDLE*) NOT_HERE HRESULT WINAPI
      CreateCubeTexture(UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9**, HANDLE*) NOT_HERE HRESULT WINAPI
      CreateVertexBuffer(UINT bytes, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9** out, HANDLE*) override {
    Points* p = new Points;
    if (!p->b.Make(bytes, D3D11_BIND_VERTEX_BUFFER)) {
      p->Release();
      *out = nullptr;
      return E_OUTOFMEMORY;
    }
    *out = p;
    return D3D_OK;
  }
  HRESULT WINAPI CreateIndexBuffer(UINT bytes, DWORD, D3DFORMAT format, D3DPOOL, IDirect3DIndexBuffer9** out, HANDLE*) override {
    Corners* c = new Corners;
    c->format = format;
    if (!c->b.Make(bytes, D3D11_BIND_INDEX_BUFFER)) {
      c->Release();
      *out = nullptr;
      return E_OUTOFMEMORY;
    }
    *out = c;
    return D3D_OK;
  }
  HRESULT WINAPI CreateRenderTarget(UINT w, UINT h, D3DFORMAT format, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9** out, HANDLE*) override {
    *out = nullptr;
    if (format == kNull) {
      Surf* s = new Surf;
      s->w = w;
      s->h = h;
      s->nothing = true;
      s->told = format;
      *out = s;
      return D3D_OK;
    }
    IDirect3DTexture9* t = nullptr;
    const HRESULT hr = CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, &t, nullptr);
    if (FAILED(hr)) return hr;
    *out = ((Tex*)t)->levels[0];
    return D3D_OK;
  }
  HRESULT WINAPI CreateDepthStencilSurface(UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9**, HANDLE*) NOT_HERE HRESULT WINAPI
      UpdateSurface(IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const POINT*) NOT_HERE HRESULT WINAPI
      UpdateTexture(IDirect3DBaseTexture9* a, IDirect3DBaseTexture9* b) override {
    Tex *from = (Tex*)a, *to = (Tex*)b;
    if (!to->texture) return D3DERR_INVALIDCALL;
    for (size_t i = 0; i < std::min(from->levels.size(), to->levels.size()); i++) {
      Surf* s = from->levels[i];
      if (!s->memory.empty()) g_ctx->UpdateSubresource(to->texture, (UINT)i, nullptr, s->memory.data(), s->Pitch(), 0);
    }
    return D3D_OK;
  }
  HRESULT WINAPI GetRenderTargetData(IDirect3DSurface9* a, IDirect3DSurface9* b) override {
    Surf *from = (Surf*)a, *to = (Surf*)b;
    D3D11_TEXTURE2D_DESC d{};
    d.Width = from->w;
    d.Height = from->h;
    d.MipLevels = d.ArraySize = 1;
    d.Format = from->format;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* stage = nullptr;
    HRESULT hr = g_dev->CreateTexture2D(&d, nullptr, &stage);
    if (FAILED(hr)) return hr;
    g_ctx->CopySubresourceRegion(stage, 0, 0, 0, 0, from->texture, from->level, nullptr);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (SUCCEEDED(hr = g_ctx->Map(stage, 0, D3D11_MAP_READ, 0, &m))) {
      const UINT row = from->Pitch();
      to->memory.resize(row * from->h);
      for (UINT y = 0; y < from->h; y++) memcpy(&to->memory[y * row], (const BYTE*)m.pData + y * m.RowPitch, row);
      g_ctx->Unmap(stage, 0);
    }
    stage->Release();
    return hr;
  }
  HRESULT WINAPI GetFrontBufferData(UINT, IDirect3DSurface9*) NOT_HERE HRESULT WINAPI
      StretchRect(IDirect3DSurface9* a, const RECT*, IDirect3DSurface9* b, const RECT*, D3DTEXTUREFILTERTYPE filter) override {
    Surf *from = (Surf*)a, *to = (Surf*)b;
    if (!from->texture || !to->texture) return D3DERR_INVALIDCALL;
    D3D11_TEXTURE2D_DESC x{}, y{};
    from->texture->GetDesc(&x);
    to->texture->GetDesc(&y);
    if (from->w == to->w && from->h == to->h && x.Format == y.Format && x.SampleDesc.Count == y.SampleDesc.Count) {
      g_ctx->CopySubresourceRegion(to->texture, to->level, 0, 0, 0, from->texture, from->level, nullptr);
      return D3D_OK;
    }
    return Blit(from, to, filter == D3DTEXF_LINEAR) ? D3D_OK : D3DERR_INVALIDCALL;
  }
  HRESULT WINAPI ColorFill(IDirect3DSurface9* s, const RECT*, D3DCOLOR c) override {
    const float v[4] = { (c >> 16 & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c & 255) / 255.0f, (c >> 24) / 255.0f };
    ID3D11RenderTargetView* w = ((Surf*)s)->Write();
    if (!w) return D3DERR_INVALIDCALL;
    g_ctx->ClearRenderTargetView(w, v);
    return D3D_OK;
  }
  HRESULT WINAPI CreateOffscreenPlainSurface(UINT w, UINT h, D3DFORMAT format, D3DPOOL, IDirect3DSurface9** out, HANDLE*) override {
    Surf* s = new Surf;
    s->w = w;
    s->h = h;
    s->told = format;
    s->format = To11(format);
    s->plain = true;
    *out = s;
    return D3D_OK;
  }
  HRESULT WINAPI SetRenderTarget(DWORD i, IDirect3DSurface9* s) override {
    if (i > 3) return D3DERR_INVALIDCALL;
    if (Put(g_now.target[i], (Surf*)s)) g_newTargets = g_newStates = true;
    // Direct3D 9 does this as well
    if (i == 0 && s) {
      g_now.view = { 0, 0, ((Surf*)s)->w, ((Surf*)s)->h, 0, 1 };
      g_newView = true;
    }
    return D3D_OK;
  }
  HRESULT WINAPI GetRenderTarget(DWORD i, IDirect3DSurface9** s) override {
    if (i > 3 || !g_now.target[i]) {
      *s = nullptr;
      return D3DERR_NOTFOUND;
    }
    *s = g_now.target[i];
    (*s)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI SetDepthStencilSurface(IDirect3DSurface9* s) override {
    if (Put(g_now.depth, (Surf*)s)) g_newTargets = true;
    return D3D_OK;
  }
  HRESULT WINAPI GetDepthStencilSurface(IDirect3DSurface9** s) override {
    *s = g_now.depth;
    if (!*s) return D3DERR_NOTFOUND;
    (*s)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI BeginScene() override { return D3D_OK; }
  HRESULT WINAPI EndScene() override { return D3D_OK; }
  HRESULT WINAPI Clear(DWORD, const D3DRECT*, DWORD flags, D3DCOLOR c, float z, DWORD) override {
    if ((flags & D3DCLEAR_TARGET) && g_now.target[0]) ColorFill(g_now.target[0], nullptr, c);
    if ((flags & D3DCLEAR_ZBUFFER) && g_now.depth && g_now.depth->deep) g_ctx->ClearDepthStencilView(g_now.depth->deep, D3D11_CLEAR_DEPTH, z, 0);
    return D3D_OK;
  }
  HRESULT WINAPI SetTransform(D3DTRANSFORMSTATETYPE, const D3DMATRIX*) NOT_HERE HRESULT WINAPI
      GetTransform(D3DTRANSFORMSTATETYPE, D3DMATRIX*) NOT_HERE HRESULT WINAPI MultiplyTransform(D3DTRANSFORMSTATETYPE, const D3DMATRIX*) NOT_HERE HRESULT WINAPI
      SetViewport(const D3DVIEWPORT9* v) override {
    if (memcmp(&g_now.view, v, sizeof(*v))) {
      g_now.view = *v;
      g_newView = true;
    }
    return D3D_OK;
  }
  HRESULT WINAPI GetViewport(D3DVIEWPORT9* v) override {
    *v = g_now.view;
    return D3D_OK;
  }
  HRESULT WINAPI SetMaterial(const D3DMATERIAL9*) NOT_HERE HRESULT WINAPI GetMaterial(D3DMATERIAL9*) NOT_HERE HRESULT WINAPI
      SetLight(DWORD, const D3DLIGHT9*) NOT_HERE HRESULT WINAPI GetLight(DWORD, D3DLIGHT9*) NOT_HERE HRESULT WINAPI
      LightEnable(DWORD, BOOL) NOT_HERE HRESULT WINAPI GetLightEnable(DWORD, BOOL*) NOT_HERE HRESULT WINAPI
      SetClipPlane(DWORD, const float*) NOT_HERE HRESULT WINAPI GetClipPlane(DWORD, float*) NOT_HERE HRESULT WINAPI
      SetRenderState(D3DRENDERSTATETYPE s, DWORD v) override {
    // the old trick of ATI: the depth in use goes into the texture in slot 0
    if (s == D3DRS_POINTSIZE && v == 0x7FA05000) {
      if (g_now.depth && g_now.depth->texture && g_now.picture[0] && g_now.picture[0]->texture)
        g_ctx->CopyResource(g_now.picture[0]->texture, g_now.depth->texture);
      return D3D_OK;
    }
    if ((DWORD)s < 256 && g_now.render[s] != v) {
      g_now.render[s] = v;
      g_newStates = true;
    }
    return D3D_OK;
  }
  HRESULT WINAPI GetRenderState(D3DRENDERSTATETYPE s, DWORD* v) override {
    *v = (DWORD)s < 256 ? g_now.render[s] : 0;
    return D3D_OK;
  }
  HRESULT WINAPI CreateStateBlock(D3DSTATEBLOCKTYPE, IDirect3DStateBlock9** out) override {
    *out = new Block;
    return D3D_OK;
  }
  HRESULT WINAPI BeginStateBlock() NOT_HERE HRESULT WINAPI EndStateBlock(IDirect3DStateBlock9**) NOT_HERE HRESULT WINAPI
      SetClipStatus(const D3DCLIPSTATUS9*) NOT_HERE HRESULT WINAPI GetClipStatus(D3DCLIPSTATUS9*) NOT_HERE static int Slot(DWORD s) {
    return s < 16 ? (int)s : s >= D3DVERTEXTEXTURESAMPLER0 && s <= D3DVERTEXTEXTURESAMPLER3 ? 16 + (int)(s - D3DVERTEXTEXTURESAMPLER0) : -1;
  }
  HRESULT WINAPI GetTexture(DWORD s, IDirect3DBaseTexture9** t) override {
    const int i = Slot(s);
    *t = i < 0 ? nullptr : g_now.picture[i];
    if (*t) (*t)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI SetTexture(DWORD s, IDirect3DBaseTexture9* t) override {
    const int i = Slot(s);
    if (i < 0) return D3DERR_INVALIDCALL;
    if (Put(g_now.picture[i], (Tex*)t)) g_newPictures = true;
    return D3D_OK;
  }
  HRESULT WINAPI GetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE, DWORD* v) override {
    *v = 0;
    return D3D_OK;
  }
  HRESULT WINAPI SetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE, DWORD) override { return D3D_OK; }
  HRESULT WINAPI GetSamplerState(DWORD s, D3DSAMPLERSTATETYPE t, DWORD* v) override {
    const int i = Slot(s);
    *v = i < 0 ? 0 : g_now.sampler[i][t & 15];
    return D3D_OK;
  }
  HRESULT WINAPI SetSamplerState(DWORD s, D3DSAMPLERSTATETYPE t, DWORD v) override {
    const int i = Slot(s);
    if (i >= 0 && g_now.sampler[i][t & 15] != v) {
      g_now.sampler[i][t & 15] = v;
      g_newSamplers = true;
    }
    return D3D_OK;
  }
  HRESULT WINAPI ValidateDevice(DWORD*) NOT_HERE HRESULT WINAPI SetPaletteEntries(UINT, const PALETTEENTRY*) NOT_HERE HRESULT WINAPI
      GetPaletteEntries(UINT, PALETTEENTRY*) NOT_HERE HRESULT WINAPI SetCurrentTexturePalette(UINT) NOT_HERE HRESULT WINAPI
      GetCurrentTexturePalette(UINT*) NOT_HERE HRESULT WINAPI SetScissorRect(const RECT*) NOT_HERE HRESULT WINAPI GetScissorRect(RECT*) NOT_HERE HRESULT WINAPI
      SetSoftwareVertexProcessing(BOOL) NOT_HERE BOOL WINAPI GetSoftwareVertexProcessing() override {
    return FALSE;
  }
  HRESULT WINAPI SetNPatchMode(float) NOT_HERE float WINAPI GetNPatchMode() override { return 0; }
  static UINT Count(D3DPRIMITIVETYPE type, UINT n) { return type == D3DPT_TRIANGLESTRIP ? n + 2 : n * 3; }
  HRESULT WINAPI DrawPrimitive(D3DPRIMITIVETYPE type, UINT start, UINT n) override {
    if (!n) return D3D_OK;
    if (!Apply(type)) return D3DERR_INVALIDCALL;
    g_ctx->Draw(Count(type, n), start);
    return D3D_OK;
  }
  HRESULT WINAPI DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT base, UINT, UINT, UINT start, UINT n) override {
    if (!n) return D3D_OK;
    if (!g_now.corners || !Apply(type)) return D3DERR_INVALIDCALL;
    const UINT often = g_now.stream[0].often;
    if (often & D3DSTREAMSOURCE_INDEXEDDATA) g_ctx->DrawIndexedInstanced(Count(type, n), often & 0x3FFFFFFF, start, base, 0);
    else g_ctx->DrawIndexed(Count(type, n), start, base);
    return D3D_OK;
  }
  HRESULT WINAPI DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT n, const void* points, UINT stride) override {
    // in parts, if there are more than fit
    UINT all = Count(type, n);
    const BYTE* from = (const BYTE*)points;
    const UINT most = type == D3DPT_TRIANGLESTRIP ? all : kRing / stride / 3 * 3;
    while (all) {
      const UINT now = std::min(all, most), bytes = now * stride;
      const UINT at = (g_ringAt + stride - 1) / stride * stride;
      const bool again = at + bytes > kRing;
      D3D11_MAPPED_SUBRESOURCE m{};
      if (FAILED(g_ctx->Map(g_ring, 0, again ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m))) return D3DERR_INVALIDCALL;
      const UINT place = again ? 0 : at;
      memcpy((BYTE*)m.pData + place, from, bytes);
      g_ctx->Unmap(g_ring, 0);
      g_ringAt = place + bytes;
      if (!Apply(type)) return D3DERR_INVALIDCALL;
      const UINT offset = 0;
      g_ctx->IASetVertexBuffers(0, 1, &g_ring, &stride, &offset);
      g_ctx->Draw(now, place / stride);
      g_newStreams = true;
      all -= now;
      from += bytes;
    }
    return D3D_OK;
  }
  HRESULT WINAPI DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT) NOT_HERE HRESULT WINAPI
      ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer9*, IDirect3DVertexDeclaration9*, DWORD) NOT_HERE HRESULT WINAPI
      CreateVertexDeclaration(const D3DVERTEXELEMENT9* e, IDirect3DVertexDeclaration9** out) override {
    Layout* l = new Layout;
    for (; e->Stream != 0xFF; e++) l->all.push_back(*e);
    *out = l;
    return D3D_OK;
  }
  HRESULT WINAPI SetVertexDeclaration(IDirect3DVertexDeclaration9* l) override {
    if (Put(g_now.layout, (Layout*)l)) g_newLayout = true;
    return D3D_OK;
  }
  HRESULT WINAPI GetVertexDeclaration(IDirect3DVertexDeclaration9** l) override {
    *l = g_now.layout;
    if (*l) (*l)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI SetFVF(DWORD) override { return D3D_OK; }
  HRESULT WINAPI GetFVF(DWORD* f) override {
    *f = 0;
    return D3D_OK;
  }
  // the first number: how long the code is. DXBC says that at its 24th byte
  HRESULT WINAPI CreateVertexShader(const DWORD* code, IDirect3DVertexShader9** out) override {
    Vs* v = new Vs;
    v->code.assign((const BYTE*)code, (const BYTE*)code + code[6]);
    const HRESULT hr = g_dev->CreateVertexShader(code, code[6], nullptr, &v->shader);
    if (FAILED(hr)) {
      v->Release();
      v = nullptr;
    }
    *out = v;
    return hr;
  }
  HRESULT WINAPI SetVertexShader(IDirect3DVertexShader9* v) override {
    if (Put(g_now.vs, (Vs*)v)) g_newShaders = true;
    return D3D_OK;
  }
  HRESULT WINAPI GetVertexShader(IDirect3DVertexShader9** v) override {
    *v = g_now.vs;
    if (*v) (*v)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI SetVertexShaderConstantF(UINT at, const float* v, UINT n) override {
    if (at + n > 256) return D3DERR_INVALIDCALL;
    if (memcmp(g_now.vertex[at], v, n * 16)) {
      memcpy(g_now.vertex[at], v, n * 16);
      g_newVertex = true;
    }
    return D3D_OK;
  }
  HRESULT WINAPI GetVertexShaderConstantF(UINT at, float* v, UINT n) override {
    memcpy(v, g_now.vertex[at], n * 16);
    return D3D_OK;
  }
  HRESULT WINAPI SetVertexShaderConstantI(UINT, const int*, UINT) NOT_HERE HRESULT WINAPI GetVertexShaderConstantI(UINT, int*, UINT) NOT_HERE HRESULT WINAPI
      SetVertexShaderConstantB(UINT, const BOOL*, UINT) NOT_HERE HRESULT WINAPI GetVertexShaderConstantB(UINT, BOOL*, UINT) NOT_HERE HRESULT WINAPI
      SetStreamSource(UINT i, IDirect3DVertexBuffer9* b, UINT offset, UINT stride) override {
    if (i > 1) return D3DERR_INVALIDCALL;
    Stream& s = g_now.stream[i];
    Put(s.from, (Points*)b);
    s.offset = offset;
    s.stride = stride;
    g_newStreams = true;
    return D3D_OK;
  }
  HRESULT WINAPI GetStreamSource(UINT i, IDirect3DVertexBuffer9** b, UINT* offset, UINT* stride) override {
    Stream& s = g_now.stream[i & 1];
    *b = s.from;
    if (*b) (*b)->AddRef();
    *offset = s.offset;
    *stride = s.stride;
    return D3D_OK;
  }
  HRESULT WINAPI SetStreamSourceFreq(UINT i, UINT often) override {
    if (i < 2) g_now.stream[i].often = often;
    return D3D_OK;
  }
  HRESULT WINAPI GetStreamSourceFreq(UINT i, UINT* often) override {
    *often = g_now.stream[i & 1].often;
    return D3D_OK;
  }
  HRESULT WINAPI SetIndices(IDirect3DIndexBuffer9* b) override {
    if (Put(g_now.corners, (Corners*)b)) g_newStreams = true;
    return D3D_OK;
  }
  HRESULT WINAPI GetIndices(IDirect3DIndexBuffer9** b) override {
    *b = g_now.corners;
    if (*b) (*b)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI CreatePixelShader(const DWORD* code, IDirect3DPixelShader9** out) override {
    Ps* p = new Ps;
    const HRESULT hr = g_dev->CreatePixelShader(code, code[6], nullptr, &p->shader);
    if (FAILED(hr)) {
      p->Release();
      p = nullptr;
    }
    *out = p;
    return hr;
  }
  HRESULT WINAPI SetPixelShader(IDirect3DPixelShader9* p) override {
    if (Put(g_now.ps, (Ps*)p)) g_newShaders = true;
    return D3D_OK;
  }
  HRESULT WINAPI GetPixelShader(IDirect3DPixelShader9** p) override {
    *p = g_now.ps;
    if (*p) (*p)->AddRef();
    return D3D_OK;
  }
  HRESULT WINAPI SetPixelShaderConstantF(UINT at, const float* v, UINT n) override {
    if (at + n > 224) return D3DERR_INVALIDCALL;
    if (memcmp(g_now.pixel[at], v, n * 16)) {
      memcpy(g_now.pixel[at], v, n * 16);
      g_newPixel = true;
    }
    return D3D_OK;
  }
  HRESULT WINAPI GetPixelShaderConstantF(UINT at, float* v, UINT n) override {
    memcpy(v, g_now.pixel[at], n * 16);
    return D3D_OK;
  }
  HRESULT WINAPI SetPixelShaderConstantI(UINT, const int*, UINT) NOT_HERE HRESULT WINAPI GetPixelShaderConstantI(UINT, int*, UINT) NOT_HERE HRESULT WINAPI
      SetPixelShaderConstantB(UINT, const BOOL*, UINT) NOT_HERE HRESULT WINAPI GetPixelShaderConstantB(UINT, BOOL*, UINT) NOT_HERE HRESULT WINAPI
      DrawRectPatch(UINT, const float*, const D3DRECTPATCH_INFO*) NOT_HERE HRESULT WINAPI
      DrawTriPatch(UINT, const float*, const D3DTRIPATCH_INFO*) NOT_HERE HRESULT WINAPI DeletePatch(UINT) NOT_HERE
      // only the clock of the card, for Profile.cpp
      HRESULT WINAPI CreateQuery(D3DQUERYTYPE type, IDirect3DQuery9** q) override {
    if (!q) return D3DERR_INVALIDCALL;
    *q = nullptr;
    if (type != D3DQUERYTYPE_TIMESTAMP && type != D3DQUERYTYPE_TIMESTAMPFREQ) return D3DERR_NOTAVAILABLE;
    const D3D11_QUERY_DESC d{ type == D3DQUERYTYPE_TIMESTAMP ? D3D11_QUERY_TIMESTAMP : D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
    ID3D11Query* made = nullptr;
    if (FAILED(g_dev->CreateQuery(&d, &made))) return D3DERR_NOTAVAILABLE;
    *q = new Clock11(made, type);
    return S_OK;
  }
};

// ================================================================ around our drawing
static std::unordered_map<void*, Surf*> g_foreign;
static Surf* Foreign(ID3D11View* view, bool depth) {
  if (!view) return nullptr;
  const auto known = g_foreign.find(view);
  if (known != g_foreign.end()) return known->second;
  ID3D11Resource* r = nullptr;
  ID3D11Texture2D* t = nullptr;
  view->GetResource(&r);
  if (r) r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t);
  Drop(r);
  if (!t) return nullptr;
  D3D11_TEXTURE2D_DESC d{};
  t->GetDesc(&d);
  Surf* s = new Surf;
  s->foreign = true;
  s->texture = t;
  s->w = d.Width;
  s->h = d.Height;
  view->AddRef();
  if (depth) {
    s->deep = (ID3D11DepthStencilView*)view;
    s->format = d.Format;
  } else {
    s->write = (ID3D11RenderTargetView*)view;
    D3D11_RENDER_TARGET_VIEW_DESC v{};
    s->write->GetDesc(&v);
    s->format = v.Format;
  }
  s->told = To9(s->format);
  return g_foreign[view] = s;
}
void Forget() {
  for (auto*& t : g_now.target) Put<Surf>(t, nullptr);
  Put<Surf>(g_now.depth, nullptr);
  for (auto& f : g_foreign) f.second->Release();
  g_foreign.clear();
}

IDirect3DDevice9* Make(ID3D11Device* device, ID3D11DeviceContext* context) {
  if (g_self) return g_self;
  g_dev = device;
  g_ctx = context;
  g_dev->AddRef();
  g_ctx->AddRef();
  D3D11_BUFFER_DESC b{ 256 * 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
  HRESULT hr = g_dev->CreateBuffer(&b, nullptr, &g_vertexNumbers);
  if (SUCCEEDED(hr)) hr = g_dev->CreateBuffer(&b, nullptr, &g_pixelNumbers);
  b.ByteWidth = kRing;
  b.BindFlags = D3D11_BIND_VERTEX_BUFFER;
  if (SUCCEEDED(hr)) hr = g_dev->CreateBuffer(&b, nullptr, &g_ring);
  if (FAILED(hr)) return nullptr;
  DWORD* r = g_now.render;
  r[D3DRS_ZENABLE] = r[D3DRS_ZWRITEENABLE] = 1;
  r[D3DRS_ZFUNC] = D3DCMP_GREATEREQUAL;
  r[D3DRS_FILLMODE] = D3DFILL_SOLID;
  r[D3DRS_CULLMODE] = D3DCULL_NONE;
  r[D3DRS_SRCBLEND] = D3DBLEND_ONE;
  r[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
  r[D3DRS_COLORWRITEENABLE] = 15;
  for (auto& s : g_now.sampler) {
    s[D3DSAMP_ADDRESSU] = s[D3DSAMP_ADDRESSV] = D3DTADDRESS_WRAP;
    s[D3DSAMP_MINFILTER] = s[D3DSAMP_MAGFILTER] = s[D3DSAMP_MIPFILTER] = D3DTEXF_LINEAR;
    s[D3DSAMP_MAXANISOTROPY] = 1;
  }
  return g_self = new Device;
}
// What GD3D11 has set and we change (see Apply and Blit). SwapDeviceContextState would do it with one call, but with it the driver of NVIDIA stopped the card
// within seconds (DXGI_ERROR_DEVICE_HUNG)
struct Theirs {
  ID3D11InputLayout* layout;
  D3D11_PRIMITIVE_TOPOLOGY shape;
  ID3D11Buffer *points[2], *corners;
  UINT stride[2], offset[2], cornersAt;
  DXGI_FORMAT cornersAre;
  ID3D11VertexShader* vs;
  ID3D11HullShader* hs;
  ID3D11DomainShader* ds;
  ID3D11GeometryShader* gs;
  ID3D11PixelShader* ps;
  ID3D11Buffer *vertexNumbers, *pixelNumbers;
  ID3D11ShaderResourceView *pixelRead[16], *vertexRead[4];
  ID3D11SamplerState *pixelSamplers[16], *vertexSamplers[4];
  ID3D11RasterizerState* raster;
  UINT views;
  D3D11_VIEWPORT view[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
  ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
  ID3D11DepthStencilView* depth;
  ID3D11BlendState* blend;
  float factor[4];
  UINT samples;
  ID3D11DepthStencilState* deep;
  UINT stencil;

  void Keep() {
    g_ctx->IAGetInputLayout(&layout);
    g_ctx->IAGetPrimitiveTopology(&shape);
    g_ctx->IAGetVertexBuffers(0, 2, points, stride, offset);
    g_ctx->IAGetIndexBuffer(&corners, &cornersAre, &cornersAt);
    g_ctx->VSGetShader(&vs, nullptr, nullptr);
    g_ctx->HSGetShader(&hs, nullptr, nullptr);
    g_ctx->DSGetShader(&ds, nullptr, nullptr);
    g_ctx->GSGetShader(&gs, nullptr, nullptr);
    g_ctx->PSGetShader(&ps, nullptr, nullptr);
    g_ctx->VSGetConstantBuffers(13, 1, &vertexNumbers);
    g_ctx->PSGetConstantBuffers(13, 1, &pixelNumbers);
    g_ctx->PSGetShaderResources(0, 16, pixelRead);
    g_ctx->VSGetShaderResources(0, 4, vertexRead);
    g_ctx->PSGetSamplers(0, 16, pixelSamplers);
    g_ctx->VSGetSamplers(0, 4, vertexSamplers);
    views = ARRAYSIZE(view);
    g_ctx->RSGetState(&raster);
    g_ctx->RSGetViewports(&views, view);
    g_ctx->OMGetRenderTargets(ARRAYSIZE(targets), targets, &depth);
    g_ctx->OMGetBlendState(&blend, factor, &samples);
    g_ctx->OMGetDepthStencilState(&deep, &stencil);
    // we have none of these
    g_ctx->HSSetShader(nullptr, nullptr, 0);
    g_ctx->DSSetShader(nullptr, nullptr, 0);
    g_ctx->GSSetShader(nullptr, nullptr, 0);
  }
  void PutBack() {
    // the targets first: what is still written cannot be read
    g_ctx->OMSetRenderTargets(ARRAYSIZE(targets), targets, depth);
    g_ctx->OMSetBlendState(blend, factor, samples);
    g_ctx->OMSetDepthStencilState(deep, stencil);
    g_ctx->RSSetState(raster);
    g_ctx->RSSetViewports(views, view);
    g_ctx->PSSetShaderResources(0, 16, pixelRead);
    g_ctx->VSSetShaderResources(0, 4, vertexRead);
    g_ctx->PSSetSamplers(0, 16, pixelSamplers);
    g_ctx->VSSetSamplers(0, 4, vertexSamplers);
    g_ctx->VSSetConstantBuffers(13, 1, &vertexNumbers);
    g_ctx->PSSetConstantBuffers(13, 1, &pixelNumbers);
    g_ctx->VSSetShader(vs, nullptr, 0);
    g_ctx->HSSetShader(hs, nullptr, 0);
    g_ctx->DSSetShader(ds, nullptr, 0);
    g_ctx->GSSetShader(gs, nullptr, 0);
    g_ctx->PSSetShader(ps, nullptr, 0);
    g_ctx->IASetInputLayout(layout);
    g_ctx->IASetPrimitiveTopology(shape);
    g_ctx->IASetVertexBuffers(0, 2, points, stride, offset);
    g_ctx->IASetIndexBuffer(corners, cornersAre, cornersAt);
    auto drop = [](auto&... p) { (Drop(p), ...); };
    drop(layout, points[0], points[1], corners, vs, hs, ds, gs, ps, vertexNumbers, pixelNumbers, raster, depth, blend, deep);
    for (auto*& p : pixelRead) Drop(p);
    for (auto*& p : vertexRead) Drop(p);
    for (auto*& p : pixelSamplers) Drop(p);
    for (auto*& p : vertexSamplers) Drop(p);
    for (auto*& p : targets) Drop(p);
  }
};
static Theirs g_theirs;
void Enter(ID3D11RenderTargetView* const* targets, int count, ID3D11DepthStencilView* depth, const D3D11_VIEWPORT& view) {
  if (g_busy) return;
  g_busy = true;
  g_theirs.Keep();
  // what is compared must not be left from the last time
  if (g_foreign.size() > 16) Forget();
  for (int i = 0; i < 4; i++) Put(g_now.target[i], i < count ? Foreign(targets[i], false) : (Surf*)nullptr);
  Put(g_now.depth, Foreign(depth, true));
  g_now.view = { (DWORD)view.TopLeftX, (DWORD)view.TopLeftY, (DWORD)view.Width, (DWORD)view.Height, view.MinDepth, view.MaxDepth };
  g_now.render[D3DRS_ZFUNC] = D3DCMP_GREATEREQUAL;
  AllNew();
}
void Leave() {
  if (!g_busy) return;
  g_theirs.PutBack();
  for (auto*& t : g_now.target) Put<Surf>(t, nullptr);
  Put<Surf>(g_now.depth, nullptr);
  g_busy = false;
}
IDirect3DTexture9* Wrap(ID3D11ShaderResourceView* view) {
  ID3D11Resource* r = nullptr;
  ID3D11Texture2D* texture = nullptr;
  view->GetResource(&r);
  if (r) r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&texture);
  Drop(r);
  if (!texture) return nullptr;
  D3D11_TEXTURE2D_DESC d{};
  texture->GetDesc(&d);
  Tex* t = new Tex;
  t->texture = texture;
  t->read = view;
  view->AddRef();
  t->w = d.Width;
  t->h = d.Height;
  t->told = To9(d.Format);
  return t;
}
ID3D11ShaderResourceView* Read(IDirect3DTexture9* t) { return t ? ((Tex*)t)->read : nullptr; }
ID3D11PixelShader* Shader(IDirect3DPixelShader9* p) { return p ? ((Ps*)p)->shader : nullptr; }
ID3D11Buffer* PixelNumbers() {
  if (g_newPixel) {
    Upload(g_pixelNumbers, g_now.pixel, sizeof(g_now.pixel));
    g_newPixel = false;
  }
  return g_pixelNumbers;
}

}  // namespace Device11
