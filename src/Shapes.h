#pragma once
#include <emmintrin.h>
// Triangles that are worked out for each picture: small things on the ground, animals, what flies away from a blow. See VS_Clutter and PS_Clutter

#include <Windows.h>
#include "Engine.h"
#include <d3d9.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace ENGINE {
// what a triangle is. FUR: fur, feathers, skin, shells; WING: a wing of a butterfly, own = which one; MEMBRANE: one that can be seen through
enum { SOLID, FROND, LEAF, IVY, BLADE, LILY, THREAD, CRYSTAL, CAP, BUTTERFLY, DRAGONFLY, BUZZ, FISH, PRINT, PUFF, BIRD, FUR, WING, MEMBRANE };
// turned: direction of the surface, alpha: how much the wind moves it. For animals: place on the body, alpha: a number of its own.
// what: place on the leaf, kind, a number of its own. tone: color, alpha: how much light there is
struct ClutterPoint {
  float x, y, z;
  DWORD turned, what, tone;
};

inline DWORD Pack4(float x, float y, float z, float w) {
  const __m128i v = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(_mm_min_ps(_mm_max_ps(_mm_set_ps(w, x, y, z), _mm_setzero_ps()), _mm_set1_ps(1)), _mm_set1_ps(255)),
                                                _mm_set1_ps(0.01f))),
                s = _mm_packs_epi32(v, v);
  return (DWORD)_mm_cvtsi128_si32(_mm_packus_epi16(s, s));
}
struct P3 {
  float x, y, z;
};
inline P3 operator+(P3 a, P3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline P3 operator-(P3 a, P3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline P3 operator*(P3 a, float f) { return { a.x * f, a.y * f, a.z * f }; }
inline float DotP(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float LongP(P3 a) { return sqrtf(DotP(a, a)); }
inline P3 CrossP(P3 a, P3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline P3 UnitP(P3 a) {
  const float l = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
  return l > 1e-5f ? a * (1 / l) : P3{ 0, 1, 0 };
}
inline P3 MixP(P3 a, P3 b, float t) { return a + (b - a) * t; }

// Post.cpp to Clutter.cpp: Life.cpp and Impact.cpp add what they have to the picture. veil: can be seen through
struct Place;
void Life_Shapes(const Place& place, std::vector<ClutterPoint>& solid, std::vector<ClutterPoint>& veil);
void Impact_Shapes(const Place& place, std::vector<ClutterPoint>& solid, std::vector<ClutterPoint>& veil);
// Waves.cpp: something falls into the water: rings, and drops if it is large. y: height of the water there
void Waves_Splash(float x, float z, float y, float much);
}
