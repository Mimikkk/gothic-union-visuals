// Small things that make a place look lived in: ferns, bushes, mushrooms, sticks and cones in forests, ivy on walls, reeds and lilies at the
// water, shells on beaches, dripstone, crystals and threads in caves. All of it is built here from triangles, always the same at the same
// place, by another thread. Dragonflies and fish are in the same buffers and move in the shader. Birds high above, the flies around the
// dead, footprints and the dust of steps are worked out for each picture.

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <future>
#include <unordered_map>
#include "Scene.h"
#include "Shadow.h"
#include "Life.h"
#include "Shapes.h"
#include "Marks.h"
#include "Impact.h"

namespace ENGINE {

template <class T> static void Drop(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}

struct ClutterMade {
  std::vector<ClutterPoint> points;
  std::vector<DWORD> corners;
};
struct Patch {
  IDirect3DVertexBuffer9* points = nullptr;
  IDirect3DIndexBuffer9* corners = nullptr;
  UINT count = 0, triangles = 0;
  bool ready = false;
  std::future<ClutterMade> work;
};
static std::unordered_map<unsigned, Patch> g_patches;
static IDirect3DVertexDeclaration9* g_clutterLayout = nullptr;
static unsigned g_clutterWorld = 0;
static const float kClutterReach = 3000;

struct Builder {
  ClutterMade out;
  unsigned seed = 1;
  float R() {
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) / 16777216.0f;
  }
  float light = 1;
  size_t Put(P3 at, P3 n, float sway, float u, float v, int kind, float own, const P3& color) {
    out.points.push_back({ at.x, at.y, at.z, Pack4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, sway), Pack4(u, v, kind / 255.0f, own),
                           Pack4(color.x, color.y, color.z, light) });
    return out.points.size() - 1;
  }
  void Tri(size_t a, size_t b, size_t c) {
    out.corners.push_back((DWORD)a);
    out.corners.push_back((DWORD)b);
    out.corners.push_back((DWORD)c);
  }
  void Quad(size_t a) {
    Tri(a, a + 1, a + 2);
    Tri(a, a + 2, a + 3);
  }
  // a flat card: middle, half of its width and of its height
  void Card(P3 at, P3 x, P3 y, float sway, int kind, float own, const P3& color) {
    const P3 n = UnitP(CrossP(y, x));
    const P3 up = n.y < 0 ? n * -1 : n;
    const size_t a = Put(at - x - y, up, sway, 0, 0, kind, own, color);
    Put(at - x + y, up, sway, 0, 1, kind, own, color);
    Put(at + x + y, up, sway, 1, 1, kind, own, color);
    Put(at + x - y, up, sway, 1, 0, kind, own, color);
    Quad(a);
  }
  // a stem from one place to another
  void Stick(P3 a, P3 b, float ra, float rb, int sides, float swayA, float swayB, int kind, const P3& color) {
    const P3 way = UnitP(b - a), x = UnitP(CrossP(way, fabsf(way.y) > 0.8f ? P3{ 1, 0, 0 } : P3{ 0, 1, 0 })), y = CrossP(way, x);
    const float own = R();
    const size_t first = out.points.size();
    for (int i = 0; i < sides; i++) {
      const float t = i * 6.2831853f / sides;
      const P3 n = x * cosf(t) + y * sinf(t);
      Put(a + n * ra, n, swayA, (float)i / sides, 0, kind, own, color);
      Put(b + n * rb, n, swayB, (float)i / sides, 1, kind, own, color);
    }
    for (int i = 0; i < sides; i++) {
      const size_t p = first + i * 2, q = first + (i + 1) % sides * 2;
      Tri(p, p + 1, q + 1);
      Tri(p, q + 1, q);
    }
  }
  // round things: rows from the bottom to the top, given as (radius, height)
  void Turned(P3 at, const float (*rows)[2], int count, int sides, float scale, int kind, float own, const P3& color, P3 lean = { 0, 1, 0 }) {
    const P3 y = UnitP(lean), x = UnitP(CrossP(y, { 0.3f, 0.1f, 1 })), z = CrossP(x, y);
    const size_t first = out.points.size();
    for (int r = 0; r < count; r++)
      for (int i = 0; i < sides; i++) {
        const float t = (i + (r & 1) * 0.5f) * 6.2831853f / sides;
        const int up = std::min(r + 1, count - 1), down = std::max(r - 1, 0);
        const float dr = rows[up][0] - rows[down][0], dh = rows[up][1] - rows[down][1], l = std::max(sqrtf(dr * dr + dh * dh), 0.001f);
        const P3 side = x * cosf(t) + z * sinf(t);
        Put(at + side * (rows[r][0] * scale) + y * (rows[r][1] * scale), UnitP(side * (dh / l) - y * (dr / l)), 0, (float)i / sides, (float)r / (count - 1),
            kind, own, color);
      }
    for (int r = 0; r + 1 < count; r++)
      for (int i = 0; i < sides; i++) {
        const size_t a = first + r * sides + i, b = first + r * sides + (i + 1) % sides;
        Tri(a, a + sides, b + sides);
        Tri(a, b + sides, b);
      }
  }

  void Fern(P3 at, float size) {
    const int fronds = 6 + (int)(R() * 4);
    const float turn = R() * 6.28f, tone = 0.8f + 0.45f * R();
    const P3 color = P3{ 0.20f, 0.33f, 0.09f } * tone;
    for (int f = 0; f < fronds; f++) {
      const float a = turn + (f + R() * 0.5f) * 6.2831853f / fronds, length_ = size * (0.75f + 0.45f * R()), rise = 0.95f + 0.5f * R(), own = R();
      const P3 out_{ cosf(a), 0, sinf(a) }, side{ -out_.z, 0, out_.x };
      size_t last = 0;
      for (int s = 0; s <= 5; s++) {
        const float t = s / 5.0f;
        // up first, then over
        const P3 mid = at + out_ * (length_ * (t * 0.90f)) + P3{ 0, length_ * (rise * t - 1.05f * rise * t * t * 0.92f), 0 };
        const P3 n = UnitP(P3{ 0, 1, 0 } + out_ * (-(rise - 1.93f * rise * t)));
        const float w = length_ * 0.21f;
        const size_t p = Put(mid - side * w - P3{ 0, w * 0.22f, 0 }, n, t * 0.6f, 0, t, FROND, own, color);
        Put(mid + side * w - P3{ 0, w * 0.22f, 0 }, n, t * 0.6f, 1, t, FROND, own, color);
        if (s) {
          Tri(last, p, p + 1);
          Tri(last, p + 1, last + 1);
        }
        last = p;
      }
    }
  }
  void Bush(P3 at, float high, int stems, const P3& leaf) {
    for (int s = 0; s < stems; s++) {
      const float a = R() * 6.28f, lean = 0.12f + 0.55f * R(), h = high * (0.65f + 0.45f * R());
      const P3 top = at + P3{ cosf(a) * h * lean, h, sinf(a) * h * lean };
      Stick(at, top, 0.7f, 0.25f, 3, 0, 0.7f, SOLID, { 0.20f, 0.15f, 0.09f });
      const int leaves = 7 + (int)(h / 6);
      for (int i = 0; i < leaves; i++) {
        const float t = 0.22f + 0.80f * (i + R()) / leaves, b = i * 2.4f + R(), size = (3.6f + 3.4f * R()) * (1.15f - 0.45f * t);
        const P3 out_{ cosf(b), 0.35f + 0.5f * R(), sinf(b) }, y = UnitP(out_), x = UnitP(CrossP(y, { 0, 1, 0 }));
        const P3 base = at + (top - at) * t;
        Card(base + y * (size * 1.25f), UnitP(x + P3{ 0, (R() - 0.5f) * 0.8f, 0 }) * (size * 0.72f), y * size * 1.25f, 0.25f + 0.6f * t, LEAF, R(),
             leaf * (0.75f + 0.5f * R()));
      }
    }
  }
  void Mushrooms(P3 at, int many) {
    static const P3 kCaps[4] = { { 0.42f, 0.24f, 0.11f }, { 0.52f, 0.09f, 0.05f }, { 0.55f, 0.42f, 0.25f }, { 0.33f, 0.20f, 0.12f } };
    const P3 cap = kCaps[(int)(R() * 3.99f)];
    for (int i = 0; i < many; i++) {
      const float a = R() * 6.28f, far_ = 3 + 16 * R(), size = 2.2f + 4.6f * R() * R() + 1.2f, high = size * (1.1f + 0.8f * R());
      const P3 p = at + P3{ cosf(a) * far_, 0, sinf(a) * far_ };
      Stick(p - P3{ 0, 2, 0 }, p + P3{ 0, high, 0 }, size * 0.26f, size * 0.20f, 5, 0, 0, SOLID, { 0.62f, 0.55f, 0.43f });
      static const float kRows[5][2] = { { 0.30f, 0 }, { 1.0f, -0.12f }, { 0.92f, 0.28f }, { 0.55f, 0.58f }, { 0.02f, 0.68f } };
      Turned(p + P3{ 0, high, 0 }, kRows, 5, 8, size, CAP, R(), cap * (0.8f + 0.4f * R()), { (R() - 0.5f) * 0.5f, 1, (R() - 0.5f) * 0.5f });
    }
  }
  void Twig(P3 at, P3 n) {
    const float a = R() * 6.28f, l = 12 + 38 * R() * R() + 6 * R(), r = 0.5f + l * 0.018f;
    const P3 way = UnitP(CrossP(n, { cosf(a), 0, sinf(a) })), side = CrossP(n, way);
    const P3 mid = at + way * l + n * (r * 0.8f + 1.5f * R()) + side * (l * 0.25f * (R() - 0.5f)),
             end = mid + way * l * 0.8f + side * (l * 0.7f * (R() - 0.5f)) - n * 0.6f;
    const P3 color = P3{ 0.27f, 0.20f, 0.13f } * (0.65f + 0.6f * R());
    Stick(at + n * r * 0.6f, mid, r, r * 0.8f, 4, 0, 0, SOLID, color);
    Stick(mid, end, r * 0.8f, r * 0.3f, 4, 0, 0, SOLID, color);
    if (R() < 0.6f)
      Stick(mid, mid + way * l * 0.45f + side * (l * 0.5f * (R() < 0.5f ? -1 : 1)) + n * (2 + 4 * R()), r * 0.5f, r * 0.15f, 3, 0, 0, SOLID, color);
  }
  void Cone(P3 at, P3 n) {
    static const float kRows[6][2] = { { 0.1f, -1.3f }, { 0.75f, -0.8f }, { 0.92f, -0.1f }, { 0.72f, 0.6f }, { 0.35f, 1.15f }, { 0.03f, 1.45f } };
    const float a = R() * 6.28f, size = 1.9f + 1.3f * R();
    Turned(at + n * size * 0.8f, kRows, 6, 7, size, SOLID, R(), P3{ 0.31f, 0.20f, 0.11f } * (0.7f + 0.5f * R()), { cosf(a), 0.15f, sinf(a) });
  }
};

struct Spot {
  P3 at;
  float light;
};
static Spot Within(Builder& b, const SoilTriangle& g) {
  float s = b.R(), t = b.R();
  if (s + t > 1) {
    s = 1 - s;
    t = 1 - t;
  }
  Spot r;
  float* const o[3] = { &r.at.x, &r.at.y, &r.at.z };
  for (int c = 0; c < 3; c++) *o[c] = g.p[0][c] + (g.p[1][c] - g.p[0][c]) * s + (g.p[2][c] - g.p[0][c]) * t;
  r.light = g.light[0] + (g.light[1] - g.light[0]) * s + (g.light[2] - g.light[0]) * t;
  return r;
}
// the height of a triangle above a place, or -1e9
static float HeightAt(const SoilTriangle& g, float x, float z) {
  const float ax = g.p[1][0] - g.p[0][0], az = g.p[1][2] - g.p[0][2], bx = g.p[2][0] - g.p[0][0], bz = g.p[2][2] - g.p[0][2], dx = x - g.p[0][0],
              dz = z - g.p[0][2], det = ax * bz - az * bx;
  if (fabsf(det) < 1) return -1e9f;
  const float s = (dx * bz - dz * bx) / det, t = (ax * dz - az * dx) / det;
  if (s < -0.01f || t < -0.01f || s + t > 1.01f) return -1e9f;
  return g.p[0][1] + (g.p[1][1] - g.p[0][1]) * s + (g.p[2][1] - g.p[0][1]) * t;
}
// slow waves over the land, 0 to 1: where things grow together
static float Wave(float x, float z, float size) {
  x /= size;
  z /= size;
  return 0.5f + 0.25f * (sinf(x + 1.9f * sinf(z * 0.83f)) + sinf(z * 1.27f + 1.6f * sinf(x * 0.71f + 2)));
}

static ClutterMade Build(int cx, int cz, const ClutterSource& from) {
  Builder b;
  b.seed = (unsigned)(cx * 73856093 + cz * 19349663) | 1;
  b.out.points.reserve(60000);
  static const size_t kFull = 230000;
  std::vector<const SoilTriangle*> water, flat;
  for (const auto& g : from.all) {
    if (g.kind == SOIL_WATER) water.push_back(&g);
    else if (fabsf(g.n[1]) > 0.45f) flat.push_back(&g);
  }
  auto level = [&](float x, float y, float z) {
    float best = -1e9f;
    for (auto* w : water) {
      const float h = HeightAt(*w, x, z);
      if (h > -1e8f && fabsf(h - y) < 260 && h > best) best = h;
    }
    return best;
  };
  float rest[12] = {};
  auto many = [&](int what, float wanted) {
    rest[what] += wanted;
    const int n = (int)rest[what];
    rest[what] -= n;
    return n;
  };
  int darts = 0, fish = 0, webs = 0;
  for (const auto& g : from.all) {
    if (b.out.points.size() > kFull) break;
    const P3 u{ g.p[1][0] - g.p[0][0], g.p[1][1] - g.p[0][1], g.p[1][2] - g.p[0][2] }, v{ g.p[2][0] - g.p[0][0], g.p[2][1] - g.p[0][1], g.p[2][2] - g.p[0][2] },
        c = CrossP(u, v);
    const float area = sqrtf(c.x * c.x + c.y * c.y + c.z * c.z) / 20000;
    P3 n = UnitP(c);
    if (g.kind != SOIL_WALL && n.y < 0) n = n * -1;
    if (g.kind <= SOIL_OTHER) {
      const bool forest = g.kind == SOIL_FOREST;
      const float ferns = forest                 ? 0.95f
                          : g.kind == SOIL_GRASS ? 0.10f
                                                 : 0,
                  bushes = forest                 ? 0.42f
                           : g.kind == SOIL_GRASS ? 0.13f
                           : g.kind == SOIL_OTHER ? 0.035f
                                                  : 0.008f;
      for (int i = many(0, area * ferns); i > 0; i--) {
        const Spot s = Within(b, g);
        if (Wave(s.at.x, s.at.z, 340) < 0.47f || s.at.y < from.sea + 60 || level(s.at.x, s.at.y, s.at.z) > s.at.y) continue;
        b.light = s.light;
        b.Fern(s.at - P3{ 0, 2, 0 }, 34 + 44 * b.R());
      }
      for (int i = many(1, area * bushes); i > 0; i--) {
        const Spot s = Within(b, g);
        if (Wave(s.at.x + 900, s.at.z, 420) < 0.50f || s.at.y < from.sea + 60 || level(s.at.x, s.at.y, s.at.z) > s.at.y) continue;
        b.light = s.light;
        b.Bush(s.at - P3{ 0, 2, 0 }, 34 + 62 * b.R(), 3 + (int)(b.R() * 5), b.R() < 0.75f ? P3{ 0.20f, 0.29f, 0.09f } : P3{ 0.33f, 0.28f, 0.10f });
      }
      if (forest || g.kind == SOIL_GRASS) {
        for (int i = many(2, area * (forest ? 0.85f : 0.05f)); i > 0; i--) {
          const Spot s = Within(b, g);
          b.light = s.light;
          b.Twig(s.at, n);
        }
        for (int i = many(3, area * (forest ? 0.60f : 0)); i > 0; i--) {
          const Spot s = Within(b, g);
          if (Wave(s.at.x, s.at.z + 700, 260) < 0.45f) continue;
          b.light = s.light;
          b.Cone(s.at, n);
        }
        for (int i = many(4, area * (forest ? 0.035f : 0.006f)); i > 0; i--) {
          const Spot s = Within(b, g);
          b.light = s.light;
          b.Mushrooms(s.at, 2 + (int)(b.R() * 5));
        }
      }
    }
    // the ground below water may be of anything
    if (g.kind != SOIL_WALL && g.kind != SOIL_WATER && fabsf(g.n[1]) > 0.6f) {
      if (!water.empty()) {
        // reeds stand where the water is shallow, lilies a little farther out
        for (int i = many(6, area * 5.0f); i > 0; i--) {
          const Spot s = Within(b, g);
          const float w = level(s.at.x, s.at.y, s.at.z), deep = w - s.at.y;
          if (w < -1e8f || fabsf(w - from.sea) < 4) continue;
          b.light = s.light;
          if (deep > 4 && deep < 75 && Wave(s.at.x, s.at.z, 330) > 0.50f) {
            const int blades = 3 + (int)(b.R() * 4);
            for (int k = 0; k < blades; k++) {
              const float a = b.R() * 6.28f, h = deep + 55 + 105 * b.R(), bend = h * (0.06f + 0.22f * b.R()), wide = 1.1f + 1.1f * b.R(), own = b.R();
              const P3 root = s.at + P3{ (b.R() - 0.5f) * 16, 0, (b.R() - 0.5f) * 16 }, over{ cosf(a), 0, sinf(a) }, side{ -over.z, 0, over.x },
                       color = P3{ 0.24f, 0.33f, 0.12f } * (0.75f + 0.5f * b.R());
              size_t last = 0;
              for (int q = 0; q <= 4; q++) {
                const float t = q / 4.0f;
                const P3 mid = root + P3{ 0, h * t, 0 } + over * (bend * t * t);
                const size_t p = b.Put(mid - side * (wide * (1.02f - t)), over, t * t, 0, t, BLADE, own, color);
                b.Put(mid + side * (wide * (1.02f - t)), over, t * t, 1, t, BLADE, own, color);
                if (q) {
                  b.Tri(last, p, p + 1);
                  b.Tri(last, p + 1, last + 1);
                }
                last = p;
              }
              if (b.R() < 0.20f) {
                const P3 top = root + P3{ over.x * 3, h * 0.92f, over.z * 3 };
                b.Stick(root, top, 0.5f, 0.4f, 3, 0, 0.75f, SOLID, { 0.30f, 0.32f, 0.14f });
                b.Stick(top, top + P3{ 0, 13, 0 }, 1.7f, 1.5f, 6, 0.75f, 0.85f, SOLID, { 0.25f, 0.14f, 0.07f });
              }
            }
            if (darts < 5 && b.R() < 0.03f) {
              darts++;
              const float own = b.R();
              const P3 at{ s.at.x, w + 45, s.at.z }, color = b.R() < 0.5f ? P3{ 0.10f, 0.45f, 0.62f } : P3{ 0.62f, 0.16f, 0.10f };
              auto part = [&](float x0, float x1, float z0, float z1, float kind) {
                const size_t a = b.out.points.size();
                const float xs[4] = { x0, x0, x1, x1 }, zs[4] = { z0, z1, z1, z0 };
                for (int k = 0; k < 4; k++)
                  b.out.points.push_back({ at.x, at.y, at.z, Pack4(xs[k] * 0.5f + 0.5f, 0.5f, zs[k] * 0.5f + 0.5f, own),
                                           Pack4(kind, k == 1 || k == 2 ? 1.0f : 0.0f, (int)DRAGONFLY / 255.0f, own), Pack4(color.x, color.y, color.z, 1) });
                b.Quad(a);
              };
              part(-0.05f, 0.05f, -1, 0.55f, 0);
              for (float side : { -1.0f, 1.0f }) {
                part(0, side, 0.12f, 0.34f, 1);
                part(0, side, -0.18f, 0.06f, 1);
              }
            }
          } else if (deep > 30 && deep < 190 && Wave(s.at.x + 500, s.at.z, 300) > 0.60f && b.R() < 0.34f) {
            const float size = 8 + 13 * b.R(), a = b.R() * 6.28f;
            const P3 x{ cosf(a), 0, sinf(a) }, y{ -x.z, 0, x.x }, at{ s.at.x, w + 1.2f + 0.8f * b.R(), s.at.z };
            b.light = std::max(s.light, 0.7f);
            b.Card(at, x * size, y * size, 0, LILY, b.R(), P3{ 0.10f, 0.165f, 0.06f } * (0.8f + 0.5f * b.R()));
            if (b.R() < 0.16f)
              for (int k = 0; k < 9; k++) {
                const float t = k * 2.4f, open = 0.35f + 0.10f * (k % 3);
                const P3 out_ = UnitP(P3{ cosf(t) * open * 2, 1, sinf(t) * open * 2 }), side = UnitP(CrossP(out_, { 0, 1, 0 }));
                b.Card(at + out_ * 4.2f, side * 1.9f, out_ * 4.2f, 0, LEAF, 0.02f, k > 6 ? P3{ 0.95f, 0.75f, 0.20f } : P3{ 0.92f, 0.80f, 0.84f });
              }
          } else if (deep > 70 && fish < 14 && b.R() < 0.02f) {
            fish++;
            const float own = b.R();
            const P3 at{ s.at.x, w - std::min(deep * 0.45f, 60.0f), s.at.z }, color = b.R() < 0.7f ? P3{ 0.30f, 0.34f, 0.30f } : P3{ 0.55f, 0.30f, 0.14f };
            const size_t a = b.out.points.size();
            // seen from above and from the side: two strips that cross
            for (int turn = 0; turn < 2; turn++)
              for (int q = 0; q <= 5; q++)
                for (float side : { -1.0f, 1.0f }) {
                  static const float kWide[6] = { 0.55f, 0.10f, 0.42f, 0.62f, 0.45f, 0.05f };
                  const float x = turn ? 0 : side * kWide[q] * 0.32f, y = turn ? side * kWide[q] * 0.50f : 0, z = q / 2.5f - 1;
                  b.out.points.push_back({ at.x, at.y, at.z, Pack4(x * 0.5f + 0.5f, y * 0.5f + 0.5f, z * 0.5f + 0.5f, own),
                                           Pack4(side * 0.5f + 0.5f, q / 5.0f, (int)FISH / 255.0f, own), Pack4(color.x, color.y, color.z, 0.8f) });
                }
            for (int turn = 0; turn < 2; turn++)
              for (int q = 0; q < 5; q++) {
                const size_t p = a + turn * 12 + q * 2;
                b.Tri(p, p + 2, p + 3);
                b.Tri(p, p + 3, p + 1);
              }
          }
        }
      }
      if (g.kind == SOIL_SAND)
        for (int i = many(7, area * 0.45f); i > 0; i--) {
          const Spot s = Within(b, g);
          if (s.at.y > from.sea + 160 || s.at.y < from.sea - 40) continue;
          static const float kRows[5][2] = { { 1.0f, -0.05f }, { 0.95f, 0.22f }, { 0.70f, 0.46f }, { 0.36f, 0.60f }, { 0.02f, 0.66f } };
          b.light = s.light;
          b.Turned(s.at, kRows, 5, 9, 1.6f + 2.6f * b.R(), SOLID, b.R(), P3{ 0.78f, 0.68f, 0.56f } * (0.75f + 0.35f * b.R()),
                   UnitP(n + P3{ (b.R() - 0.5f) * 0.9f, 0, (b.R() - 0.5f) * 0.9f }));
        }
    }
    if (g.kind == SOIL_WALL) {
      // ivy: some walls have a lot of it, most have none
      for (int i = many(8, area * 150); i > 0 && b.out.points.size() < kFull; i--) {
        const Spot s = Within(b, g);
        const float here = Wave(s.at.x + s.at.y * 0.35f, s.at.z - s.at.y * 0.35f, 210), region = Wave(s.at.x + 3000, s.at.z, 1100);
        if (region < 0.46f || here < 0.52f || b.R() > (here - 0.52f) * 14) continue;
        const float size = 3.4f + 3.6f * b.R(), a = b.R() * 6.28f;
        // the normal of a wall may look either way: leaves on both sides
        const float face = b.R() < 0.5f ? -1.0f : 1.0f;
        const P3 out_ = n * face, x0 = UnitP(CrossP({ 0, 1, 0 }, out_)), y0 = CrossP(out_, x0);
        const P3 x = UnitP(x0 * cosf(a * 0.16f) + y0 * sinf(a * 0.16f) + out_ * ((b.R() - 0.5f) * 0.9f)),
                 y = UnitP(CrossP(out_, x) * -1 + out_ * (0.15f + 0.5f * b.R()));
        b.light = s.light;
        b.Card(s.at + out_ * (2.0f + 6.0f * b.R()), x * size, y * size, 0.12f, IVY, b.R(), P3{ 0.13f, 0.225f, 0.075f } * (0.7f + 0.7f * b.R()));
      }
    } else if (g.kind == SOIL_ROCK && fabsf(g.n[1]) > 0.5f) {
      // under a roof of rock: a cave
      for (int i = many(9, area * 1.6f); i > 0; i--) {
        const Spot s = Within(b, g);
        float above = 1e9f, below = 1e9f;
        const SoilTriangle* lid = nullptr;
        for (auto* f : flat)
          if (f != &g) {
            const float h = HeightAt(*f, s.at.x, s.at.z);
            if (h < -1e8f) continue;
            if (h > s.at.y + 90 && h - s.at.y < above) {
              above = h - s.at.y;
              lid = f;
            }
            if (h < s.at.y - 90) below = std::min(below, s.at.y - h);
          }
        b.light = 0.12f;
        const P3 stone = P3{ g.color[0], g.color[1], g.color[2] } * 0.55f + P3{ 0.12f, 0.105f, 0.085f };
        const float what = b.R();
        if (above < 1400 && lid && lid->kind == SOIL_ROCK) {
          if (what < 0.30f) {
            static const float kRows[5][2] = { { 1.0f, -0.1f }, { 0.62f, 0.7f }, { 0.38f, 1.7f }, { 0.20f, 2.8f }, { 0.03f, 3.7f } };
            const float size = 3 + 9 * b.R() * b.R() + 2 * b.R();
            for (int k = 0; k < 1 + (int)(b.R() * 3); k++)
              b.Turned(s.at + P3{ (b.R() - 0.5f) * size * 5 * (k > 0), 0, (b.R() - 0.5f) * size * 5 * (k > 0) }, kRows, 5, 7, size * (k ? 0.6f : 1), SOLID,
                       b.R(), stone, { (b.R() - 0.5f) * 0.14f, 1, (b.R() - 0.5f) * 0.14f });
          } else if (what < 0.345f && Wave(s.at.x, s.at.z, 500) > 0.55f) {
            const P3 color = Wave(s.at.z, s.at.x, 1500) > 0.5f ? P3{ 0.25f, 0.55f, 0.85f } : P3{ 0.30f, 0.75f, 0.55f };
            for (int k = 0; k < 5; k++) {
              const float a = b.R() * 6.28f, l = 6 + 16 * b.R();
              const P3 way = UnitP({ cosf(a) * 0.6f, 1, sinf(a) * 0.6f }), mid = s.at + way * l;
              b.Stick(s.at, mid, l * 0.16f, l * 0.13f, 6, 0, 0, CRYSTAL, color);
              b.Stick(mid, mid + way * l * 0.35f, l * 0.13f, 0.1f, 6, 0, 0, CRYSTAL, color);
            }
          } else if (what < 0.40f) b.Mushrooms(s.at, 2 + (int)(b.R() * 4));
        } else if (below < 1400 && below > 180) {
          if (what < 0.42f) {
            static const float kRows[5][2] = { { 1.0f, -0.4f }, { 0.55f, 0.9f }, { 0.32f, 2.2f }, { 0.16f, 3.6f }, { 0.02f, 5.0f } };
            const float size = std::min(2 + 9 * b.R() * b.R() + 2 * b.R(), below * 0.06f);
            for (int k = 0; k < 1 + (int)(b.R() * 4); k++)
              b.Turned(s.at + P3{ (b.R() - 0.5f) * size * 7 * (k > 0), 2, (b.R() - 0.5f) * size * 7 * (k > 0) }, kRows, 5, 7, size * (k ? 0.55f : 1), SOLID,
                       b.R(), stone, { 0, -1, 0 });
          } else if (what < 0.60f && webs < 90) {
            webs++;
            const float l = 25 + 60 * b.R(), a = b.R() * 6.28f;
            b.Card(s.at - P3{ 0, l * 0.8f, 0 }, P3{ cosf(a), 0, sinf(a) } * (12 + 24 * b.R()), { 0, l, 0 }, 0.35f, THREAD, b.R(), { 0.62f, 0.62f, 0.60f });
          }
        }
      }
    }
  }
  // around the foot of trees
  for (const Trunk& t : from.trunks) {
    if (b.out.points.size() > kFull) break;
    float ground = -1e9f, light = 1;
    for (auto* f : flat) {
      const float h = HeightAt(*f, t.x, t.z);
      if (h > ground && h < t.y + 160 && h > t.y - 200) {
        ground = h;
        light = (f->light[0] + f->light[1] + f->light[2]) / 3;
      }
    }
    if (ground < -1e8f) continue;
    b.light = light;
    const float a = b.R() * 6.28f;
    if (b.R() < 0.55f) b.Mushrooms({ t.x + cosf(a) * t.wide * 1.7f, ground, t.z + sinf(a) * t.wide * 1.7f }, 3 + (int)(b.R() * 6));
    for (int i = 0; i < 3; i++)
      if (b.R() < 0.6f) {
        const float c = b.R() * 6.28f, r = t.wide * (1.5f + b.R());
        b.Fern({ t.x + cosf(c) * r, ground - 3, t.z + sinf(c) * r }, 26 + 30 * b.R());
      }
    // roots that come out of the ground for a moment
    for (int i = 0; i < 4; i++) {
      const float c = a + i * 1.6f + b.R() * 0.7f, l = t.wide * (2.4f + 1.6f * b.R());
      const P3 way{ cosf(c), 0, sinf(c) }, base{ t.x, ground, t.z }, color{ 0.22f, 0.165f, 0.11f };
      b.Stick(base + way * t.wide * 0.6f + P3{ 0, t.wide * 0.55f, 0 }, base + way * l * 0.55f + P3{ 0, 1.5f, 0 }, t.wide * 0.24f, t.wide * 0.15f, 6, 0, 0,
              SOLID, color);
      b.Stick(base + way * l * 0.55f + P3{ 0, 1.5f, 0 }, base + way * l + P3{ way.z * 8, -5, -way.x * 8 }, t.wide * 0.15f, t.wide * 0.05f, 6, 0, 0, SOLID,
              color);
    }
  }
  return std::move(b.out);
}

static void ClearPatch(Patch& p) {
  Drop(p.points);
  Drop(p.corners);
  p.count = p.triangles = 0;
}
void Clutter_Drop() {
  for (auto& p : g_patches) {
    ClearPatch(p.second);
    p.second.ready = false;
  }
  for (auto it = g_patches.begin(); it != g_patches.end();)
    if (!it->second.work.valid()) it = g_patches.erase(it);
    else ++it;
  Drop(g_clutterLayout);
}
static void Upload(IDirect3DDevice9* device, Patch& p, const ClutterMade& made) {
  ClearPatch(p);
  if (made.corners.empty()) return;
  void* to = nullptr;
  const UINT bytes = (UINT)(made.points.size() * sizeof(ClutterPoint)), more = (UINT)(made.corners.size() * 4);
  bool fine =
      SUCCEEDED(device->CreateVertexBuffer(bytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &p.points, nullptr)) && SUCCEEDED(p.points->Lock(0, bytes, &to, 0));
  if (fine) {
    memcpy(to, made.points.data(), bytes);
    p.points->Unlock();
  }
  fine = fine && SUCCEEDED(device->CreateIndexBuffer(more, D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_DEFAULT, &p.corners, nullptr)) &&
         SUCCEEDED(p.corners->Lock(0, more, &to, 0));
  if (!fine) {
    ClearPatch(p);
    return;
  }
  memcpy(to, made.corners.data(), more);
  p.corners->Unlock();
  p.count = (UINT)made.points.size();
  p.triangles = (UINT)made.corners.size() / 3;
}
bool Clutter_Near(IDirect3DDevice9* device, const Place& place) {
  const unsigned world = Scene_World();
  if (!world) return false;
  // a thread that still works on the old world only has copies, but its result is of no use
  if (world != g_clutterWorld) {
    for (auto& p : g_patches) {
      if (p.second.work.valid()) p.second.work.wait();
      ClearPatch(p.second);
    }
    g_patches.clear();
    g_clutterWorld = world;
  }
  const int cx = (int)floorf(place.world[0][3] / kCell), cz = (int)floorf(place.world[2][3] / kCell);
  for (auto it = g_patches.begin(); it != g_patches.end();) {
    const int x = (int)(it->first >> 16) - 32768, z = (int)(it->first & 0xFFFF) - 32768;
    if (std::max(abs(x - cx), abs(z - cz)) > 2 && !it->second.work.valid()) {
      ClearPatch(it->second);
      it = g_patches.erase(it);
    } else ++it;
  }
  bool any = false, busy = false;
  for (auto& p : g_patches)
    if (p.second.work.valid()) {
      if (busy || p.second.work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        busy = true;
        continue;
      }
      const ClutterMade made = p.second.work.get();
      Upload(device, p.second, made);
      static const bool test = GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0;
      if (test) Log("TEST clutter: %u corners, %u triangles", p.second.count, p.second.triangles);
      busy = true;
    }
  for (int r = 0; r <= 1 && !busy; r++)
    for (int x = cx - r; x <= cx + r && !busy; x++)
      for (int z = cz - r; z <= cz + r && !busy; z++) {
        Patch& p = g_patches[(unsigned)(x + 32768) << 16 | (unsigned)(z + 32768) & 0xFFFF];
        if (p.ready || Memory_Tight()) continue;
        p.ready = true;
        auto from = std::make_shared<ClutterSource>();
        if (!Scene_CopyClutter(x, z, *from)) continue;
        p.work = std::async(std::launch::async, [x, z, from] { return Build(x, z, *from); });
        busy = true;
      }
  for (auto& p : g_patches) any |= p.second.triangles > 0;
  return any;
}

// what is new in each picture: footprints, dust, flies and birds
static std::vector<ClutterPoint> g_now, g_veil;
static void Moving(const Place& place, float life) {
  g_now.clear();
  g_veil.clear();
  static bool warm = false;
  if (!warm) {
    warm = true;
    for (int i = 0; i < 3; i++)
      g_veil.push_back({ place.world[0][3], place.world[1][3], place.world[2][3], Pack4(0.5f, 1, 0.5f, 0), Pack4(0, 0, (int)PUFF / 255.0f, 0), 0 });
  }  // see Dents_Draw
  const float eye[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  const float time = GetTickCount64() % 100000000 / 1000.0f;
  struct Trail {
    Step s;
    float born;
  };
  static std::vector<Trail> trails;
  static std::vector<Step> fresh;
  Scene_Steps(eye, fresh);
  for (const Step& s : fresh) {
    if (s.soft > 0 && g_set.clutter > 0) trails.push_back({ s, time });
    Impact_Step(s);
  }
  if (trails.size() > 260) trails.erase(trails.begin(), trails.begin() + (trails.size() - 260));
  auto quad = [](std::vector<ClutterPoint>& to, P3 at, P3 x, P3 y, P3 n, float strong, int kind, float own, const float* c, float light) {
    static const float k[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
    for (auto& e : k) {
      const P3 p = at + x * (e[0] * 2 - 1) + y * (e[1] * 2 - 1);
      to.push_back({ p.x, p.y, p.z, Pack4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, strong), Pack4(e[0], e[1], kind / 255.0f, own),
                     Pack4(c[0], c[1], c[2], light) });
    }
  };
  const float wet = place.weather[1];
  for (const Trail& t : trails) {
    const float age = time - t.born;
    if (age < 0 || age > 150) continue;
    const P3 n{ t.s.n[0], t.s.n[1], t.s.n[2] }, ahead = UnitP(P3{ t.s.way[0], 0, t.s.way[1] } - n * (t.s.way[0] * t.s.n[0] + t.s.way[1] * t.s.n[2])),
                                                side = CrossP(n, ahead), at{ t.s.at[0], t.s.at[1], t.s.at[2] };
    const float own = fabsf(at.x * 0.137f) - floorf(fabsf(at.x * 0.137f));
    if (g_set.dents <= 0)
      quad(g_veil, at + n * 0.9f, side * (t.s.size * 0.44f), ahead * t.s.size, n, t.s.soft * std::min((150 - age) / 40, 1.0f), PRINT, own, t.s.color, 1);
    // dust only from dry ground
    if (age < 1.3f && wet < 0.2f && t.s.soft > 0.5f) {
      const float k = age / 1.3f, r = t.s.size * (0.8f + 2.6f * k);
      const P3 x{ place.world[0][0], place.world[1][0], place.world[2][0] }, y{ place.world[0][1], place.world[1][1], place.world[2][1] };
      quad(g_veil, at + P3{ -t.s.way[0] * 10 * k, 3 + r * 0.45f, -t.s.way[1] * 10 * k }, x * r, y * (r * 0.75f), n, (1 - k) * (1 - k) * 0.55f, PUFF, own,
           t.s.color, 1);
    }
  }
  // drops that whoever wades throws up
  for (const WaterSplash& s : Waves_Splashes())
    for (int k = 0; k < 7; k++) {
      const float a = s.own * 6.28f + k * 0.9f, out_ = (45 + 60 * fabsf(sinf(k * 7.7f + s.own * 9))) * s.much,
                  up = (130 + 90 * fabsf(cosf(k * 5.1f + s.own * 5))) * s.much, y = up * s.age - 490 * s.age * s.age * 0.9f;
      if (y < 0) continue;
      const float pale[3] = { 0.40f, 0.44f, 0.46f }, r = 1.1f + 1.5f * fabsf(sinf(k * 3.3f));
      const P3 x{ place.world[0][0], place.world[1][0], place.world[2][0] }, y2{ place.world[0][1], place.world[1][1], place.world[2][1] };
      quad(g_veil, { s.at[0] + cosf(a) * out_ * s.age, s.at[1] + y, s.at[2] + sinf(a) * out_ * s.age }, x * r, y2 * r, { 0, 1, 0 }, 0.9f, PUFF, s.own, pale, 1);
    }
  // blood: drops that are drawn out along their way, then flat spots that dry
  for (const BloodSpot& b : Wounds_Blood()) {
    const P3 at{ b.at[0], b.at[1], b.at[2] }, n{ b.n[0], b.n[1], b.n[2] };
    const float own = fabsf(b.v[0] * 0.0137f + b.v[2] * 0.0211f), dry = std::min(b.age / 45, 1.0f),
                red[3] = { 0.150f - 0.075f * dry, 0.006f + 0.010f * dry, 0.006f + 0.004f * dry };
    if (b.lies) {
      if (g_set.marks > 0) continue;
      const P3 way = UnitP(P3{ b.v[0], 0, b.v[2] } + P3{ 0.01f, 0, 0 }), side = UnitP(CrossP(n, way)), ahead = CrossP(side, n);
      quad(g_veil, at + n * 1.0f, side * b.size, ahead * (b.size * (1.1f + own - floorf(own))), n, std::min((100 - b.age) / 25, 1.0f) * 1.25f, PUFF,
           own - floorf(own), red, 1);
    } else {
      const P3 v{ b.v[0], b.v[1], b.v[2] }, look = UnitP(at - P3{ eye[0], eye[1], eye[2] }), along = UnitP(v), side = UnitP(CrossP(along, look));
      quad(g_veil, at, side * b.size, along * (b.size * 2.2f), { 0, 1, 0 }, 1.25f, PUFF, 0.5f, red, 1);
    }
  }
  Impact_Shapes(place, g_now, g_veil);
  if (life <= 0 || g_lifeRests) return;
  Life_Shapes(place, g_now, g_veil);
  // flies around the dead
  float dead[4][4];
  const int count = Scene_Dead(eye, dead, 4);
  const float black[3] = { 0.05f, 0.05f, 0.06f };
  for (int i = 0; i < count; i++)
    for (int k = 0; k < 14; k++) {
      const float a = time * (2.6f + k * 0.31f) + k * 2.1f, r = dead[i][3] * (0.25f + 0.75f * (0.5f + 0.5f * sinf(time * 0.9f + k * 1.7f)));
      const P3 at{ dead[i][0] + cosf(a) * r + 6 * sinf(time * 9 + k * 5), dead[i][1] + 8 + 22 * (0.5f + 0.5f * sinf(time * 1.7f + k * 3.3f)),
                   dead[i][2] + sinf(a * 0.83f) * r + 6 * cosf(time * 11 + k) };
      const P3 x{ place.world[0][0], place.world[1][0], place.world[2][0] }, y{ place.world[0][1], place.world[1][1], place.world[2][1] };
      quad(g_now, at, x * 0.75f, y * 0.75f, { 0, 1, 0 }, 1, BUZZ, 0, black, 1);
    }
  // birds in the sky, by day and without rain
  if (place.rain[3] < 0.3f || NightNow() > 0.4f || place.clouds[1] > 0.3f) return;
  const float dark[3] = { 0.09f, 0.085f, 0.085f };
  for (int f = 0; f < 3; f++) {
    // each flock circles over a place in a grid of 200 m
    const float gx = (floorf(eye[0] / 20000 + 0.5f) + (f == 1   ? 0.5f
                                                       : f == 2 ? -0.5f
                                                                : 0)) *
                     20000,
                gz = (floorf(eye[2] / 20000 + 0.5f) + (f == 2 ? 0.5f : 0)) * 20000;
    for (int k = 0; k < 7; k++) {
      const float t = time * 0.075f + f * 2.1f + k * 0.055f, r = 5200 + 1500 * f + 260 * sinf(k * 2.3f + time * 0.2f);
      const P3 at{ gx + cosf(t) * r, eye[1] + 3300 + 700 * f + 220 * sinf(k * 1.9f + time * 0.13f), gz + sinf(t) * r }, ahead{ -sinf(t), 0, cosf(t) },
          side{ ahead.z, 0, -ahead.x };
      // some strokes, then it glides
      const float beat = sinf(time * 7 + k * 1.3f) * std::clamp(sinf(time * 0.5f + k * 2.7f) * 3 + 0.8f, 0.12f, 1.0f), span = 62;
      const DWORD n = Pack4(0.5f, 1, 0.5f, 1), w = Pack4(0, 0, (int)BIRD / 255.0f, 0), c = Pack4(dark[0], dark[1], dark[2], 1);
      for (float s : { -1.0f, 1.0f }) {
        const P3 joint = at + side * (s * span * 0.45f) + P3{ 0, span * 0.30f * beat + 6, 0 },
                 tip = at + side * (s * span) + P3{ 0, span * 0.62f * beat, 0 } - ahead * 16, back = at - ahead * 17, front = at + ahead * 15;
        for (const P3& p : { front, joint, back, joint + ahead * 7, tip, joint - ahead * 9 }) g_now.push_back({ p.x, p.y, p.z, n, w, c });
      }
      const P3 tail = at - ahead * 38;
      for (const P3& p : { at + ahead * 26, tail + side * 9, tail - side * 9 }) g_now.push_back({ p.x, p.y, p.z, n, w, c });
    }
  }
}

static bool ClutterBegin(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float,
                         float life) {
  if (!g_clutterLayout) {
    const D3DVERTEXELEMENT9 layout[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 },
                                         { 0, 12, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 1 },
                                         { 0, 16, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 2 },
                                         { 0, 20, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0 },
                                         D3DDECL_END() };
    if (FAILED(device->CreateVertexDeclaration(layout, &g_clutterLayout))) return false;
  }
  device->SetVertexDeclaration(g_clutterLayout);
  device->SetVertexShader(vs);
  device->SetPixelShader(ps);
  device->SetVertexShaderConstantF(3, &eye.nearest, 1);
  device->SetVertexShaderConstantF(33, place.world[0], 8);
  const float dayLife = life > 0 && NightNow() < 0.4f && place.clouds[1] < 0.3f ? 1.0f : 0.0f,
              set[4] = { kClutterReach, dayLife, life, Post_HasFur() ? 1.0f : 0.0f };
  device->SetVertexShaderConstantF(48, set, 1);
  device->SetPixelShaderConstantF(48, set, 1);
  float light[2][4] = {};
  Scene_Light(light[0], light[1]);
  light[0][3] = At(24, 0) / 100.0f;
  device->SetVertexShaderConstantF(124, light[0], 2);
  float feet[8][4] = {}, speed[8] = {};
  const float at[3] = { place.world[0][3], place.world[1][3], place.world[2][3] };
  Scene_Feet(at, feet, speed);
  Scene_Slim(feet);
  device->SetVertexShaderConstantF(100, feet[0], 8);
  float cold[4][4] = {};
  Impact_Cold(cold, 4);
  device->SetVertexShaderConstantF(144, cold[0], 4);
  return true;
}
void Clutter_Draw(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float much,
                  float life) {
  g_veil.clear();
  if (!ClutterBegin(device, vs, ps, eye, place, much, life)) return;
  if (much > 0)
    for (auto& p : g_patches) {
      if (!p.second.triangles) continue;
      device->SetStreamSource(0, p.second.points, 0, sizeof(ClutterPoint));
      device->SetIndices(p.second.corners);
      device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, p.second.count, 0, p.second.triangles);
    }
  Moving(place, life);
  if (!g_now.empty()) device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)g_now.size() / 3, g_now.data(), sizeof(ClutterPoint));
}
// what can be seen through: dust, smoke, drops. After the grass, which would be painted over it otherwise
void Clutter_Veil(IDirect3DDevice9* device, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps, const View& eye, const Place& place, float much,
                  float life) {
  if (g_veil.empty() || !ClutterBegin(device, vs, ps, eye, place, much, life)) return;
  device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
  device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
  device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
  device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
  device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)g_veil.size() / 3, g_veil.data(), sizeof(ClutterPoint));
  device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
  Post_Opaque(device);
}

}  // namespace ENGINE
