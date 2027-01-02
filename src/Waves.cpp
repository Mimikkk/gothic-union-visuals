// Water that moves as water does. Two squares of open water are made from a spectrum of waves (each length of wave runs with its own speed) by
// another thread, for the sea and as a breath on lakes. Around the camera lies a third square, 18 m wide, where waves run away from whoever swims
// or wades and from drops of rain, and meet each other.

#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstring>
#include <future>
#include <emmintrin.h>
#include "Scene.h"
#include "Shadow.h"
#include "Shapes.h"

namespace ENGINE {

template <class T> static void Drop(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}
typedef std::complex<float> Number;
static const int kWave = 128, kLog = 7;
static const float kLength[2] = { 4200, 930 }, kPi = 3.14159265f;
static IDirect3DTexture9 *g_wave[2] = {}, *g_ripple = nullptr;

// height, slope in both directions (for a square of 2 pi), how sharp the crest is. All with a mean of 0.5
struct Texel {
  unsigned short r, g, b, a;
};
struct WaveMade {
  std::vector<Texel> to[2];
};
static Number g_start[2][kWave * kWave], g_against[2][kWave * kWave];
static float g_speed[2][kWave * kWave], g_scale[2] = { 1, 1 };

static void Turn(Number* a, int stride) {
  for (int i = 1, j = 0; i < kWave; i++) {
    int bit = kWave >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i * stride], a[j * stride]);
  }
  static const std::vector<Number> roots = [] {
    std::vector<Number> r(kWave / 2);
    for (int i = 0; i < kWave / 2; i++) r[i] = std::polar(1.0f, 2 * kPi * i / kWave);
    return r;
  }();
  for (int length = 2; length <= kWave; length <<= 1)
    for (int i = 0; i < kWave; i += length)
      for (int k = 0; k < length / 2; k++) {
        Number &x = a[(i + k) * stride], &y = a[(i + k + length / 2) * stride];
        const Number w = roots[k * (kWave / length)], t(y.real() * w.real() - y.imag() * w.imag(), y.real() * w.imag() + y.imag() * w.real());
        y = x - t;
        x += t;
      }
}
static void Turn2(std::vector<Number>& a) {
  for (int y = 0; y < kWave; y++) Turn(&a[y * kWave], 1);
  for (int x = 0; x < kWave; x++) Turn(&a[x], kWave);
}
static void Prepare() {
  unsigned seed = 77;
  auto chance = [&] {
    seed = seed * 1664525u + 1013904223u;
    return ((seed >> 8) + 0.5f) / 16777216.0f;
  };
  auto bell = [&] {
    const float u = chance(), v = chance();
    return Number(sqrtf(-2 * logf(u)) * cosf(2 * kPi * v), sqrtf(-2 * logf(u)) * sinf(2 * kPi * v));
  };
  for (int c = 0; c < 2; c++) {
    float sum = 0;
    for (int y = 0; y < kWave; y++)
      for (int x = 0; x < kWave; x++) {
        const float kx = 2 * kPi * (x < kWave / 2 ? x : x - kWave) / kLength[c], ky = 2 * kPi * (y < kWave / 2 ? y : y - kWave) / kLength[c],
                    k = sqrtf(kx * kx + ky * ky);
        const int i = y * kWave + x;
        g_speed[c][i] = sqrtf(981 * k);
        if (k < 1e-6f || abs(x < kWave / 2 ? x : x - kWave) > kWave * 0.42f || abs(y < kWave / 2 ? y : y - kWave) > kWave * 0.42f) {
          g_start[c][i] = 0;
          continue;
        }
        // the longest waves of each square, and what the first square has must not come again in the second
        const float longest = c == 0 ? 1500.0f : 330.0f, along = (kx * 0.83f + ky * 0.56f) / k, kl = k * longest / (2 * kPi);
        const float much = expf(-1 / (kl * kl)) / powf(k, 4) * (0.12f + 0.88f * along * along) * (along < 0 ? 0.25f : 1.0f) * expf(-k * k * 9);
        g_start[c][i] = bell() * sqrtf(much * 0.5f);
        sum += std::norm(g_start[c][i]) * 2;
      }
    g_scale[c] = 1 / std::max(sqrtf(sum), 1e-20f);
    for (int y = 0; y < kWave; y++)
      for (int x = 0; x < kWave; x++) g_against[c][y * kWave + x] = std::conj(g_start[c][(kWave - y) % kWave * kWave + (kWave - x) % kWave]);
  }
}
static WaveMade MakeWaves(float time) {
  static const bool ready = (Prepare(), true);
  WaveMade made;
  std::vector<Number> a(kWave * kWave), b(kWave * kWave);
  auto pack = [](float v, float range) { return (unsigned short)(std::clamp(v / range * 0.5f + 0.5f, 0.0f, 1.0f) * 65535); };
  for (int c = 0; c < 2 && ready; c++) {
    const float unit = kLength[c] / (2 * kPi);
    for (int y = 0; y < kWave; y++)
      for (int x = 0; x < kWave; x++) {
        const int i = y * kWave + x;
        const Number w = std::polar(1.0f, fmodf(g_speed[c][i] * time, 2 * kPi)), h = (g_start[c][i] * w + g_against[c][i] * std::conj(w)) * g_scale[c];
        const float kx = (float)(x < kWave / 2 ? x : x - kWave), ky = (float)(y < kWave / 2 ? y : y - kWave);
        // height + i * slope: both are real, so one turn makes two of them
        a[i] = h + Number(0, 1) * (Number(0, kx) * h);
        b[i] = Number(0, ky) * h;
      }
    Turn2(a);
    Turn2(b);
    made.to[c].resize(kWave * kWave);
    for (int i = 0; i < kWave * kWave; i++) {
      // crests are sharper than valleys
      const float h = std::clamp(a[i].real(), -3.5f, 3.5f), sharp = 1 + 0.36f * h;
      made.to[c][i] = { pack(h + 0.18f * (h * h - 1), 4), pack(a[i].imag() * sharp, 60), pack(b[i].real() * sharp, 60), pack(h, 4) };
    }
    (void)unit;
  }
  return made;
}

// ---------------------------------------------------------------- the square around the camera
static const int kPond = 256;
static const float kStep = 7;
static std::vector<float> g_high(kPond* kPond), g_was(kPond* kPond);
static int g_pondX = 0, g_pondZ = 0;
static float g_pondY = -1e6f, g_pondRest = 0;
static bool g_pondMoves = false;
static std::vector<WaterSplash> g_splashes;
const std::vector<WaterSplash>& Waves_Splashes() { return g_splashes; }

static void Shift(int dx, int dz) {
  for (auto* field : { &g_high, &g_was }) {
    std::vector<float> to(kPond * kPond);
    for (int z = std::max(0, -dz); z < std::min(kPond, kPond - dz); z++)
      for (int x = std::max(0, -dx); x < std::min(kPond, kPond - dx); x++) to[z * kPond + x] = (*field)[(z + dz) * kPond + x + dx];
    field->swap(to);
  }
}
static void Push(float x, float z, float wide, float much) {
  const float cx = x / kStep - g_pondX, cz = z / kStep - g_pondZ, r = std::max(wide / kStep, 1.0f);
  for (int j = std::max(2, (int)(cz - r * 2)); j <= std::min(kPond - 3, (int)(cz + r * 2)); j++)
    for (int i = std::max(2, (int)(cx - r * 2)); i <= std::min(kPond - 3, (int)(cx + r * 2)); i++) {
      const float d = ((i - cx) * (i - cx) + (j - cz) * (j - cz)) / (r * r);
      // pushed down in the middle, up around it: the water goes somewhere
      if (d < 4) g_high[j * kPond + i] += much * (d - 1) * expf(-d * 1.6f);
    }
  g_pondMoves = true;
}
void Waves_Splash(float x, float z, float y, float much) {
  if (fabsf(y - g_pondY) > 30) return;
  Push(x, z, 9 + 10 * std::min(much, 2.0f), 0.85f * std::min(much, 2.0f) + 0.05f);
  if (much > 0.5f && g_splashes.size() < 40) {
    static float own = 0;
    own = own * 7.3f + 0.137f;
    own -= floorf(own);
    g_splashes.push_back({ { x, g_pondY, z }, own, 0, 0.45f + 0.4f * much });
  }
}
static void Flow() {
  float most = 0;
  static std::vector<float> to(kPond * kPond);
  for (int z = 1; z < kPond - 1; z++) {
    const float *h = &g_high[z * kPond], *up = h - kPond, *down = h + kPond;
    const float* was = &g_was[z * kPond];
    float* out = &to[z * kPond];
    const float edgeZ = (float)std::min(z, kPond - 1 - z);
    int x = 1;
    const __m128 two = _mm_set1_ps(2), four = _mm_set1_ps(4), much = _mm_set1_ps(0.30f), less = _mm_set1_ps(0.988f);
    for (; x + 4 <= kPond - 1; x += 4) {
      const __m128 here = _mm_loadu_ps(h + x),
                   around = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_loadu_ps(h + x - 1), _mm_loadu_ps(h + x + 1)), _mm_loadu_ps(up + x)), _mm_loadu_ps(down + x));
      _mm_storeu_ps(
          out + x,
          _mm_mul_ps(_mm_add_ps(_mm_sub_ps(_mm_mul_ps(here, two), _mm_loadu_ps(was + x)), _mm_mul_ps(_mm_sub_ps(around, _mm_mul_ps(here, four)), much)), less));
    }
    for (; x < kPond - 1; x++) out[x] = (h[x] * 2 - was[x] + (h[x - 1] + h[x + 1] + up[x] + down[x] - h[x] * 4) * 0.30f) * 0.988f;
    // the border swallows what comes to it
    if (edgeZ < 14) {
      const float f = 0.80f + 0.20f * edgeZ / 14;
      for (int x = 1; x < kPond - 1; x++) out[x] *= f;
    }
    for (int x = 1; x < 14; x++) {
      const float f = 0.80f + 0.20f * x / 14;
      out[x] *= f;
      out[kPond - 1 - x] *= f;
    }
    for (int x = 1; x < kPond - 1; x += 3) most = std::max(most, fabsf(out[x]));
  }
  g_was.swap(g_high);
  g_high.swap(to);
  if (most < 0.004f) {
    g_pondMoves = false;
    std::fill(g_high.begin(), g_high.end(), 0.0f);
    std::fill(g_was.begin(), g_was.end(), 0.0f);
  }
}

void Waves_Drop() {
  Drop(g_wave[0]);
  Drop(g_wave[1]);
  Drop(g_ripple);
}
void Waves_Update(IDirect3DDevice9* device, const Place& place, float sea, float lake, float rain) {
  static std::future<WaveMade> work;
  static const ULONGLONG begin = GetTickCount64();
  static ULONGLONG last = 0;
  const ULONGLONG now = GetTickCount64();
  auto fill = [&](IDirect3DTexture9*& t, int size, const Texel* from) {
    if (!t && FAILED(device->CreateTexture(size, size, 1, D3DUSAGE_DYNAMIC, D3DFMT_A16B16G16R16, D3DPOOL_DEFAULT, &t, nullptr))) {
      t = nullptr;
      return;
    }
    D3DLOCKED_RECT r{};
    if (FAILED(t->LockRect(0, &r, nullptr, D3DLOCK_DISCARD))) return;
    for (int y = 0; y < size; y++) memcpy((BYTE*)r.pBits + y * r.Pitch, from + y * size, size * sizeof(Texel));
    t->UnlockRect(0);
  };
  if (work.valid() && work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const WaveMade made = work.get();
    for (int c = 0; c < 2; c++) fill(g_wave[c], kWave, made.to[c].data());
  }
  if (!work.valid()) work = std::async(std::launch::async, MakeWaves, (now - begin) / 1000.0f + 40);

  // the pond follows the camera, in whole steps
  // between two steps nothing moves, and the map stays as it is
  static bool changed = true;
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  const float level = lake > -1e5f && fabsf(lake - at[1]) < fabsf(sea - at[1]) ? lake : sea;
  const float ahead = kPond * kStep * 0.30f;
  const int px = (int)floorf((at[0] + place.world[0][2] * ahead) / kStep / 8) * 8 - kPond / 2,
            pz = (int)floorf((at[2] + place.world[2][2] * ahead) / kStep / 8) * 8 - kPond / 2;
  if (fabsf(level - g_pondY) > 2) {
    std::fill(g_high.begin(), g_high.end(), 0.0f);
    std::fill(g_was.begin(), g_was.end(), 0.0f);
    g_pondY = level;
    g_pondX = px;
    g_pondZ = pz;
    g_pondMoves = false;
    changed = true;
  }
  if (px != g_pondX || pz != g_pondZ) {
    if (g_pondMoves) Shift(px - g_pondX, pz - g_pondZ);
    g_pondX = px;
    g_pondZ = pz;
    changed = true;
  }
  const float passed = std::min((now - last) / 1000.0f, 0.06f);
  last = now;
  for (auto& s : g_splashes) s.age += passed;
  g_splashes.erase(std::remove_if(g_splashes.begin(), g_splashes.end(), [](const WaterSplash& s) { return s.age > 0.9f; }), g_splashes.end());
  float feet[8][4] = {}, speed[8] = {};
  const int count = level > -1e5f ? Scene_Feet(at, feet, speed) : 0;
  g_pondRest += passed * 60;
  static unsigned seed = 5;
  auto chance = [&] {
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) / 16777216.0f;
  };
  for (int n = 0; g_pondRest >= 1 && n < 4; n++, g_pondRest -= 1) {
    changed = true;
    for (int i = 0; i < count && i < 8; i++) {
      const float deep = g_pondY - feet[i][1];
      if (feet[i][3] <= 0 || deep < 3 || deep > 200 || speed[i] < 0.05f) continue;
      const float much = std::min(deep / 40, 1.0f) * speed[i];
      static int step = 0;
      Push(feet[i][0] + (chance() - 0.5f) * 14, feet[i][2] + (chance() - 0.5f) * 14, std::clamp(feet[i][3] * 0.55f, 12.0f, 40.0f), 0.62f * much);
      if (deep < 130 && speed[i] > 0.4f && ++step % 7 == 0 && g_splashes.size() < 40)
        g_splashes.push_back({ { feet[i][0] + (chance() - 0.5f) * 30, g_pondY, feet[i][2] + (chance() - 0.5f) * 30 }, chance(), 0, 0.5f + much });
    }
    for (float drops = rain * 9; drops > chance(); drops -= 1) Push((g_pondX + chance() * kPond) * kStep, (g_pondZ + chance() * kPond) * kStep, 7, 0.9f);
    if (g_pondMoves) Flow();
  }
  static std::vector<Texel> texels(kPond * kPond, Texel{ 32768, 32768, 32768, 32768 });
  static bool still = false;
  if (g_ripple && ((!g_pondMoves && still) || !changed)) return;
  still = !g_pondMoves;
  changed = false;
  auto pack = [](float v) { return (unsigned short)(std::clamp(v * 0.5f + 0.5f, 0.0f, 1.0f) * 65535); };
  const __m128 half = _mm_set1_ps(0.5f), one = _mm_set1_ps(1), whole = _mm_set1_ps(65535), high = _mm_set1_ps(1.0f / 12), slope = _mm_set1_ps(1 / (2 * kStep));
  const __m128i middle = _mm_set1_epi32(32768), turn = _mm_set1_epi16((short)-32768);
  // four numbers of 0..65535 each: there is no packing without a sign, so they go down by half and up again
  auto packed = [&](__m128 v) {
    return _mm_sub_epi32(_mm_cvttps_epi32(_mm_mul_ps(_mm_min_ps(_mm_max_ps(_mm_add_ps(_mm_mul_ps(v, half), half), _mm_setzero_ps()), one), whole)), middle);
  };
  for (int z = 1; z < kPond - 1; z++) {
    const float* const h = &g_high[z * kPond];
    Texel* const to = &texels[z * kPond];
    int x = 1;
    for (; x + 4 <= kPond - 1; x += 4) {
      const __m128i r = packed(_mm_mul_ps(_mm_loadu_ps(h + x), high)),
                    g = packed(_mm_mul_ps(_mm_sub_ps(_mm_loadu_ps(h + x + 1), _mm_loadu_ps(h + x - 1)), slope)),
                    b = packed(_mm_mul_ps(_mm_sub_ps(_mm_loadu_ps(h + x + kPond), _mm_loadu_ps(h + x - kPond)), slope));
      const __m128i rb = _mm_xor_si128(_mm_packs_epi32(r, b), turn), g0 = _mm_xor_si128(_mm_packs_epi32(g, _mm_sub_epi32(_mm_setzero_si128(), middle)), turn),
                    lo = _mm_unpacklo_epi16(rb, g0), hi = _mm_unpackhi_epi16(rb, g0);
      _mm_storeu_si128((__m128i*)(to + x), _mm_unpacklo_epi32(lo, hi));
      _mm_storeu_si128((__m128i*)(to + x + 2), _mm_unpackhi_epi32(lo, hi));
    }
    for (; x < kPond - 1; x++) to[x] = { pack(h[x] / 12), pack((h[x + 1] - h[x - 1]) / (2 * kStep)), pack((h[x + kPond] - h[x - kPond]) / (2 * kStep)), 0 };
  }
  fill(g_ripple, kPond, texels.data());
}
// s14, s15: open water, s8: the square around the camera. c94: strength, is there a square, c95: its corner, 1 / size, height
void Waves_Bind(IDirect3DDevice9* device, float strength) {
  IDirect3DTexture9* const all[3] = { g_wave[0], g_wave[1], g_ripple };
  const DWORD slots[3] = { 14, 15, 8 };
  for (int i = 0; i < 3; i++) {
    device->SetTexture(slots[i], all[i]);
    for (auto a : { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV }) device->SetSamplerState(slots[i], a, i < 2 ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP);
    for (auto f : { D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER }) device->SetSamplerState(slots[i], f, D3DTEXF_LINEAR);
    device->SetSamplerState(slots[i], D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  }
  const float set[8] = {
    g_wave[0] && g_wave[1] ? strength : 0, g_ripple && g_pondMoves ? strength : 0, 0, 0, g_pondX * kStep, g_pondZ * kStep, 1 / (kPond * kStep), g_pondY
  };
  device->SetPixelShaderConstantF(94, set, 2);
}

}  // namespace ENGINE
