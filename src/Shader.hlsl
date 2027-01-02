// The shaders of zVisuals (Direct3D 9, shader model 3). This file is put into the DLL. A file System\zVisuals.hlsl replaces it, for experiments.

// x, y: size of one pixel of the texture that is read; z, w: direction of the blur
float4 Pixel : register(c0);
// shadows, clarity, sharpness, colors
float4 Amount : register(c1);
// glow, time, soft sky, shade in corners (0 without a depth map)
float4 More : register(c2);
// near, far, half width and half height of the view at distance 1
float4 View : register(c3);
// x: moonlight, for renderers that calculate the light themselves
float4 Extra : register(c4);
// sun or moon. Place on the screen, how strong its rays are, width of the screen / height
float4 SunPlace : register(c5);
// its color, and how much it colors the air
float4 SunColor : register(c6);
// the direction to it, seen from the camera, w: 1 = the sun is far below the horizon
float4 SunWay : register(c7);
// strength of the lamps, strength of the light that is thrown back, how many lamps
float4 Light : register(c8);
// place seen from the camera, range
float4 Lamp[12] : register(c9);
float4 LampColor[12] : register(c21);
// from what the camera sees to the world: three rows, w: place of the camera
float4 World[3] : register(c33);
// color of the sky, time in seconds
float4 Above : register(c36);
// morning mist, wet ground, distance of the one who talks (0 = nobody), height of the player's feet
float4 Weather : register(c37);
// strength of the water, where the fog of the game begins, where it is complete, height of the sea
float4 Sea : register(c38);
// strength of the clouds, rain, how far the wind has moved them, light of the sun or moon
float4 Clouds : register(c39);
// lightning, shadows of the clouds, rings of raindrops, 1 = outdoors
float4 Rain : register(c40);
// height of the sea and of the nearest lake, z: the barrier of Gothic I is in the sky
float4 Shore : register(c63);
// where there is water of these heights around the camera: corner x and z, 1 / size in cm
float4 WetPlace : register(c88);
sampler WetMap : register(s13);
// how much brighter caves and houses are, how much the air around lamps glows, how strong the haze over fires is, how far the eye gets used to the light
float4 Inside : register(c64);
// the first lamps throw shadows. x: how many of them, up to three, w: how strong
float4 Fires : register(c65);
sampler FireMap : register(s11);
// the glow of the air, half size
sampler Air : register(s10);
// from the world to the shadow maps: detailed and wide. x: strength
float4 ShadowNear[3] : register(c41);
float4 ShadowFar[3] : register(c44);
float4 ShadowSet : register(c47);
// from the detailed map to the one of the people
float4 PeopleShift : register(c87);
sampler NearMap : register(s6);
sampler FarMap : register(s7);
sampler PeopleMap : register(s8);
// distances before water was drawn, and the picture of that moment
sampler Ground : register(s4);
sampler Before : register(s5);
sampler Depth : register(s2);
sampler Corner : register(s3);
sampler Picture : register(s0);
sampler Soft : register(s1);

// the camera of the picture before: three rows, w: its place
float4 Earlier[3] : register(c67);
// x, y: how far this picture has been moved, in parts of the screen, z: how much of the pictures before stays, w: their view, width / height
float4 Steady : register(c70);
// people and animals nearby: the middle of each, half of its size, and how far it went since the picture before
float4 MoverAt[8] : register(c200);
float4 MoverHalf[8] : register(c208);
float4 MoverWay[8] : register(c216);
// x: with smoothing over time the noise is another one in each picture, and the mean of many has none left
float4 Frame : register(c71);
// one pixel: how bright the picture is, as an eye that needs a moment to get used to it
sampler Meter : register(s12);
// the grain of surfaces (cargo xtask texture)
sampler DetailMap : register(s5);

static const float3 kLight = float3(0.299, 0.587, 0.114);
// Direct3D 9 counts pixels from their corner, Direct3D 11 from their middle
#ifdef DX11
static const float HALF = 0;
#else
static const float HALF = 0.5;
#endif
// the picture of the game is made for the screen. Light can only be added and multiplied where twice as much is twice as bright
float3 Linear(float3 c) { return pow(max(c, 0), 2.2); }
float3 Screen(float3 c) { return pow(max(c, 0), 0.4545455); }
// noise that is even everywhere: neighbours are as different as possible
float Even(float2 pixel) { return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))) + Frame.x); }
float3 ToWorld(float3 p) { return float3(dot(World[0].xyz, p), dot(World[1].xyz, p), dot(World[2].xyz, p)); }
// 1 = night: the sky is dark, and not only because of the weather
float Night() { return min(1 - smoothstep(0.14, 0.34, max(Above.r, max(Above.g, Above.b))), SunWay.w); }
// 1 = the red hour before sunrise or after sunset
float Dusk() { return saturate((Above.r - Above.b * 1.25) * 7); }
// what the air between here and there looks like at last. The game has one very strong color for it: blue as paint by day, red as paint in the
// evening. Real haze is paler, and golden when the sun is low
// It is brighter and warmer where the sun stands, and cooler on the other side
float3 Haze(float3 way) {
  float l = dot(Above.rgb, kLight), dusk = Dusk();
  float3 sun = ToWorld(SunWay.xyz);
  float to = dot(way.xz, sun.xz) / max(length(way.xz) * length(sun.xz), 0.001) * 0.5 + 0.5;
  to *= to;
  float3 day = lerp(Above.rgb, l * float3(0.95, 1.0, 1.08), 0.40 * Clouds.y);
  day = lerp(day * 0.92, day + SunColor.rgb * l * 0.15 * saturate(Clouds.w) * (1 - Clouds.y), to);
  float3 evening = lerp(l * float3(0.86, 0.80, 1.06), l * float3(1.72, 1.00, 0.62), to);
  return lerp(lerp(day, evening, dusk * (1 - 0.6 * Clouds.y)), Above.rgb, Night());
}
// the sky without clouds: hazy at the horizon, deep above, and glowing where the sun goes down
float3 SkyIn(float3 way, float3 sun) {
  float l = dot(Above.rgb, kLight), dusk = Dusk(), y = saturate(way.y), to = saturate(dot(way, sun));
  float3 high = lerp(Above.rgb * float3(0.60, 0.76, 0.98), l * float3(0.72, 0.78, 1.22), dusk);
  float3 c = lerp(Haze(way), high, smoothstep(0.0, 0.62, y) * lerp(0.85, 1.0, dusk));
  // a pale rim above the horizon by day
  c += l * float3(0.30, 0.31, 0.29) * pow(1 - y, 5) * (1 - dusk) * 0.45;
  c += SunColor.rgb * l * (pow(to, 5) * lerp(0.16, 0.95, dusk) + pow(to, 40) * lerp(0.35, 0.8, dusk)) * lerp(1, pow(1 - y, 2), dusk) * (1 - 0.8 * Clouds.y);
  return c;
}

void VS(float4 p : POSITION, float2 t : TEXCOORD0, out float4 op : POSITION, out float2 ot : TEXCOORD0) {
  op = p;
  ot = t;
}

float4 PS_Copy(float2 t : TEXCOORD0) : COLOR { return tex2Dlod(Picture, float4(t, 0, 0)); }

// a quarter of the size. Alpha: what is bright enough to glow
float4 PS_Small(float2 t : TEXCOORD0) : COLOR {
  float3 c = tex2D(Picture, t + Pixel.xy * float2(-1, -1)).rgb + tex2D(Picture, t + Pixel.xy * float2(1, -1)).rgb +
             tex2D(Picture, t + Pixel.xy * float2(-1, 1)).rgb + tex2D(Picture, t + Pixel.xy * float2(1, 1)).rgb;
  c *= 0.25;
  return float4(c, saturate((max(c.r, max(c.g, c.b)) - 0.60) * 2.2));
}

float4 PS_Blur(float2 t : TEXCOORD0) : COLOR {
  static const float w[5] = { 0.1964826, 0.2969069, 0.0944704, 0.0103814, 0.0 };
  static const float o[5] = { 0.0, 1.4117647, 3.2941176, 5.1764706, 0.0 };
  float2 d = Pixel.xy * Pixel.zw;
  float4 c = tex2D(Picture, t) * w[0];
  for (int i = 1; i < 4; i++) c += (tex2D(Picture, t + d * o[i]) + tex2D(Picture, t - d * o[i])) * w[i];
  return c;
}

// Some renderers turn the depth around: near is 1 and far is 0 (ReversedDepthBuffer of GLegacyAltRenderer). x: 1 = the depth map is like that,
// y: 1 = our own corners have to be turned around as well
float4 Turned : register(c86);
float4 Seat(float4 o) {
  o.z = Turned.y > 0.5 ? o.w - o.z : o.z;
  return o;
}
// a place seen from the camera, as if it were some cm nearer: things that lie on other things must not flicker
#ifdef DX11
// GD3D11: near is 1, far is 0. Written so that nothing is lost in the distance
float4 Seen(float3 p, float cm) {
  float q = max(p.z - cm, View.x * 0.5);
  return float4(p.x / View.z, p.y / View.w, p.z * View.x * (View.y - q) / ((View.y - View.x) * q), p.z);
}
#else
float4 Seen(float3 p, float cm) {
  float A = View.y / (View.y - View.x);
  return Seat(float4(p.x / View.z, p.y / View.w, p.z * A - View.x * A * p.z / max(p.z - cm, View.x * 0.5), p.z));
}
#endif
#ifdef GBUFFER
// what GD3D11 wants to know besides the color: which way it looks (seen from the camera), how much it shines and how sharply, how much light the world has there
static float3 SolidNormal = float3(0, 0, -1);
static float2 SolidGloss = float2(0, 30);
static float SolidLight = 1;
#endif
// distance in cm. The sky has none: it is drawn without depth
#ifdef DX11
float Far(float d) { return d; }
#else
float Far(float d) { return View.x * View.y / max(View.y - d * (View.y - View.x), 0.0001); }
#endif
// always 0 = near, 1 = far
#ifdef DX11
// distances at once: 1 - d would lose nearly all that is far away
float Raw(float2 t) {
  float d = tex2Dlod(Depth, float4(t, 0, 0)).r;
  return d <= 0 ? 1e9 : View.x * View.y / (View.x + d * (View.y - View.x));
}
#else
float Raw(float2 t) { return abs(Turned.x - tex2Dlod(Depth, float4(t, 0, 0)).r); }
#endif
// exactly 1: mountains in the distance come very close to it
#ifdef DX11
bool Sky(float d) { return d >= 1e8; }
#else
bool Sky(float d) { return d >= 0.9999998; }
#endif
float3 Place(float2 t, float z) { return float3((t.x * 2 - 1) * View.z, (1 - t.y * 2) * View.w, 1) * z; }

float3 FromWorld(float3 w) { return World[0].xyz * w.x + World[1].xyz * w.y + World[2].xyz * w.z; }
float2 OnScreen(float3 p) { return float2(p.x / (p.z * View.z) * 0.5 + 0.5, 0.5 - p.y / (p.z * View.w) * 0.5); }
// 1 = nothing in the way, 0 = only fog. What the shader adds to a thing has to vanish in it as well
float Clear(float z) {
  float c = 1 - saturate((z - Sea.y) / (Sea.z - Sea.y));
  return c * c;
}
float Behind(float2 t) { return tex2Dlod(Ground, float4(t, 0, 0)).r; }

// floor() is a little inexact here, so the usual trick with a sine would give two pixels of one cell different numbers
float Hash(float2 p) {
  float3 q = frac(p.xyx * 0.1031);
  q += dot(q, q.yzx + 33.33);
  return frac((q.x + q.y) * q.z);
}
float Noise(float2 p) {
  float2 i = floor(p), f = frac(p);
  f = f * f * (3 - 2 * f);
  return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), f.x), lerp(Hash(i + float2(0, 1)), Hash(i + 1), f.x), f.y);
}

// rings of raindrops: slope
float2 Rings(float2 w) {
  float2 sum = 0;
  for (int i = 0; i < 2; i++) {
    float2 q = w / 46 + i * 17.7, cell = floor(q);
    float h = Hash(cell + 3.3), run = Above.w * (0.9 + 0.3 * h) + h * 9, age = frac(run), k = floor(run);
    float2 at = float2(Hash(cell + k * 1.7), Hash(cell + k * 2.3 + 9.1)) * 0.5 + 0.25, d = frac(q) - at;
    float l = length(d), r = l - age * 0.24;
    sum += d / max(l, 0.01) * sin(r * 70) * saturate(1 - abs(r) * 14) * (1 - age) * step(0.35, h);
  }
  return sum;
}

// follows a ray over the screen until it goes behind something. rgb: what it meets, a: how sure that is. A ray that leaves the picture
// brings the color of the place where it left, with a = 0, or -1 if that is the sky
// low: what is less than this above the start is not taken
float4 Mirror(float3 p, float3 way, float start, float low) {
  float step = start, z = 0;
  float3 at = p + way * start;
  float found = 0;
  float2 t = 0, last = 0.5;
  for (int i = 0; i < 26; i++) {
    t = OnScreen(at);
    [branch] if (at.z > 5 && all(t > 0) && all(t < 1)) {
      z = Behind(t);
      last = t;
      float deep = at.z - z;
      // the bottom of the sea is lower than the water, so it cannot be in the mirror. Neither can the second sea below the waves
      if (deep > 0 && deep < step * 1.6 + 25 && ToWorld(Place(t, z) - p).y > low) found = 1;
    }
    [branch] if (found > 0.5) break;
    step *= 1.24;
    at += way * step;
  }
  if (found < 0.5) {
    float far_ = Behind(last);
    if (Far(Raw(last)) < far_ - 2) return float4(0, 0, 0, -1);
    // what lies lower than the start, like the bottom of the sea, cannot be in the mirror
    bool sky = far_ > 900000 || ToWorld(Place(last, far_) - p).y < low;
    return float4(tex2Dlod(Picture, float4(last, 0, 0)).rgb, sky ? -1 : 0);
  }
  // closer
  for (int j = 0; j < 5; j++) {
    step *= 0.5;
    float2 q = OnScreen(at);
    at += way * (at.z > Behind(q) ? -step : step);
  }
  t = OnScreen(at);
  // the ray only passed behind it, or it is so far away that the fog has the color of the sky
  z = Behind(t);
  // Or water covers that place, and its color would be the one of the water
  if (z > min(View.y * 0.45, Sea.z * 0.8) || Far(Raw(t)) < z - 2 || abs(at.z - z) > z * 0.12 + 30 || ToWorld(Place(t, z) - p).y < low)
    return float4(0, 0, 0, -1);
  float2 rim = smoothstep(0, 0.12, t) * smoothstep(0, 0.12, 1 - t);
  return float4(tex2Dlod(Picture, float4(t, 0, 0)).rgb, rim.x * rim.y * saturate(way.z * 2 + 1.2));
}

// the surface at a place, from the nearer neighbour on each side, so that edges do not bend it
float3 Surface(float2 t, float2 px, float z, float3 p) {
  float zl = Far(Raw(t - float2(px.x, 0))), zr = Far(Raw(t + float2(px.x, 0))), zu = Far(Raw(t - float2(0, px.y))), zd = Far(Raw(t + float2(0, px.y)));
  float3 dx = abs(zr - z) < abs(z - zl) ? Place(t + float2(px.x, 0), zr) - p : p - Place(t - float2(px.x, 0), zl);
  float3 dy = abs(zd - z) < abs(z - zu) ? Place(t + float2(0, px.y), zd) - p : p - Place(t - float2(0, px.y), zu);
  float3 n = normalize(cross(dx, dy));
  return dot(n, p) > 0 ? -n : n;
}

// half size: color, a: distance. The shade in corners looks at 24 places, and small ones close to each other are read much faster
// Light that has been thrown back once goes on: the picture before this one has it already, with the light of lamps and the shadows of the sun
float4 PS_Half(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t), z = Sky(d) ? 60000 : min(Far(d), 60000);
  float3 c = tex2Dlod(Picture, float4(t, 0, 0)).rgb;
  [branch] if (Steady.z > 0 && z < 6000) {
    float3 w = ToWorld(Place(t, z)) + float3(World[0].w, World[1].w, World[2].w) - float3(Earlier[0].w, Earlier[1].w, Earlier[2].w);
    float3 p = Earlier[0].xyz * w.x + Earlier[1].xyz * w.y + Earlier[2].xyz * w.z;
    float2 q = OnScreen(p);
    [branch] if (p.z > 5 && q.x > 0 && q.x < 1 && q.y > 0 && q.y < 1) {
      float3 was = min(tex2Dlod(Soft, float4(q, 0, 0)).rgb, 1);
      c = lerp(c, min(was, c * 2.5 + 0.12), 0.85);
    }
  }
  return float4(c, z);
}

// Distances alone, half size: what looks at many places around reads these, a fraction of the large map in full detail
float4 PS_Dist(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t);
  return Sky(d) ? 60000 : min(Far(d), 60000);
}

// Half size, smoothed afterwards. Alpha: how much light reaches a place, in two sizes: close, where things stand on the ground (contact
// shadow), and wide, in corners and under tables (ambient occlusion). Color: light that the surroundings throw back (global illumination)
float4 PS_Corner(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t), z = Far(d);
  // the sky, and what the fog hides
  [branch] if (Sky(d) || saturate(1.6 - z / 6000) * Clear(z) <= 0.002) return float4(0, 0, 0, 1);
  float3 p = Place(t, z), n = Surface(t, Pixel.xy, z, p);
  float2 flat_ = float2(View.w / View.z, 1);
  float turn = Even(t / Pixel.xy) * 6.2831853;
  float close = 0, wide = 0;
  float3 back = 0;
  for (int i = 0; i < 8; i++) {
    float s, c;
    sincos(turn + i * 2.3999632, s, c);
    // 30 cm around the place
    float2 q = t + float2(c, s) * flat_ * min(30 / (z * View.w * 2), 0.06) * ((i + 0.7) / 8);
    float3 v = Place(q, Behind(q)) - p;
    float l = max(length(v), 0.01);
    close += saturate(dot(v, n) / l - 0.08 - 0.4 / l) * saturate(1.4 - l / 32);
  }
  for (int j = 0; j < 14; j++) {
    float s, c;
    sincos(turn + 1.3 + j * 2.3999632, s, c);
    // up to six meters
    float r = sqrt((j + 0.6) / 14);
    float2 q = t + float2(c, s) * flat_ * min(600 / (z * View.w * 2), 0.42) * r * r * r;
    float4 there = tex2Dlod(Picture, float4(q, 0, 0));
    float3 v = Place(q, there.a) - p;
    float l = max(length(v), 0.01);
    float facing = saturate(dot(v, n) / l - 0.06);
    wide += facing * saturate(1.25 - l / 130);
    // what is seen from here sends its color
    back += there.a > 59000 ? 0 : there.rgb * there.rgb * facing * saturate(1.15 - l / 640);
  }
  // far away the fog takes over
  float seen = saturate(1.6 - z / 6000) * Clear(z);
  float shade = (1 - saturate(close / 8 * 3.9) * 0.88) * (1 - saturate(wide / 14 * 2.4) * 0.65);
  return float4(back / 14 * 4.4 * seen, lerp(1, shade, seen));
}

// smooths along one direction, but not across edges. The depth map is the small one here (PS_Dist)
float4 PS_CornerBlur(float2 t : TEXCOORD0) : COLOR {
  float4 sum = tex2D(Picture, t);
  float z = tex2Dlod(Depth, float4(t, 0, 0)).r, all = 1, part = 1 / (8 + z * 0.035);
  [branch] if (z > 59000) return sum;
  [unroll] for (int i = 1; i <= 4; i++)[unroll] for (int side = -1; side <= 1; side += 2) {
    float2 q = t + Pixel.xy * Pixel.zw * (i * side);
    float w = exp(-i * i / 10.0) * saturate(1 - abs(tex2Dlod(Depth, float4(q, 0, 0)).r - z) * part);
    sum += tex2Dlod(Picture, float4(q, 0, 0)) * w;
    all += w;
  }
  return sum / all;
}

// Shadows of fires: from each place towards the fire, over the picture. Whoever sits in between is in the way
float FireLit(float3 p, float4 lamp, float turn) {
  float3 to = lamp.xyz - p;
  float l = length(to), dark = 0, thick = 45 + l * 0.02;
  // beyond its light, and in the fire itself
  [branch] if (l > lamp.w * 1.15 || l < 40) return 1;
  // the fire itself, its wood and its stones throw none
  float stop = 1 - min(62 / max(l, 1), 0.8);
  for (int j = 0; j < 20; j++) {
    // close steps near the place, wide ones near the fire
    float s = (j + turn) / 20;
    float3 q = p + to * (s * s * stop);
    float2 g = OnScreen(float3(q.xy, max(q.z, 1)));
    float behind = q.z - Behind(saturate(g));
    dark = step(1.2 + q.z * 0.004, behind) * step(behind, thick);
    [branch] if (dark > 0.5) break;
  }
  return 1 - dark;
}
float4 PS_Fire(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t), z = Far(d);
  float3 p = Place(t, z), n = Surface(t, Pixel.xy, z, p);
  float turn = Even(t / Pixel.xy);
  p += n * (1.5 + z * 0.004);
  float3 lit = 1;
  [branch] if (z < 3500) {
    lit.x = FireLit(p, Lamp[0], turn);
    [branch] if (Fires.x > 1) lit.y = FireLit(p, Lamp[1], turn);
    [branch] if (Fires.x > 2) lit.z = FireLit(p, Lamp[2], turn);
  }
  return float4(lit, 1);
}

// Smoothing over time. Each picture is moved by a part of a pixel, and what the pictures before have seen of the same place is added: edges,
// leaves and thin grass get as smooth as with many samples, and the noise of shadows and beams goes away.
// Sampler 1: the pictures so far, alpha: how far away
float3 ToYcc(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 FromYcc(float3 c) { return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
// Catmull-Rom with five readings: stays sharp where a simple mix would get blurrier with every picture
float3 SharpHistory(float2 t) {
  float2 size = 1 / Pixel.xy, at = t * size, mid = floor(at - 0.5) + 0.5, f = at - mid;
  float2 w0 = f * (-0.5 + f * (1 - 0.5 * f)), w1 = 1 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f),
         w12 = w1 + w2;
  float2 a = (mid - 1) * Pixel.xy, b = (mid + w2 / w12) * Pixel.xy, c = (mid + 2) * Pixel.xy;
  float4 sum = float4(tex2Dlod(Soft, float4(b.x, a.y, 0, 0)).rgb, 1) * w12.x * w0.y + float4(tex2Dlod(Soft, float4(a.x, b.y, 0, 0)).rgb, 1) * w0.x * w12.y +
               float4(tex2Dlod(Soft, float4(b, 0, 0)).rgb, 1) * w12.x * w12.y + float4(tex2Dlod(Soft, float4(c.x, b.y, 0, 0)).rgb, 1) * w3.x * w12.y +
               float4(tex2Dlod(Soft, float4(b.x, c.y, 0, 0)).rgb, 1) * w12.x * w3.y;
  return max(sum.rgb / sum.a, 0);
}
float4 PS_Steady(float2 t : TEXCOORD0) : COLOR {
  float3 now = tex2Dlod(Picture, float4(t, 0, 0)).rgb, m = ToYcc(now), lo = m, hi = m, mean = m, square = m * m;
  // the nearest place around decides where it was: edges of things move with the thing
  float d = Raw(t), nearest = d, farthest = d;
  float2 from = t;
  for (int y = -1; y <= 1; y++)
    for (int x = -1; x <= 1; x++)
      if (x != 0 || y != 0) {
        float2 q = t + float2(x, y) * Pixel.xy;
        float3 c = ToYcc(tex2Dlod(Picture, float4(q, 0, 0)).rgb);
        mean += c;
        square += c * c;
        float e = Raw(q);
        farthest = max(farthest, e);
        if (e < nearest) {
          nearest = e;
          from = q;
        }
      }
  float z = Sky(nearest) ? 1e6 : Far(nearest);
  float4 keep = float4(now, min(z, 60000));
  [branch] if (Steady.z <= 0) return keep;
  // where was it in the picture before?
  float3 w = ToWorld(Place(from - Steady.xy, z));
  // who walks takes its place along, and its limbs move on their own: there the pictures before count for little, or the ground shows through
  float alive = 0;
  float3 went = 0;
  [branch] if (z < 3000) for (int j = 0; j < 8; j++) {
    float3 in_ = MoverHalf[j].xyz - abs(w - MoverAt[j].xyz);
    if (min(in_.x, min(in_.y, in_.z)) > 0) {
      alive = 1;
      went = MoverWay[j].xyz;
    }
  }
  w += float3(World[0].w - Earlier[0].w, World[1].w - Earlier[1].w, World[2].w - Earlier[2].w) - went;
  float3 p = Earlier[0].xyz * w.x + Earlier[1].xyz * w.y + Earlier[2].xyz * w.z;
  // what the pictures before never saw: the mean of its surrounding, or a stripe of noise would run along the edges
  float4 fresh = float4(lerp(now, max(FromYcc(mean / 9), 0), 0.6), keep.a);
  // leaves and grass sway: what they looked like a moment ago is still right
  float plants = saturate((Far(farthest) - Far(nearest)) / (Far(nearest) * 0.05 + 12) - 0.3) * (Sky(nearest) ? 0 : 1) * (1 - alive);
  float2 was = t + OnScreen(p) - (from - Steady.xy);
  [branch] if (p.z < 1 || any(was < 0) || any(was > 1)) return fresh;
  float4 there = tex2Dlod(Soft, float4(was, 0, 0));
  float3 old = ToYcc(SharpHistory(was));
  // only colors that are possible here now: otherwise whoever walks away would leave a shadow behind
  mean /= 9;
  float3 wide = sqrt(max(square / 9 - mean * mean, 0)) * (1 + 0.5 * plants - 0.35 * alive) + 0.002;
  float3 off = old - mean, part = abs(off) / wide;
  float most = max(part.x, max(part.y, part.z));
  if (most > 1) old = mean + off / most;
  // something else was there before
  float same = saturate(1.25 - abs(there.a - min(p.z, 60000)) / (min(p.z, 60000) * 0.06 + 25));
  float move = length((was - t) / Pixel.xy);
  float stay = Steady.z * lerp(1, 0.50, alive) * lerp(lerp(0.25, 0.60, max(plants, 1 - saturate(move / 6))), 1, same) * lerp(1, 0.80, saturate(move / 20)) *
               lerp(1, 0.55, saturate((move - 30) / 90)) * lerp(1, 0.93, saturate(most - 1));
  // bright single pixels must not win
  float a = stay / (1 + old.x), b = (1 - stay) / (1 + m.x);
  return float4(max(FromYcc((old * a + m * b) / (a + b)), 0), keep.a);
}

// Edges: along an edge the picture is mixed with the neighbour on the side that differs more (after FXAA by Timothy Lottes)
float Lum(float2 t) { return dot(tex2Dlod(Picture, float4(t, 0, 0)).rgb, kLight); }
float4 PS_Edges(float2 t : TEXCOORD0) : COLOR {
  // tex2Dlod everywhere: with tex2D the compiler cannot leave anything out, and looks for the ends of an edge where there is none
  float2 px = Pixel.xy;
  float3 middle = tex2Dlod(Picture, float4(t, 0, 0)).rgb;
  float m = dot(middle, kLight);
  float n = Lum(t - float2(0, px.y)), s = Lum(t + float2(0, px.y)), w = Lum(t - float2(px.x, 0)), e = Lum(t + float2(px.x, 0));
  float hi = max(m, max(max(n, s), max(w, e))), lo = min(m, min(min(n, s), min(w, e))), range = hi - lo;
  [branch] if (range < max(0.024, hi * 0.11)) return float4(middle, 1);
  float nw = Lum(t - px), se = Lum(t + px), ne = Lum(t + float2(px.x, -px.y)), sw = Lum(t + float2(-px.x, px.y));
  bool flat_ = abs(nw + sw - 2 * w) + 2 * abs(n + s - 2 * m) + abs(ne + se - 2 * e) >= abs(nw + ne - 2 * n) + 2 * abs(w + e - 2 * m) + abs(sw + se - 2 * s);
  float one = flat_ ? n : w, two = flat_ ? s : e, step = flat_ ? px.y : px.x;
  float g1 = abs(one - m), g2 = abs(two - m), g = max(g1, g2) * 0.25, side;
  if (g1 >= g2) {
    step = -step;
    side = (one + m) * 0.5;
  } else side = (two + m) * 0.5;
  float2 start = t + (flat_ ? float2(0, step * 0.5) : float2(step * 0.5, 0)), along = flat_ ? float2(px.x, 0) : float2(0, px.y);
  // to both ends of the edge
  float2 a = start, b = start;
  float da = 0, db = 0;
  bool ea = false, eb = false;
  static const float stride[8] = { 1, 1, 1.5, 2, 2, 3, 4, 8 };
  for (int i = 0; i < 8; i++) {
    if (!ea) {
      a -= along * stride[i];
      da = Lum(a) - side;
      ea = abs(da) >= g;
    }
    if (!eb) {
      b += along * stride[i];
      db = Lum(b) - side;
      eb = abs(db) >= g;
    }
  }
  float la = flat_ ? t.x - a.x : t.y - a.y, lb = flat_ ? b.x - t.x : b.y - t.y;
  bool nearA = la < lb;
  float shift = ((nearA ? da : db) < 0) != (m - side < 0) ? 0.5 - min(la, lb) / (la + lb) : 0;
  // single pixels and thin things
  float around = abs((2 * (n + s + w + e) + nw + ne + sw + se) / 12 - m) / range;
  around = smoothstep(0, 1, saturate(around));
  shift = max(shift, around * around * 0.65);
  return float4(tex2Dlod(Picture, float4(t + (flat_ ? float2(0, step) : float2(step, 0)) * shift, 0, 0)).rgb, 1);
}

// the sky alone, softened: only neighbours that are sky as well count
float3 SoftSky(float2 t, float3 c) {
  float3 sum = c;
  float all = 1;
  for (int i = 1; i < 16; i++) {
    float s, k;
    sincos(i * 2.3999632, s, k);
    float2 q = t + float2(k, s) * sqrt(i / 16.0) * Pixel.xy * 11;
    float w = Sky(Raw(q)) ? 1 : 0;
    sum += tex2Dlod(Picture, float4(q, 0, 0)).rgb * w;
    all += w;
  }
  return sum / all;
}

// Clouds: a ray through a layer of air. The noise says where it is thick, and a second look towards the sun how much light gets there
// The same kind of noise, made once and read from then on. r: noise, g: noise 17 cells further, for the layer above
#ifdef VERTEX
sampler NoiseMap : register(s0);
#else
sampler NoiseMap : register(s9);
#endif
float4 PS_NoiseMap(float2 t : TEXCOORD0) : COLOR {
  float2 cell = floor(t * 256);
  return float4(Hash(cell), Hash(fmod(cell + 17, 256)), 0, 1);
}
float2 Noises(float2 p) {
  float2 i = floor(p), f = p - i;
  return tex2Dlod(NoiseMap, float4((i + f * f * (3 - 2 * f) + 0.5) / 256, 0, 0)).rg;
}
float Noise3(float2 p, float y) {
  float i = floor(y), f = y - i;
  float2 two = Noises(p + i * 17);
  return lerp(two.x, two.y, f * f * (3 - 2 * f));
}
// heaps: round above, sharp folds between them
float Heap(float2 p, float y) {
  float n = Noise3(p, y) * 2 - 1;
  return 1 - abs(n);
}
// at: where the finest folds are read. The same for a whole look, or they would turn into streaks
float Thick(float2 p, float h, float cover, uniform bool fine, float2 at) {
  // flat below, round above
  float need = cover + h * h * 0.34 + 0.12 * saturate(0.10 - h) / 0.10, d = Noises(p).x * 0.56;
  // even with everything that the finer layers could add there is no cloud here
  [branch] if (d + 0.44 <= need) return 0;
  float y = h * 0.55;
  d += Heap(p * 2.3 + 7.1, y * 2.3) * 0.22;
  [branch] if (d + 0.22 <= need) return 0;
  d += Heap(p * 5.3 + 3.7, y * 5.3) * 0.12;
  // the finest folds only fray the edges. Bent by noise, or they would be rings
  if (fine) {
    at += (Noises(at * 4.3) - 0.5) * 0.09;
    d += 0.055 - (0.10 - Noise3(at * 11.9 + 1.3, h * 1.6) * 0.13 - Noise3(at * 27.0 + 5.9, h * 2.4) * 0.07) * (1 - saturate((d - need) * 4));
  } else d += 0.055;
  return saturate((d - need) * 5.5);
}
// the clouds in one direction. rgb: their light, already as strong as they cover, a: how much they cover
float4 CloudIn(float3 way, float turn) {
  if (way.y < 0.012) return 0;
  float3 sun = normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0));
  // the sky changes slowly: more clouds here, fewer there
  float2 wind = float2(Clouds.z, Clouds.z * 0.45);
  float2 base = World[0].w * float2(1, 0) / 52000 + World[2].w * float2(0, 1) / 52000 + wind;
  float through = 1, light = 0, all = 0;
  float2 slant = way.xz / (way.y + 0.20), to = sun.xz / (max(sun.y, 0) + 0.25);
  for (int i = 0; i < 20; i++) {
    float h = (i + turn) / 20;
    float2 p = base + slant * (1.05 + h * 0.30);
    float cover = lerp(lerp(0.66, 0.44, Noises(p * 0.21 + 11).x), 0.26, Clouds.y);
    float d = Thick(p, h, cover, true, base + slant * 1.2);
    [branch] if (d > 0.002) {
      // how much cloud lies towards the sun. Light that has been thrown about inside gets much further than light that goes straight
      float dark = Thick(p + to * 0.05, h + 0.10, cover, false, p) * 0.8 + Thick(p + to * 0.16, h + 0.26, cover, false, p) * 1.2;
      float lit = (exp(-dark * 1.9) * 0.72 + exp(-dark * 0.45) * 0.28) * (0.45 + 0.55 * h) * (1 - 0.35 * exp(-d * 3)) + 0.05;
      float a = 1 - exp(-d * 0.62);
      // the undersides are not even
      lit *= lerp(1, lerp(0.72, 1.18, Noises(p * 3.1 + 2.2).x), 1 - h);
      light += through * a * lit;
      all += through * a;
      through *= 1 - a;
    }
    // nothing behind it can be seen any more
    [branch] if (through < 0.02) break;
  }
  if (all < 0.003) return 0;
  light /= all;
  float day = max(Above.r, max(Above.g, Above.b)), towards = saturate(dot(way, sun));
  // edges near the sun glow: thin cloud sends the light on
  float rim = (pow(towards, 6) * 0.40 + pow(towards, 60) * 0.9) * through * Clouds.w;
  float3 bright = SunColor.rgb * Clouds.w * lerp(1.45, 0.60, Clouds.y) * (0.30 + 0.70 * saturate(day * 1.5));
  float dusk = Dusk();
  bright = max(bright, SunColor.rgb * day * 0.75 * dusk);
  float3 shade = lerp(lerp(Above.rgb, day.xxx, 0.72), day * float3(0.62, 0.58, 0.80), dusk * 0.8) * lerp(0.60, 0.48, Clouds.y) + 0.012;
  float3 c = shade + bright * (light * lerp(0.95, 0.35, Clouds.y) + rim);
  // lightning inside of them
  c += float3(0.75, 0.82, 1.0) * Rain.x * (0.35 + 1.7 * light) * smoothstep(0.35, 0.75, Noise(base * 1.7 + slant * 0.8 + floor(Clouds.z * 40)));
  // the storm of the valley is gloomy: dark folds and pale edges, where a closed cover would be one grey
  [branch] if (Shore.w > 0) {
    float2 q = base + slant * 1.15;
    q += (Noises(q * 1.9 + 3.1) - 0.5) * 0.30;
    float fold =
        Noises(q * 1.3 + 5.7).x * 0.42 + Noises(q * 3.1 + 1.9).x * 0.30 + (1 - abs(Noises(q * 6.7 + 8.3).x * 2 - 1)) * 0.18 + Noises(q * 14.9).x * 0.10;
    c *= lerp(0.36, 1.45, smoothstep(0.26, 0.76, fold)) * float3(0.90, 0.98, 1.10);
  }
  // far away the air between here and there takes over, and at last there is only the sky
  c = lerp(Haze(way) * 1.04, c, smoothstep(0.02, 0.26, way.y) * 0.9 + 0.1);
  float a2 = all * smoothstep(0.012, 0.10, way.y) * Clouds.x;
  // never as bright as the sun itself
  c = c / (1 + max(max(c.r, max(c.g, c.b)) - 0.80, 0));
  return float4(c * a2, a2);
}
// how much of a place is only fog, and shows what is behind it: the sky with its clouds. Otherwise trees and rocks in the distance would be
// cut out of the clouds
float FogOver(float z) { return smoothstep(0.88, 1.0, saturate((z - Sea.y) / max(Sea.z - Sea.y, 1))); }
// The fog of the game hides everything in the end, and mountains become plates of one color. A little of them is always left
float FogKept(float z, float from, float to) { return saturate((z - from) / max(to - from, 1)) * lerp(0.60, 1, smoothstep(1.0, 1.9, z / max(to, 1))); }
float4 PS_Cloud(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t);
  [branch] if (!Sky(d) && !Sky(Raw(t + Pixel.xy * 2)) && !Sky(Raw(t - Pixel.xy * 2))) return 0;
  return CloudIn(normalize(ToWorld(Place(t, 1))), Even(t / Pixel.xy));
}

// one star at most in each cell of a net over the sky
float3 Stars(float3 way) {
  float3 sum = 0;
  for (int i = 0; i < 2; i++) {
    float2 g = way.xz / (1 + max(way.y, 0)) * (i == 0 ? 46 : 105) + i * 37.3, cell = floor(g);
    float h = Hash(cell + 0.5), k = Hash(cell + 19.7), m = Hash(cell + 71.3);
    float d = length(frac(g) - 0.5 - (float2(k, m) - 0.5) * 0.7);
    // few bright ones, many faint ones
    float size = i == 0 ? 0.055 + 0.03 * k : 0.095, light = (i == 0 ? 0.35 + 0.75 * m * m : 0.10 + 0.30 * m * m) * step(i == 0 ? 0.80 : 0.72, h);
    light *= 0.85 + 0.15 * sin(Above.w * (1.5 + 3 * k) + m * 40);
    float3 tint = lerp(float3(1.0, 0.86, 0.70), float3(0.72, 0.84, 1.0), Hash(cell + 5.1));
    sum += tint * light * (saturate(1 - d / size) + 0.20 * pow(saturate(1 - d / (size * 3.2)), 2));
  }
  return sum;
}

// how much of the sun a cloud takes away from a place in the world
float CloudShade(float3 w) {
  float3 sun = normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0));
  if (sun.y < 0.04) return 0;
  float2 p = w.xz / 52000 + float2(Clouds.z, Clouds.z * 0.45) + sun.xz / (sun.y + 0.20) * 1.15;
  float cover = lerp(lerp(0.66, 0.44, Noises(p * 0.21 + 11).x), 0.26, Clouds.y);
  return 0.65 * smoothstep(0.25, 0.75, Thick(p, 0.16, cover, false, p));
}

// the world seen from the sun. Vertex shader: place of the thing, then the map
float4 ThingPlace[3] : register(c50);
float4 ToMap[3] : register(c54);
void VS_Shadow(float4 p : POSITION, float3 u : TEXCOORD0, out float4 o : POSITION, out float3 t : TEXCOORD0) {
  float4 w = float4(dot(ThingPlace[0], p), dot(ThingPlace[1], p), dot(ThingPlace[2], p), 1);
  o = float4(dot(ToMap[0], w), dot(ToMap[1], w), dot(ToMap[2], w), 1);
  t = u;
}
float4 PS_Shadow(float3 t : TEXCOORD0) : COLOR {
  // leaves let light through. Where exactly their texture has holes is not known, but nobody can tell from a shadow
  if (t.z > 0.5) clip(Noise(t.xy * 23) * 0.6 + Noise(t.xy * 57) * 0.4 - 0.47);
  return 0;
}

// The wind. Gusts travel over the land with 6 m each second, and between them it is almost calm. Trees, bushes and grass ask the same function
static const float2 kWind = float2(0.85, 0.53);
float Gust(float2 at) {
  float g = Noises((at - kWind * Above.w * 600) / float2(1500, 1900)).x;
  return lerp(0.28, 1.25, smoothstep(0.28, 0.74, g)) * (1 + 0.7 * Clouds.y);
}

// ================================================================ ground that changes its shape, and fire in the grass: see Dents.cpp
// Field: r = bumps are pressed flat, g = lifted in cm, b = grass is down or cut, a = loose soil. Burn: r = burnt, g = glows, b = dry
#ifdef VERTEX
float4 FieldSet : register(c126);
float4 DentShift : register(c127);
sampler FieldMap : register(s2);
sampler BurnMap : register(s3);
#else
float4 FieldSet : register(c180);
// x: which map is drawn, y: 1 = the ground itself has not been lifted
float4 DentSet : register(c181);
sampler FieldMap : register(s6);
sampler FineMap : register(s7);
sampler BurnMap : register(s8);
#endif
float2 InField(float2 w) { return (w - FieldSet.xy) * FieldSet.z + 0.5; }
float4 FieldAt(float2 w) {
  float2 t = InField(w), e = abs(t - 0.5);
  return tex2Dlod(FieldMap, float4(t, 0, 0)) * step(max(e.x, e.y), 0.492) * FieldSet.w;
}
float4 BurnAt(float2 w) {
  float2 t = InField(w), e = abs(t - 0.5);
  return tex2Dlod(BurnMap, float4(t, 0, 0)) * step(max(e.x, e.y), 0.492) * FieldSet.w;
}
#ifdef VERTEX
void VS_Dent(float2 at : POSITION, float4 q : TEXCOORD0, float4 how : TEXCOORD1, float4 more : TEXCOORD2, out float4 o : POSITION, out float4 q2 : TEXCOORD0,
             out float4 how2 : TEXCOORD1, out float4 more2 : TEXCOORD2) {
  float2 t = (at - FieldSet.xy) * FieldSet.z * 2;
  o = float4(t.x + DentShift.x, -t.y + DentShift.y, 0.5, 1);
  q2 = q;
  how2 = how;
  more2 = more;
}
#else
float4 PS_Dent(float4 q : TEXCOORD0, float4 how : TEXCOORD1, float4 more : TEXCOORD2) : COLOR {
  float2 cm = q.xy, k = cm / q.zw, w = more.zw;
  float l = length(k), kind = floor(how.x + 0.5), strong = how.y, seed = how.z;
  float2 way = k / max(l, 0.001);
  [branch] if (DentSet.x > 1.5) {
    // a square of the fire, with torn edges
    float a = saturate((0.86 - l + ((Noises(w / 13).x - 0.5) * 0.95 + (Noises(w / 5).y - 0.5) * 0.35) * saturate((1 - l) * 5)) * 2.6);
    return float4(how.yzw, more.y) * a;
  }
  float flat_ = 0, high = 0, down = 0, loose = 0, press = 0, ridge = 0;
  [branch] if (kind == 0) {
    // a crater: the floor stays where it was, a wall of earth around it rises, and what was thrown out lies in rays
    float lobes = Noises(way * 1.7 + seed * 131).x, fine = Noises(way * 4.6 + seed * 71).y, rays = Noises(way * 8.5 + seed * 53).x,
          clod = Noises(cm / 6.5 + seed * 40).x, clod2 = Noises(cm / 15 + seed * 20).y;
    float rr = 0.50 * (0.84 + 0.32 * lobes), t = l / rr, far_ = saturate((1 - l) / (1 - rr));
    float rim = t < 1 ? smoothstep(0.42, 1, t) : far_ * far_;
    high = rim * (0.45 + 0.85 * fine) * (0.80 + 0.40 * clod2) * more.x;
    flat_ = 1 - smoothstep(0.9, 1.3, t);
    down = saturate(2.4 - t * 1.05 + (fine - 0.5));
    loose = saturate(max(1.55 - t, (rays - 0.42) * 2.6 * far_) + (clod - 0.5) * 0.5);
    ridge = clod * clod * clod * 5.5 * saturate(loose * 1.6) * saturate(t * 2);
  }
  else if (kind == 1) {
    // a furrow: pressed in, with earth thrown up on both sides, more on one
    float wide = q.z / 4, taper = smoothstep(0, 0.42, 1 - abs(k.y) - 0.34 * Noises(cm / 5.5 + seed * 17).y),
          x = cm.x + (Noises(float2(cm.y / 13, seed * 50)).x - 0.5) * wide * 1.4, s = abs(x) / wide, crumb = Noises(cm / 3.1 + seed * 30).x;
    press = saturate(1 - s * s) * taper * more.y;
    ridge = exp(-pow((s - 1.55) / 0.60, 2)) * (x * (seed - 0.5) > 0 ? 1 : 0.5) * taper * (0.45 + 1.0 * crumb) * more.x;
    loose = max(smoothstep(3.4, 1.0, s + crumb * 1.3), 0.7 * smoothstep(3.0, 1.9, s + crumb * 0.7)) * taper * saturate(0.15 + more.y / 3);
    down = saturate((4.0 - s) * 1.6) * saturate(taper * 1.6);
    flat_ = down * 0.4;
  }
  else if (kind == 2) {
    float sole = length((k - float2(0, 0.26)) / float2(0.62, 0.52)), heel = length((k - float2(0, -0.56)) / float2(0.50, 0.27)), d = min(sole, heel),
          in_ = 1 - smoothstep(0.76, 1.0, d);
    press = in_ * more.y * (0.85 + 0.3 * Noises(cm / 2.2 + seed * 9).x);
    ridge = smoothstep(0.86, 1.04, d) * (1 - smoothstep(1.06, 1.36, d)) * (0.5 + 0.8 * Noises(cm / 3.7 + seed * 30).y) * more.x;
    flat_ = in_ * 0.8;
    down = saturate(1.6 - d) * 0.25;
    loose = in_ * 0.30;
  }
  else if (kind == 3) {
    // where somebody fell: flat, with a low torn edge
    float l2 = l + (Noises(way * 1.9 + seed * 70).x - 0.5) * 0.34 + (Noises(cm / 11 + seed * 11).x - 0.5) * 0.14, edge = exp(-pow((l2 - 0.80) / 0.11, 2));
    flat_ = 1 - smoothstep(0.62, 0.88, l2);
    down = 1 - smoothstep(0.74, 1.0, l2);
    high = edge * (0.4 + 0.9 * Noises(way * 4 + seed * 33).y) * more.x;
    loose = saturate(edge * 0.75 + flat_ * 0.22 * Noises(cm / 7).x);
    ridge = edge * Noises(cm / 4.1).x * 1.6;
  }
  else if (kind == 4) {
    down = saturate((1 - max(abs(k.x), abs(k.y)) + 0.35 * (Noises(cm / 9 + seed * 30).x - 0.5)) * 4);
    loose = down * 0.10;
  }
  else if (kind == 7) {
    // trampled in a fight. more.x: how much. The limits are torn by noise
    // turned and bent, or this noise has straight streaks along the axes of the world
    float2 w2 = float2(w.x * 0.788 - w.y * 0.616, w.x * 0.616 + w.y * 0.788) + (Noises(w / 23 + 3) - 0.5) * 26 + (Noises(w / 8.7 + 5) - 0.5) * 8;
    float a = Noises(w2 / 37).x * 0.55 + Noises(float2(w2.x * 0.6 - w2.y * 0.8, w2.x * 0.8 + w2.y * 0.6) / 29 + 11).y * 0.45,
          b = Noises(w2 / 11 + 7).y * 0.5 + Noises(w / 13.7 + 2).x * 0.5, c = Noises(w / 4.3).x, from_ = saturate(more.x * 5),
          t = more.x + ((a - 0.5) * 0.95 + (b - 0.5) * 0.36) * from_;
    down = smoothstep(0.10, 0.42, t) * saturate(more.x * 8) * 0.40;
    // where nobody has walked there is nothing, or the squares of the grid show as straight edges
    loose = smoothstep(0.46, 0.74, t + (c - 0.5) * 0.16) * from_ * 0.40;
    float torn = smoothstep(0.72, 1.0, t) * from_;
    flat_ = down * 0.5;
    press = loose * (1.1 + 1.5 * smoothstep(0.60, 0.35, b));
    ridge = (torn * c * c * 5.0 + loose * (1 - loose) * 4 * c * 2.2) * smoothstep(0.38, 0.60, b);
  }
  else {
    // pushed outwards by force: grass lies flat, and the ground is scraped in rays
    float ray = Noises(way * 11 + seed * 91).x, ray2 = Noises(way * 26 + seed * 17).y,
          ring = smoothstep(0.06, 0.30, l) * smoothstep(1, 0.55, l + (Noises(way * 3 + seed * 41).x - 0.5) * 0.4);
    down = smoothstep(1, 0.70, l + (ray - 0.5) * 0.3);
    float broken = smoothstep(0.30, 0.62, Noises(cm / 24 + seed * 7).x * 0.7 + Noises(cm / 9 + seed * 3).y * 0.4) * smoothstep(0.16, 0.42, l);
    float scrape = smoothstep(0.55, 0.85, ray * 0.55 + ray2 * 0.55) * ring * broken;
    press = scrape * more.y;
    loose = saturate(scrape * 1.1 + ring * 0.30 * Noises(cm / 8).x);
    ridge = smoothstep(0.30, 0.50, ray * 0.55 + ray2 * 0.55) * (1 - scrape) * ring * broken * more.x * Noises(cm / 5).x;
    flat_ = ring * 0.5;
  }
  return DentSet.x < 0.5 ? float4(flat_, high, down, loose) * strong : float4(press, ridge, 0, 8) * strong / 8;
}
float RidgeAt(float2 t) {
  float2 s = tex2Dlod(FineMap, float4(t, 0, 0)).rg;
  return (s.y - s.x) * 8;
}
// what has been thrown up, scraped and burnt gets its own color, light and shadow
float4 DentFeet[8] : register(c110);
float4 PS_Soil(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t);
  clip(Sky(d) ? -1 : 1);
  float z = Far(d);
  float3 p = Place(t, z), w = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w);
  float2 u = InField(w.xz), e = abs(u - 0.5);
  clip(0.490 - max(e.x, e.y));
  float4 f = tex2Dlod(FieldMap, float4(u, 0, 0)), b = tex2Dlod(BurnMap, float4(u, 0, 0)), s = tex2Dlod(FineMap, float4(u, 0, 0));
  clip(f.g * 0.2 + f.a + b.r + b.g + b.b + s.r + s.g - 0.012);
  float3 n = ToWorld(Surface(t, Pixel.xy, z, p));
  float up_ = smoothstep(0.20, 0.55, n.y);
  [unroll] for (int i = 0; i < 8; i++) {
    float2 v = w.xz - DentFeet[i].xz;
    if (DentFeet[i].w > 1 && dot(v, v) < DentFeet[i].w * DentFeet[i].w && w.y < DentFeet[i].y + 260 &&
        w.y > DentFeet[i].y + (n.y < 0.80 ? 5 : 7 + 0.30 * length(v)))
      up_ = 0;
  }
  clip(up_ - 0.02);
  float3 c = tex2D(Picture, t).rgb, was = c;
  float l = dot(c, kLight);
  // the slope of what is too small for the mesh
  float wide = max(1.6, z * View.w * Pixel.y * 2.2), step_ = wide * FieldSet.z;
  float2 slope =
      float2(RidgeAt(u + float2(step_, 0)) - RidgeAt(u - float2(step_, 0)), RidgeAt(u + float2(0, step_)) - RidgeAt(u - float2(0, step_))) / (2 * wide);
  if (DentSet.y > 0) {
    float g = 6 * FieldSet.z;
    slope += float2(tex2Dlod(FieldMap, float4(u + float2(g, 0), 0, 0)).g - tex2Dlod(FieldMap, float4(u - float2(g, 0), 0, 0)).g,
                    tex2Dlod(FieldMap, float4(u + float2(0, g), 0, 0)).g - tex2Dlod(FieldMap, float4(u - float2(0, g), 0, 0)).g) /
             12;
  }
  float3 bent = normalize(n - float3(slope.x, 0, slope.y) * 1.7), sun = normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0));
  float direct = saturate(Clouds.w) * saturate(sun.y * 5) * (1 - 0.8 * Clouds.y), here = f.g + RidgeAt(u), low = length(sun.xz);
  float relit = (0.50 + 0.12 * bent.y + direct * saturate(dot(bent, sun))) / (0.50 + 0.12 * n.y + direct * saturate(dot(n, sun)));
  // towards the sun: is there something higher?
  float shade = 0, far_ = 2.4;
  float2 ahead = sun.xz / max(low, 0.05);
  [unroll] for (int k = 0; k < 7; k++) {
    float2 v = u + ahead * far_ * FieldSet.z;
    shade = max(shade, (tex2Dlod(FieldMap, float4(v, 0, 0)).g + RidgeAt(v) - here - far_ * sun.y / max(low, 0.05)) / (0.9 + far_ * 0.10));
    far_ *= 1.62;
  }
  relit *= 1 - 0.52 * saturate(shade) * direct;
  // hollows see less of the sky
  float around = 0;
  [unroll] for (int j = 0; j < 4; j++) {
    float2 v = float2(j == 0 ? 1 : j == 1 ? -1 : 0, j == 2 ? 1 : j == 3 ? -1 : 0);
    around += tex2Dlod(FieldMap, float4(u + v * 26 * FieldSet.z, 0, 0)).g * 0.11 + RidgeAt(u + v * 5 * FieldSet.z) * 0.25;
  }
  relit *= 1 - 0.40 * saturate((around - f.g * 0.44 - RidgeAt(u)) / 4.5);
  float2 grain = Noises(w.xz / 2.6 + w.y * 0.1), clod = Noises(w.xz / 9.5);
  // earth from below: brown, darker because it is damp, and rough
  float3 soil = l * float3(1.12, 0.92, 0.70) * (0.50 + 0.42 * grain.x + 0.24 * clod.x);
  c = lerp(c, soil, saturate(f.a * 1.25 + (grain.y - 0.5) * 0.5 * f.a) * 0.90);
  // burnt: the picture of the ground stays below the soot, and grey ash lies on it
  float char_ = saturate(b.r + (clod.y - 0.5) * 0.55 * b.r + (grain.x - 0.5) * 0.35 * b.r),
        ash = smoothstep(0.42, 0.66, Noises(w.xz / 38).x * 0.45 + clod.x * 0.35 + grain.y * 0.24) * smoothstep(0.35, 0.8, b.r) * (1 - b.g);
  float3 soot = l * lerp(float3(0.68, 0.64, 0.58), float3(0.27, 0.25, 0.235), smoothstep(0.18, 0.75, char_));
  soot = lerp(soot, (0.30 + 0.75 * l) * float3(0.62, 0.59, 0.54) * dot(max(Above.rgb, 0.15), kLight) * 1.2, ash * 0.55);
  c = lerp(c, l * float3(1.20, 1.02, 0.62), b.b * 0.45 * (1 - char_));
  c = lerp(c, soot, smoothstep(0.03, 0.22, char_));
  // pressed earth is dark and damp
  c *= 1 - 0.50 * saturate(s.r * 8 / 3.0) * float3(0.90, 1.0, 1.12);
  c *= lerp(1, clamp(relit, 0.30, 1.75), up_);
  // in the shadow of a body earth is dark, but never a hole. Soot may be black
  c = max(c, was * float3(0.46, 0.40, 0.33) * (0.8 + 0.4 * grain.x) * (1 - char_));
  float coal =
      smoothstep(0.74 - 0.10 * saturate(b.g * 1.6 - 0.8), 0.86, grain.y * 0.55 + clod.y * 0.50 + 0.10 * sin(Above.w * (4 + 5 * grain.x) + clod.x * 30)) *
      saturate(b.g * 1.5) * saturate(1.3 - l * 3.5);
  c += float3(1.0, 0.27, 0.045) * coal * 0.95;
  return float4(max(lerp(was, c, up_), 0), 1);
}
#endif

// Grass: two crossed cards for each tuft. x: how far it reaches, y: how high it is
float4 GrassSet : register(c48);
// burnt or pushed aside: see Marks_Grass. A place with its radius, then: gone, pushed, -, is there one
float4 Hurt[8] : register(c128);
float4 HurtHow[8] : register(c136);
// frozen places: x, z, radius, how much
float4 Cold[4] : register(c144);
// x: how strongly the ground is lifted, see VS_Ground
float4 Lifted : register(c93);
// what it is made of: 0 stone, 1 soil, 2 wood, 3 cloth and leather, 4 metal, 5 bark. How strong that is, how much moss grows, shadows of the relief on itself
float4 Stuff : register(c89);
// people and animals, then things that lie there: place, radius
float4 Feet[24] : register(c100);
// the light of this hour where the world has none and where it has all
#ifdef VERTEX
float4 GrassLight[2] : register(c124);
#else
float4 GrassLight[2] : register(c84);
#endif
// Gothic I has no light at all in some shades. Its rocks are pale enough for that, grass and stones would be black. w: how much they get at least
#ifdef DX11
float3 InShade(float light) { return 1; }
#else
float3 InShade(float light) { return lerp(max(GrassLight[0].rgb, GrassLight[1].rgb * GrassLight[0].w), GrassLight[1].rgb, light); }
#endif
void VS_Grass(float4 root : POSITION, float4 pack : COLOR1, float4 tone : COLOR0, out float4 o : POSITION, out float4 t : TEXCOORD0, out float4 c : TEXCOORD1,
              out float4 fire : TEXCOORD2, out float3 red : TEXCOORD3) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  // see GrassCorner in Grass.cpp. The corners go around the card: bottom left, top left, top right, bottom right
  float code = floor(pack.b * 255 + 0.5), kind = floor(code / 4), corner = code - kind * 4, angle = pack.r * 6.2831853;
  float3 k = float3(corner < 1.5 ? -1 : 1, corner > 0.5 && corner < 2.5 ? 1 : 0, pack.g);
  float chance = frac(k.z * 13.7);
  // the farther, the fewer: each tuft has its own distance where it sinks into the ground
  float away = length(root.xyz - eye), u_ = saturate((chance - 0.52) / 0.48),
        own_ = chance > 0.52 ? lerp(GrassSet.w * 0.556, GrassSet.x, u_ * u_) : GrassSet.w * (0.40 + 0.30 * chance),
        small = saturate((1 - away / (own_ * (kind > 3.5 ? 0.55 : 1))) * 7);
  // meadows are not even: high here, low there
  float2 q = root.xz / 520;
  float patch_ = 0.5 + 0.5 * sin(q.x + 1.7 * sin(q.y * 0.7)) * sin(q.y * 1.3 + 1.1 * sin(q.x * 0.9));
  // meadows in the distance: few wide tufts, and only where the fine grass has ended
  float wide_ = pack.a > 0.5 ? 1 : 0;
  if (wide_ > 0) small = saturate((away - GrassSet.x * 0.50) / 2000) * saturate((1 - away / (GrassSet.w * 2.28 * (0.6 + 0.4 * chance))) * 4);
  float high = (1 + 0.45 * wide_) *
               (kind == 1   ? 72
                : kind == 2 ? 50
                : kind == 3 ? 58
                : kind == 4 ? 84
                : kind == 5 ? 60
                : kind == 6 ? 56
                : kind == 7 ? 98
                            : 50) *
               (kind > 3.5 ? lerp(0.45, 1.25, k.z) : lerp(0.48, 1.30, k.z)) * lerp(0.60, 1.25, patch_) * GrassSet.y * small * (1 - 0.38 * GrassSet.z),
        wide = high * (0.56 + 1.5 * wide_);
  // the few that are left in the distance are wider
  float spread = (1 - wide_) * saturate((away - 1800) / max(GrassSet.x * 0.7 - 1800, 1000));
  wide *= 1 + 1.6 * spread;
  high *= 1 + 0.35 * spread;
  float s, co;
  sincos(angle, s, co);
  float3 w = root.xyz + float3(co, 0, s) * k.x * wide;
  // the wind runs over it in waves, and gusts come and go
  float gust = Gust(root.xz);
  float wave = (sin(Above.w * 1.7 + root.x / 210 + root.z / 330) * 0.6 + sin(Above.w * 3.9 + root.x / 90 + k.z * 6) * 0.22) * gust;
  float cold = 0;
  [unroll] for (int m = 0; m < 4; m++) cold =
      max(cold, Cold[m].w * smoothstep(1.0, 0.72, length(root.xz - Cold[m].xy) / Cold[m].z + 0.35 * (frac(k.z * 23.1) - 0.5)));
  float2 lean = kWind * (wave * 0.20 + 0.42 * gust - 0.08) * (1 - 0.92 * cold) + (float2(k.z, frac(k.z * 5.7)) - 0.5) * 0.35;
  // whoever walks through it treads it down and to the side
  float flat_ = 0;
  float2 away_ = 0;
  for (int i = 0; i < 24; i++) {
    float2 d = root.xz - Feet[i].xz;
    float l = length(d), near = Feet[i].w > 1 ? saturate(1 - l / Feet[i].w) * step(abs(root.y - Feet[i].y), 120) : 0;
    if (near > flat_) away_ = d / max(l, 1) * near;
    lean += d / max(l, 1) * near * 1.1;
    flat_ = max(flat_, near);
  }
  float4 dent = FieldAt(root.xz), burn = BurnAt(root.xz);
  root.y += dent.g;
  float down = saturate(dent.b) * (chance < 0.80 ? 1 : 0.35);
  [branch] if (HurtHow[0].w > 0) for (int j = 0; j < 8; j++) {
    float2 d = root.xz - Hurt[j].xz;
    float l = length(d), near = HurtHow[j].w * saturate(1.25 - l / max(Hurt[j].w, 1)) * step(abs(root.y - Hurt[j].y), 130);
    lean += d / max(l, 1) * near * HurtHow[j].y * 1.6;
  }
  // what is pressed down lies on its side, away from where it was pressed, and does not get shorter
  float2 slope = float2(FieldAt(root.xz - float2(14, 0)).b - FieldAt(root.xz + float2(14, 0)).b,
                        FieldAt(root.xz - float2(0, 14)).b - FieldAt(root.xz + float2(0, 14)).b),
         aside = float2(frac(root.x * 0.137 + root.z * 0.071), frac(root.z * 0.119 - root.x * 0.053)) - 0.5;
  slope = normalize(slope * 2.5 + aside + 0.001);
  float2 lies = (away_ + slope * down) * high * 0.80;
  // both cards of a tuft turn until they lie on each other, and get narrower: otherwise a cross would lie there
  float lying = smoothstep(0.15, 0.75, down);
  float2 axis_ = float2(co, s), over_ = float2(slope.y, -slope.x);
  over_ *= dot(over_, axis_) < 0 ? -1 : 1;
  w.xz += (normalize(lerp(axis_, over_, lying) + 0.0001) * (1 - 0.62 * lying) - axis_) * k.x * wide;
  // half of them do not survive that at all
  high *= 1 - step(chance, 0.82) * smoothstep(0.42, 0.74, down);
  red = float3(burn.a, frac(k.z * 17.3), cold);
  lies *= 1 - 0.95 * smoothstep(0.45, 0.80, dent.a);
  high *= 1 - 0.55 * flat_;
  high *= (1 - 0.86 * down) * (1 - 0.95 * smoothstep(0.45, 0.80, dent.a));
  // burnt from the tip down. Some stalks stay, black and bent
  float stays = chance > 0.6 ? 0.30 : 0.60;
  lean += (float2(frac(k.z * 9.1), frac(k.z * 3.3)) - 0.5) * 1.1 * burn.r * (1 - 0.6 * down);
  high *= 1 - 0.18 * smoothstep(0.55, 1, burn.r);
  fire = float4(burn.rgb, 1 - stays * saturate(burn.r * 1.25));
  w.xz += lean * high * k.y * k.y + lies * k.y;
  w.y += high * k.y * (1 - 0.18 * dot(lean, lean)) - 2;
  float3 p = FromWorld(w - eye);
  float A = View.y / (View.y - View.x);
  // one that has sunk is not drawn
  // the ground below may have been lifted a little, see VS_Ground
  float over = 8 * Lifted.x * saturate((3000 - away) / 800);
  o = small <= 0 || FromWorld(root.xyz - eye).z < 5 ? float4(0, 0, -2, 1) : Seen(p, over);
  // two rows of four pictures
  float row = kind > 3.5 ? 1 : 0;
  t = float4((kind - row * 4 + lerp(0.012, 0.988, k.x * 0.5 + 0.5)) / 4, (row + 1 - k.y * 0.985) * 0.5, k.y, p.z);
  // the tone of the ground, not its darkness: a picture of grass is dark because it shows the shade between the blades
  float3 ground = max(tone.rgb, 0.02);
  float l = dot(ground, kLight);
  c.rgb = pow(ground / l, 0.55) * lerp(0.95, 1.45, saturate(l * 2)) * InShade(tone.a) * lerp(0.86, 1.14, frac(k.z * 7.7)) *
          lerp(float3(1.09, 0.98, 0.80), float3(0.88, 1.0, 0.94), 0.5 + 0.5 * sin(root.x / 310 + 1.3 * sin(root.z / 270)) * sin(root.z / 350));
  // the colony is a poor country with a yellow light: short, dull grass
  c.rgb = lerp(c.rgb, dot(c.rgb, kLight) * float3(0.98, 1.0, 0.92), 0.48 * GrassSet.z) * (1 - 0.28 * GrassSet.z);
  // plants have a color of their own, and some of them are dying
  if (kind > 3.5) c.rgb *= lerp(float3(0.80, 0.72, 0.74), float3(0.78, 0.60, 0.46), step(0.90, frac(k.z * 5.3))) * lerp(0.78, 1.12, frac(k.z * 3.1));
#ifdef DX11
  c.a = tone.a;
#else
  c.a = pow(saturate(dot(normalize(p), SunWay.xyz)), 3);
#endif
}
float4 PS_Grass(float4 t : TEXCOORD0, float4 c : TEXCOORD1, float4 fire : TEXCOORD2, float3 red : TEXCOORD3, float2 at : VPOS) : COLOR {
  float4 g = tex2D(Picture, t.xy);
  // the line where it burns wanders down each blade
  float torn = frac(t.x * 23.7 + floor(t.x * 40) * 0.37), line_ = fire.w + (torn - 0.5) * 0.22 * saturate(fire.x * 3);
  [branch] if (fire.x > 0.01) clip(line_ - t.z);
  // the foot of a tuft has no straight edge: some blades begin a little higher
  g.a *= saturate((t.z - 0.13 * frac(sin(floor(t.x * 90) * 91.7) * 437.5)) * 14 + 0.25);
  clip(g.a - lerp(0.42, lerp(0.22, 0.62, Even(at)), Frame.y));
  // light from behind shines through the thin upper half
  // ears: not too yellow
  if (g.r > g.g * 1.05) g.rgb = lerp(g.rgb, dot(g.rgb, kLight), 0.35);
  float bare = dot(g.rgb, kLight), black = saturate(fire.x * 1.6 + (fire.x > 0.01 ? saturate(1 - (line_ - t.z) * 5) : 0)),
        hot = fire.y * (fire.x < 0.97 ? saturate(1 - (line_ - t.z) * 9) : 0) * step(0.01, fire.x);
  // blood: drops and short runs on some of the blades, the green shows through. In a pool their feet stand in it
  float blade = frac(sin(floor(t.x * 70) * 12.9 + red.y * 78.2) * 437.5), run = frac(t.z * 2.3 + blade * 9);
  float hit = saturate(red.x * 1.35),
        wet = smoothstep(1 - 0.80 * hit, 1.10 - 0.80 * hit, blade) * smoothstep(0.10, 0.30, run) * smoothstep(1.0, 0.78, run) * saturate(red.x * 4);
  // the closer to the middle, the more of a blade
  wet = max(wet, smoothstep(0.55, 1.0, red.x) * smoothstep(0.95, 0.35, t.z + 0.4 * (blade - 0.5)));
  // it darkens the blade, and the blade stays what it is
  g.rgb = lerp(g.rgb, bare * float3(0.98, 0.085, 0.07), wet * 0.92);
  // frost sits on the tips
  float white = red.z * smoothstep(0.02, 0.42, t.z + 0.30 * (blade - 0.5));
  g.rgb = lerp(lerp(g.rgb, dot(g.rgb, kLight), 0.45 * red.z), float3(0.66, 0.74, 0.80) * (0.62 + 0.9 * dot(g.rgb, kLight)), white * 0.92);
  c.rgb = lerp(c.rgb, dot(c.rgb, kLight), red.z * 0.8);
  g.rgb = lerp(g.rgb, bare * float3(1.38, 1.12, 0.60), saturate(fire.z + fire.x * 2) * 0.75);
  g.rgb = lerp(g.rgb, bare * 0.17 + 0.006, black);
  c.rgb = lerp(c.rgb, dot(c.rgb, kLight), black);
  g.rgb += float3(1.5, 0.52, 0.10) * hot;
#ifdef GBUFFER
  // a meadow as a whole looks up
  SolidNormal = FromWorld(float3(0, 1, 0));
  SolidLight = c.a;
  return float4(g.rgb * c.rgb * lerp(0.50, 1.14, t.z), 1);
#endif
  float3 color = g.rgb * c.rgb * lerp(0.50, 1.14, t.z) * (1 + 0.9 * c.a * t.z * SunColor.rgb * saturate(Clouds.w));
  color *= lerp(1, float3(0.82, 0.88, 1.0), Night());
  // the fog of the game
  color = lerp(color, Above.rgb, saturate((t.w - Sea.y) / max(Sea.z - Sea.y, 1)));
  return float4(color, 1);
}

float4 CloserThan(float3 p, float cm) {
  float A = View.y / (View.y - View.x);
  return Seen(p, cm);
}
// Stones and leaves on the ground, see LitterPoint in Litter.cpp
void VS_Litter(float4 at : POSITION, float4 turned : COLOR1, float4 what : COLOR2, float4 tone : COLOR0, out float4 o : POSITION, out float4 t : TEXCOORD0,
               out float4 c : TEXCOORD1, out float3 w : TEXCOORD2, out float3 n : TEXCOORD3) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  float away = length(at.xyz - eye);
  w = at.xyz;
  // the ground below may have been lifted a little, see VS_Ground: things on it go up as well
  w.y += Lifted.x * 3.5 * (Noises(w.xz / 205).x * 0.60 + Noises(w.xz / 83 + 9.3).x * 0.40) * saturate((3000 - away) / 800);
  float4 dent = FieldAt(at.xz);
  float burnt = BurnAt(at.xz).r;
  w.y += dent.g - 26 * smoothstep(0.55, 0.85, dent.a);
  float3 p = FromWorld(w - eye);
  float A = View.y / (View.y - View.x);
  // (never leave out single corners: the triangle would reach over half of the screen)
  o = CloserThan(p, 6 * Lifted.x * saturate((3000 - away) / 800));
  n = turned.rgb * 2 - 1;
  // for a stone x is the height above the ground
  t = float4(what.b > 0.5 ? what.r * 2 - 1 : turned.a * 2 - 1, what.g * 2 - 1, what.b, away);
  // the sky lights what looks up, and the ground takes light away below
  c = float4(tone.rgb * InShade(tone.a) * (0.62 + 0.42 * n.y) * 1.25, what.a);
#ifdef DX11
  c.rgb = tone.rgb * 1.15;
  t.z = (what.b > 0.5 ? 1 : 0) + tone.a * 0.49;
#endif
  c.rgb = lerp(c.rgb, dot(c.rgb, kLight) * 0.30, saturate(burnt * 1.2));
}
// Leaves on their way down. They fill a box around the camera that moves along without being seen, as the dust does. y: how much forest there is
void VS_Falling(float4 at : POSITION, float4 turned : COLOR1, float4 what : COLOR2, float4 tone : COLOR0, out float4 o : POSITION, out float4 t : TEXCOORD0,
                out float4 c : TEXCOORD1, out float3 w : TEXCOORD2, out float3 n : TEXCOORD3) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w), box = float3(2400, 900, 2400);
  float time = Above.w, own = what.a, gust = 0.6 + 0.4 * sin(time * 0.37 + own * 6);
  // it swings from side to side while it falls, and the wind takes it along
  float swing = time * (1.6 + 1.2 * own) + own * 40;
  float3 drift = float3(time * 38 * gust + 34 * sin(swing), -time * (42 + 34 * own) + 9 * cos(swing * 2), time * 22 * gust + 30 * cos(swing * 0.8));
  w = eye + (frac(at.xyz + (drift - eye) / box) - 0.5) * box + float3(0, 60, 0);
  float a = swing * 1.3, b = sin(swing) * 0.9, s, co, sb, cb;
  sincos(a, s, co);
  sincos(b, sb, cb);
  float3 x = float3(co * cb, sb, s * cb), y = float3(-s, 0.3 * sb, co);
  float size = 3.4 + 2.2 * own;
  float2 k = what.rg * 2 - 1;
  float3 middle = FromWorld(w - eye);
  w += (x * k.x * 0.62 + y * k.y) * size;
  float3 p = FromWorld(w - eye);
  float A = View.y / (View.y - View.x), away = length(p);
  bool gone = turned.r > GrassSet.y || middle.z < 170 || length(middle) > 1150;
  o = gone ? float4(0, 0, -2, 1) : Seen(p, 0);
  n = normalize(cross(y, x));
  t = float4(k, 1, away);
#ifdef DX11
  t.z = 1.45;
  c = float4(lerp(dot(tone.rgb, kLight), tone.rgb, 0.65), own);
#else
  c = float4(lerp(dot(tone.rgb, kLight), tone.rgb, 0.65) * GrassLight[1].rgb * (0.75 + 0.35 * abs(n.y)) * 0.95, own);
#endif
}
float4 PS_Litter(float4 t : TEXCOORD0, float4 c : TEXCOORD1, float3 w : TEXCOORD2, float3 n : TEXCOORD3, float2 at : VPOS) : COLOR {
  // in the distance they dissolve, each at a place of its own. (Do not let them sink: under a bridge or an arch they would come out again)
  clip(saturate((GrassSet.x * (0.55 + 0.35 * c.a) - t.w) / 300 + 1) - lerp(0.5, Even(at) * 0.998, Frame.y) - 0.001);
  float3 color = c.rgb;
#ifdef GBUFFER
  SolidLight = saturate((t.z - (t.z > 0.5 ? 1 : 0)) / 0.49);
  SolidNormal = FromWorld(normalize(n));
#endif
  // from three sides, or it would be drawn out on slopes
  float3 side = pow(abs(n), 3);
  side /= side.x + side.y + side.z;
  float4 g = tex2D(DetailMap, w.xz / 33 + c.a) * side.y + tex2D(DetailMap, w.zy / 33 + c.a) * side.x + tex2D(DetailMap, w.xy / 33 + c.a) * side.z;
  if (t.z > 0.5) {
    // the outline of a leaf with a stalk, and its veins
    float y = t.y * 0.5 + 0.5, wide = sin(saturate(y * 1.12 - 0.12) * 3.1415927) * lerp(0.95, 0.60, y) * (0.88 + 0.12 * sin(y * 40 + c.a * 9));
    clip(max(wide, y < 0.16 ? 0.07 : 0) - abs(t.x));
    color *= 1 - 0.35 * saturate(1 - abs(t.x) * 12) - 0.16 * saturate(1 - abs(frac(y * 5 - abs(t.x) * 1.4) - 0.5) * 9);
    color *= 0.75 + 0.5 * g.a;
  } else {
    float3 bent = normalize(n + float3(g.r - 0.5, 0, g.g - 0.5) * 1.1), sun = normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0));
    // dark where it goes into the ground
#ifdef GBUFFER
    SolidNormal = FromWorld(bent);
    color *= (0.40 + 1.2 * g.a) * lerp(0.50, 1, saturate(t.x * 0.5 + 0.5));
#else
    color *= (0.40 + 1.2 * g.a) * (1 + (dot(bent, sun) - dot(n, sun)) * 0.8 * saturate(Clouds.w)) * lerp(0.50, 1, saturate(t.x * 0.5 + 0.5));
#endif
  }
#ifdef GBUFFER
  return float4(color, 1);
#endif
  color = lerp(color, Above.rgb, saturate((t.w - Sea.y) / max(Sea.z - Sea.y, 1)));
  return float4(color, 1);
}

float Hash1(float x) { return frac(sin(x * 12.9898 + 0.7) * 43758.5453); }
// Clutter, see ClutterPoint in Clutter.cpp. GrassSet: how far it reaches, 1 = butterflies are out, strength of life
#ifdef VERTEX
void VS_Clutter(float4 at : POSITION, float4 turned : COLOR1, float4 what : COLOR2, float4 tone : COLOR0, out float4 o : POSITION, out float4 t : TEXCOORD0,
                out float4 c : TEXCOORD1, out float3 w : TEXCOORD2, out float4 n : TEXCOORD3) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  float kind = floor(what.b * 255 + 0.5), time = Above.w, own = what.a;
  float burnt = 0, gore = 0, rime = 0;
  bool gone = false;
  w = at.xyz;
  n = float4(turned.rgb * 2 - 1, 0);
  if (kind > 8.5 && kind < 12.5 && kind != 11) {
    // it flies or swims around the place where it was put
    float3 k = turned.rgb * 2 - 1;
    float me = turned.a * 40;
    float3 here, next;
    [unroll] for (int i = 0; i < 2; i++) {
      float z = time + i * 0.06;
      float3 way;
      if (kind == 9)
        way = float3(sin(z * 0.43 + me) * 170 + sin(z * 1.9 + me * 2) * 34, sin(z * 0.9 + me) * 34 + sin(z * 6.3 + me) * 7,
                     cos(z * 0.37 + me * 1.3) * 170 + cos(z * 2.3 + me) * 30);
      else if (kind == 10) {
        float s = floor(z * 0.7 + me), f = smoothstep(0, 0.35, frac(z * 0.7 + me));
        way = lerp(float3(Hash1(s), Hash1(s + 0.3) * 0.35, Hash1(s + 0.7)), float3(Hash1(s + 1), Hash1(s + 1.3) * 0.35, Hash1(s + 1.7)), f) * 260 -
              float3(130, 40, 130) + float3(0, sin(z * 5) * 2, i * 0.5);
      } else way = float3(sin(z * 0.21 + me) * 140 + sin(z * 0.63 + me) * 30, sin(z * 0.4 + me) * 6, cos(z * 0.17 + me * 1.7) * 140);
      if (i == 0) here = way;
      else next = way;
    }
    float3 ahead = next - here;
    ahead.y *= 0.4;
    ahead = normalize(ahead + float3(0, 0, 0.001));
    float3 side = normalize(cross(float3(0, 1, 0), ahead)), up = cross(ahead, side);
    float size = kind == 9 ? 3.4 : kind == 10 ? 5.6 : 11 + 9 * own;
    if (kind == 9) {
      float a = 0.25 + sin(time * 17 + me * 3) * 1.05;
      k = float3(k.x * cos(a), abs(k.x) * sin(a), k.z);
    }
    if (kind == 10 && what.r > 0.5) k.y += abs(k.x) * sin(time * 90 + me) * 0.25;
    if (kind == 12) k.x += sin(time * 5 + me - k.z * 2.2) * 0.16 * saturate(0.6 - k.z);
    w = at.xyz + here + (side * k.x + up * k.y + ahead * k.z) * size;
    n.xyz = kind == 12 ? up : normalize(up + 0.001);
    gone = kind == 12 ? GrassSet.z <= 0 : GrassSet.y <= 0;
  } else if (kind < 8.5 && turned.a > 0) {
    // the wind, and whoever walks through it
    float gust = Gust(at.xz);
    float wave = sin(time * 1.9 + at.x / 160 + at.z / 210 + own * 3) * 0.6 + sin(time * 5.1 + own * 30) * 0.22;
    w.xz += kWind * (wave + 0.45) * gust * 13 * turned.a;
    for (int i = 0; i < 8; i++) {
      float2 d = at.xz - Feet[i].xz;
      float l = length(d), near = Feet[i].w > 1 ? saturate(1 - l / (Feet[i].w * 1.15)) * step(abs(at.y - Feet[i].y), 130) : 0;
      w.xz += d / max(l, 1) * near * 34 * turned.a;
      w.y -= near * 18 * turned.a;
    }
    float4 dent = FieldAt(at.xz);
    float4 took = BurnAt(at.xz);
    burnt = took.r;
    gore = took.a * (0.45 + 0.55 * frac(own * 31.7));
    [unroll] for (int m = 0; m < 4; m++) rime =
        max(rime, Cold[m].w * smoothstep(1.0, 0.72, length(at.xz - Cold[m].xy) / Cold[m].z + 0.35 * (frac(own * 23.1) - 0.5)));
    w.y += dent.g - dent.b * 24 * turned.a - 45 * smoothstep(0.55, 0.85, dent.a) - burnt * 22 * turned.a;
    w.xz += (float2(own, frac(own * 7.3)) - 0.5) * 30 * turned.a * burnt;
  }
  float3 p = FromWorld(w - eye);
  float A = View.y / (View.y - View.x), away = length(p);
  // whole things have gone before the end: the pixel shader has dissolved them
  o = gone ? float4(0, 0, -2, 1) : kind == 13 ? CloserThan(p, 9) : Seen(p, 0);
  t = float4(what.rg * 2 - 1, kind, away);
  float3 light = InShade(tone.a);
  float3 plain = tone.rgb;
  if (kind > 0.5 && kind < 4.5) {
    plain = lerp(plain, dot(plain, kLight) * float3(1.16, 1.0, 0.52), 0.55) *
            lerp(float3(1.12, 0.94, 0.75), float3(0.92, 1.02, 0.92), 0.5 + 0.5 * sin(at.x / 430 + 1.3 * sin(at.z / 370)));
    plain = lerp(plain, float3(0.135, 0.098, 0.052) * (0.7 + 0.6 * own), 0.75 * step(0.88, frac(own * 9.7)));
  }
  // ferns: as dark as the grass that they stand in
  if (kind == 1) plain = lerp(plain, dot(plain, kLight), 0.22) * 0.60;
  plain = lerp(plain, dot(plain, kLight) * float3(0.98, 0.085, 0.07), saturate(gore * 0.85));
  plain = lerp(plain, float3(0.62, 0.70, 0.76) * (0.25 + 1.2 * dot(plain, kLight)), rime * 0.80);
  plain = lerp(plain, dot(plain, kLight) * 0.17 + 0.004, saturate(burnt * 1.5));
  c = float4(plain * light, own);
#ifdef DX11
  n.w = kind > 12.5 && kind < 14.5 ? turned.a : tone.a;
#else
  n.w = kind > 12.5 && kind < 14.5 ? turned.a : saturate(dot(light, kLight) * 1.6);
#endif
}
#endif
sampler FurMap : register(s14);
sampler FeatherMap : register(s15);
float4 PS_Clutter(float4 t : TEXCOORD0, float4 c : TEXCOORD1, float3 w : TEXCOORD2, float4 n4 : TEXCOORD3, float2 at : VPOS, float face : VFACE) : COLOR {
  float kind = floor(t.z + 0.5), y = t.y * 0.5 + 0.5, x = t.x;
  if (kind < 12.5) clip(saturate((GrassSet.x * (0.72 + 0.28 * frac(c.a * 7.3)) - t.w) / 420 + 1) - lerp(0.5, Even(at) * 0.998, Frame.y) - 0.001);
  float3 n = normalize(n4.xyz + float3(0, 0.0001, 0)), sun = normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0)),
         v = normalize(w - float3(World[0].w, World[1].w, World[2].w));
  float3 color = c.rgb;
  float direct = saturate(Clouds.w), thin = 0, alpha = 1, lit = 1;
#ifdef GBUFFER
  SolidNormal = FromWorld(dot(n, v) > 0 ? -n : n);
  SolidLight = kind > 12.5 && kind < 14.5 ? 1 : n4.w;
#endif
  if (kind == 13) {
    // a footprint: sole and heel are pressed in, and there is a little wall of earth around them
    float2 k = float2(x, y * 2 - 1);
    float sole = length((k - float2(0, 0.30)) / float2(0.78, 0.58)), heel = length((k - float2(0, -0.62)) / float2(0.62, 0.30)), d = min(sole, heel);
    float in_ = 1 - smoothstep(0.80, 0.98, d), wall = smoothstep(0.85, 1.02, d) * (1 - smoothstep(1.05, 1.30, d));
    return float4(wall > in_ ? c.rgb * 1.5 : c.rgb * 0.22, saturate(in_ * 0.62 + wall * 0.22) * n4.w);
  }
  if (kind == 14) {
    float own_ = c.a * 9, r2 = dot(t.xy, t.xy), soft = n4.y < -0.5 ? saturate((n4.x * 100 - 0.5) / 9) : 1;
    float2 smoke = Noises(t.xy * 2.1 + own_ * 5);
    float cloud = smoke.x * 0.62 + smoke.y * 0.38;
    float body = n4.y < -0.5 ? smoothstep(0, 0.75, 1 - r2) * smoothstep(0.50, 0.86, cloud + 0.30 * (1 - r2)) : saturate(1 - r2) * (0.6 + 0.4 * cloud);
    // the side of the sky is brighter
    return float4(lerp(c.rgb, dot(c.rgb, kLight), 0.2) * 1.9 * (n4.y < -0.5 ? 1.05 + 0.35 * t.y + 0.35 * (cloud - 0.5) : 1), body * soft * n4.w);
  }
  if (kind == 1) {
    // a frond: many small leaves on both sides, shorter to the tip
    float edge = sin(saturate(y * 1.05 + 0.10) * 3.1415927) * (1 - 0.35 * y), row = frac(y * 17 - abs(x) * 1.5);
    clip(max(edge * (0.42 + 0.62 * smoothstep(0.0, 0.55, row) * smoothstep(1.02, 0.72, row)) - abs(x), 0.035 - abs(x)));
    color *= (0.72 + 0.45 * smoothstep(0.05, 0.5, row)) * lerp(0.62, 1.25, y);
    thin = 0.75;
  } else if (kind == 2) {
    float wide = sin(saturate(y * 1.06 - 0.04) * 3.1415927) * lerp(0.98, 0.62, y);
    clip(max(wide, y < 0.12 ? 0.06 : 0) - abs(x));
    color *= 1 - 0.20 * saturate(1 - abs(x) * 14) - 0.12 * saturate(1 - abs(frac(y * 5 - abs(x) * 1.5) - 0.5) * 8);
    color *= lerp(0.78, 1.12, y);
    thin = 0.7;
  } else if (kind == 3) {
    // ivy: three points
    float a = atan2(x, y - 0.30), r = length(float2(x, (y - 0.30) * 1.75));
    clip(0.42 + 0.44 * pow(abs(cos(a * 1.5)), 1.4) + 0.08 * cos(a * 7) - r);
    color *= 1 + 0.55 * saturate(1 - abs(sin(a * 1.5)) * 9) * step(0.06, r) - 0.20 * r;
    thin = 0.3;
  } else if (kind == 4) {
    color *= lerp(0.45, 1.25, y) * (0.86 + 0.28 * abs(x));
    thin = 0.5;
  } else if (kind == 5) {
    float r = length(t.xy), a = atan2(t.x, t.y);
    clip(min(0.97 + 0.03 * sin(a * 11) - r, abs(a) - 0.16 * (1 - r * 0.2)));
    color *= (0.82 + 0.35 * r) * (1 - 0.16 * saturate(1 - abs(sin(a * 6.5)) * 7) * r);
    lit = 1.1;
  } else if (kind == 6) {
    // threads that hang down, with nets between them
    float s = frac(x * 2.5 + 0.5 + 0.12 * sin(y * 9 + c.a * 20)) - 0.5, k = floor(x * 2.5 + 0.5), rung = frac(y * 9 + abs(s) * abs(s) * 5 + k * 0.37) - 0.5;
    float line_ = max(1 - abs(s) * 26, (1 - abs(rung) * 11) * 0.8) * step(frac(sin(k * 7.1 + c.a * 40) * 43.7) * 0.75, y) * (1 - smoothstep(0.75, 1, abs(x)));
    clip(line_ - lerp(0.35, Even(at) * 0.95 + 0.04, Frame.y));
    color *= 0.8;
  } else if (kind == 7) {
    float rim = pow(1 - abs(dot(n, v)), 2);
    color = c.rgb * (0.75 + 1.5 * rim) + float3(0.7, 0.85, 1.0) * c.rgb * 0.30 + pow(saturate(dot(reflect(v, n), float3(0.3, 0.8, 0.5))), 18) * 0.35;
    return float4(lerp(color, Above.rgb, saturate((t.w - Sea.y) / max(Sea.z - Sea.y, 1))), 1);
  } else if (kind == 8) {
    // a cap with its pale flakes, and darker below
    float2 q = float2((x * 0.5 + 0.5) * 7, y * 4);
    float dots = smoothstep(0.30, 0.18, length(frac(q + float2(floor(q.y) * 0.5, 0)) - 0.5)) * step(0.35, y);
    color = lerp(color, dot(color, kLight) * 0.4 + 0.42 * float3(1, 0.93, 0.80) * n4.w, dots * step(0.45, c.a) * 0.8) * (y < 0.22 ? 0.55 : 1);
  } else if (kind == 9) {
    float r = length(float2(t.x * 0.9, t.y * 0.8));
    clip(1.02 + 0.12 * sin(atan2(t.y, t.x) * 6) - r);
    color *= lerp(1, 0.18, smoothstep(0.72, 0.95, r)) * (1 - 0.6 * smoothstep(0.16, 0.08, length(t.xy - float2(0.35, 0.35))));
    thin = 0.5;
    lit = 1.25;
  } else if (kind == 10) {
    if (x > 0) {
      clip((Even(at) < 0.45 ? 1 : 0) - 0.5);
      color = lerp(color, 0.8, 0.6);
    } else color *= 0.8 + 0.5 * step(0.5, frac(y * 7));
  } else if (kind == 11) {
    clip(1 - length(t.xy));
  } else if (kind == 12) {
    color *= lerp(0.7, 1.25, abs(x)) * (0.8 + 0.4 * frac(y * 9));
  } else if (kind == 16) {
    // hair and feathers lie along the body, x around it, y from the nose to the tail. own below 0.5: smooth, such as skin and shells
    float hair = step(0.5, c.a), g = tex2D(DetailMap, float2(t.x * lerp(0.9, 1.7, hair), t.y * lerp(0.9, 0.35, hair)) + c.a * 3).a;
    [branch] if (hair > 0.5 && GrassSet.w > 0.5) {
      // painted by the game's own hand: only how light it is against its surroundings, and a little of its color
      float lod = clamp(log2(max(t.w, 1) / 170), 0, 4), along = t.y * 0.5 + 0.5, wing = c.a > 0.77 && c.a < 0.79 ? 1 : 0,
            bird = c.a > 0.68 && c.a < 0.79 ? 1 : 0;
      float2 at_ = wing > 0.5   ? t.xy * 0.5 + 0.5
                   : bird > 0.5 ? float2(0.38 + 0.11 * t.x, 0.26 + 0.34 * along)
                                : float2(0.38 + 0.50 * along, 0.27 - 0.155 * n.y);
      float3 paint = bird > 0.5 ? tex2Dlod(FeatherMap, float4(at_, 0, lod)).rgb : tex2Dlod(FurMap, float4(at_, 0, lod)).rgb;
      float l = dot(paint, kLight),
            l0 = wing > 0.5 ? 0.30 : max(dot(bird > 0.5 ? tex2Dlod(FeatherMap, float4(at_, 0, 5)).rgb : tex2Dlod(FurMap, float4(at_, 0, 5)).rgb, kLight), 0.05);
      // outside of the painted wing it is black
      clip(l - 0.045 * wing);
      float deep_ = clamp(l / l0, 0.30, 2.0);
      // white wings are not black below
      if (wing > 0.5) deep_ = lerp(deep_, clamp(deep_, 0.72, 1.35), smoothstep(0.09, 0.24, dot(c.rgb, kLight)));
      if (wing < 0.5) deep_ = lerp(1, clamp(deep_, 0.5, 1.5), bird > 0.5 ? 0.35 : 0.42);
      color = lerp(c.rgb * deep_, paint * dot(c.rgb, kLight) / l0, 0.10);
      // black feathers shine blue
      color += bird * n4.w * float3(0.030, 0.036, 0.055) * pow(1 - abs(dot(n, v)), 2);
    }
    else color *= lerp(0.72 + 0.56 * g, 0.50 + 1.0 * g, hair); color += c.rgb * 0.45 * pow(1 - abs(dot(n, v)), 3) * hair;
    float spark_ = pow(saturate(dot(reflect(v, n), sun)), 24) * direct;
    color += (1 - hair) * spark_ * 0.30;
    thin = 0.12 * hair;
  } else if (kind == 17) {
    // a wing: x from the body to the tip, y from behind to the front. Which butterfly it is is in own
    float2 q = float2(t.x * 0.5 + 0.5, t.y * 0.5 + 0.5);
    float which = floor(c.a * 10 + 0.5);
    float2 f = (q - float2(0.48, 0.67)) / float2(0.56, 0.26), h = (q - float2(0.32, 0.28)) / (float2(0.37, 0.29) * (which == 3 ? 0.76 : 1));
    f.y -= f.x * (which == 3 ? 0.62 : 0.85);
    // the outer edge of the front wing is hollow and ends in a point: without that two wings are a heart
    float outer = (which == 3 ? 0.76 : 0.69) + 0.60 * (q.y - 0.5) - (which == 3 ? 0 : 0.07) * sin(saturate((q.y - 0.48) / 0.46) * 3.14159);
    float fore = max(length(f), 1 + (q.x - outer) * 4.5),
          hind = length(h) + (which == 2 || which == 5 ? 0.075 : 0.03) * cos(atan2(h.y, h.x) * 9) * step(0, h.x),
          tail = which == 4 ? max(abs(q.x - 0.36 - 0.25 * (0.1 - q.y)) / 0.05, (0.08 - q.y) / 0.10) : 9;
    float r = min(fore, min(hind, tail));
    clip(1 - r);
    float rim = smoothstep(0.86, 1.02, r), isFore = step(fore, hind), vein = saturate(1 - abs(frac(atan2(q.x, q.y - 0.48) * 3.2) - 0.5) * 16) * 0.35;
    float2 spots = isFore > 0.5 ? f : h;
    float dot1 = length(f - float2(0.22, 0.05)), dot2 = length(f - float2(0.60, 0.15)), dot3 = length(h - float2(0.45, -0.05));
    float3 base = c.rgb;
    if (which == 0) base = lerp(base, 0.07, max(isFore * smoothstep(0.55, 0.75, f.x + 0.4 * f.y), smoothstep(0.17, 0.12, dot1)));
    else if (which == 1) base = lerp(base, float3(0.85, 0.36, 0.05), smoothstep(0.13, 0.08, min(dot1, length(h - float2(0.1, 0.1)))));
    else if (which == 2) {
      float e = min(length((f - float2(0.62, 0.22)) * float2(1, 0.8)), dot3 * 0.9);
      base = lerp(base, float3(0.06, 0.05, 0.06), rim);
      base = e < 0.34 ? (e < 0.12 ? float3(0.05, 0.05, 0.09) : e < 0.22 ? float3(0.25, 0.42, 0.85) : float3(0.88, 0.74, 0.32)) : base;
      base = lerp(base, 0.05, isFore * smoothstep(0.16, 0.11, length((f - float2(0.12, 0.45)) * float2(0.7, 1))));
    } else if (which == 3) base = lerp(lerp(base * (0.75 + 0.5 * q.x), base * 0.40, smoothstep(0.74, 0.92, r)), 0.55, smoothstep(0.93, 0.99, r) * 0.6);
    else if (which == 4) {
      float bands = smoothstep(0.35, 0.65, abs(frac(f.x * 2.1 + 0.2) - 0.5) * 2) * isFore * step(0.10, f.y + 0.45 * (1 - f.x));
      base = lerp(base, 0.045, max(max(bands, vein * 1.5), smoothstep(0.62, 0.70, r)));
      base = lerp(base, float3(0.20, 0.34, 0.80), (1 - isFore) * smoothstep(0.60, 0.66, r) * smoothstep(0.86, 0.80, r));
      base = lerp(base, float3(0.95, 0.80, 0.35), smoothstep(0.84, 0.92, r) * 0.40 * smoothstep(0.25, 0.60, abs(frac(atan2(spots.y, spots.x) * 3) - 0.5) * 2));
      base = lerp(base, float3(0.75, 0.14, 0.06), (1 - isFore) * smoothstep(0.24, 0.18, length(h - float2(0.10, -0.72))));
    } else if (which == 5) {
      float2 g = float2(r * 1.9, atan2(spots.y, spots.x) * 1.1);
      base = lerp(base, 0.06, max(rim, step(0.5, frac(g.x + 0.5 * floor(frac(g.y) * 2))) * 0.92));
    } else if (which == 6) {
      base = lerp(base, float3(0.80, 0.70, 0.42),
                  smoothstep(0.62, 0.74, r) * smoothstep(0.90, 0.78, r) * 0.45 * smoothstep(0.25, 0.60, abs(frac(atan2(spots.y, spots.x) * 2.4) - 0.5) * 2) +
                      smoothstep(0.22, 0.14, dot2));
      base = lerp(base, 0.04, smoothstep(0.10, 0.06, dot2));
    } else {
      float wave = sin(q.x * 26 + sin(q.y * 17) * 1.6) * 0.5 + 0.5;
      base *= 0.62 + 0.55 * wave * (0.6 + 0.4 * sin(q.x * 9));
      base = lerp(base, base * 0.35, smoothstep(0.17, 0.10, abs(dot1 - 0.05)) + rim * 0.5);
    }
    // faded, as everything in this country, and without a hard line around it
    base = lerp(c.rgb, base, 0.68);
    base = lerp(base, dot(base, kLight), 0.20 + 0.30 * saturate((base.b - max(base.r, base.g)) * 4)) * (1 - vein * 1.5) *
           (1 - 0.40 * smoothstep(0.78, 0.98, r)) * (1 - 0.45 * smoothstep(0.80, 1.0, r) * smoothstep(520, 420, t.w) * smoothstep(290, 360, t.w)) *
           (0.80 + 0.35 * Noises(q * 5 + c.a * 9).x) * (which == 0 || which == 3 || which == 5 ? 0.76 : 0.92) * (0.70 + 0.30 * smoothstep(0.0, 0.35, q.x)) *
           0.80;
    // the underside is paler
    color = base * n4.w * (face > 0 ? 1 : 0.85);
    thin = 0.30;
    lit = c.a > 0.71 ? 1.1 : 1.7;
  } else if (kind == 18) {
    float r = length(t.xy);
    clip(1 - r);
    clip((Even(at) < 0.40 + 0.35 * step(0.86, r) ? 1 : 0) - 0.5);
    color = lerp(color, 0.75, 0.45);
    lit = 1.1;
    thin = 0.4;
  }
  if (kind < 0.5) {
    // bark, stone and shells: their grain
    float4 g = tex2D(DetailMap, w.xz / 21 + c.a) * 0.5 + tex2D(DetailMap, float2(w.x + w.z, w.y) / 21 + c.a) * 0.5;
    color *= 0.45 + 1.1 * g.a;
  }
  if (kind == 16) {
    color *= lerp(c.a > 0.77 && c.a < 0.79 ? 0.88 : 0.62, 1, smoothstep(-0.65, 0.25, n.y));
    float l16 = dot(color, kLight);
    color *= min(1, (0.40 + 0.30 * saturate(l16 - 0.40)) / max(l16, 0.001));
  }
#ifdef GBUFFER
  // the sun comes on top of it here
  if (kind == 16) color *= lerp(1, 0.66, smoothstep(0.15, 0.40, dot(color, kLight)));
  // leaves let light through, so they are as bright from below as from above
  if (thin > 0 && kind != 16) SolidNormal = normalize(SolidNormal + FromWorld(float3(0, 1.2, 0)));
  // light goes through feathers
  else if (kind == 16 && c.a > 0.68 && c.a < 0.79) SolidNormal = normalize(SolidNormal + FromWorld(float3(0, c.a > 0.77 ? 1.8 : 0.75, 0)));
  return float4(color * lit, alpha);
#endif
  // the sky from above, the sun from one side or through the leaf
  float facing = dot(n, sun);
  // a spread wing is nearly as light from below
  if (kind == 16 && c.a > 0.77 && c.a < 0.79) n.y = max(n.y, abs(n.y) * 0.6);
  color *= lit * (0.60 + 0.38 * n.y + 0.45 * direct * (thin > 0 ? abs(facing) * 0.75 : saturate(facing)));
  color += c.rgb * float3(1.15, 1.25, 0.45) * thin * direct * pow(saturate(dot(v, sun)), 3) * 1.1;
  color = lerp(color, Above.rgb, saturate((t.w - Sea.y) / max(Sea.z - Sea.y, 1)) * (kind == 15 ? 0.5 : 1));
  return float4(color, alpha);
}

// w: 1 = what is dark stands out: beams on plaster
// how strong the pictures for near surfaces are, y: 1 = they lie in the world, 0 = on the thing, 2 = on the thing and along its grain
float4 Detail : register(c74);
// Many lamps of the game are almost pure red. Flames are golden. Light with some blue in it stays as it is
float3 Golden(float3 c) {
  float red = saturate((c.r - 3 * max(c.b, c.g * 0.45)) / max(c.r, 0.02) * 2.5);
  return float3(c.r * (1 - 0.10 * red), lerp(c.g, max(c.g, c.r * 0.52), red), lerp(c.b, max(c.b, c.r * 0.17), red));
}
// ================================================================ rock, see Rock.cpp
// Cliffs and walls are drawn once more with a shape. It comes from the height map of their own picture
// x: size of a pixel at a distance of 1, y: strength, z: where it ends
float4 RockSet : register(c75);
// noise in space: the same on all sides of a rock, and never drawn out
float InSpace(float3 w) { return Noise3(w.xz, w.y); }
// The place on the screen, and a distance that is some cm smaller than the true one: for what lies on an old surface
float4 Closer(float3 p, float cm) {
  float A = View.y / (View.y - View.x);
  return Seen(p, cm);
}
// how wide steps are at a distance: the mesh gets coarser, and so does the picture
float Softness(float away) { return clamp(away * 0.0085, 6.5, 60); }
// how far a place in a triangle is from what is marked at its corners, in cm
float From(float3 mark, float3 a, float3 p1, float3 p2, float3 p3) {
  float many = dot(mark, 1);
  if (many < 0.5) return 1e4;
  if (many > 2.5) return 0;
  // the corner that is not like the two others, and the edge across from it
  float3 odd = many > 1.5 ? 1 - mark : mark;
  float3 q = odd.x > 0.5 ? p2 - p3 : odd.y > 0.5 ? p3 - p1 : p1 - p2;
  return (1 - dot(mark, a)) * length(cross(p2 - p1, p3 - p1)) / max(length(q), 1);
}

// the light of the sky: much from above, some from the side, little from below
float FromSky(float y) { return y > 0 ? lerp(0.60, 0.92, y) : lerp(0.60, 0.29, -y); }

float Lace(float2 w, float time);
// Waterfalls. The picture of the game for them is flat. Here the water starts clear and smooth, gets faster on its way down and tears into white
// threads. It bulges, and its sides are ragged
// how far the water has come: grows slowly where it is fast, so that the pattern gets longer
float Run(float below) { return 26 * pow(max(below, 0) + 60, 0.55) - 450 * Above.w; }
void VS_Fall(float3 at : POSITION, float3 where_ : TEXCOORD0, float3 side : TEXCOORD1, out float4 o : POSITION, out float4 t : TEXCOORD0,
             out float4 p : TEXCOORD1) {
  float run = Run(where_.x), loose = saturate(where_.x / 160) * saturate(side.x / 70) * saturate(where_.y / 40 + 0.3);
  float swell = Noises(float2(where_.z / 90, run / 260)).x * 30 + Noises(float2(where_.z / 34 + 7, run / 120)).x * 14 - 10;
  at.xz += side.yz * swell * loose;
  p = float4(FromWorld(at - float3(World[0].w, World[1].w, World[2].w)), side.x);
  o = Closer(p.xyz, 12 + p.z * 0.002);
  // x: across, y: how thick the water is here, z: how far below the edge, w: how far above the foot
  t = float4(where_.z, swell * loose, where_.xy);
}
float4 PS_Fall(float4 t : TEXCOORD0, float4 p : TEXCOORD1) : COLOR {
  float away = length(p.xyz), pixel = away * RockSet.x, run = Run(t.z), torn = saturate((t.z - 25) / 260);
  float bend = (Noises(float2(t.x / 120, run / 700)).x - 0.5) * 34;
  float wide = Noises(float2((t.x + bend) / 44, run / 420)).x, mid = Noises(float2((t.x + bend) / 17 + 3.7, run * 1.12 / 300)).x;
  float thin = lerp(Noises(float2((t.x + bend) / 6.5 + 9.1, run * 1.25 / 190)).x, 0.5, saturate(pixel / 7 - 0.3)),
        drops = lerp(Noises(float2(t.x / 3.1, run * 1.4 / 60)).x, 0.5, saturate(pixel / 3 - 0.3));
  float streak = wide * 0.34 + mid * 0.30 + thin * 0.22 + drops * 0.14;
  float foot = exp(-max(t.w, 0) / 75), edge = exp(-p.w / 38);
  float white = smoothstep(0.36, 0.70, streak + t.y * 0.004) * lerp(0.08, 0.66, torn) + foot * (0.45 + 0.5 * mid) + edge * torn * 0.25;
  float3 sun = SunColor.rgb * 0.10 * saturate(Clouds.w), day = lerp(dot(Above.rgb, kLight), Above.rgb, 0.25);
  float light = dot(GrassLight[1].rgb, kLight) + 0.05;
  float3 tint = lerp(1, day / max(dot(day, kLight), 0.02), 0.5);
  float3 clear_ = float3(0.15, 0.205, 0.205) * light * tint, foam = (float3(0.74, 0.77, 0.765) * light + sun) * tint;
  float3 c = lerp(clear_, foam, saturate(white));
  // ragged sides, and gaps between the threads further down
  float a = smoothstep(0.0, 1.0, (p.w + 6 - 46 * (mid * 0.6 + thin * 0.4) * (0.25 + torn)) / 16);
  a *= saturate(0.99 - torn * 0.14 * smoothstep(0.50, 0.30, streak) + white * 0.3);
  clip(a - 0.04);
  c = lerp(saturate(c), Above.rgb, FogKept(away, Sea.y, Sea.z));
  return float4(c, a);
}
// Where it lands. side.x 1: foam that drifts over the pool, 0: spray that rises
void VS_Mist(float3 at : POSITION, float3 where_ : TEXCOORD0, float3 side : TEXCOORD1, out float4 o : POSITION, out float4 t : TEXCOORD0,
             out float4 p : TEXCOORD1, out float4 w : TEXCOORD2) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  if (side.x > 0.5) {
    p.xyz = FromWorld(at - eye);
    t = float4(where_.x, 0, 0, where_.z);
    w = float4(at.xz - side.yz * Above.w * 55, 1, 0);
  } else {
    float age = frac(Above.w * 0.38 + side.y), r = (70 + 75 * age) * where_.z;
    float turn = side.y * 40 + age * 0.7, s, c;
    sincos(turn, s, c);
    float high = (6 + 80 * age) * where_.z + where_.y * r;
    p.xyz = FromWorld(at - eye + float3(0, (6 + 80 * age) * where_.z, 0));
    p.xy += where_.xy * r;
    t = float4(where_.x, where_.y, sin(age * 3.14159) * 0.42, high / (28 * where_.z));
    w = float4(float2(where_.x * c - where_.y * s, where_.x * s + where_.y * c) * 1.7 + side.y * 90, 0, 0);
  }
  p.w = 0;
  o = Closer(p.xyz, 5 + p.z * 0.004);
}
float4 PS_Mist(float4 t : TEXCOORD0, float4 p : TEXCOORD1, float4 w : TEXCOORD2) : COLOR {
  float light = dot(GrassLight[1].rgb, kLight) + 0.05, away = length(p.xyz), a;
  float3 day = lerp(dot(Above.rgb, kLight), Above.rgb, 0.25);
  [branch] if (w.z > 0.5) {
    float lace = Lace(w.xy, Above.w), far_ = t.x;
    a = smoothstep(lerp(0.12, 0.62, far_), lerp(0.42, 0.90, far_), lace) * saturate(1 - far_) * 0.85;
  }
  else {
    float r = dot(t.xy, t.xy), cloud = Noises(w.xy).x * 0.6 + Noises(w.xy * 2.3 + 5).x * 0.4;
    a = saturate(1 - r) * saturate(1 - r) * smoothstep(0.15, 0.75, cloud) * t.z * saturate(t.w);
  }
  float3 c = float3(0.76, 0.79, 0.785) * light * lerp(1, day / max(dot(day, kLight), 0.02), 0.5);
  return float4(saturate(c), a * (1 - FogKept(away, Sea.y, Sea.z)));
}

// how high in cm, 1 = a roof, pixels of the height map
float4 WallSet : register(c76);
#ifdef VERTEX
// The ground close to the camera, see Ground.cpp. set: r = how far it may be lifted, a = light
float GroundBump(float2 w) { return saturate(Noises(w / 205).x * 0.60 + Noises(w / 83 + 9.3).x * 0.40); }
void VS_Ground(float3 at : POSITION, float2 u : TEXCOORD0, float4 set : COLOR0, out float4 o : POSITION, out float4 light : COLOR0, out float2 uv : TEXCOORD0,
               out float3 p : TEXCOORD1, out float3 round_ : TEXCOORD2) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  float away = length(at - eye), much = WallSet.x * set.r * saturate((3000 - away) / 800);
  // Things that lie there press it down. Feet do not: the ground would sink and rise with every step
  for (int i = 8; i < 24; i++) {
    float l = length(at.xz - Feet[i].xz);
    if (Feet[i].w > 1 && abs(at.y - Feet[i].y) < 120) much *= smoothstep(0.45, 1.25, l / max(Feet[i].w, 1));
  }
  float4 dent = FieldAt(at.xz);
  float border = saturate(set.r * 4), up_ = dent.g * border;
  much *= 1 - 0.92 * saturate(dent.r);
  float h = GroundBump(at.xz), hx = GroundBump(at.xz + float2(14, 0)), hz = GroundBump(at.xz + float2(0, 14));
  float2 rise = (float2(FieldAt(at.xz + float2(7, 0)).g - FieldAt(at.xz - float2(7, 0)).g, FieldAt(at.xz + float2(0, 7)).g - FieldAt(at.xz - float2(0, 7)).g)) *
                border / 14;
  p = FromWorld(at + float3(0, h * much + up_, 0) - eye);
  o = Closer(p, 0.3 + p.z * 0.0007);
  // sun and lamps see the bumps
  round_ = FromWorld(normalize(float3((h - hx) * much / 14 - rise.x, 1, (h - hz) * much / 14 - rise.y))) * (much > 0.01 || up_ > 0.05 ? 1 : 0);
  uv = u;
  // hollows get less of the sky
#ifdef DX11
  light = float4(set.aaa, lerp(1, 0.80 + 0.36 * h, saturate(much / 5)));
#else
  light = float4(lerp(GrassLight[0].rgb, GrassLight[1].rgb, set.a) * lerp(1, 0.80 + 0.36 * h, saturate(much / 5)), 1);
#endif
}
// A limb that was cut off, see Wounds_DrawPieces. set: r = flesh, a = light
void VS_Piece(float3 at : POSITION, float2 u : TEXCOORD0, float3 n : NORMAL, float4 set : COLOR0, out float4 o : POSITION, out float4 light : COLOR0,
              out float2 uv : TEXCOORD0, out float3 p : TEXCOORD1, out float3 round_ : TEXCOORD2, out float4 more : TEXCOORD3, out float cap : TEXCOORD4) {
  p = FromWorld(at - float3(World[0].w, World[1].w, World[2].w));
  o = CloserThan(p, 0);
  round_ = FromWorld(n);
  uv = u;
  // set.b: how much darker it is there
#ifdef DX11
  light = float4(set.aaa, 1 - set.b);
#else
  light = float4(lerp(GrassLight[0].rgb, GrassLight[1].rgb, set.a) * (0.75 + 0.25 * n.y) * (1 - set.b), 1);
#endif
  more = float4(at, set.r);
  // how large the opening is, 0 = skin
  cap = set.g * 60;
}
// Walls, roofs and beams: the height map of their picture moves the corners
sampler WallHeights : register(s1);
void VS_Wall(float2 k : POSITION, float3 p1 : TEXCOORD0, float2 u1 : TEXCOORD1, float4 n1 : COLOR0, float3 p2 : TEXCOORD2, float2 u2 : TEXCOORD3,
             float4 n2 : COLOR1, float3 p3 : TEXCOORD4, float2 u3 : TEXCOORD5, float4 n3 : COLOR2, float4 rim : COLOR3, float4 room : COLOR4,
             out float4 o : POSITION, out float4 light : COLOR0, out float2 uv : TEXCOORD0, out float3 p : TEXCOORD1, out float3 n : TEXCOORD2,
             out float inside : TEXCOORD3) {
  float3 a = float3(1 - k.x - k.y, k.x, k.y);
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  float3 old = p1 * a.x + p2 * a.y + p3 * a.z;
  uv = u1 * a.x + u2 * a.y + u3 * a.z;
  float4 all = n1 * a.x + n2 * a.y + n3 * a.z;
  float3 way = normalize(all.xyz * 2 - 1), flat_ = normalize(cross(p2 - p1, p3 - p1) + 1e-6);
  if (dot(flat_, way) < 0) flat_ = -flat_;
  float back = smoothstep(0, 9, From(step(0.75, rim.xyz), a, p1, p2, p3)), away = length(old - eye);
  // how much of the picture lies between two corners
  float2 e1 = u2 - u1, e2 = u3 - u1;
  float dense = sqrt(abs(e1.x * e2.y - e1.y * e2.x) / max(length(cross(p2 - p1, p3 - p1)), 1));
  float lod = log2(max(dense * Softness(away) * 0.55 * WallSet.z, 1));
  float high = tex2Dlod(WallHeights, float4(uv, 0, lod)).r;
  float out_ = 0.5 + high * WallSet.x * back * saturate(2 - away / 1900) * min(RockSet.y, 1.5);
  p = FromWorld(old + way * out_ - eye);
  o = Closer(p, 0.4 + p.z * 0.0006);
  // the picture is laid on as on the flat wall
  p = FromWorld(old - eye);
  n = flat_;
  inside = back;
#ifdef DX11
  light = float4(all.aaa, 1);
#else
  light = float4(lerp(GrassLight[0].rgb, GrassLight[1].rgb, all.a), 1);
#endif
}
// Cliffs and walls of stone stay as the game has painted them, PS_ReliefFast colors them like all other ground. Only the surface is no longer flat: what is
// bright in the picture stands out a little, in soft shapes
void VS_Rock(float2 k : POSITION, float3 p1 : TEXCOORD0, float2 u1 : TEXCOORD1, float4 n1 : COLOR0, float3 p2 : TEXCOORD2, float2 u2 : TEXCOORD3,
             float4 n2 : COLOR1, float3 p3 : TEXCOORD4, float2 u3 : TEXCOORD5, float4 n3 : COLOR2, float4 rim : COLOR3, float4 room : COLOR4,
             out float4 o : POSITION, out float4 light : COLOR0, out float2 uv : TEXCOORD0, out float3 p : TEXCOORD1, out float3 round_ : TEXCOORD2) {
  float3 a = float3(1 - k.x - k.y, k.x, k.y);
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  float3 old = p1 * a.x + p2 * a.y + p3 * a.z;
  uv = u1 * a.x + u2 * a.y + u3 * a.z;
  float4 all = n1 * a.x + n2 * a.y + n3 * a.z;
  float3 way = normalize(all.xyz * 2 - 1);
  // flat again where something else begins, and where the drawing of cliffs ends
  float away = length(old - eye), back = smoothstep(0, 60, From(step(0.75, rim.xyz), a, p1, p2, p3)) * saturate(2 - away / 1900);
  float2 e1 = u2 - u1, e2 = u3 - u1;
  float dense = sqrt(abs(e1.x * e2.y - e1.y * e2.x) / max(length(cross(p2 - p1, p3 - p1)), 1));
  float lod = log2(max(dense * max(Softness(away), 14) * WallSet.z, 1));
  float high = tex2Dlod(WallHeights, float4(uv, 0, lod)).r * 0.55 + tex2Dlod(WallHeights, float4(uv, 0, lod + 1.6)).r * 0.45;
  float out_ = min(saturate(high * 2.2 - 0.7) * WallSet.x * back * RockSet.y, dot(room.xyz, a) * 240);
  p = FromWorld(old + way * out_ - eye);
  o = Closer(p, 0.5 + p.z * 0.0006);
  // color and light as on the flat rock
  p = FromWorld(old - eye);
  round_ = 0;
#ifdef DX11
  light = float4(all.aaa, 1);
#else
  light = float4(lerp(GrassLight[0].rgb, GrassLight[1].rgb, all.a), 1);
#endif
}
#endif

// Roofs and planks: each piece has a round face, its own tone and a shadow on its neighbours, and the mortar lies in the dark
float4 PS_Wall(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float3 n : TEXCOORD2, float inside : TEXCOORD3) : COLOR {
  n = normalize(n);
  float2 ux = ddx(uv), uy = ddy(uv);
  float3 wx = ToWorld(ddx(p)), wy = ToWorld(ddy(p));
  float away = length(p), pixel = away * RockSet.x;
  // how the picture runs over the wall: pictures for each cm, as two directions in the world
  float3 a = cross(wy, n), b = cross(n, wx);
  float det = dot(wx, a);
  det = abs(det) < 1e-9 ? 1e-9 : det;
  float3 gu = (a * ux.x + b * uy.x) / det, gv = (a * ux.y + b * uy.y) / det;
  // the heights of whole stones, without the grain of their surface
  float texels = max(length(ux), length(uy)) * WallSet.z, lod = max(log2(max(texels, 0.001)), 1.6), step_ = exp2(lod) / WallSet.z;
  float h = tex2Dlod(Soft, float4(uv, 0, lod)).r;
  float dx = tex2Dlod(Soft, float4(uv + float2(step_, 0), 0, lod)).r - tex2Dlod(Soft, float4(uv - float2(step_, 0), 0, lod)).r;
  float dy = tex2Dlod(Soft, float4(uv + float2(0, step_), 0, lod)).r - tex2Dlod(Soft, float4(uv - float2(0, step_), 0, lod)).r;
  float around = tex2Dlod(Soft, float4(uv, 0, lod + 2.6)).r, wide = tex2Dlod(Soft, float4(uv, 0, 12)).r;
  float there = saturate(1.7 - pixel / 4);
  float carve = min(Stuff.y, 1.6);
  float3 slope = (gu * dx + gv * dy) / (2 * step_) * WallSet.x * (1.15 + 0.85 * carve) * there;
  slope *= min(1, (1.9 + 0.8 * carve) / max(length(slope), 0.001));
  // and the grain, only for the light
  float4 fine = tex2Dgrad(Soft, uv, ux, uy);
  slope += (gu * (fine.g - 0.5) + gv * (fine.b - 0.5)) * (190 + 170 * carve) * saturate(1.5 - away / 1500);
  float3 bent = normalize(n - slope), sun = normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0));
  float shines = saturate(Clouds.w) * (1 - 0.8 * Clouds.y), out_ = dot(sun, n);
  // a stone throws its shadow
  float shade = 1;
  [branch] if (shines > 0.05 && out_ > 0 && there > 0) {
    float3 along = (sun - n * out_) / max(out_, 0.25);
    float2 slide = float2(dot(gu, along), dot(gv, along));
    [unroll] for (int i = 1; i <= 4; i++) {
      float far_ = i * i * 0.85;
      shade = min(shade, 1 - saturate((tex2Dlod(Soft, float4(uv + slide * far_, 0, lod)).r - h - far_ / WallSet.x) * 5));
    }
    shade = lerp(1, shade, there);
  }
  // deep places get little of the sky
  float low = saturate((around - h) * 3.2 + (wide - h) * 1.1),
        hollow = lerp(1, lerp(1.10 + 0.10 * carve, 0.36 - 0.16 * min(carve, 1.3), saturate(low * (1 + 0.6 * carve))), there);
  // the joints between stones and boards are narrow and black, and the edges beside them catch the light
  float beside = tex2Dlod(Soft, float4(uv, 0, lod + 1.5)).r;
  hollow *= lerp(1, (1 - 0.60 * smoothstep(0.03, 0.22, beside - h) * min(carve, 1.3)) * (1 + 0.32 * smoothstep(0.03, 0.22, h - beside) * carve),
                 saturate(2 - away / 1800));
  float3 c = tex2Dgrad(Picture, uv, ux, uy).rgb, soft = tex2Dlod(Picture, float4(uv, 0, max(lod + 2.2, 4))).rgb,
         mean = tex2Dlod(Picture, float4(uv, 0, 12)).rgb;
  // the shadows that are painted into the picture make room for the real ones
  c = lerp(c, c * (dot(mean, kLight) + 0.04) / (dot(soft, kLight) + 0.04), 0.35);
  float grey = dot(c, kLight);
  c = lerp(c, c * (dot(mean, kLight) * 0.6 + 0.4 * grey + 0.02) / (grey + 0.02), 0.30 * there);
  // no stone has the color of the next one. The ground makes walls dirty, and the rain washes them
  float tone = tex2Dlod(Picture, float4(uv * 0.5 + 0.21, 0, max(lod + 1.2, 3))).g / max(mean.g, 0.02);
  float3 w = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w);
  c *= lerp(1, clamp(tone, 0.72, 1.32), 0.55) * lerp(0.86, 1.12, InSpace(w / 170));
  c *= lerp(1, float3(0.90, 0.95, 0.80), 0.35 * smoothstep(0.55, 0.75, InSpace(float3(w.x, w.y * 0.35, w.z) / 95 + 4)));
  [branch] if (away < 900 && Detail.x > 0) {
    float2 q = uv * 5;
    float4 g = tex2Dgrad(DetailMap, q, ux * 5, uy * 5);
    c *= 1 + (g.a - 0.5) * (0.9 + 0.7 * carve) * saturate(1.4 - away / 650) * Detail.x;
  }
#ifdef GBUFFER
  SolidNormal = FromWorld(bent);
  SolidLight = light.g;
  return float4(saturate(c * hollow * lerp(1, shade, 0.4)), 1);
#endif
  // the upper edge of a stone against its lower one: in the shade this is all the light that shows its shape
  float sky = FromSky(bent.y) / FromSky(clamp(n.y, -0.3, 0.8)) * hollow * (1 + (0.55 + 0.35 * carve) * clamp(bent.y - n.y, -0.8, 0.8));
  float3 much = sky + shines * 1.25 * (saturate(dot(bent, sun)) * shade - saturate(out_) * 0.62) * float3(1.06, 1.0, 0.90);
  c *= (Golden(light.rgb) + 0.02) * max(much, 0.20 - 0.09 * min(carve, 1.3)) * lerp(1.90, 1.20, saturate(dot(light.rgb, kLight) * 2.2));
  c = lerp(saturate(c), Above.rgb, FogKept(away, Sea.y, Sea.z));
  return float4(c, 1);
}

// strength of the smallest shadows, of the light that water throws on what is above it
float4 Contact : register(c91);
// Where things touch the ground a shadow map is too coarse. A short look over the picture towards the sun finds what stands there
float Touching(float3 p, float3 n, float2 pixel) {
  float3 from = p + n * (0.8 + p.z * 0.002);
  float turn = Even(pixel), dark = 0, reach = 42, thick = 14 + p.z * 0.01;
  for (int j = 0; j < 11; j++) {
    float s = (j + turn) / 11;
    float3 q = from + SunWay.xyz * reach * s * s;
    float behind = q.z - Far(Raw(OnScreen(q)));
    dark = step(0.6 + q.z * 0.0025, behind) * step(behind, thick) * (1 - s * s);
    // what comes later is less dark
    [branch] if (dark > 0) break;
  }
  // and once more over a few cm: belts, straps, hilts and blades of grass
  float tiny = 0;
  [branch] if (Contact.x > 0 && p.z < 1100) {
    float3 close = p + n * (0.25 + p.z * 0.0011);
    for (int k = 0; k < 9; k++) {
      float s = (k + turn) / 9;
      float3 q = close + SunWay.xyz * 11 * s;
      float behind = q.z - Far(Raw(OnScreen(q)));
      tiny = step(0.18 + q.z * 0.0009, behind) * step(behind, 7 + p.z * 0.004) * (1 - s * 0.7);
      [branch] if (tiny > 0) break;
    }
    tiny *= saturate(2.2 - p.z / 500) * Contact.x;
  }
  return (1 - dark * saturate(2 - p.z / 1200)) * (1 - saturate(tiny));
}
// one of twenty places around it
float LitAt(float2 t, float z, float i, float turn, float soft) {
  float s, c;
  sincos(turn + i * 2.3999632, s, c);
  float2 q = t + float2(c, s) * sqrt((i + 0.5) / 20) * soft;
  return step(z - 0.00016, tex2Dlod(NearMap, float4(q, 0, 0)).r) *
         step(z + PeopleShift.z - 0.00022, tex2Dlod(PeopleMap, float4(q + PeopleShift.xy * float2(0.5, -0.5), 0, 0)).r);
}
// 1 = in the sun
float Lit(float3 w, float3 n, float2 pixel) {
  float turn = Even(pixel) * 6.2831853;
  float lean = 1 - saturate(dot(n, normalize(ToWorld(SunWay.xyz))));
  float4 a = float4(w + n * (2.0 + 2.5 * lean), 1);
  float3 m = float3(dot(ShadowNear[0], a), dot(ShadowNear[1], a), dot(ShadowNear[2], a));
  float rim = max(abs(m.x), abs(m.y)), use = 1 - smoothstep(0.82, 0.97, rim), near = 0, wide = 0;
  [branch] if (use > 0) {
    float2 t = float2(m.x * 0.5 + 0.5, 0.5 - m.y * 0.5) + HALF / 2048;
    // how far away is what throws the shadow? The farther, the softer
    float gap = 0, count = 0.001;
    for (int k = 0; k < 6; k++) {
      float s, c;
      sincos(turn + k * 2.3999632, s, c);
      float d = m.z - tex2Dlod(NearMap, float4(t + float2(c, s) * sqrt((k + 0.5) / 6) * 0.003, 0, 0)).r;
      gap += max(d, 0);
      count += step(0.0002, d);
    }
    float soft = clamp(gap / count * 0.10, 0.00055, 0.0024);
    // six places all over the circle. Where all of them agree, as they do nearly everywhere, the other fourteen would say the same
    for (int i = 0; i < 6; i++) near += LitAt(t, m.z, i * 7 - (i > 2 ? 20 : 0), turn, soft);
    [branch] if ((near > 0.5 && near < 5.5) || (count > 0.5 && count < 5.5)) {
      for (int o = 6; o < 20; o++) near += LitAt(t, m.z, fmod(o * 7, 20), turn, soft);
      near /= 20;
    }
    else near /= 6; }
  [branch] if (use < 1) {
    float4 b = float4(w + n * 9, 1);
    float3 f = float3(dot(ShadowFar[0], b), dot(ShadowFar[1], b), dot(ShadowFar[2], b));
    float2 t = float2(f.x * 0.5 + 0.5, 0.5 - f.y * 0.5) + HALF / 2048;
    for (int i = 0; i < 9; i++) {
      float s, c;
      sincos(turn + i * 2.3999632, s, c);
      wide += step(f.z - 0.0007, tex2Dlod(FarMap, float4(t + float2(c, s) * sqrt((i + 0.5) / 9) * 0.0009, 0, 0)).r);
    }
    wide = lerp(wide / 9, 1, smoothstep(0.85, 0.98, max(abs(f.x), abs(f.y))));
  }
  return lerp(wide, near, use);
}

// a net of thin lines, like foam, with small bubbles
float Lace(float2 w, float time) {
  float grain = (Noises(w / 3.4 + time * 0.2).x - 0.5) * 0.26 + (Noises(w / 1.5 + 4.4).x - 0.5) * 0.18;
  w += (float2(Noises(w / 47 + time * 0.10).x, Noises(w / 43 + 9.1 - time * 0.08).x) - 0.5) * 34;
  float a = 1 - abs(Noises(w / 23).x * 2 - 1), b = 1 - abs(Noises(w / 9.7 + 3.3).x * 2 - 1), c = Noises(w / 71 + 5.5).x;
  return saturate(a * a * 0.58 + b * b * 0.42 + (c - 0.5) * 0.5 + grain);
}

// ================================================================ marks: see Marks.cpp
// x: are there any, y: seconds
float4 MarkSet : register(c97);
float4 MarkFeet[8] : register(c110);
sampler MarkMap : register(s10);
void VS_Mark(float3 at : POSITION, float4 center : TEXCOORD0, float4 along : TEXCOORD1, float4 up : TEXCOORD2, float4 more : TEXCOORD3, out float4 o : POSITION,
             out float3 p : TEXCOORD0, out float4 c : TEXCOORD1, out float4 a : TEXCOORD2, out float4 n : TEXCOORD3, out float4 m : TEXCOORD4) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  p = FromWorld(at - eye);
  o = float4(p.x / View.z, p.y / View.w, p.z * 0.5, p.z);
  c = center;
  a = along;
  n = up;
  m = more;
}
// spots of random size in a grid: x: how deep inside of one, y: a number of its own
float2 Drops(float2 q, float seed, float few) {
  float2 best = float2(-1, 0);
  float2 id = floor(q);
  [unroll] for (int i = 0; i < 4; i++) {
    float2 g = id + float2(i == 1 || i == 3 ? 1 : 0, i > 1 ? 1 : 0) + (frac(q) < 0.5 ? -1 : 0);
    float2 r = Noises(g * 1.37 + seed * 91.7), r2 = Noises(g.yx * 1.91 + seed * 37.3 + 5.1);
    float big = 0.10 + 0.34 * r2.x * r2.x;
    float d = 1 - length(q - g - 0.5 - (r - 0.5) * 0.9) / big;
    if (r2.y > few && d > best.x) best = float2(d, r.x);
  }
  return best;
}
// red: blood, green: soot, blue: frost, alpha: how fresh the blood is, or how hot the soot
float4 PS_Mark(float3 p : TEXCOORD0, float4 c : TEXCOORD1, float4 a : TEXCOORD2, float4 n : TEXCOORD3, float4 m : TEXCOORD4) : COLOR {
  float2 t = OnScreen(p);
  float d = Raw(t);
  clip(Sky(d) ? -1 : 1);
  float3 w = ToWorld(Place(t, Far(d))) + float3(World[0].w, World[1].w, World[2].w), r = w - c.xyz, side = cross(a.xyz, n.xyz);
  float2 cm = float2(dot(r, side), dot(r, a.xyz)), q = cm / float2(n.w, a.w);
  float high = dot(r, n.xyz), kind = floor(c.w + 0.5), age = m.x, seed = m.y, strong = m.z, lies = kind == 8 ? m.w : min(m.w, 26);
  clip(min(1 - max(abs(q.x), abs(q.y)), min(m.w - high, lies + high)));
  // blades of grass get less of it the higher they are, and not all of them
  float2 rough = Noises(cm / 2.3 + seed * 50);
  float up_ = m.w > 15 ? saturate(1.15 - high / m.w - 0.55 * rough.x * saturate(high / 12)) : saturate((m.w - high) / 3);
  // people stand on it. It is not on them
  // legs are steep: at most the paw is wet
  float steep = abs(normalize(cross(ddx(w), ddy(w)) + float3(0, 1e-5, 0)).y);
  // in a meadow the grass has it, the earth below only a little
  up_ *= m.w > 15 && kind < 4.5 && n.y > 0.5 ? 0.42 : 1;
  [branch] if (kind != 8 && n.y > 0.5) for (int i = 0; i < 8; i++) {
    float2 f = w.xz - MarkFeet[i].xz;
    if (MarkFeet[i].w > 1 && dot(f, f) < MarkFeet[i].w * MarkFeet[i].w && w.y < MarkFeet[i].y + 260)
      up_ *= smoothstep(1, -3, w.y - MarkFeet[i].y - (steep < 0.75 ? 6 : 9 + 0.32 * length(f)) + (rough.y - 0.5) * 7);
  }
  float l = length(q);
  float2 way = q / max(l, 0.001);
  float much = 0;
  [branch] if (kind == 0) {
    // three kinds of spots: torn blots with drops ahead of them, long streaks, and nothing but fine spray
    float sort = frac(seed * 7.31);
    float2 s = q * float2(sort > 0.6 && sort < 0.9 ? 2.3 : 1.12, 1) + float2(0, 0.16);
    float2 bend = Noises(cm / 7.5 + seed * 131) - 0.5, bend2 = Noises(cm / 2.6 + seed * 57) - 0.5;
    float body = sort > 0.9 ? 0 : min(0.58 - length(s + bend * 0.85 + bend2 * 0.26) + bend2.x * 0.14, (0.93 - max(abs(q.x), abs(q.y)) + bend2.y * 0.12) * 0.8);
    float cover = smoothstep(0, clamp(1.0 / n.w, 0.05, 0.22), body);
    // it dries from its rim, and there it is thickest
    much = cover * lerp(1, 0.60, smoothstep(0.05, 0.26, body));
    float2 q2 = float2(cm.x, cm.y * 0.62);
    float2 spot = Drops(q2 / 4.4 + seed * 17, seed, 0.50 + 0.46 * l);
    much = max(much, smoothstep(0, 0.30, spot.x + bend2.y * 0.3) * 0.82 * step(l, 0.97));
    float2 dust = Drops(q2 / 1.6 + seed * 31, seed + 0.3, (sort > 0.9 ? 0.40 : 0.60) + 0.42 * l);
    much = max(much, smoothstep(0, 0.4, dust.x) * 0.70 * step(l, 0.97));
  }
  else if (kind == 1) {
    // a pool grows in fingers, large ones and small ones
    // below an open neck (strong above 1) it comes at once
    float grown = strong > 1 ? 1 - exp(-max(age - 0.05, 0) / 0.55) : 1 - exp(-(age + 0.7) / 5);
    strong = min(strong, 1);
    // bent by a smaller noise: on its own the large one has straight edges
    float2 bent_ = cm + (Noises(cm / 6.5 + seed * 37) - 0.5) * 9 + (Noises(cm / 2.4 + seed * 91) - 0.5) * 3;
    float big = Noises(bent_ / 25 + seed * 20).x - 0.5, mid = Noises(bent_ / 9 + seed * 71).y - 0.5, fine = Noises(cm / 3 + seed * 13).x - 0.5;
    float body = grown * 0.80 - l + (big * 0.75 + mid * 0.34) * (0.35 + 0.65 * grown) + fine * 0.09;
    much = smoothstep(0, 0.035, body) * lerp(1, 0.80, smoothstep(0.02, 0.13, body) * (1 - smoothstep(0.22, 0.5, body)));
    much = max(much, smoothstep(0, 0.3, Drops(cm / 4.1 + seed * 17, seed, 0.72 + 0.2 * l).x) * 0.8 * step(l, 0.97) * grown);
  }
  else if (kind == 2) {
    // y = 1 is down. A blot above, and threads that run out of it, each at its own speed
    float2 s = float2(cm.x / n.w, (cm.y + a.w * 0.62) / n.w);
    float ls = length(s), torn = Noises(s / max(ls, 0.001) * 2.1 + seed * 131).x;
    much = smoothstep(0.42 + 0.5 * torn, 0.30 + 0.4 * torn, ls);
    much = max(much, smoothstep(0, 0.35, Drops(cm / 3.6 + seed * 17, seed, 0.62 + 0.3 * l).x) * 0.8 * step(l, 0.98));
    [unroll] for (int k = 0; k < 5; k++) {
      float2 h = Noises(float2(k * 3.7 + 0.5, seed * 211)), h2 = Noises(float2(k * 5.1 + 9.5, seed * 157));
      float mid = (h.x - 0.5) * 1.1 * n.w + (Noises(float2(cm.y / 11, k + seed * 40)).x - 0.5) * 2.2,
            long_ = a.w * 1.55 * (0.25 + 0.75 * h.y) * (1 - exp(-age / (1.2 + 5 * h2.x)));
      float y = (cm.y + a.w * 0.62), wide = 0.35 + 0.65 * h2.y, bead = saturate(1 - abs(y - long_ + 1.2) / 2.2);
      float line_ = smoothstep(wide + bead * 0.8 + 0.35, wide * 0.5 + bead * 0.5, abs(cm.x - mid)) * step(0, y) * smoothstep(long_, long_ - 1, y);
      much = max(much, line_ * (0.62 + 0.38 * bead));
    }
  }
  else if (kind == 3) {
    // soot: burnt through in the middle, thrown outwards in streaks at the rim, with embers that go out one after the other
    float streak = Noises(way * 6.5 + seed * 131).x, cloud = Noises(cm / 14 + seed * 80).x * 0.6 + Noises(cm / 4.5 + seed * 50).y * 0.4;
    float burnt = saturate(1.30 - l * (1.15 + 0.35 * streak) - 0.75 * cloud);
    // thin and broken at the rim: soot is dust that settles, not paint
    burnt = burnt * burnt * (3 - 2 * burnt) * (0.62 + 0.38 * smoothstep(0.30, 0.65, cloud + 0.5 * (1 - l)));
    float2 coal = Noises(cm / 2.6 + seed * 60), coal2 = Noises(cm / 7 + seed * 10);
    float hot = saturate((coal.x * 0.6 + coal2.x * 0.6 - 0.80 - age * 0.05) * 6) * saturate(1.2 - l * 1.3) *
                (0.65 + 0.35 * sin(age * (5 + 7 * coal.y) + coal2.y * 40)) * exp(-age * 0.12);
    return float4(0, burnt * strong * up_, 0, hot * strong * up_);
  }
  else if (kind == 4) {
    // frost: needles that grow away from the middle, and melt back from the rim
    float spread = saturate(age * 2.5), melt = saturate((age - 9) / 26);
    float needle = 1 - abs(Noises(way * 8.5 + seed * 131 + l * 0.6).x - 0.5) * 2, fine = 1 - abs(Noises(cm / 3.4 + seed * 90).x - 0.5) * 2;
    float edge = spread * (0.62 + 0.38 * pow(needle, 3)) * (1 - 0.75 * melt);
    float ice = smoothstep(edge, edge * 0.25, l) * (0.40 + 0.60 * smoothstep(0.30, 0.72, rough.x * 0.6 + pow(fine, 3) * 0.7)) * (1 - melt * 0.6);
    return float4(0, 0, saturate(ice) * strong * up_, 0);
  }
  else if (kind == 5) {
    // the figure that lightning leaves: a few arms that break and split, and end where the ground is low
    float2 s = q + (Noises(q * 2.4 + seed * 70) - 0.5) * 0.44 + (Noises(q * 7.5 + seed * 30) - 0.5) * 0.17 + (Noises(cm / 3.5 + seed * 11) - 0.5) * 0.06;
    float ls = length(s), turn = atan2(s.x, s.y) / 6.2831853 + 0.5, line_ = 0;
    [unroll] for (int k = 0; k < 2; k++) {
      float arms = k == 0 ? 5 : 11, from = k == 0 ? 0 : 0.20, f = turn * arms + k * 0.37;
      float2 own = Noises(float2(floor(f) % arms * 2.3 + 0.5, k * 7 + seed * 99));
      float away = abs(frac(f) - 0.25 - 0.5 * own.y) / arms * 6.28 * ls * n.w, end_ = 0.24 + 0.36 * own.x,
            thick = saturate(1 - ls / end_) * (k == 0 ? 1.6 : 0.9) + 0.18;
      line_ = max(line_, smoothstep(thick, thick * 0.2, away) * step(from, ls) * step(ls, end_) * (k == 0 ? 1 : step(0.5, own.x)) *
                             step(0.30, Noises(cm / 4 + k * 9 + seed * 5).x + 0.12));
    }
    float middle = smoothstep(0.20, 0.02, ls + (rough.x - 0.5) * 0.12);
    // blue at first (below one half), then the middle is red for a moment
    return float4(0, max(line_ * 0.75, middle * 0.9) * strong * up_, 0, max((line_ + middle) * exp(-age * 9), middle * 0.12 * exp(-age * 1.6)) * strong * up_);
  }
  else if (kind == 6) {
    // a scratch is paler than the stone around it, with a dark line in it
    float thin = (1 - q.y * q.y) * (0.6 + 0.8 * rough.x);
    return float4(0, smoothstep(0.35, 0.05, abs(q.x)) * thin * 0.55 * strong, smoothstep(1, 0.5, abs(q.x)) * thin * 0.40 * strong,
                  smoothstep(0.7, 0.1, abs(q.x)) * exp(-age * 5) * strong);
  }
  else if (kind == 7) {
    float sole = length((q - float2(0, 0.30)) / float2(0.78, 0.58)), heel = length((q - float2(0, -0.62)) / float2(0.62, 0.30));
    much = smoothstep(1, 0.82, min(sole, heel)) * smoothstep(0.25, 0.60, rough.x * 0.6 + rough.y * 0.4 + strong * 0.45) * 0.9;
  }
  else if (kind == 8) {
    // blood on a blade: round about its axis, most of it near the tip, in streaks along it
    float2 b = float2(cm.x, high);
    clip(m.w - length(b));
    float rim = m.w < 5 ? saturate((m.w - length(b)) / 1.2) : 1;
    float streak = Noises(float2((cm.x + high) / 1.4 + 9, cm.y / 13 + seed * 9)).x, blot = Noises(cm / 5 + 40).y;
    float2 run_ = Noises(float2(cm.y / 24 + seed * 9, seed * 31));
    much =
        smoothstep(0.30, 0.52, run_.x * 0.45 + Noises(float2((cm.x + 0.6 * high) / 2.2, cm.y / 38 + seed * 5)).y * 0.35 + 0.22 * q.y + strong * 0.38 - 0.10) *
        saturate((q.y + 0.75) * 2) * (0.72 + 0.28 * streak);
    up_ = rim;
  }
  else return 0; much *= strong * up_;
  return float4(much, 0, 0, much * exp(-age / 28));
}

// how high the sea runs up its shore just now, in cm
float Front(float2 w) {
  float tide = 0.5 + 0.5 * sin(Above.w * 0.70 + Noises(w / 460).x * 9),
        torn = Noises(w / 58 + Above.w * 0.03).x * 0.6 + Noises(w / 17).x * 0.3 + Noises(w / 6).x * 0.1;
  return (1.5 + 13 * tide) * (0.25 + 1.3 * torn);
}

// before water, smoke and glass are drawn: they are not in the depth map, and what is behind them must not shine through
float4 PS_Early(float2 t : TEXCOORD0) : COLOR {
  float3 c = tex2D(Picture, t).rgb;
  float d0 = Raw(t);
  bool sky = Sky(d0);
  // without the clouds of the game the sky is even already
  float3 game = c;
  float laid = 0;
  // what a fight has left behind is a part of the surface: all light comes later
  float4 marks = 0;
  [branch] if (MarkSet.x > 0 && !sky) {
    marks = tex2Dlod(MarkMap, float4(t, 0, 0));
    [branch] if (marks.r + marks.g + marks.b > 0.004) {
      float l = dot(c, kLight);
      // soot: what is left is grey and hardly shows what was there
      c = lerp(c, l * lerp(float3(0.65, 0.62, 0.58), float3(0.29, 0.27, 0.255), smoothstep(0.25, 0.9, marks.g)), saturate(marks.g * 2.2));
      // frost lies on top
      float white = 0.20 * MarkSet.z + 0.07 + l * 1.25;
      c = lerp(c, float3(1.02, 0.99, 0.95) * white, min(marks.b * (0.75 + 1.6 * saturate(l * 2.6)), 0.72));
      // fresh blood is red where it is thin and nearly black where it is thick. Dry blood is brown
      float fresh = saturate(marks.a / max(marks.r, 0.05));
      float3 thin = lerp(float3(0.42, 0.19, 0.125), float3(0.40, 0.085, 0.052), fresh),
             thick = lerp(float3(0.20, 0.080, 0.052), float3(0.25, 0.020, 0.017), fresh);
      c = lerp(c, lerp(thin, thick, smoothstep(0.58, 0.96, marks.r)) * (l * 0.80 + 0.008 + 0.13 * MarkSet.z * (0.4 + 0.6 * fresh)),
               smoothstep(0.02, 0.50, marks.r) * 0.94);
      laid = dot(c, kLight);
    }
  }
  // Shore.w: the sky of the valley, where our clouds come only with rain
  [branch] if (sky && (Clouds.x <= 0 || Shore.w > 0)) {
    float3 even = SoftSky(t, c), star = max(c - even, 0);
    float soft = saturate(0.85 * More.z);
    c = lerp(c, even, soft);
    // the barrier of Gothic I: smoothing must not take its light away
    c += max(star - 0.012, 0) * soft * Shore.z * (1 - Night());
    // smoothing takes the stars away. At night they come back, brighter than before
    c += star * 2.2 * saturate(More.z) * (Night());
  }
  float3 valley = c;
  [branch] if (sky && Clouds.x > 0) {
    c = game;
    float night = Night();
    [branch] if (night > 0) {
      float3 way = normalize(ToWorld(Place(t, 1)));
      float high = saturate(way.y);
      // darker above
      c *= lerp(1, lerp(1.15, 0.55, sqrt(high)), night * Clouds.x);
      c += Stars(way) * night * Clouds.x * smoothstep(0.02, 0.25, high) * (1 - Clouds.y);
    }
    [branch] if (night < 1) {
      // the sun, the moon and the barrier are brighter than the sky of the game, and stay
      float3 way = normalize(ToWorld(Place(t, 1))), more = max(c - Above.rgb * 1.12 - 0.02, 0);
      c = lerp(SkyIn(way, normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0))) + more, c, night);
    }
    // a cloud is no thing: it is as bright as the light that comes through it
    float2 e = Pixel.xy * 0.75;
    float4 cloud = (tex2Dlod(Soft, float4(t + e, 0, 0)) + tex2Dlod(Soft, float4(t - e, 0, 0)) + tex2Dlod(Soft, float4(t + float2(e.x, -e.y), 0, 0)) +
                    tex2Dlod(Soft, float4(t + float2(-e.x, e.y), 0, 0))) /
                   4;
    // Gothic I: the lightning of the barrier is brighter than its sky, and in front of the clouds
    float3 bolt = Shore.z > 0 ? max(c - Above.rgb * 1.20 - 0.03, 0) * Shore.z : 0;
    // the sky of the valley is even behind the barrier, so all that is brighter is the barrier
    if (Shore.w > 0) bolt = max(game - Above.rgb * 1.02 - 0.01, 0) * 1.15;
    c = c * (1 - cloud.a) + cloud.rgb;
    c = 1 - (1 - saturate(c)) * (1 - saturate(bolt * (0.5 + 0.9 * cloud.a)));
    if (Shore.w > 0) c = lerp(valley, c, saturate(Clouds.x));
  }
  [branch] if (!sky) {
    // shade, but not on what shines by itself
    float4 corner = tex2D(Corner, t);
    float bright = max(c.r, max(c.g, c.b)), shade = lerp(1, corner.a, saturate(More.w * (1 - 0.7 * smoothstep(0.6, 0.95, bright))));
    float z = Far(d0), clear = Clear(z);
    float3 p = Place(t, z), n = Surface(t, Pixel.xy, z, p), wn, w = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w);
    // Everything here is made of flat pieces. The mean of the surfaces around a place, 2.5 cm away, makes faces, barrels and trunks round
    // (the slope from one side to the other is the mean of theirs, for a fifth of the readings)
    float3 soft = n;
    [branch] if (z < 1500) {
      float2 way = max(float2(2.5 / (z * View.z * 2), 2.5 / (z * View.w * 2)), Pixel.xy * 1.5);
      float3 at[4];
      [unroll] for (int k = 0; k < 4; k++) {
        float2 q = t + float2(k == 0 ? 1 : k == 1 ? -1 : 0, k == 2 ? 1 : k == 3 ? -1 : 0) * way;
        float zq = Far(Raw(q));
        at[k] = abs(zq - z) < 6 + z * 0.01 ? Place(q, zq) : p;
      }
      float3 mean = cross(at[0] - at[1], at[2] - at[3]);
      float much = length(mean);
      if (much > 0.0001) soft = n + mean * ((dot(mean, p) > 0 ? -4 : 4) / much);
      soft = normalize(lerp(n, soft, saturate(2 - z / 750)));
    }
    wn = ToWorld(soft);
    // the color of the thing itself is not known. A brightened picture is near enough
    float3 self = c / max(bright, 0.12) * lerp(0.35, 0.75, saturate(bright * 1.6));
    c *= shade;
    float cloudy = 0, inSun = 0.5;
    [branch] if (Rain.y > 0 && clear > 0) cloudy = CloudShade(w) * Rain.y;
    c *= lerp(1, float3(0.80, 0.83, 0.88), cloudy * clear);
    [branch] if (ShadowSet.x > 0 && clear > 0) {
      // what is dark already has its shadow painted on
      float free = saturate(0.10 + dot(c, kLight) * 2.6);
      float3 sunWay = normalize(ToWorld(SunWay.xyz));
      float facing = dot(wn, sunWay);
      // grass and leaves are cards that stand in all directions. A meadow as a whole looks up. Where the picture is that rough, so does each blade
      float2 wide = Pixel.xy * 3;
      float rough = abs(Far(Raw(t + float2(wide.x, 0))) + Far(Raw(t - float2(wide.x, 0))) - 2 * z) +
                    abs(Far(Raw(t + float2(0, wide.y))) + Far(Raw(t - float2(0, wide.y))) - 2 * z);
      facing = lerp(facing, max(facing, 0.35 + 0.45 * sunWay.y), saturate((rough / (z * 0.02 + 3) - 0.5) * 1.5) * saturate(2 - z / 9000));
      // what is turned away from the sun needs no look at the map
      float sun = 0.4;
      [branch] if (facing > -0.10) {
        sun = Lit(w, wn, t / Pixel.xy);
        [branch] if (sun > 0.05 && z < 2400) sun *= Touching(p, n, t / Pixel.xy);
      }
      // what is turned away from the sun gets none anyway
      sun = min(sun, smoothstep(-0.10, 0.25, facing) * 0.6 + 0.4);
      // Two lights: the sky, cool and from everywhere, and the sun. How warm they are changes with the hour
      float3 skyLight = lerp(float3(0.80, 0.94, 1.26), 1, 0.25) * 0.43, sunLight = lerp(1, SunColor.rgb / max(dot(SunColor.rgb, kLight), 0.05), 0.70) * 1.24;
      float direct = saturate((sun - 0.4) / 0.6) * saturate(facing * 0.75 + 0.30);
      inSun = direct;
      float3 both = skyLight * lerp(1, 1.30, 1 - free) + sunLight * direct * (1 - 0.7 * cloudy);
      c = Screen(Linear(c) * lerp(1, both, saturate(ShadowSet.x) * (1 - 0.35 * cloudy) * clear));
    }
    // Everything green has the same yellow in it. In the shade leaves look bluer, because only the sky lights them
    float green = saturate((c.g / max(c.r, 0.01) - 0.92) * 6) * saturate((c.g / max(c.b, 0.01) - 1.15) * 3) * (1 - Night()) * clear;
    c.b += 0.16 * c.g * green * (1 - inSun * 0.7);
    c.r *= lerp(1, lerp(0.88, 0.97, inSun), green);
    c = lerp(c, dot(c, kLight), 0.12 * green);
    // lightning
    c *= 1 + Rain.x * Rain.w * 1.6 * clear;
    c += self * corner.rgb * Light.y * lerp(1, shade, 0.5);

    // land that the water has just left is dark and shines a little
    [branch] if (z < 4500) {
      float2 over = w.yy - Shore.xy, reach = float2(26 + 16 * sin(Above.w * 0.35 + w.x / 330 + w.z / 410), 7) * (0.6 + 0.8 * Noises(w.xz / 90).x);
      // land of the same height far from the water stays dry, and so do boards over it and hollows that no wave reaches
      float2 near_ = tex2Dlod(WetMap, float4((w.xz - WetPlace.xy) * WetPlace.z, 0, 0)).ba;
      float2 damp = saturate(1 - over / reach) * step(-9, over) * saturate(near_ * 2);
      float wetland = smoothstep(0, 0.45, max(damp.x, damp.y)) * (1 - z / 4500);
      // a thin sheet of the sea runs up the sand and back again, with foam at its front
      float front = Front(w.xz),
            sheet = smoothstep(front, front * 0.86, over.x) * step(-9, over.x) * step(0.35, wn.y) * (1 - z / 4500) * saturate(near_.x * 2 - 1);
      c *= 1 - float3(0.46, 0.42, 0.38) * wetland;
      [branch] if (sheet > 0) {
        float dark = Night(), net = Lace(w.xz, Above.w);
        float3 air = lerp(dot(Above.rgb, float3(0.4, 0.4, 0.2)), Above.rgb, 0.35) + float3(0.050, 0.064, 0.098) * dark;
        c = lerp(c, c * float3(0.78, 0.90, 0.92) + air * 0.07, sheet);
        float edge = smoothstep(0.62, 0.97, over.x / front) * (0.45 + 0.55 * smoothstep(0.15, 0.5, net)), rest = smoothstep(0.52, 0.80, net) * 0.75;
        c = lerp(c, min(air * lerp(1.15, 1.60, net) + float3(0.13, 0.145, 0.18) * dark, 0.95), sheet * max(edge, rest) * 0.88 * clear);
      }
      c += lerp(dot(Above.rgb, kLight), Above.rgb, 0.4) * wetland * (0.03 + 0.30 * pow(1 - saturate(dot(-normalize(p), n)), 3)) * clear;
    }

    // Water throws the light of the sun up again: bright nets that swim over bridges, cliffs and the roofs of caves
    [branch] if (Contact.y > 0 && z < 3500) {
      float2 up_ = w.yy - Shore.xy;
      float2 there = tex2Dlod(WetMap, float4((w.xz + wn.xz * 60 - WetPlace.xy) * WetPlace.z, 0, 0)).rg;
      float2 high_ = saturate(1 - up_ / 420) * step(6, up_) * there;
      float hangs = max(high_.x, high_.y) * saturate(0.55 - wn.y) * WetPlace.w * (1 - z / 3500);
      [branch] if (hangs > 0.01) {
        float2 q2 = w.xz + w.y * float2(0.45, -0.35);
        float net2 = smoothstep(0.50, 0.92, Lace(q2 * 0.42, Above.w * 1.3)), net3 = smoothstep(0.50, 0.92, Lace(q2 * 0.42 + 90, Above.w * 1.0 + 50));
        float sunny = saturate(Clouds.w) * (1 - 0.8 * Clouds.y);
        c += self * lerp(1, SunColor.rgb, 0.6) * (net2 + net3 * 0.6) * hangs * hangs * Contact.y * (lerp(0.22, 0.10, Rain.w) + 0.75 * sunny * Rain.w) * clear;
      }
    }

    // wet blood and frost shine, embers glow. How the blood is curved is in the picture of the marks itself
    [branch] if (marks.r + marks.g + marks.b > 0.004) {
      float2 slope = float2(tex2Dlod(MarkMap, float4(t + float2(Pixel.x * 1.5, 0), 0, 0)).r - marks.r,
                            tex2Dlod(MarkMap, float4(t + float2(0, Pixel.y * 1.5), 0, 0)).r - marks.r);
      float wetBlood = min(marks.a, marks.r);
      // how bright the bare ground would be here by now: shade has been laid over the blood and over what the game has drawn alike
      float bare = dot(game, kLight) * (laid > 0.0005 ? min(dot(c, kLight) / laid, 1.5) : 1);
      // in the shade it is still blood, and not soot
      c = max(c, float3(0.12, 0.0145, 0.012) * min(marks.r * 1.2, 1) * saturate(MarkSet.z * 2.5) * saturate(0.55 + dot(game, kLight) * 9) * clear);
      [branch] if (wetBlood > 0.02 && z < 3000) {
        float3 bent = normalize(n - float3(slope.x, -slope.y, 0) * 1.6), back = reflect(normalize(p), bent), there = ToWorld(back);
        float edge = 0.045 + 0.60 * pow(1 - saturate(dot(-normalize(p), bent)), 4);
        // the sky in it is no brighter than what lies around it, and it is seen through red
        c += min((Haze(there) * Rain.w + 0.10 * (1 - Rain.w)) * edge * wetBlood * 0.45, 0.06) * float3(1, 0.62, 0.55) * saturate(bare * 14);
      }
      // it never gives more light than the ground that it lies on. Only the sun and lamps shine in it
      // where it lies thick it fills the joints between stones, and is as dark there as on them
      c *= lerp(1, min(1, max(bare * 1.15, lerp(0.0008, 0.016 * saturate(MarkSet.z * 2.5), smoothstep(0.35, 0.8, marks.r))) / max(dot(c, kLight), 0.0001)),
                saturate(marks.r * 2));
      [branch] if (wetBlood > 0.02 && z < 3000) {
        float3 bent = normalize(n - float3(slope.x, -slope.y, 0) * 1.6), back = reflect(normalize(p), bent);
        c += SunColor.rgb * pow(saturate(dot(back, SunWay.xyz)), 90) * wetBlood * inSun * saturate(Clouds.w) * 0.30;
        [branch] if (Light.z > 0) for (int i = 0; i < 4; i++) {
          float3 v = Lamp[i].xyz - p;
          float far_ = length(v);
          if (i < Light.z) c += LampColor[i].rgb * pow(saturate(dot(back, v / max(far_, 1))), 40) * saturate(1 - far_ / max(Lamp[i].w, 1)) * wetBlood * 0.5;
        }
      }
      c.b = lerp(c.b, min(c.b, c.g), saturate(marks.r * 3) * step(marks.g + marks.b, marks.r));
      float2 sparkle = Noises(w.xz / 1.3 + w.y);
      c += marks.b * step(0.80, sparkle.x) * step(0.72, sparkle.y) * (0.10 + 0.55 * inSun * saturate(Clouds.w)) * clear;
      // lightning in the ground is blue, soot glows red
      float heat = marks.a * saturate(1 - marks.r * 20);
      c += heat * (heat > 0.42 ? float3(0.55, 0.70, 1.5) : float3(1.15, 0.30, 0.05)) * clear;
    }
    // rain: what looks up gets dark and shines, most of all in puddles
    [branch] if (Weather.y > 0) {
      // (farther away the edges of the polygons would show in a puddle)
      float flat_ = smoothstep(0.88, 0.99, wn.y),
            pool = smoothstep(0.50, 0.68, Noise(w.xz / 170) * 0.7 + Noise(w.xz / 47) * 0.3) * (1 - smoothstep(1200, 2500, z));
      float wet = Weather.y * flat_ * saturate(1.3 - z / 4500) * clear;
      c *= 1 - 0.30 * wet;
      if (Rain.z > 0 && z < 900) {
        float2 g = Rings(w.xz) * 0.10 * pool;
        n = normalize(n + FromWorld(float3(g.x, 0, g.y)));
      }
      float3 way = reflect(normalize(p), n);
      float grazing = pow(1 - saturate(dot(-normalize(p), n)), 3);
      [branch] if (wet > 0.05) {
        float4 seen = Mirror(p + n * 2, way, 4 + 8 * Even(t / Pixel.xy), 3.2);
        // what is not in the picture is the grey sky
        float3 grey = lerp(Haze(ToWorld(way)), dot(Above.rgb, kLight), 0.6 * Clouds.y) * 0.75, shine = lerp(grey, seen.rgb, saturate(seen.a));
        c = lerp(c, shine, wet * lerp(0.05, 0.40, pool) * lerp(0.35, 1, grazing));
      }
    }

    // torches and fires, for each pixel
    // caves and houses: dark things gain most, lights stay
    [branch] if (Inside.x > 0) {
      float gain = 1 + 0.60 * Inside.x;
      c = c * gain / (1 + c * (gain - 1));
    }

    [branch] if (Light.x > 0 && Light.z > 0 && clear > 0) {
      float3 sum = 0, wide = 0;
      // how much of the light of up to three fires gets here
      float3 fire = 1;
      [branch] if (Fires.w > 0) fire = lerp(1, tex2Dlod(FireMap, float4(t, 0, 0)).rgb, saturate(Fires.w));
      for (int i = 0; i < 12; i++) {
        [branch] if (i >= Light.z) break;
        float past = i < 1 ? fire.x : i < 2 ? fire.y : i < 3 ? fire.z : 1;
        // its light ends somewhere, and most of the picture lies behind that
        float3 v = Lamp[i].xyz - p;
        float l2 = dot(v, v), most_ = Lamp[i].w * 2.4 + 250;
        [branch] if (l2 < most_ * most_) {
          float l = sqrt(l2), near = saturate(1 - l / max(Lamp[i].w, 1));
          sum += LampColor[i].rgb * near * near * (0.25 + 0.75 * saturate(dot(v, n) / max(l, 1))) * past;
          // the game lights things by itself as well, and knows no shadows
          c *= 1 - 0.55 * (1 - past) * smoothstep(0, 0.55, near);
          // what the walls around a lamp throw back fills the room, softly and much further than its own light. Only if the lamp can be seen
          float reach = saturate(1 - l / (Lamp[i].w * 2.4 + 250));
          wide += LampColor[i].rgb * abs(LampColor[i].a) * reach * reach * (0.75 + 0.25 * dot(v, n) / max(l, 1));
        }
      }
      sum += wide * 0.17 * Light.y;
      // Many lamps in one room: the eye gets used to them. Without this, walls burn out and everything is orange
      sum /= 1 + 0.75 * max(sum.r, max(sum.g, sum.b));
      sum = lerp(sum, dot(sum, kLight), 0.12);
      // at night everything looks blue, but it is not: a fire shows the real color
      float night = Night();
      sum *= lerp(1, 0.40, (1 - night) * Rain.w);
      self = lerp(self, max(self.r, max(self.g, self.b)) * float3(1, 0.96, 0.9), 0.65 * night * saturate((self.b - self.r) * 4));
      float3 lit = self * sum * clear * Light.x * lerp(1, shade, 0.6);
      c = 1 - (1 - saturate(c)) * (1 - saturate(lit));
    }
  }
  // sky and land meet in the same haze, a little paler than the fog of the game
  [branch] if (Clouds.x > 0) {
    float3 way = normalize(ToWorld(Place(t, 1))), haze = Haze(way);
    if (sky) c = lerp(c, lerp(haze, c, smoothstep(0.0, 0.12, way.y)), Shore.w > 0 ? saturate(Clouds.x) : 1);
    // the game has put its own color there, as strong as the fog is
    else if (Shore.w <= 0) c = max(c + (haze - Above.rgb) * FogKept(Far(d0) * length(Place(t, 1)), Sea.y, Sea.z), 0);
  }
  // mist lies low, thicker with distance, and moves slowly
  [branch] if (Weather.x > 0) {
    float3 p = Place(t, sky ? 9000 : min(Far(d0), 9000));
    float3 w = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w);
    float low = exp(-max(w.y - Weather.w, 0) / 320);
    float drift = 0.65 + 0.7 * Noise(w.xz / 900 + Above.w * 0.03) * Noise(w.xz / 310 - Above.w * 0.05);
    // far away it is even, or the sky gets stripes
    drift = lerp(drift, 0.8, saturate(length(p) / 5000));
    float mist = saturate((1 - exp(-length(p) / 2600)) * low * drift * Weather.x);
    c = lerp(c, lerp(Above.rgb, float3(0.72, 0.76, 0.82) * max(Above.r, max(Above.g, Above.b)), 0.6), mist * 0.85);
  }

  // the air between here and there takes the color of the sun, most of all when looking towards it
  if (SunColor.w > 0) {
    float3 way = normalize(Place(t, 1));
    float towards = saturate(dot(way, SunWay.xyz));
    float wide = pow(towards, 4), close = pow(towards, 24);
    float air = sky ? 0.50 : lerp(1 - exp(-max(Far(d0) - 300, 0) / 16000), 0.50, FogOver(Far(d0) * length(Place(t, 1))));
    float much = saturate(air * (0.24 * wide + 0.30 * close) * SunColor.w);
    c = 1 - (1 - saturate(c)) * (1 - SunColor.rgb * much);
  }
  return float4(max(c + (Even(t / Pixel.xy) - 0.5) / 255, 0), 1);
}

// distances before water is drawn
float4 PS_Ground(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t);
  return Sky(d) ? 1000000 : Far(d);
}

// What stands around the camera, remembered from the pictures before. Across: all directions, down: from 30 degrees below the horizon to the
// zenith. a: how far away it is, the sky 60000. Less than 0: never seen, and filled with what lies beside it. xyz: from where
float4 Center : register(c72);
float4 OldCenter : register(c73);
sampler Around : register(s3);
float2 Round(float3 d) { return float2(atan2(d.x, d.z) / 6.2831853 + 0.5, (d.y + 0.5) / 1.5); }
// This map is made from the one before. A color that is no number would stay in it forever, and things that mirror it would get black
float3 Sane(float3 c) { return float3(c.r >= 0 && c.r < 60000 ? c.r : 0, c.g >= 0 && c.g < 60000 ? c.g : 0, c.b >= 0 && c.b < 60000 ? c.b : 0); }
float4 PS_Around(float2 t : TEXCOORD0) : COLOR {
  float y = t.y * 1.5 - 0.5, turn = (t.x - 0.5) * 6.2831853, flat_ = sqrt(max(1 - y * y, 0)), s, c;
  sincos(turn, s, c);
  float3 d = float3(s * flat_, y, c * flat_), eye = float3(World[0].w, World[1].w, World[2].w), moved = Center.xyz - OldCenter.xyz;
  float4 old = OldCenter.w > 0 ? tex2Dlod(Around, float4(t, 0, 0)) : 0;
  [branch] if (OldCenter.w > 0 && dot(moved, moved) > 0.01) {
    for (int i = 0; i < 3; i++) old = tex2Dlod(Around, float4(Round(normalize(moved + d * max(abs(old.a), 50))), 0, 0));
    if (abs(old.a) < 50000 && old.a != 0) old.a = sign(old.a) * max(length(d * abs(old.a) - moved * 0), 50);
  }
  // is it on the screen now?
  float far_ = old.a > 0 ? old.a : 3000, last = 0;
  float2 at = 0;
  bool seen = true;
  for (int k = 0; k < 4; k++) {
    float3 v = FromWorld(Center.xyz + d * far_ - eye);
    at = OnScreen(v);
    if (v.z < 5 || any(at < 0.004) || any(at > 0.996)) seen = false;
    else {
      float r = Raw(at);
      last = far_;
      far_ = Sky(r) ? 60000 : min(length(ToWorld(Place(at, Far(r))) + eye - Center.xyz), 60000);
    }
  }
  if (seen) {
    float3 now = tex2Dlod(Picture, float4(at, 0, 0)).rgb;
    return float4(Sane(old.a == 0 ? now : lerp(Sane(old.rgb), Sane(now), 0.35)), far_);
  }
  // from its neighbours, first those at the same height
  [branch] if (old.a == 0) {
    static const float2 ways[8] = { { 1, 0 }, { -1, 0 }, { 5, 0 }, { -5, 0 }, { 16, 0 }, { -16, 0 }, { 0, 3 }, { 0, -3 } };
    for (int j = 0; j < 8; j++) {
      float4 n = tex2Dlod(Around, float4(t.x + ways[j].x / 1024, saturate(t.y + ways[j].y / 384), 0, 0));
      if (old.a == 0 && n.a != 0 && OldCenter.w > 0) old = float4(n.rgb, -abs(n.a));
    }
  }
  return old;
}
// what a ray that starts at p meets there. a: 0 = nothing is known, 1 = a thing, 2 = the sky
float4 FromAround(float3 p, float3 way) {
  float3 from = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w) - Center.xyz, w = ToWorld(way);
  float b = dot(from, w), l = dot(from, from), s = 1500;
  for (int i = 0; i < 4; i++) {
    float far_ = abs(tex2Dlod(Around, float4(Round(normalize(from + w * s)), 0, 0)).a);
    s = lerp(s, max(-b + sqrt(max(b * b - l + far_ * far_, 0)), 40), 0.75);
  }
  float2 t = Round(normalize(from + w * s));
  float4 sum = tex2Dlod(Around, float4(t, 0, 0)) * 2;
  float sky = 0;
  for (int k = 0; k < 4; k++) {
    float4 c = tex2Dlod(Around, float4(t + float2(k < 2 ? -1 : 1, k % 2 ? -1.6 : 1.6) * 0.0022, 0, 0));
    sum.rgb += c.rgb;
    sky += abs(c.a) > 45000 ? 0.25 : 0;
  }
  return float4(sum.rgb / 6, sum.a == 0 || Center.w < 0.5 ? 0 : 1 + sky);
}

// Water. It is where something flat is in front of what was there before
// The sea: sharp crests and wide valleys. Each layer is bent by noise, turned and made smaller, so that nothing repeats. In cm
// The waves come from Waves.cpp. The same square is laid down twice, turned and in two sizes, so that nothing repeats
sampler WaveLong : register(s14);
sampler WaveShort : register(s15);
sampler Ripples : register(s8);
// strength of the waves, of the rings around whoever is in the water
float4 WaveSet : register(c94);
// corner of the square with the rings, 1 / size, its height
float4 RipplePlace : register(c95);
static const float2 kTurned = float2(0.82, 0.5724);
float2 WaveAt(float2 w) { return float2(w.x * kTurned.x + w.y * kTurned.y, w.y * kTurned.x - w.x * kTurned.y); }
float SeaHeight(float2 w, float high) {
  return ((tex2Dlod(WaveLong, float4(w / 4200, 0, 0)).r - 0.5) * 8 * 0.24 + (tex2Dlod(WaveLong, float4(WaveAt(w) / 9700, 0, 0)).r - 0.5) * 8 * 0.30) * high *
         WaveSet.x;
}
float2 SeaSlope(float2 w, float high, float fine) {
  float2 a = (tex2Dlod(WaveLong, float4(w / 4200, 0, 0)).gb - 0.5) * 120 * 6.2831853 / 4200 * 0.24;
  float2 b = (tex2Dlod(WaveLong, float4(WaveAt(w) / 9700, 0, 0)).gb - 0.5) * 120 * 6.2831853 / 9700 * 0.30;
  float2 c = (tex2Dlod(WaveShort, float4(w / 930, 0, 0)).gb - 0.5) * 120 * 6.2831853 / 930 * 0.055 * fine;
  return (a + float2(b.x * kTurned.x - b.y * kTurned.y, b.x * kTurned.y + b.y * kTurned.x) + c) * high * WaveSet.x;
}
// Lakes and rivers: a mirror that is never quite still. In cm
// least: what is smaller than this would only flicker
float LakeHeight(float2 w, float least) {
  float time = Above.w * 1.7, sum = 0, much = 5.2, size = 170;
  float2 bend = (float2(Noises(w / 420 + time * 0.031).x, Noises(w / 380 + 23.7 - time * 0.027).x) - 0.5) * 130;
  w += bend;
  for (int i = 0; i < 4; i++) {
    sum += (Noises(w / size + time * float2(0.24, 0.13)).x + Noises(float2(w.y, -w.x) / (size * 1.13) + 7.7 - time * float2(0.15, 0.21)).x - 1) * much *
           saturate(size / least - 0.5);
    w = float2(w.x * 0.8 - w.y * 0.6, w.x * 0.6 + w.y * 0.8) + 131.7;
    size *= 0.47;
    much *= 0.42;
  }
  return sum;
}
// people and animals: place of the feet, w: how much they stir the water
float4 Wading[8] : register(c76);
float4 PS_Water(float2 t : TEXCOORD0) : COLOR {
  float3 c = tex2D(Picture, t).rgb;
  float d = Raw(t), z = Far(d), under = Behind(t);
  // hardly any water: the ground as it was
  [branch] if (Sky(d) || under - z < 0.1 + z * 0.0004) return float4(Sky(d) ? c : tex2Dlod(Before, float4(t, 0, 0)).rgb, 1);
  float3 p = Place(t, z), n = Surface(t, Pixel.xy, z, p);
  // waterfalls stay as they are
  float is = smoothstep(0.55, 0.80, ToWorld(n).y);
  if (is <= 0) return float4(lerp(Haze(ToWorld(normalize(p))), c, Clear(z)), 1);
  float3 eye = normalize(p), w = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w);

  // the sea has one height everywhere
  float sea = 1 - smoothstep(60, 160, abs(w.y - Sea.w)), above = max(World[1].w - w.y, 1), down = (under / z - 1) * above;
  float high = 21 * (1 + 0.7 * Clouds.y) * (0.04 + 0.96 * smoothstep(10, 170, down)) * sea, crest = 0;
  float3 ray = ToWorld(eye);
  [branch] if (sea > 0 && above > high * 1.3 && z < 9000) {
    // where does the look meet the waves? From above their crests down to their valleys
    float slope = max(-ray.y, 0.004), far_ = length(p), tall = high * (1 - smoothstep(4500, 9000, z));
    float from = max(far_ - tall * 1.3 / slope, far_ * 0.35), to = min(min(far_ + tall * 0.8 / slope, far_ * 1.8), far_ * max(under / z, 1)),
          step_ = (to - from) / 9, at = from;
    float3 e = float3(World[0].w, World[1].w, World[2].w);
    float gap = 0, last = 0;
    for (int i = 0; i < 9; i++) {
      at += step_;
      float3 s = e + ray * at;
      gap = s.y - w.y - SeaHeight(s.xz, tall);
      [branch] if (gap < 0) break;
      last = gap;
    }
    // between the last two places
    at -= step_ * saturate(-gap / max(last - gap, 0.01)) * (gap < 0 ? 1 : 0);
    w = e + ray * at;
    p = eye * at;
    z = p.z;
    crest = saturate((w.y - (e.y + ray.y * far_)) / max(tall, 1) * 0.8 + 0.1);
  }
  float3 wave = 0;
  // not too small: the steps of the noise texture would show as dots
  float px = max(4, z * 0.0035), ps = max(11, z * 0.006);
  [branch] if (sea > 0) {
    // far away the waves are smaller than a pixel. They get flat, or the sea would flicker
    float tall = high * (1 - 0.75 * smoothstep(3000, 14000, z));
    wave.xy = SeaSlope(w.xz, tall, saturate(1.3 - z / 4500)) +
              (float2(Noises(w.xz / 31 + Above.w * 0.35).x, Noises(w.xz / 29 + 5.1 - Above.w * 0.3).x) - 0.5) * 0.10 * saturate(1.3 - z / 2500);
  }
  [branch] if (sea < 1) {
    float h = LakeHeight(w.xz, z * 0.012 + 1);
    wave.xy += float2(LakeHeight(w.xz + float2(px, 0), z * 0.012 + 1) - h, LakeHeight(w.xz + float2(0, px), z * 0.012 + 1) - h) / px * (1 - sea) *
               saturate(1.25 - z / 6000);
  }
  // a breath of open water on lakes, and the rings around whoever is in it
  wave.xy += (tex2Dlod(WaveShort, float4(w.xz / 760, 0, 0)).gb - 0.5) * 120 * 6.2831853 / 760 * 0.75 * WaveSet.x * (1 - sea) * saturate(1.3 - z / 3500);
  float churned = 0;
  [branch] if (WaveSet.y > 0 && abs(w.y - RipplePlace.w) < 40) {
    float2 rt = (w.xz - RipplePlace.xy) * RipplePlace.z;
    float2 inside = saturate((0.5 - abs(rt - 0.5)) * 12);
    float3 ring = tex2Dlod(Ripples, float4(rt + HALF / 256, 0, 0)).rgb - 0.5;
    float there = inside.x * inside.y * WaveSet.y;
    wave.xy += ring.gb * 2 * 1.5 * there;
    churned = saturate(length(ring.gb) * 5 - 0.35) * there;
  }
  if (Rain.z > 0 && z < 1500) wave.xy += Rings(w.xz) * 0.16 * Rain.z * (1 - z / 1500);
  // Rings run away from everybody who stands in it, and white water stays close to whoever moves
  float stirred = 0;
  [branch] if (z < 2500) for (int who = 0; who < 8; who++) {
    float2 way = w.xz - Wading[who].xz;
    float l = length(way), deepness = w.y - Wading[who].y;
    [branch] if (Wading[who].w > 0 && l < 260 && deepness > 2 && deepness < 190) {
      float much = Wading[who].w * saturate(deepness / 15);
      wave.xy += way / max(l, 1) * sin(l * 0.17 - Above.w * 10) * exp(-l / 80) * 0.34 * much * (WaveSet.y > 0 ? 0.25 : 1);
      stirred = max(stirred, saturate(1 - l / (34 + 40 * much)) * saturate(much * 1.6 - 0.25));
    }
  }
  float3 bent = FromWorld(normalize(float3(-wave.x, 1, -wave.y)));

  // how much light there is. The sky of the night is almost black, but the night is not
  float day = dot(Above.rgb, float3(0.4, 0.4, 0.2)), night = Night();
  float3 air = lerp(day.xxx, Above.rgb, 0.35) + float3(0.050, 0.064, 0.098) * night;

  // the ground, moved a little by the waves, and softer the deeper it is
  float2 q = t - wave.xy * float2(0.12, 0.15) * saturate(down / 40) * saturate(500 / z);
  if (Behind(q) < z) q = t;
  float deep = max(Behind(q) - z, 0);
  float2 blur = Pixel.xy * (0.5 + 3.5 * saturate(down / 90));
  float3 below = 0;
  for (int k = 0; k < 4; k++) {
    float2 g = q + blur * float2(k < 2 ? -1 : 1, k % 2 == 0 ? -1 : 1);
    below += tex2Dlod(Before, float4(Behind(g) < z ? q : g, 0, 0)).rgb;
  }
  // wet ground is darker from the first drop on: that is what shows where the water begins
  below *= 0.25 * lerp(1, 0.62, saturate(down / 2.5));
  // light that the waves gather on the ground
  float net = Lace(w.xz * 0.55 + wave.xy * 40, Above.w * 1.6);
  below *= 1 + (smoothstep(0.45, 0.95, net) * 1.9 - 0.30) * saturate(down / 6) * exp(-down / 130) * (0.35 + 0.65 * saturate(Clouds.w));

  float3 body = float3(0.80, 1.07, 1.05) * lerp(dot(air, kLight), air, 0.4) * 0.21;
  float3 left = exp(-deep * float3(0.0062, 0.0040, 0.0042) - down * float3(0.012, 0.0055, 0.0060));
  // light in the crests
  float3 water = below * left + body * (1 + crest * 1.1 * float3(0.8, 1.15, 1.0)) * (1 - left.g);

  // the mirror: soft, and strong only at a flat angle
  float3 way = reflect(eye, bent), world = ToWorld(way);
  if (world.y < 0.05) {
    world.y = 0.05;
    way = normalize(FromWorld(normalize(world)));
  }
  float4 seen = Mirror(p, way, 25, lerp(5, 62, sea));
  // what the screen does not show comes from what has been seen before
  float hit = saturate(seen.a);
  float4 round_ = FromAround(p, way);
  float3 sky = Above.rgb * lerp(1.05, 0.82, saturate(world.y * 1.6));
  float free = round_.a > 0 ? saturate(round_.a - 1) : 1;
  bool open = hit < 0.5 && free > 0.5;
  float3 mirror = lerp(round_.a > 0 ? round_.rgb : sky, seen.rgb, hit);
  // the sky of the game is a very strong blue
  mirror = lerp(dot(mirror, kLight), mirror, 0.62);
  float strong = 0.02 + lerp(0.72, 0.60, sea) * pow(1 - saturate(dot(-eye, bent)), lerp(3.6, 4.2, sea));
  water = lerp(water, mirror, strong);
  // in a cave there is less of all this
  float roomy = lerp(0.5, 1, Rain.w);
  // Looking straight down there is hardly a mirror, and still a surface can be seen: the side of each wave that is turned to the light shines
  float3 from_ = ToWorld(SunWay.xyz);
  float2 light = from_.xz / max(length(from_.xz), 0.001);
  float side = saturate(0.45 + dot(-wave.xy, light) * 3.2);
  water += air * (0.04 + 0.22 * side * side) * saturate(down / 3) * roomy;
  // lamps and fires on the waves
  [branch] if (Light.z > 0) {
    float3 lit = 0;
    for (int m = 0; m < 12; m++) {
      [branch] if (m >= Light.z) break;
      float3 v = Lamp[m].xyz - p;
      float l = length(v), near = saturate(1 - l / max(Lamp[m].w * 1.4, 1));
      lit += LampColor[m].rgb * near * near * (0.10 + 1.6 * pow(saturate(dot(way, v / max(l, 1))), 24));
    }
    water += lit * Light.x;
  }
  // the sun: a soft path of light with a few sparks
  if (open) {
    float to = saturate(dot(way, SunWay.xyz));
    water += SunColor.rgb * (pow(to, 90) * 0.16 + pow(to, 700) * 0.55) * saturate(Clouds.w) * (1 - 0.8 * Clouds.y);
  }

  // foam: at the sea lines run up to the shore and leave lace behind, and high crests break. Lakes have a thin rim
  [branch] if (z < 8000) {
    float lace = Lace(w.xz + wave.xy * 25, Above.w), away = 1 - smoothstep(2500, 8000, z), foam, wide = saturate(z / 3500) * 0.30;
    float reach = lerp(9, 60, sea), shore = saturate(1 - down / reach);
    float run = frac(Above.w * 0.11 + Noises(w.xz / 520).x * 1.5), at = lerp(reach * 1.5, 0, run);
    float line_ = saturate(1 - abs(down - at) / (reach * 0.10 + at * 0.16)) * smoothstep(0, 0.2, run) * (1 - smoothstep(0.85, 1, run)) * sea;
    // what a line has passed stays white for a while
    float wake = saturate(1 - (down - at) / (reach * 0.7)) * step(at, down) * (1 - run * 0.6) * sea;
    // near the very edge the same foam as on the sand, or a line would show between them
    float seam = sea * (1 - smoothstep(0, 9, down)) * saturate(Front(w.xz) / 5);
    foam = smoothstep(0.62 - wide - 0.36 * shore * (1 - seam * 0.7), 0.80 + wide - 0.32 * shore * (1 - seam * 0.7), lace) * shore * lerp(0.55, 1, sea);
    foam = max(foam, line_ * smoothstep(0.10, 0.42, lace));
    foam = max(foam, wake * smoothstep(0.42, 0.72, lace) * 0.75);
    foam = max(foam,
               smoothstep(0.74, 1.02, crest + 0.16 * (Noises(w.xz / 1900 + Above.w * 0.02).x - 0.5)) * smoothstep(0.40 - wide, 0.72 + wide, lace) * 0.70 * sea);
    // a rim that is always there, right where the water ends
    float torn = Noises(w.xz / 19 + Above.w * 0.06).x * 0.6 + Noises(w.xz / 6.3 - Above.w * 0.05).x * 0.4;
    float rim = lerp(0.7, 0.9, sea) + lerp(1.0, 4.2, sea) * torn * (0.75 + 0.25 * sin(Above.w * 0.9 + w.x / 210 + w.z / 260));
    foam = max(foam, smoothstep(rim, rim * 0.45, down) * lerp(0.50, 0.95, sea) * (0.55 + 0.45 * smoothstep(0.15, 0.5, lace)) * (1 - seam));
    foam = max(foam, churned * smoothstep(0.36, 0.66, lace) * 0.9);
    foam = max(foam, stirred * smoothstep(0.30, 0.62, lace) * 1.1);
    float3 white = air * lerp(1.15, 1.60, lace) + float3(0.13, 0.145, 0.18) * night + SunColor.rgb * 0.12 * saturate(Clouds.w) * (1 - night);
    white *= roomy;
    water = lerp(water, min(white, 0.95), saturate(foam) * 0.74 * away * (0.70 + 0.30 * side));
  }
  // in the distance the fog of the game takes over
  float3 haze = Haze(ray);
  water = lerp(haze, water, Clear(z));
  return float4(max(lerp(c, water, is * saturate(Sea.x)) + (Even(t / Pixel.xy) - 0.5) / 255, 0), 1);
}

// Relief. The game has pictures of stones, but no heights. They are taken from the picture: what is brighter than its surrounding is
// higher, for small and for large things. r: height, g and b: slope
float Tone(float2 t, float lod) { return dot(tex2Dlod(Picture, float4(t, 0, lod)).rgb, float3(0.35, 0.5, 0.15)); }
float ToneWide(float2 t, float lod, float r) {
  float sum = Tone(t, lod) * 2;
  for (int i = 0; i < 8; i++) {
    float s, c;
    sincos(i * 0.7853982, s, c);
    sum += Tone(t + float2(c, s) * r, lod);
  }
  return sum / 10;
}
float Raised(float2 t) {
  // Pixel.z: the level of the picture with 256 pixels
  float all = ToneWide(t, Pixel.z + 5, 0.22), wide = ToneWide(t, Pixel.z + 3, 0.055), mid = ToneWide(t, Pixel.z + 1.5, 0.014), fine = Tone(t, Pixel.z);
  // large dark places are stains or paint more often than holes, so they hardly count
  float h = (wide - all) * 0.15 + (mid - wide) * 0.95 + (fine - mid) * 0.30;
  return saturate(0.55 + h / (all * 0.85 + 0.07) * 0.8);
}
// alpha: does it change more from left to right (above 0.5) or from top to bottom? The mean of the whole picture, in its smallest copy, says
// which way the grain of wood runs
float4 PS_Height(float2 t : TEXCOORD0) : COLOR {
  float e = 1.0 / 256, x = Raised(t + float2(e, 0)) - Raised(t - float2(e, 0)), y = Raised(t + float2(0, e)) - Raised(t - float2(0, e));
  return float4(Raised(t), saturate(0.5 + x), saturate(0.5 + y), saturate(0.5 + (abs(x) - abs(y)) * 2));
}

// Walls and ground, instead of the fixed way of Direct3D: picture x light. The place seen from the camera comes in the second coordinate
// depth in cm, distance where it ends
// This kind of shader has only 32 registers, so it uses the first three once more
#define Relief Pixel
#define ReliefSun Amount
#define ReliefLamp More
// which way is up, seen from the camera
#define ReliefUp View
// how many pixels the height map has
float4 HeightSize : register(c62);
// the crown of a tree: middle and radius, seen from the camera. y: a number of its own
float4 Crown : register(c72);
float4 CrownOwn : register(c73);
// what has been seen around the camera (PS_Around), for things that shine. w: 1 = there is some
float4 AroundAt : register(c90);
sampler Mirrored : register(s10);
float3 EnvAt(float3 way, float rough) {
  float2 t = float2(atan2(way.x, way.z) / 6.2831853 + 0.5, (clamp(way.y, -0.45, 0.95) + 0.5) / 1.5);
  float3 sum = 0;
  float all = 0.0001;
  [unroll] for (int i = 0; i < 6; i++) {
    float s, c;
    sincos(i * 2.3999632, s, c);
    float4 e = tex2Dlod(Mirrored, float4(t + float2(c * 0.6, s) * sqrt(i / 6.0) * rough, 0, 0));
    float is = e.a != 0 ? 1 : 0;
    sum += e.rgb * is;
    all += is;
  }
  return lerp(Above.rgb * (0.55 + 0.35 * way.y), sum / all, saturate(all / 3) * AroundAt.w);
}
// Beams are much darker than the plaster between them. 1 = a beam
float BeamAt(float2 q, float lod, float mean) { return smoothstep(0.92, 0.66, dot(tex2Dlod(Picture, float4(q, 0, lod)).rgb, kLight) / mean); }
float4 ReliefColor(float4 light, float2 uv, float3 p, float3 round_, uniform bool fast, uniform bool person) {
#ifdef GBUFFER
  // light.a: how much of the color is left in hollows
  SolidLight = light.g;
  light = light.a;
#else
  light.rgb = Golden(light.rgb);
#endif
  bool beams = false;
  if (fast && !person) beams = Detail.w > 0.5;
  float2 ux = ddx(uv), uy = ddy(uv);
  float3 px = ddx(p), py = ddy(p), n = cross(px, py);
  n = normalize(n);
  if (dot(n, p) > 0) n = -n;
  // how the picture runs over the surface: pictures per cm in both of its directions
  float3 a = cross(py, n), b = cross(n, px);
  float det = dot(px, a);
  det = abs(det) < 1e-9 ? 1e-9 : det;
  float3 gu = (a * ux.x + b * uy.x) / det, gv = (a * ux.y + b * uy.y) / det;
  float away = length(p);
  float3 v = p / away;
  // stone, wood and bark are cut deep, the rest only a little
  float carve = 0;
  if (fast)
    carve = min(Stuff.y, 1.6) * (beams                                                                ? 0
                                 : Stuff.x < 0.5 || Stuff.x > 4.5 || (Stuff.x > 1.5 && Stuff.x < 2.5) ? 1
                                 : Stuff.x > 3.1 && Stuff.x < 3.4                                     ? 0
                                                                                                      : 0.35);
  float into = max(-dot(v, n), 0.30), steep = saturate(1.25 - abs(dot(n, ReliefUp.xyz)) * 1.6),
        most_ = Relief.x * (1 + 0.35 * steep * saturate(Relief.x * 0.4)) * (beams ? 2.0 : 1) * (1 + 0.8 * carve),
        deep = most_ * saturate((1 - away / (Relief.y * (1 + steep))) * 2);
  // Close to a wall one pixel of the height map covers many of the screen, and it would look like melted wax
  float drawn = 1;
  if (fast) {
    drawn = lerp(0.30 + 0.20 * saturate(carve), 1, saturate(max(length(ux), length(uy)) * HeightSize.x * 1.6));
    deep *= drawn;
  }
  if (fast) {
    // most of the picture is too far away for depth: the plain texture and a little gloss
    [branch] if (deep <= 0.001) {
      float4 c = tex2Dgrad(Picture, uv, ux, uy);
      float r = tex2Dgrad(Soft, uv, ux, uy).r;
      n = dot(round_, round_) > 0.25 ? normalize(round_) : n;
#ifdef GBUFFER
      SolidNormal = n;
      SolidGloss = float2(Relief.z * 0.06 * r, 30);
      return float4(c.rgb * light.rgb, 1);
#endif
      float3 toLamp = ReliefLamp.xyz - p;
      float far_ = length(toLamp), lamp = saturate(1 - far_ / ReliefLamp.w);
      toLamp /= max(far_, 1);
      float most = max(c.r, max(c.g, c.b)), grey = saturate(1 - (most - min(c.r, min(c.g, c.b))) / max(most, 0.05) * 3.2);
      float gloss = Relief.z * (0.04 + 0.60 * grey * saturate(most * 2.4 - 0.45) * saturate(r * 1.6 - 0.3)) + Relief.w * 0.45;
      float shine = pow(saturate(dot(n, normalize(ReliefSun.xyz - v))), 26) * ReliefSun.w + pow(saturate(dot(n, normalize(toLamp - v))), 22) * lamp * 1.5;
      c.rgb = c.rgb * light.rgb + light.rgb * shine * gloss * (0.35 + 0.65 * r);
      c.a *= light.a;
      return c;
    }
  }
  float3 along = (v + n * dot(-v, n)) / into;
  float2 slide = float2(dot(gu, along), dot(gv, along)) * deep;

  // follow the ray until it is below the surface. It begins above the middle, so that neighbours fit together
  const int STEPS = 14;
  // as many steps as there are pixels of the height map on the way. A wall that is seen from the front needs three of them
  float steps = STEPS, lod = 0;
  if (fast) {
    lod = max(0, log2(max(length(ux), length(uy)) * HeightSize.x));
    steps = clamp(ceil(length(slide) * HeightSize.x / exp2(lod) * 0.8), 3, STEPS);
  }
  float beamLod = lod + 1.7, plaster = 1;
  if (fast && !person) {
    [branch] if (beams) {
      plaster = max(dot(tex2Dlod(Picture, float4(uv, 0, 12)).rgb, kLight), 0.02);
      steps = STEPS;
    }
  }
  float2 q = uv - slide * 0.5, qs = slide / steps, best = q;
  float level = 1, before = 0, open = 1;
  for (int i = 0; i < STEPS; i++) {
    float h = fast ? tex2Dlod(Soft, float4(q, 0, lod)).r : tex2Dgrad(Soft, q, ux, uy).r;
    if (fast && !person) { [branch] if (beams) h = BeamAt(q, beamLod, plaster); }
    float under = h - level;
    // the crossing lies between this step and the one before
    float k = saturate(under / max(under + before, 0.0001));
    float hit = open * step(0, under);
    best = lerp(best, q - qs * k, hit);
    open *= 1 - step(0, under);
    before = max(level - h, 0);
    level -= 1.0 / steps;
    q += qs;
    if (fast) { [branch] if (open < 0.5 || i + 1.5 > steps) break; }
  }
  best = lerp(best, q, open);
  float4 c = tex2Dgrad(Picture, best, ux, uy), r = tex2Dgrad(Soft, best, ux, uy);
  if (fast && !person) {
    [branch] if (beams) {
      float x = 1.5 / HeightSize.x;
      r.r = BeamAt(best, beamLod, plaster);
      r.g = 0.5 + 0.6 * (BeamAt(best + float2(x, 0), beamLod, plaster) - BeamAt(best - float2(x, 0), beamLod, plaster));
      r.b = 0.5 + 0.6 * (BeamAt(best + float2(0, x), beamLod, plaster) - BeamAt(best - float2(0, x), beamLod, plaster));
    }
  }

  float part = deep / max(most_ * drawn, 0.001);
  // slope of the height per cm. The table holds the difference over 2 / 256 of a picture
  // models bring round normals. Those of the world are flat
  n = dot(round_, round_) > 0.25 ? normalize(round_) : n;
  float3 bent = normalize(n - (gu * (r.g - 0.5) + gv * (r.b - 0.5)) * 100 * most_ * (0.55 + 0.20 * steep) * (1 + 0.45 * carve) * part * lerp(1, drawn, 0.6));
  // Skin is smooth: the picture of a face has eyes and shadows in it, which are no hills
  float skin = 0;
  if (person) {
    [branch] if (Stuff.x > 3.1 && Stuff.x < 3.4) {
      float high_ = max(c.r, max(c.g, c.b)) + 0.001, rich = (high_ - min(c.r, min(c.g, c.b))) / high_;
      skin = smoothstep(0.14, 0.26, rich) * (1 - smoothstep(0.62, 0.78, rich)) * step(c.b, c.g) * step(c.g, c.r) * smoothstep(0.04, 0.16, high_);
      bent = normalize(lerp(bent, n, 0.85 * skin));
    }
  }
  float3 toLamp = ReliefLamp.xyz - p;
  float far_ = length(toLamp), lamp = saturate(1 - far_ / ReliefLamp.w);
  toLamp /= max(far_, 1);
  float change = (dot(bent, ReliefSun.xyz) - dot(n, ReliefSun.xyz)) * ReliefSun.w * 0.75 + (dot(bent, toLamp) - dot(n, toLamp)) * lamp * 1.1;
  // without any light from the side: the camera itself, so that something remains
  change += (dot(bent, -v) - dot(n, -v)) * (0.35 + 0.45 * carve);
#ifdef GBUFFER
  change = 0;
#endif

  // a little shadow behind what is high, as seen from the light
  float3 to = ReliefSun.xyz * ReliefSun.w * 0.7 + toLamp * lamp;
  float up = max(dot(to, n), 0.25);
  float3 side = (to - n * dot(to, n)) / up;
  float2 ls = float2(dot(gu, side), dot(gv, side)) * deep * 0.5;
  float dark = 0;
  if (fast && !beams) {
    // each stone throws its shadow on the next one: from here towards the light, over the heights
    [branch] if (saturate(ReliefSun.w * 0.7 + lamp) > 0.05) {
      float2 far2 = ls * (1 + 1.4 * Stuff.w);
      [unroll] for (int m2 = 1; m2 < 9; m2++) {
        float s2 = (m2 - 0.4) / 8;
        dark = max(dark, (tex2Dlod(Soft, float4(best + far2 * s2, 0, lod)).r - r.r - s2 * 0.55) * (1.35 - 0.6 * s2));
      }
      dark *= 1 + 0.6 * Stuff.w;
    }
  } else if (fast) {
    [branch] if (up > 0 && saturate(ReliefSun.w * 0.7 + lamp) > 0.05) for (int m = 1; m < 4; m++) dark =
        max(dark, (beams ? BeamAt(best + ls * m / 3, beamLod, plaster) : tex2Dlod(Soft, float4(best + ls * m / 3, 0, lod)).r) - r.r - m * 0.167);
  }
  // plaster is not dark because it lies deeper
  if (beams) r.r = 0.6;
  else
    for (int j = 1; j < 5; j++) dark = max(dark, tex2Dgrad(Soft, best + ls * j / 4, ux, uy).r - r.r - j * 0.125);
  float strong = saturate(ReliefSun.w * 0.7 + lamp);
  dark *= 1 - skin;
  float hollow = 1 - (1 - smoothstep(0.15, 0.62, r.r)) * (0.16 + 0.34 * min(carve, 1.3)) * (1 - skin) * part * saturate(Relief.x * 0.6);
  // near things: the picture has no more to show, so its heights are used once more, much smaller
  float fine = 0;
  if (fast) {
    // surfaces from close by have a grain of their own: 64 cm for each picture, and once more much finer
    float near = saturate(1.3 - away / 700) * Detail.x * (1 - skin);
    [branch] if (near > 0) {
      float2 dq, dx, dy;
      float3 side = gu / max(length(gu), 1e-6), up_ = gv / max(length(gv), 1e-6);
      if (!person && Detail.y > 1.5) {
        // whole powers of two, or the picture would slide when the camera moves
        float k = exp2(clamp(floor(-log2(max(length(gu), 1e-5) * 64) + 0.5), -3, 6));
        dq = best * k;
        dx = ux * k;
        dy = uy * k;
        if (tex2Dlod(Soft, float4(0.5, 0.5, 0, 12)).a > 0.5) {
          dq = dq.yx;
          dx = dx.yx;
          dy = dy.yx;
          float3 s = side;
          side = up_;
          up_ = s;
        }
      } else if (!person && Detail.y > 0.5) {
        // on the plane that is closest to the wall
        float3 w = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w), wn = abs(ToWorld(n)), wx = ToWorld(px), wy = ToWorld(py);
        if (wn.y > max(wn.x, wn.z)) {
          dq = w.xz;
          dx = wx.xz;
          dy = wy.xz;
          side = FromWorld(float3(1, 0, 0));
          up_ = FromWorld(float3(0, 0, 1));
        } else if (wn.x > wn.z) {
          dq = w.zy;
          dx = wx.zy;
          dy = wy.zy;
          side = FromWorld(float3(0, 0, 1));
          up_ = FromWorld(float3(0, 1, 0));
        } else {
          dq = w.xy;
          dx = wx.xy;
          dy = wy.xy;
          side = FromWorld(float3(1, 0, 0));
          up_ = FromWorld(float3(0, 1, 0));
        }
        dq /= 64;
        dx /= 64;
        dy /= 64;
      } else {
        dq = best * 5;
        dx = ux * 5;
        dy = uy * 5;
      }
      float4 g = tex2Dgrad(DetailMap, dq, dx, dy), g2 = tex2Dgrad(DetailMap, dq * 3.7 + 0.37, dx * 3.7, dy * 3.7);
      float close = saturate(1.6 - away / 170) * 0.7;
      float3 turned = side * ((g.r - 0.5) + (g2.r - 0.5) * close) + up_ * ((g.g - 0.5) + (g2.g - 0.5) * close);
      float3 finer = normalize(bent + turned * (0.65 + 0.75 * carve) * near);
#ifndef GBUFFER
      change += ((dot(finer, ReliefSun.xyz) - dot(bent, ReliefSun.xyz)) * ReliefSun.w * 0.75 + (dot(finer, toLamp) - dot(bent, toLamp)) * lamp * 1.1 +
                 (dot(finer, -v) - dot(bent, -v)) * 0.45);
#endif
      bent = finer;
      fine = ((g.a - 0.5) * 1.15 + (g2.a - 0.5) * 0.8 * close) * near * (1 + 0.7 * carve);
    }
  }
  // gloss. Metal and stone are grey, and skin and cloth are not
  float most = max(c.r, max(c.g, c.b)), grey = saturate(1 - (most - min(c.r, min(c.g, c.b))) / max(most, 0.05) * 3.2);
  float gloss = Relief.z * (0.04 + 0.60 * grey * saturate(most * 2.4 - 0.45) * saturate(r.r * 1.6 - 0.3)) + Relief.w * 0.45;
  float shine = pow(saturate(dot(bent, normalize(ReliefSun.xyz - v))), 26) * ReliefSun.w + pow(saturate(dot(bent, normalize(toLamp - v))), 22) * lamp * 1.5;
  // pictures of ground are often pale and flat. What lies deeper gets darker, what is high a little brighter
  c.rgb *= 1 + (r.r - 0.55) * (0.22 + 0.42 * carve) * (1 - skin) * part * saturate(Relief.x * 0.6);
  // Joints, cracks and gaps: what lies deeper than its surroundings gets no light, and edges catch it
  if (fast && !person) {
    [branch] if (carve > 0.3 && away < 4500) {
      float around = tex2Dlod(Soft, float4(best, 0, lod + 2.6)).r * 0.6 + tex2Dlod(Soft, float4(best, 0, lod + 4)).r * 0.4, off = r.r - around,
            held = carve * saturate(2 - away / 2250);
      c.rgb *= (1 - 0.72 * smoothstep(0.03, 0.30, -off) * min(held, 1.25)) * (1 + 0.42 * smoothstep(0.04, 0.28, off) * held);
    }
  }
  float metal = 0, mossy = 0;
  if (fast) {
    [branch] if (!person && Stuff.z > 0 && away < 2600) {
      // moss: on what looks up, in what lies deep, and in patches
      float3 mw = ToWorld(p) + float3(World[0].w, World[1].w, World[2].w), mn = ToWorld(bent);
      float3 ma = abs(ToWorld(n));
      float2 mq = ma.y > 0.65 ? mw.xz : ma.x > ma.z ? mw.zy : mw.xy;
      float grows = Noises(mq / 310).x * 0.62 + Noises(mq.yx / 67 + 3.3).x * 0.38, tufts = Noises(mq / 7.0).x * 0.6 + Noises(mq / 2.9).x * 0.4;
      mossy = smoothstep(0.50, 0.66, grows + 0.20 * mn.y - 0.16 + (0.55 - r.r) * 0.22 + (tufts - 0.5) * 0.16) * saturate(2.6 - away / 1000) * saturate(Stuff.z);
      float3 green = lerp(float3(0.115, 0.135, 0.040), float3(0.215, 0.235, 0.070), saturate(tufts * 1.5 - 0.2)) * (0.75 + 0.5 * Noises(mq / 140 + 9.1).x);
      c.rgb = lerp(c.rgb, green * 1.35, mossy * 0.86);
    }
    metal = Stuff.y * (Stuff.x > 3.5 && Stuff.x < 4.5                     ? saturate(grey * 1.5 + 0.2)
                       : Stuff.x > 2.5 && Stuff.x < 3.5 && Detail.y < 0.5 ? grey * grey * saturate(most * 2.4 - 0.40) * 0.85
                                                                          : 0);
    c.rgb *= 1 - 0.45 * metal;
  }
  c.rgb *= light.rgb * clamp(1 + change, 0.62 - 0.24 * min(carve, 1.3), 1.40 + 0.35 * carve) *
           (1 - saturate(dark * 2.6) * (fast ? 0.5 + 0.22 * Stuff.w : 0.5) * strong * part) * hollow * (1 + fine);
#ifdef GBUFFER
  SolidNormal = bent;
  SolidGloss = lerp(float2(gloss * 0.30 * (0.35 + 0.65 * r.r) * (1 - mossy), 30), float2(0.9, 60), metal);
  c.a = 1;
  return c;
#endif
  c.rgb += light.rgb * shine * gloss * (0.35 + 0.65 * r.r) * (1 - mossy) * (1 - metal);
  if (fast) {
    [branch] if (Stuff.y > 0 && away < 2600) {
      // each material sends light back in its own way: metal like a mirror with its own color, wood and leather with a wide soft sheen, wet stone at a flat angle
      float near2 = saturate(2.6 - away / 1000), wood = Stuff.x > 1.5 && Stuff.x < 2.5 ? 1 : 0, hide = Stuff.x > 2.5 && Stuff.x < 3.5 ? 1 : 0,
            stone = Stuff.x < 0.5 ? 1 : 0;
      float power = lerp(wood * 16 + hide * 11 + stone * 30 + 6, 70, metal),
            much = (wood * 0.30 + hide * 0.17 + stone * 0.16) * (1 - metal) * (0.4 + 0.6 * r.r) + metal * 1.5;
      float hs = pow(saturate(dot(bent, normalize(ReliefSun.xyz - v))), power) * ReliefSun.w * (1 - saturate(dark * 2.6)),
            hl = pow(saturate(dot(bent, normalize(toLamp - v))), power) * lamp * 1.3;
      float3 tint = lerp(light.rgb, light.rgb * c.rgb / max(max(c.r, max(c.g, c.b)), 0.05), metal * 0.7);
      float edge = pow(saturate(1 + dot(bent, v)), 4), wetness = saturate(Relief.w) * saturate(dot(bent, ReliefUp.xyz) * 0.8 + 0.35) * (1 - 0.6 * mossy);
      c.rgb += tint * (hs + hl) * much * Stuff.y * near2 * (1 - mossy);
      float take = (metal * (0.42 + 0.58 * edge) + (wood * 0.16 + hide * 0.07 + stone * 0.10) * edge * Stuff.y + wetness * (0.05 + 0.60 * edge) * Stuff.y) *
                   near2 * (0.35 + 0.65 * r.r);
      [branch] if (take > 0.01) {
        float3 seen = EnvAt(ToWorld(reflect(v, bent)), lerp(0.055, 0.022, saturate(metal + wetness)));
        c.rgb = lerp(c.rgb, seen * lerp(1, c.rgb / max(max(c.r, max(c.g, c.b)), 0.05) * 1.15, metal * 0.75), min(take, 0.75));
      }
    }
  }
  c.a *= light.a;
  return c;
}
float4 PS_Relief(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float3 round_ : TEXCOORD2) : COLOR {
  return ReliefColor(light, uv, p, round_, false, false);
}
// The same with real branches. That kind of shader has to add the fog by itself. rgb: its color, a: is there any. Then: begin, end, 1 = it counts the way and not only the depth
float4 FogColor : register(c60);
float4 FogRange : register(c61);
float4 PS_ReliefFast(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float3 round_ : TEXCOORD2) : COLOR {
  float4 c = ReliefColor(light, uv, p, round_, true, false);
#ifdef GBUFFER
  return c;
#endif
  c.rgb = lerp(saturate(c.rgb), FogColor.rgb, FogColor.a * FogKept(FogRange.z > 0.5 ? length(p) : p.z, FogRange.x, FogRange.y));
  return c;
}

// ================================================================ bodies: skin and wounds
// Three layers: a small opening, a soaked stain around it that is much larger, and what has dried. The stain only colors the picture of the body, so
// that what was painted there stays visible, and nothing is sharper than that picture is.
// For each wound: place and kind + a random number, direction out of the skin and age in seconds, direction of the cut and size in cm
float4 Wound[24] : register(c100);
// how many, strength of the skin, 1 = nothing in it bleeds, 0 = a beast, 1 = a person, up to 2 = a person in heavy armour
float4 BodySet : register(c124);
// ice and stains as the game itself has painted them. Their mean brightness and size: 0 = not there
sampler IceMap : register(s14);
sampler StainMap : register(s15);
float4 GameMaps : register(c125);
// light of the sky on a body, for the side that the sun does not reach
float4 BodySky : register(c126);
// from the noise in a texture: much shorter than working it out
float Fleck(float2 p) { return Noises(p).x; }
float Grain(float2 p) { return Fleck(p) * 0.65 + Fleck(p * 2.3 + 7.7) * 0.35; }
// The edge of a tear: straight pieces, some long and some short. The same as in Round.cpp, which opens the body along it
float Tooth(float k, float seed) {
  float v = frac(k * 0.7548777 + seed * 7.31);
  return frac(v * v * 37.7);
}
float Jag(float x, float seed) {
  float k = floor(x / 2.4), f = x / 2.4 - k;
  return lerp(Tooth(k, seed), Tooth(k + 1, seed), f);
}
// x: 1 = in the middle of the cut, 0 = at its edge, below 0 = outside. y: cm from the edge. l, w: half of its length and width
float2 Cut(float2 q, float l, float w, float seed, float least) {
  float a = q.x / l, lens = saturate(1 - a * a), wide = max(w * lens * (0.45 + 0.9 * Jag(q.x, seed + (q.y < 0 ? 0.37 : 0))), least * step(abs(a), 1)),
        away = abs(q.y) + max(abs(q.x) - l, 0) * 1.5;
  return float2(1 - away / max(wide, 0.01), away - wide);
}
float HalfWide(int kind, float heavy) { return kind == 4 ? (heavy < 0.14 ? 0.35 : 1.9 + 2.2 * heavy) : 0.35 + 4.4 * heavy + 4 * max(heavy - 0.55, 0); }
// ice of the game, only light and dark of it
float IceOf(float2 cm, float lod) {
  return GameMaps.y > 0 ? dot(tex2Dlod(IceMap, float4(cm / 34, 0, lod)).rgb, kLight) / GameMaps.x : 0.65 + 0.7 * Grain(cm * 0.2);
}
// hurt: with wounds. The healthy ones get a shader without that part, it is five times shorter
float4 BodyOf(float4 light, float2 uv, float3 p, float3 round_, uniform bool hurt) {
  // The wounds come first: while the loop runs, nothing else has to be kept
  float4 A = 0, B = 0, C = 0, D = 0;
  float ice = 0;
  float3 px = ddx(p), py = ddy(p), flat_ = normalize(cross(px, py));
  if (dot(flat_, p) > 0) flat_ = -flat_;
  float3 n = dot(round_, round_) > 0.25 ? normalize(round_) : flat_;
  float dot_ = max(length(px), length(py)), lod = max(log2(max(dot_ * 15, 1)), 0);
  if (hurt) {
    // A: how deep, the lip of the wound, what is still dry, bruise. B: soot, coal, raw skin, embers. C: rime, strokes in the flesh, bone, flash. D: frozen flesh, hole in cloth, ash, dent
    A = float4(0, 0, 1, 0);
    C = float4(0, 0.5, 0, 0);
    // A real loop: written out eight times it was so long that the driver needed more than a second for it, in the middle of a fight.
    // Constants cannot be read by a number here, so the three rows are picked out
    [loop] for (int i = 0; i < 8; i++) {
      if (i >= BodySet.x) break;
      float4 w0 = 0, w1 = 0, w2 = 0;
      [unroll] for (int j = 0; j < 8; j++) {
        float on = step(abs(i - j), 0.5);
        w0 += Wound[j * 3] * on;
        w1 += Wound[j * 3 + 1] * on;
        w2 += Wound[j * 3 + 2] * on;
      }
      float3 d = p - w0.xyz;
      float size = w2.w;
      [branch] if (dot(d, d) < size * size * 9 + 1600) {
        int kind = (int)floor(w0.w);
        float own = frac(w0.w), seed = own * 61, heavy = floor(w1.w / 1000) / 100, age = w1.w - heavy * 100000;
        // all directions are used up here, later there is no room for them
        float2 q = float2(dot(d, w2.xyz), dot(d, cross(w1.xyz, w2.xyz)));
        float z = dot(d, w1.xyz), same = saturate(dot(n, w1.xyz) * 2.2 + 0.6) * saturate(2 - abs(z) / (size + 6)), len = length(q);
        float far0 = length(d);
        // the edges of stains and burns: large, painted strokes
        float rough = Grain(q * 0.17 + seed);
        // l, w: half of the opening. reach: how far it has soaked. t: 1 in the middle of the opening, 0 at its edge
        float l = size, w = max(HalfWide(kind, heavy), 0.6), reach = 0, t = -1, off = 99, runs = 0, grain = 0.5;
        [branch] if (kind == 3) {
          // Fire from the middle outwards: a black crust with thin cracks in it, raw and blistered flesh, and then hair and cloth that are
          // singed, further up than down because flames rise
          float far_ = far0 / size + (rough - 0.5) * 0.45, piece = Fleck(q * 0.22 + seed + 9) * 0.65 + Fleck(q * 0.6 + seed + 3) * 0.35;
          float crack = smoothstep(0.050, 0.012, abs(piece - 0.48)) * smoothstep(0.95, 0.60, far_);
          B.x = max(B.x, smoothstep(1.9, 0.7, far_ - 0.45 * saturate(dot(d, ReliefUp.xyz) / size)));
          B.y = max(B.y, smoothstep(0.88, 0.40, far_ + (piece - 0.5) * 0.9) * (1 - 0.75 * crack));
          B.z = max(B.z, max(smoothstep(1.12, 0.78, far_ + (piece - 0.5) * 0.9) * (0.35 + 0.75 * piece), crack));
          // cloth has a hole there, with a little ash around it
          D.y = max(D.y, smoothstep(0.78, 0.68, far_ + (piece - 0.5) * 0.7) * step(0.1, heavy));
          D.z = max(D.z, smoothstep(0.70, 0.78, far_ + (piece - 0.5) * 0.7) * smoothstep(0.98, 0.86, far_ + (piece - 0.5) * 0.7));
          // the cracks go on glowing for a while
          B.w = max(B.w, crack * smoothstep(0.80, 0.40, far_) * exp(-age * 1.2));
        }
        else[branch] if (kind == 7) {
          // where a limb was: muscle, one bone that is not in the middle, a dark core, and blood that runs from it
          float far_ = far0 / size;
          t = saturate((1.02 - far_ - (rough - 0.5) * 0.30) * 3) * 0.84;
          float2 b = q / size - float2(0.16, 0.10);
          C.z = max(C.z, 0.65 * smoothstep(0.17, 0.11, length(b) + (rough - 0.5) * 0.30) * step(0.4, t));
          grain = Fleck(float2(len * 0.30, atan2(q.y, q.x) * 1.1) + seed);
          reach = 9;
          w = size * 0.7;
          l = size * 0.8;
          heavy = 1;
          off = (far_ - 1) * size;
          same = 1;
        }
        else[branch] if (kind == 2) {
          // a club: the shape is dented and the skin bruised. Only when it goes on does the skin burst, in one crooked split
          float star = smoothstep(0.24, 0.60, heavy) * 5.5;
          float2 one = Cut(float2(q.x, q.y + (Jag(q.x * 0.6, own) - 0.5) * 3 + q.x * 0.25), max(star, 0.01), star * 0.34, own, 0);
          if (star > 0.8) {
            t = one.x;
            off = one.y;
          }
          l = star;
          w = star * 0.3;
          reach = star * 0.75;
          grain = Fleck(q * float2(0.25, 0.8) + seed);
        }
        else[branch] if (kind == 1) {
          t = 1 - len / (0.7 + 0.8 * heavy) - (rough - 0.5) * 0.4;
          off = len - 1.2;
          l = w = 1;
          reach = 2.5 + 5 * heavy;
        }
        else[branch] if (kind == 5) {
          // four claws beside each other: each starts deep and runs out, and no two are alike
          float gap = clamp(size * 0.27, 2.6, 5), row = clamp(floor(q.y / gap + 0.5), -1, 2), r = Tooth(row + 5, own),
                s = q.x / (size * (0.75 + 0.4 * r)) + 0.12 * row + 0.1;
          float w2 = (0.35 + 1.15 * heavy) * (0.7 + 0.6 * r) * smoothstep(-1, -0.72, s) * saturate(1 - s) * (0.55 + 0.8 * Jag(q.x, own + row * 0.21)),
                y = abs(q.y - row * gap - (r - 0.5) * 1.2);
          w2 = max(w2, dot_ * 0.5 * step(abs(s), 0.9));
          t = 1 - y / max(w2, 0.01);
          off = y - w2;
          reach = 1.2 + 4 * heavy;
          w = gap * 1.6;
          grain = Fleck(float2(q.x * 0.10, q.y * 0.9) + seed);
        }
        else {
          // a blade, or ice that has burst the skin
          [branch] if (kind == 4) l = clamp(size * 0.42, 5, 17);
          float2 one = Cut(q, l, w, own, dot_ * 0.5);
          t = one.x;
          off = one.y;
          reach = kind == 4 ? 1.5 + 4 * heavy : 2 + 7 * heavy;
          grain = Fleck(float2(q.x * 0.10, q.y * 0.9) + seed);
          [branch] if (kind == 4) {
            float cold = saturate((1.25 - far0 / size * (0.6 + 0.9 * rough)) * 1.6) * saturate(0.35 + age * 1.5);
            C.x = max(C.x, cold);
            // a band of torn flesh all around the split
            D.x = max(D.x, smoothstep(4.2, 1.6, off + (rough - 0.5) * 4) * step(0.14, heavy) * same);
          }
        }
        // the end of a stump has a face of its own, see Sever: here only its fur is soaked
        [branch] if (kind != 3 && kind != 6 && kind != 7) {
          t = min(t, 1) * same;
          // light blows open little, plate keeps most of them out
          float h = saturate(t * 1.9) * lerp(0.42, 1, smoothstep(0.08, 0.55, heavy));
          if (h > A.x) {
            A.x = h;
            C.y = grain;
          }
          A.y = max(A.y, smoothstep(0.95 + dot_, 0.30, abs(off - 0.45)) * (0.30 + 0.30 * smoothstep(0.0, 0.9, Fleck(q * 0.12 + seed + 5))) *
                             (kind == 4 ? smoothstep(0.36, 0.48, Fleck(q * 0.21 + seed + 13)) : 1) * same * saturate(heavy * 2.5) * step(-0.8, off) *
                             (kind == 7              ? 0.4
                              : q.y > 0 || kind == 4 ? 1
                                                     : 0.45));
        }
      }
    }
    // Lightning and bruises have a loop of their own, and so has the blood: all at once does not fit into the registers
    [loop] for (int k6 = 0; k6 < 8; k6++) {
      if (k6 >= BodySet.x) break;
      float4 w0 = 0, w1 = 0, w2 = 0;
      [unroll] for (int j = 0; j < 8; j++) {
        float on = step(abs(k6 - j), 0.5);
        w0 += Wound[j * 3] * on;
        w1 += Wound[j * 3 + 1] * on;
        w2 += Wound[j * 3 + 2] * on;
      }
      float3 d = p - w0.xyz;
      float size = w2.w * (floor(w0.w) == 6 || floor(w0.w) == 2 ? 1 : 0);
      [branch] if (size > 0 && dot(d, d) < size * size * 9 + 1600) {
        float own = frac(w0.w), seed = own * 61, heavy = floor(w1.w / 1000) / 100, age = w1.w - heavy * 100000;
        float2 q = float2(dot(d, w2.xyz), dot(d, cross(w1.xyz, w2.xyz)));
        float same = saturate(dot(n, w1.xyz) * 2.2 + 0.6) * saturate(2 - abs(dot(d, w1.xyz)) / (size + 6)), len = length(q), rough = Grain(q * 0.17 + seed);
        [branch] if (floor(w0.w) == 2) {
          // the mark of a shaft is longer than wide
          float ell = length(q / (size * float2(1.20, 0.85)));
          A.w = max(A.w, smoothstep(1.30, 0.20, ell + (rough - 0.5) * 0.5 + (Fleck(q * 0.35 + seed) - 0.5) * 0.9) * same * saturate(0.35 + 0.4 * age) *
                             (0.45 + 0.55 * saturate(heavy * 2)));
          // the skin is grazed in the middle, in streaks along it
          B.z = max(B.z, smoothstep(0.62, 0.30, ell + (0.62 - Fleck(q * float2(0.10, 0.9) + seed)) * 2.2) * same * saturate(heavy * 3.5) * 0.30);
          // the wall of the dent that looks away from the light is darker
          float r2 = ell * ell;
          D.w += saturate(1 - r2) * sqrt(saturate(r2)) * 2.6 *
                 clamp(0.25 + (dot(d, ReliefSun.xyz) * ReliefSun.w + dot(d, ReliefUp.xyz) * 0.6) / max(len, 1), -1, 1) * saturate(0.35 + heavy) * same;
        }
        else {
          // lightning: a small burnt place with a pale ring, and a few branches that fade
          float far_ = len / (4.0 + size * 0.08);
          float to_ = far_ + (rough - 0.5) * 0.5;
          B.y = max(B.y, smoothstep(0.85, 0.45, to_) * same);
          D.z = max(D.z, 0.9 * smoothstep(1.25, 0.95, to_) * smoothstep(0.65, 0.90, to_) * same);
          // five branches around it, each with its own length. Which one is near is told by the angle
          float turn = atan2(q.y, q.x) + seed, k = floor(turn / 1.2566 + 0.5), own_ = fmod(k + 25, 5);
          turn -= k * 1.2566 + (Tooth(own_, own) - 0.5) * 0.5;
          float x = len * cos(turn), y = len * sin(turn) + (Jag(x * 0.7, own + own_ * 0.21) - 0.5) * min(x * 0.5, 5);
          float line_ = smoothstep(3.6 + dot_, 1.5, abs(y)) * step(0, x) * saturate(1.15 - x / (size * (0.85 + 0.7 * Tooth(own_ + 7, own)))) * same;
          B.x = max(B.x, line_);
          B.z = max(B.z, line_ * 0.35);
          B.y = max(B.y, smoothstep(0.35, 0.75, line_) * 0.8);
          C.w = max(C.w, line_ * exp(-age * 5));
        }
      }
    }
    // the blood
    [loop] for (int m = 0; m < 8; m++) {
      if (m >= BodySet.x) break;
      float4 w0 = 0, w1 = 0, w2 = 0;
      [unroll] for (int j = 0; j < 8; j++) {
        float on = step(abs(m - j), 0.5);
        w0 += Wound[j * 3] * on;
        w1 += Wound[j * 3 + 1] * on;
        w2 += Wound[j * 3 + 2] * on;
      }
      float3 d = p - w0.xyz;
      float size = w2.w;
      int kind = (int)floor(w0.w);
      [branch] if (kind != 3 && kind != 6 && dot(d, d) < size * size * 9 + 1600) {
        float own = frac(w0.w), seed = own * 61, heavy = floor(w1.w / 1000) / 100, age = w1.w - heavy * 100000;
        float2 q = float2(dot(d, w2.xyz), dot(d, cross(w1.xyz, w2.xyz)));
        float z = dot(d, w1.xyz), same = kind == 7 ? 1 : saturate(dot(n, w1.xyz) * 2.2 + 0.6) * saturate(2 - abs(z) / (size + 6));
        float down = -dot(d, ReliefUp.xyz), aside = dot(d, normalize(cross(w1.xyz, ReliefUp.xyz) + 0.0001)), rough = Grain(q * 0.17 + seed);
        float painted = GameMaps.z > 0 ? saturate(tex2Dlod(StainMap, float4(aside / 62 + own * 3, 0.62 - down / 62, 0, lod)).a * 1.5) : rough;
        // l, w: half of the opening. reach: how far it has soaked
        float star = smoothstep(0.24, 0.60, heavy) * 5.5;
        float l = kind == 1 ? 1 : kind == 2 ? star : kind == 4 ? clamp(size * 0.42, 5, 17) : kind == 7 ? size * 0.8 : size;
        float w = kind == 1   ? 1
                  : kind == 2 ? star * 0.3
                  : kind == 5 ? clamp(size * 0.27, 2.6, 5) * 1.6
                  : kind == 7 ? size * 0.7
                              : max(HalfWide(kind, heavy), 0.6);
        float reach = kind == 1   ? 2.5 + 5 * heavy
                      : kind == 2 ? star * 0.75
                      : kind == 4 ? 1.5 + 4 * heavy
                      : kind == 5 ? 1.2 + 4 * heavy
                      : kind == 7 ? 9
                                  : 2 + 7 * heavy;
        heavy = kind == 7 ? 1 : heavy;
        float off = max(abs(q.x) - l, abs(q.y) - w * 0.6);
        // more of it below than above
        float near =
            length(float2(max(abs(q.x) - l * 0.75, 0) / (reach + 1.5), max(abs(q.y) - w * 0.6, 0) / (reach + 0.6))) * lerp(1.10, 0.62, smoothstep(-6, 8, down));
        float soak = saturate((1.05 - near + (painted - 0.5) * 0.75 + (rough - 0.5) * 0.7) * 2.2) * same;
        // only where it was hit, not on the arm that hangs in front of it. Close to the opening the opening counts
        soak *= (kind == 7 ? smoothstep(-size * 0.10, size * 0.55, z + (rough - 0.5) * 9) * 0.85 : smoothstep(size * 0.40 + 5, size * 0.20 + 2, abs(z))) *
                lerp(0.72, 1, smoothstep(0, 2.5, off)) * (kind == 5 ? 0.85 : 1) * lerp(1, 0.62, smoothstep(2.5, 5, off));
        // and what has run down since: each at its own pace, some wide and some narrow. Ice stops it
        float lane = Fleck(float2(aside * 0.40 + seed * 3, 0.7)), run = smoothstep(0.59, 0.70, lane + 0.05 * Fleck(float2(aside * 0.4, down * 0.12))) *
                                                                        smoothstep(l * 1.05 + 2, l * 0.35, abs(aside)) * smoothstep(-1, 3, down);
        float way_ = (4 + 44 * heavy) * saturate(0.25 + age * 0.2) * saturate(lane * 4.5 - 2.5) * (kind == 4 ? 0.35 : kind == 2 ? 0.3 : 1);
        run *= smoothstep(way_, way_ * 0.75, down) * saturate(2.4 - abs(z) / (size * 0.35 + 4));
        // several stains become one
        A.z *= 1 - max(soak, run * 0.9) * lerp(0.55, 1, smoothstep(0.05, 0.35, heavy)) * (kind == 2 ? 0.26 : 1) * lerp(1, 0.85, saturate(age / 60));
      }
    }
  }
  // the ice of the game, asked for here because there is no room later
  if (hurt) {
    float3 k = p - Wound[0].xyz;
    ice = IceOf(float2(dot(k, Wound[2].xyz), dot(k, cross(Wound[1].xyz, Wound[2].xyz))), lod);
  }
#ifndef GBUFFER
  light.rgb += BodySky.rgb * (1 + 0.3 * dot(n, ReliefUp.xyz)) * saturate(1 - dot(light.rgb, kLight) / max(dot(BodySky.rgb, kLight) * 2, 0.001));
#endif
  float4 c = ReliefColor(light, uv, p, round_, true, true);
  float3 lit = Golden(light.rgb), v = normalize(p);
  float front = saturate(-dot(n, v));
  float3 toLamp = ReliefLamp.xyz - p;
  float lamp = saturate(1 - length(toLamp) / ReliefLamp.w);
  toLamp = normalize(toLamp);

  // Skin is warm, neither grey nor bright red. Light that goes into it comes out red where it is about to end
  float most = max(c.r, max(c.g, c.b)) + 0.001, least = min(c.r, min(c.g, c.b)), rich = (most - least) / most;
  float bare = smoothstep(0.16, 0.30, rich) * (1 - smoothstep(0.55, 0.72, rich)) * step(c.b, c.g) * step(c.g, c.r),
        skin = BodySet.y * bare * smoothstep(0.05, 0.20, most);
  float turned = dot(n, ReliefSun.xyz) * ReliefSun.w + dot(n, toLamp) * lamp;
  float edge = exp(-turned * turned * 9) * saturate(ReliefSun.w + lamp);
  c.rgb *= 1 + skin * edge * float3(0.34, 0.06, -0.04);
  // the light from behind around hair, cloth and shoulders
  float behind = saturate(dot(v, ReliefSun.xyz) * 0.75 + 0.35) * ReliefSun.w * saturate(dot(n, ReliefSun.xyz) + 0.55) +
                 saturate(dot(v, toLamp) * 0.75 + 0.35) * lamp * saturate(dot(n, toLamp) + 0.55);
#ifndef GBUFFER
  c.rgb += lit * (0.10 + 0.55 * c.rgb) * pow(1 - front, 3) * behind * 1.25 * BodySet.y;
#endif

  if (hurt) {
    // beasts are skin everywhere, people only where their skin is seen
    float human = step(0.5, BodySet.w), plate = saturate(BodySet.w - 1) * human;
    bare = human > 0.5 ? bare : 1;
    plate *= 1 - bare;
    // the bottom of a deep cut shows bone in places
    C.z = max(C.z, smoothstep(0.93, 0.99, A.x) * smoothstep(0.56, 0.66, C.y) * (1 - D.x));
    float soaked = 1 - A.z;
    // the slope of the hollow, from its neighbours on the screen
    float hx = ddx(A.x), hy = ddy(A.x);
    float3 a_ = cross(py, flat_), b_ = cross(flat_, px);
    float det = dot(px, a_);
    det = abs(det) < 1e-6 ? 1e-6 : det;
    float3 bent = normalize(n + clamp((a_ * hx + b_ * hy) / det, -0.6, 0.6) * 1.6);
    float shade = saturate(0.66 + 0.35 * (dot(bent, ReliefUp.xyz) - dot(n, ReliefUp.xyz)) +
                           0.45 * (dot(bent, ReliefSun.xyz) - dot(n, ReliefSun.xyz)) * ReliefSun.w + 0.45 * (dot(bent, toLamp) - dot(n, toLamp)) * lamp);
    float wet = pow(saturate(dot(bent, normalize(ReliefSun.xyz - v))), 26) * ReliefSun.w + pow(saturate(dot(bent, normalize(toLamp - v))), 22) * lamp;
#ifdef GBUFFER
    wet = 0;
    SolidNormal = normalize(SolidNormal + bent - n);
    SolidGloss = max(SolidGloss, float2(0.55 * saturate(A.x * 2 + soaked * 0.5), 40));
#endif
    float grey = dot(c.rgb, kLight);
    // how light the picture of the body is here without its light: the flesh keeps to that, or it would glow on dark fur
    float3 level_ = lit * lerp(0.72, 1, saturate(grey / max(dot(lit, kLight), 0.02) * 3.2));
    [branch] if (BodySet.z > 0.5) {
      // stone, bones and ghosts: it only breaks
      c.rgb *= lerp(1, 0.30, smoothstep(0.02, 0.6, A.x)) * (1 + 0.25 * A.y) * (1 - 0.25 * A.w);
    }
    else {
      float cloth = (1 - bare);
      float wall = 1 - 0.68 * saturate(D.w) + 0.35 * saturate(-D.w);
      c.rgb *= wall;
      grey *= wall;
      c.rgb = lerp(c.rgb,
                   lerp(grey, c.rgb, lerp(0.7, 0.4, A.w * bare)) *
                       lerp(lerp(float3(0.88, 0.70, 0.62), human > 0.5 ? float3(0.52, 0.34, 0.39) : float3(0.44, 0.37, 0.32), smoothstep(0.20, 0.75, A.w)),
                            float3(0.50, 0.46, 0.44), cloth),
                   saturate(A.w * 1.15) * (1 - plate));
      soaked *= 1 - plate * 0.75;
      // white fur full of blood is not bright red
      float full = grey / (1 + 1.1 * grey / max(dot(lit, kLight), 0.05));
      c.rgb =
          lerp(c.rgb,
               lerp(full, c.rgb * full / max(grey, 0.001), 0.30) * lerp(float3(0.54, 0.13, 0.11), float3(0.50, 0.16, 0.135), cloth) +
                   level_ * float3(0.090, 0.005, 0.004) * (0.25 + 1.6 * saturate(grey / max(dot(lit, kLight), 0.02) * 1.6)) * smoothstep(0.55, 0.95, soaked) +
                   lit * wet * 0.05,
               soaked * 0.94);
      // the edge: skin that was pulled up, cloth that is frayed, a bright scratch in metal
      float3 torn = lerp(lerp(float3(0.40, 0.21, 0.15) * level_, grey * float3(1.25, 0.95, 0.80), human > 0.5 ? 0.25 : 0.55), grey * 0.9, cloth);
      c.rgb = lerp(c.rgb, lerp(torn, grey * 1.7 + lit * 0.05, plate), A.y * lerp(0.85, 0.6, cloth));
      // muscle in strokes along the cut, and black red at the bottom. Below cloth it begins deeper, below plate hardly ever
      float open_ = smoothstep(lerp(0.02, 0.10, cloth) + plate * 0.55, lerp(0.22, 0.34, cloth) + plate * 0.60, A.x), bottom = smoothstep(0.45, 1.0, A.x);
      float3 meat = lerp(float3(0.52, 0.085, 0.062), float3(0.115, 0.014, 0.012), bottom) * (0.50 + 1.05 * C.y);
      meat = lerp(meat, float3(0.030, 0.012, 0.010), cloth * (1 - D.x) * (1 - smoothstep(0.22, 0.42, A.x)));
      meat = lerp(meat, float3(0.52, 0.33, 0.20) * (0.7 + 0.5 * C.y), smoothstep(0.62, 0.36, A.x) * 0.75 * (1 - D.x) * step(human * cloth, 0.5));
      meat = lerp(meat, float3(0.56, 0.34, 0.22) * (0.6 + 0.5 * C.y), C.z * 0.9);
      c.rgb = lerp(c.rgb, meat * level_ * (0.45 + shade) + lit * wet * 0.10 * (1 - bottom), open_);
    }
    // burns: mostly dark. Skin gets raw, cloth only gets holes
    // blood in the sun is bright, but it does not glow
    c.rgb /= lerp(1, max(c.r / max(dot(lit, kLight) * 0.40, 0.03), 1), saturate(A.x + 1 - A.z));
    // trousers are brown too, but not as rich as skin
    float raw_ = bare * (human > 0.5 ? smoothstep(0.40, 0.52, rich) : 1);
    c.rgb = lerp(c.rgb, grey, B.x * 0.8 * (1 - raw_));
    c.rgb *= lerp(1, lerp(float3(0.34, 0.33, 0.32), float3(0.44, 0.35, 0.28), raw_), B.x * (1 - 0.4 * plate));
    c.rgb = lerp(c.rgb,
                 lerp(grey, c.rgb, 0.5) * lerp(float3(0.70, 0.30, 0.25), float3(0.62, 0.40, 0.32), saturate(B.x * 1.3)) +
                     level_ * lerp(float3(0.300, 0.070, 0.042), float3(0.190, 0.068, 0.042), saturate(B.x * 1.3)) + lit * wet * 0.10,
                 B.z * 0.9 * raw_ * (BodySet.z > 0.5 ? 0 : 1));
    c.rgb = lerp(c.rgb, grey * float3(0.30, 0.265, 0.24) + lit * float3(0.013, 0.011, 0.010), B.y * 0.90 * lerp(0.6, 1, saturate(raw_ + D.y)));
    c.rgb = lerp(c.rgb, lerp(float3(0.25, 0.120, 0.082), float3(0.045, 0.030, 0.026), saturate(B.y * 1.2)) * level_ + lit * wet * 0.06,
                 D.y * (1 - raw_) * (1 - plate) * human * 0.92);
    c.rgb = lerp(c.rgb, grey * 0.60 + level_ * 0.095, D.z * 0.75 * human * (1 - raw_));
    c.rgb += float3(1.0, 0.30, 0.04) * B.w * 0.9 +
             lerp(float3(0.20, 0.42, 0.80), float3(0.90, 0.97, 1.0), C.w * C.w) * C.w * (0.35 + 1.1 * step(0.5, frac(sin(floor(Above.w * 14)) * 43.7)));
    // Frost: everything near it is pale and stiff, the blood too. The ice of the game lies over it, thick near the split
    [branch] if (C.x > 0.01) {
      float t = ice, now_ = dot(c.rgb, kLight), strokes = saturate(now_ / max(dot(lit, kLight), 0.02) * 2.2);
      float cover = saturate(C.x * (0.50 + 0.35 * t + 0.35 * strokes)) * (1 - 0.55 * saturate(soaked * 1.2)) * (1 - 0.8 * saturate(A.x * 2));
      c.rgb = lerp(c.rgb, now_ * float3(0.93, 0.97, 1.02), C.x * 0.65);
      // the light of the game's own ice
      c.rgb = lerp(c.rgb, (now_ * 0.75 + 0.22 * lit) * float3(0.87, 0.93, 0.98) * (0.35 + 0.65 * t), cover * 0.62);
      // the torn flesh is frozen as well: dark, dull and red brown, never black
      c.rgb = lerp(
          c.rgb,
          lerp(float3(0.235, 0.072, 0.072), float3(0.17, 0.048, 0.054), saturate(A.x * 1.5)) * lerp(level_, lit, 0.4) * (0.45 + 0.6 * C.y + 0.35 * strokes),
          D.x * 0.88);
      // the tips of the torn skin are white
      c.rgb = lerp(c.rgb, float3(0.33, 0.36, 0.39) * lit * (0.6 + 0.4 * t), A.y * D.x * 0.5);
    }
  }
#ifdef GBUFFER
  // GD3D11 leaves the shaded side of a body almost black, and then nobody can see who fights. Dark cloth gets the most, and only near the eye
  c.rgb = lerp(c.rgb * 1.10 + 0.022 * (1 - saturate(A.x * 2)), c.rgb, smoothstep(900, 1500, length(p)));
  return float4(saturate(c.rgb), 1);
#endif
  c.rgb = lerp(saturate(c.rgb), FogColor.rgb, FogColor.a * FogKept(FogRange.z > 0.5 ? length(p) : p.z, FogRange.x, FogRange.y));
  return c;
}

float4 PS_Body(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float3 round_ : TEXCOORD2) : COLOR {
  return BodyOf(light, uv, p, round_, true);
}
float4 PS_Skin(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float3 round_ : TEXCOORD2) : COLOR {
  return BodyOf(light, uv, p, round_, false);
}

// a limb that was cut off
float4 PS_Piece(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float3 round_ : TEXCOORD2, float4 more : TEXCOORD3, float cap : TEXCOORD4)
    : COLOR {
  // the cut face has its place in cm, and no picture
  float4 c = ReliefColor(light, cap > 0.5 ? uv * 0.004 : uv, p, round_, true, true);
  float rough = Noises(uv * 5).x, grey = dot(c.rgb, kLight);
  // skin that is soaked at the cut
  float soaked = 0.78 * smoothstep(0.18, 0.62, more.w * (1 + (rough - 0.5) * 1.2 + (Noises(uv * 31).y - 0.5) * 1.5));
  float3 skin = lerp(c.rgb, lerp(grey, c.rgb, 0.4) * float3(0.92, 0.24, 0.19) + light.rgb * float3(0.030, 0.004, 0.003), soaked);
  // yellow fur that is only half wet is brown, not orange
  {
    float half_ = saturate(soaked * (0.78 - soaked) * 6.5);
    skin = lerp(skin, dot(skin, kLight) * float3(1.35, 0.92, 0.62), half_ * 0.6) * (1 - 0.30 * half_);
  }
  // The face of the cut, uv in cm from its middle: strands of muscle, one bone that is not in the middle, a dark rim that is not even
  float far_ = length(uv), torn = Noises(uv / 7 + 3.1).x - 0.5,
        fine = saturate(Noises(uv / 5).x * 0.6 + Noises(uv / 1.8).x * 0.7 * smoothstep(900, 250, length(p)) - 0.12),
        strand = Noises(float2(atan2(uv.y, uv.x) * 1.7, far_ / 5)).y;
  float bone = smoothstep(0.03, -0.03, length(uv / max(cap, 1) - float2(0.04, 0.27)) - 0.15 * (1 + 2.6 * torn + 0.8 * (fine - 0.5))),
        pit = smoothstep(0.03, -0.02, length(uv / max(cap, 1) - float2(0.04, 0.27)) - 0.06 * (1 + 0.5 * torn));
  float3 meat = lerp(float3(0.13, 0.028, 0.025), float3(0.30, 0.074, 0.060), saturate((fine * 0.95 + strand * 0.35 - 0.15 + torn * 0.8 - 0.45) * 1.5 + 0.45));
  meat *= lerp(0.58, 1, smoothstep(0.0, 0.17, more.w + torn * 0.10));
  meat = lerp(meat, lerp(float3(0.31, 0.21, 0.145) * (0.7 + 0.5 * fine), float3(0.20, 0.10, 0.07), pit * fine), bone * 0.75);
  // below the skin a pale ring, and under the bone the windpipe
  float ring_ = smoothstep(0.13, 0.19, more.w + torn * 0.05) * smoothstep(0.36, 0.27, more.w + torn * 0.08),
        pipe = length((uv / max(cap, 1) - float2(-0.03, -0.24)) * float2(1, 1.25));
  meat = lerp(meat, float3(0.40, 0.20, 0.145) * (0.65 + 0.6 * fine), ring_ * 0.70);
  meat = lerp(meat, float3(0.36, 0.17, 0.14) * (0.7 + 0.5 * fine), smoothstep(0.17, 0.145, pipe + torn * 0.03) * 0.85);
  meat = lerp(meat, float3(0.035, 0.008, 0.008), smoothstep(0.125, 0.095, pipe + torn * 0.03));
  // blood is dark, but never black
  meat = max(meat, float3(0.085, 0.018, 0.015));
  meat *= light.rgb;
#ifdef GBUFFER
  skin *= 1.20;
  meat *= 1.30;
#else
  meat *= 0.80;
#endif
  return float4(lerp(skin, meat, step(0.5, cap)), 1);
}

// Broken slabs of ice that stick in a frozen wound. uv: cm around it and above the skin. more.w: its random number. light.a: how light the body is
float4 PS_Crystal(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float3 round_ : TEXCOORD2, float4 more : TEXCOORD3) : COLOR {
  float3 v = normalize(p), n = normalize(round_);
  if (dot(n, v) > 0) n = -n;
  // the shaft of an arrow and its feathers. uv.x > 1: a feather
  [branch] if (more.w > 0.99) {
    float3 wood = uv.x > 1 ? float3(0.46, 0.43, 0.38) * (0.75 + 0.25 * step(0.5, frac(uv.y * 0.9)))
                           : float3(0.30, 0.20, 0.115) * (0.8 + 0.4 * Noises(float2(uv.x * 3, uv.y * 0.12)).x);
    wood = lerp(wood, float3(0.17, 0.02, 0.016), saturate(2.5 - uv.y) * 0.8);
    return float4(saturate(wood * light.rgb * (0.95 + 0.25 * dot(n, ReliefUp.xyz) + 0.3 * saturate(dot(n, ReliefSun.xyz)) * ReliefSun.w)), 1);
  }
  float dot_ = max(length(ddx(p)), length(ddy(p))), t = IceOf(uv * float2(5, 1) + more.w * 90, max(log2(max(dot_ * 15, 1)), 1.5)),
        spot = Grain(uv * float2(0.8, 0.16) + more.w * 37), side = min(frac(uv.x), 1 - frac(uv.x));
  float3 c = lerp(float3(0.44, 0.52, 0.62), float3(0.74, 0.84, 0.96), saturate((t - 1) * 1.3 + 0.45 + (spot - 0.5) * 0.8));
  // worn, pale edges between the planes
  c = lerp(c, float3(0.72, 0.79, 0.82), smoothstep(0.20, 0.0, side + (spot - 0.5) * 0.25) * 0.35);
  // blood has frozen into the foot of it
  c = lerp(c, c * float3(0.62, 0.24, 0.23), saturate((1.3 - uv.y + (spot - 0.5) * 1.6) * 0.8) * 0.8);
#ifdef GBUFFER
  SolidNormal = n;
  SolidLight = light.g;
  SolidGloss = float2(0.6, 40);
  return float4(saturate(c), 0.95 * smoothstep(-0.3, 1.5, uv.y + (Fleck(p.xy * 0.55) - 0.5) * 1.8));
#endif
  float sun = saturate(dot(n, ReliefSun.xyz)) * ReliefSun.w;
  c *= light.rgb * (1.0 + 0.20 * dot(n, ReliefUp.xyz) + 0.22 * sun);
  c += light.rgb * (pow(1 - saturate(-dot(n, v)), 3) * 0.05 + pow(saturate(dot(reflect(v, n), ReliefSun.xyz)), 14) * ReliefSun.w * 0.14 * saturate(t));
  // it has no edge where it goes into the body: rime and frozen blood hide that
  return float4(saturate(c), 0.95 * smoothstep(-0.3, 1.5, uv.y + (Fleck(p.xy * 0.55) - 0.5) * 1.8));
}

// made anew: 1
#ifdef VERTEX
// ================================================================ plants of the game
// the place of the root, w: height, 0 = leaves that are a part of the world, and nobody knows of which tree
float4 PlantAt : register(c150);
// strength of the wind, how far leaves move, 1 = a tree, 1 = leaves and 0 = wood
float4 PlantHow : register(c151);
// from the plant to the camera, and to the screen
float4 PlantView[3] : register(c152);
float4 PlantScreen[4] : register(c155);
float4 PlantDark : register(c159);
// direction and kind (1 = a direction, 0 = a place, -1 = none), color and range, how it fades
float4 PlantLight[12] : register(c160);
float3 Blown(float3 w) {
  // a tree moves as one: the gust and the rhythm are those of its root. Leaves of the world itself have no root that is known, there both change
  // so slowly from place to place that a crown has nearly the same
  bool tree = PlantHow.z > 0.5, rooted = PlantAt.w > 0;
  float2 stands = tree ? (rooted ? PlantAt.xz : w.xz * 0.3) : w.xz;
  float t = Above.w, g = Gust(stands) * PlantHow.x, more = 1 + saturate((length(w - float3(World[0].w, World[1].w, World[2].w)) - 2200) / 3500) * 0.8;
  float3 way = float3(kWind.x, 0, kWind.y), across = float3(-kWind.y, 0, kWind.x);
  // Branches: what is close together moves together. The rhythm is the same everywhere and only its beginning differs a little from place to
  // place: with a rhythm of its own for each leaf, neighbours would drift apart, and the crown would breathe
  float part = InSpace(w / 950), other = InSpace(w.zyx / 800 + 19), front = dot(stands, kWind) * 0.0021;
  // when one side of a crown goes left while the other goes right, it breathes
  if (tree) {
    part = 0.5 + (part - 0.5) * 0.16;
    other = 0.5 + (other - 0.5) * 0.25;
  }
  float slow = sin(t * 1.35 - front + part * 3.2) * 0.75 + sin(t * 2.17 - front * 1.6 + part * 4) * 0.25, quick = sin(t * 2.73 - front * 1.3 + other * 3.6);
  // leaves tremble
  float3 leaf = float3(sin(t * 9.1 + dot(w, float3(0.021, 0.017, 0.019))), 0.4 * sin(t * 10.7 + dot(w, float3(0.015, 0.024, 0.020))),
                       sin(t * 9.9 + dot(w, float3(0.018, 0.020, 0.016))));
  float3 move = 0;
  if (PlantHow.z > 0.5) {
    float out_ = 1, high = 0;
    if (PlantAt.w > 0) {
      high = max(w.y - PlantAt.y, 0);
      // Wood only sways as a whole, all around by the same way at the same height. With the way of the leaves, one side of a trunk went further than
      // the other, and it got thicker and thinner. Leaves near the trunk, or on one picture with it, stay with it as well
      out_ = PlantHow.w > 0.5 ? saturate((length(w.xz - PlantAt.xz) - 90) / 260) * saturate(high / 250) : 0;
      // the trunk: leans with the gust, and swings back
      float bend = high / 1000, lean = 4 * g + 2.5 * g * sin(t * 1.1 + PlantAt.x * 0.01);
      move += way * lean * bend * bend * 1.6;
    }
    move += (way * (0.55 + slow) * 9 + across * quick * 2.5 + float3(0, slow * 0.5, 0)) * g * out_ * more * PlantHow.y;
    move += leaf * 0.9 * (0.3 + 0.7 * g) * saturate(out_ * 2) * PlantHow.y;
  } else {
    // bushes, ferns, reeds: the higher, the more. They stand on the ground
    float high = saturate((w.y - PlantAt.y) / max(PlantAt.w, 1)), much = high * high * min(PlantAt.w, 260);
    move += (way * (0.55 * g + 0.40 * g * slow) + across * 0.20 * g * quick) * much * 0.17 * PlantHow.y + leaf * 0.9 * high * (0.3 + g) * PlantHow.y;
    move.y -= length(move.xz) * 0.22 * high;
    // whoever goes through pushes them aside
    [unroll] for (int i = 0; i < 8; i++) {
      float2 d = w.xz - Feet[i].xz;
      float l = length(d), reach = Feet[i].w * 1.35 + 25, near_ = Feet[i].w > 1 ? saturate(1 - l / reach) * step(abs(w.y - Feet[i].y - 90), 170) : 0;
      move.xz += d / max(l, 1) * near_ * high * 46;
      move.y -= near_ * high * 14;
    }
  }
  return move;
}
// how thick the leaves are around here. A crown is made of masses of leaves with air between them
float Leaves(float3 w) { return InSpace(w / 330) * 0.68 + InSpace(w.zxy / 125 + 5) * 0.32; }
void Plant(float3 at, out float4 o, out float3 p, out float4 mass) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w);
  p = float3(dot(PlantView[0], float4(at, 1)), dot(PlantView[1], float4(at, 1)), dot(PlantView[2], float4(at, 1)));
  float3 w = ToWorld(p) + eye, sun = normalize(ToWorld(SunWay.xyz) + float3(0, 0.0001, 0));
  // less leaves towards the sun: it shines on them. + 1: 0 means that nobody has filled this in
  float here = Leaves(w);
  mass = float4(1 + saturate(0.5 + (here - Leaves(w + sun * 135)) * 2.3), saturate(0.5 + (here - Leaves(w + float3(0, 130, 0))) * 2.3), here, 0);
  p = FromWorld(w + Blown(w) - eye);
  // what hangs on a wall has to stay in front of it
  if (PlantHow.y < 0.5) p *= 1 - 11 / max(length(p), 40);
  float4 v = float4(p, 1);
  o = float4(dot(PlantScreen[0], v), dot(PlantScreen[1], v), dot(PlantScreen[2], v), dot(PlantScreen[3], v));
}
// things that stand in the world: with a direction for each corner, and the light of Direct3D
void VS_Plant(float4 at : POSITION, float3 turned : NORMAL, float2 u : TEXCOORD0, out float4 o : POSITION, out float4 light : COLOR0, out float2 uv : TEXCOORD0,
              out float3 p : TEXCOORD1, out float3 n : TEXCOORD2, out float4 mass : TEXCOORD3) {
  Plant(at.xyz, o, p, mass);
  n = normalize(float3(dot(PlantView[0].xyz, turned), dot(PlantView[1].xyz, turned), dot(PlantView[2].xyz, turned)));
  float3 sum = PlantDark.rgb;
  [unroll] for (int i = 0; i < 4; i++) {
    float4 a = PlantLight[i * 3], b = PlantLight[i * 3 + 1], c = PlantLight[i * 3 + 2];
    float3 to = a.w > 0.5 ? -a.xyz : a.xyz - p;
    float l = max(length(to), 0.01), fade = a.w > 0.5 ? 1 : a.w > -0.5 ? step(l, b.w) / max(c.x + c.y * l + c.z * l * l, 0.0001) : 0;
    float d = dot(n, to / l);
    // a leaf lets light through: its back is not black
    sum += b.rgb * fade * lerp(max(d, 0), 0.38 + 0.42 * max(d, 0) + 0.16 * abs(d), PlantHow.w);
  }
  light = float4(max(saturate(sum), GrassLight[1].rgb * (PlantHow.z > 0.5 ? 0.38 : 0.62)), PlantDark.w);
  uv = u;
}
// leaves of the world itself: their light is in the corners
void VS_WorldLeaf(float4 at : POSITION, float4 color : COLOR0, float2 u : TEXCOORD0, out float4 o : POSITION, out float4 light : COLOR0,
                  out float2 uv : TEXCOORD0, out float3 p : TEXCOORD1, out float3 n : TEXCOORD2, out float4 mass : TEXCOORD3) {
  Plant(at.xyz, o, p, mass);
  n = 0;
  light = float4(max(color.rgb, GrassLight[1].rgb * 0.40), color.a);
  uv = u;
}
#endif

// Leaves and grasses of the game, everything with holes. The sun behind them shines through
float4 PS_Leaf(float4 light : COLOR0, float2 uv : TEXCOORD0, float3 p : TEXCOORD1, float4 mass : TEXCOORD3, float2 at : VPOS) : COLOR {
  float4 c = tex2D(Picture, uv);
  // a card that is seen from its edge is a smear
  float3 card = cross(ddx(p), ddy(p));
  float facing = abs(dot(card, p)) / max(length(card) * length(p), 1e-9);
  float3 v = normalize(p), base = c.rgb * light.rgb;
  // only what is green or yellow, not chains and fences
  float leaf = saturate((c.g - max(c.b, c.r * 0.80)) * 9), to = saturate(dot(v, ReliefSun.xyz));
  base *= 1 + leaf * ReliefSun.w * (0.10 + 0.70 * to * to * to) * float3(1.04, 1.08, 0.86);
  base = lerp(base, dot(base, kLight), 0.20 * leaf);
  // even needles in the shade get some light from the sky
  if (mass.x > 0.5) base = max(base, c.rgb * dot(light.rgb, kLight) * 0.55 + c.rgb * 0.05);
  if (mass.x > 0.5) {
    // masses of leaves: bright where the sun gets to them, dark behind each other and below
    float lit = mass.x - 1, day = saturate(ReliefSun.w * 1.5);
    base *= lerp(1, lerp(lerp(0.76, 1.24, lit), lerp(0.60, 1.85, lit), day) * lerp(0.78, 1.22, mass.y), leaf);
    base *= lerp(1, lerp(float3(0.90, 1.0, 1.06), float3(1.12, 1.04, 0.82), lit), leaf * day);
    c.a *= lerp(1, smoothstep(0.10, 0.30, facing), saturate(length(p) / 300) * leaf);
  }
  base = saturate(base);
  float fogged = FogColor.a * FogKept(FogRange.z > 0.5 ? length(p) : p.z, FogRange.x, FogRange.y);
  // FogColor.a * FogKept(FogRange.z > 0.5 ? length(p) : p.z, FogRange.x, FogRange.y));
  // A crown is a ball of leaves and no wallpaper: dark inside and below, bright where the sun gets to it. And no tree has the color of the next
  [branch] if (Crown.w > 0) {
    float3 o = p - Crown.xyz;
    float far_ = length(o), r = saturate(far_ / Crown.w), day = saturate(ReliefSun.w * 1.5);
    o /= max(far_, 1);
    float turned = saturate(dot(o, ReliefSun.xyz) * 0.6 + 0.4), below = saturate(-dot(o, ReliefUp.xyz));
    base *= lerp(1, lerp(0.66, 1.18, r * r) * lerp(1, lerp(0.70, 1.32, turned), day) * lerp(1, 0.78, below), 0.4 + 0.6 * leaf);
    base *= lerp(1, lerp(float3(1.10, 0.98, 0.90), float3(0.90, 1.02, 1.00), CrownOwn.x), leaf);
  }
  base = lerp(saturate(base), FogColor.rgb, fogged);
  // the game cuts at one value of alpha. With noise around it, and the mean of many pictures, the edge gets soft
  return float4(base, saturate(c.a * light.a + (Even(at) - 0.5) * 0.45 * Frame.y * Detail.z));
}

// Walls of caves and houses have a map with their light. Its coordinates come first, and the light that moves is added to it
sampler LightMap : register(s2);
float4 PS_ReliefLit(float4 light : COLOR0, float2 lit : TEXCOORD0, float2 uv : TEXCOORD1, float3 p : TEXCOORD2) : COLOR {
  float4 all = float4(saturate(tex2D(LightMap, lit).rgb + light.rgb), 1);
  float4 c = ReliefColor(all, uv, p, 0, true, false);
  c.rgb = lerp(saturate(c.rgb), FogColor.rgb, FogColor.a * FogKept(FogRange.z > 0.5 ? length(p) : p.z, FogRange.x, FogRange.y));
  return float4(c.rgb, 1);
}

float4 PS_Shade(float2 t : TEXCOORD0) : COLOR { return float4(tex2D(Picture, t).aaa * 0.7 + tex2D(Picture, t).rgb, 1); }

// Little things that shine. x: which kind, y: how strong, z: size of a pixel
float4 SparkSet : register(c49);
float4 SparkKind : register(c66);
float Sin01(float a) { return 0.5 + 0.5 * sin(a); }
void VS_Spark(float2 k : POSITION, float4 seed : TEXCOORD0, float3 root : TEXCOORD1, out float4 o : POSITION, out float4 t : TEXCOORD0,
              out float4 color : TEXCOORD1, out float4 at : TEXCOORD2) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w), p = 0, w = 0;
  float time = Above.w, size = 0;
  color = 0;
  if (SparkSet.x < 0.5) {
    // each card belongs to one lamp. A flame sends sparks up, magic has glitter around it
    float which = floor(seed.x * 12);
    float4 lamp = 0, shine = 0;
    for (int i = 0; i < 12; i++) {
      float is = i == which;
      lamp += Lamp[i] * is;
      shine += LampColor[i] * is;
    }
    float there = which < Light.z && shine.a > 0.05, fire = lamp.w > 0;
    lamp.w = abs(lamp.w);
    float own = frac(seed.x * 12);
    if (fire > 0.5) {
      float life = frac(time * (0.22 + 0.25 * seed.y) + seed.z), big = saturate(lamp.w / 850) * (lamp.w < 700 ? 0.6 : 1);
      float turn = seed.w * 6.28 + time * (1.5 + 2 * own) + life * 5, out_ = (5 + 24 * life * (0.4 + own)) * big;
      w = float3(cos(turn) * out_ + 13 * sin(time * 0.7 + seed.y * 9) * life, -38 * big + life * (60 + 95 * own) * big, sin(turn) * out_);
      size = (0.55 + 0.75 * seed.y) * (1 - life * 0.6);
      // yellow, then red, then gone. Not every spark is there all the time
      color.rgb = lerp(float3(1.0, 0.72, 0.30), float3(1.0, 0.22, 0.04), saturate(life * 1.5)) * smoothstep(0, 0.08, life) * (1 - smoothstep(0.55, 1, life));
      color.rgb *= (0.55 + 0.45 * sin(time * 23 + seed.w * 60)) * step(own, (0.15 + 0.40 * big) * lerp(0.4, 1, Night())) * step(0.3, big) * 1.7;
    } else {
      float turn = seed.w * 6.28 + time * (0.35 + 0.5 * own) * (seed.y > 0.5 ? 1 : -1), high = (seed.z - 0.5) * 2;
      float far_ = (12 + 75 * seed.y) * (0.75 + 0.25 * sin(time * 0.8 + seed.z * 20));
      w = float3(cos(turn) * far_, high * 55 + 9 * sin(time * 1.1 + seed.x * 80), sin(turn) * far_);
      size = 0.5 + 0.6 * own;
      color.rgb = shine.rgb / max(max(shine.r, shine.g), max(shine.b, 0.01)) * pow(Sin01(time * (2 + 3 * own) + seed.w * 40), 3) * 1.1;
      color.rgb = lerp(color.rgb, max(color.r, max(color.g, color.b)), 0.25);
    }
    color.rgb *= there * SparkSet.y * saturate(shine.a * 1.5) * saturate(1.6 - lamp.z / 1600);
    p = lamp.xyz + FromWorld(w);
  } else if (SparkSet.x < 1.5) {
    // dust fills a box around the camera that moves along without being seen: what leaves on one side comes back on the other
    float3 box = float3(760, 460, 760), drift = float3(6 * time + 14 * sin(time * 0.21 + seed.w * 6), -2.2 * time + 10 * sin(time * 0.33 + seed.x * 6),
                                                       4 * time + 14 * sin(time * 0.17 + seed.y * 6));
    w = (frac(seed.xyz + (drift - eye) / box) - 0.5) * box;
    p = FromWorld(w);
    float3 lit = 0;
    for (int i = 0; i < 12; i++) {
      float l = length(Lamp[i].xyz - p), near = saturate(1 - l / max(Lamp[i].w * 0.95, 1));
      lit += LampColor[i].rgb * (i < Light.z) * saturate(LampColor[i].a * 2) * near * near;
    }
    size = 0.22 + 0.30 * seed.w;
    // a grain turns, and flashes when its flat side looks here
    float flash = 0.30 + 0.9 * pow(Sin01(time * (0.9 + 1.7 * seed.w) + seed.z * 50), 6),
          rim = saturate((0.5 - max(abs(w.x) / box.x, abs(w.z) / box.z)) * 8) * saturate((0.5 - abs(w.y) / box.y) * 8);
    color.rgb = lit * flash * rim * saturate((p.z - 25) / 40) * SparkSet.y * 2.6;
    // sunbeams: how much sun there is the pixel finds out
    float to = saturate(dot(normalize(p), SunWay.xyz));
    color.a = flash * rim * saturate((p.z - 25) / 40) * SparkSet.y * (0.10 + 0.9 * to * to * to) * 0.55;
  } else {
    // each firefly has a place on the ground of the forest and stays close to it, high enough for a slope
    float2 way = float2(sin(time * 0.31 + seed.x * 40) * 34 + sin(time * 0.83 + seed.y * 30) * 14,
                        cos(time * 0.27 + seed.z * 40) * 34 + cos(time * 0.71 + seed.w * 30) * 14);
    w = root + float3(way.x, 70 + 120 * seed.z + 12 * sin(time * 0.9 + seed.w * 20), way.y) - eye;
    p = FromWorld(w);
    float blink = pow(Sin01(time * (0.8 + 0.7 * seed.w) + seed.x * 60), 2) * saturate((3000 - length(w)) / 600);
    color.rgb = float3(0.72, 1.0, 0.30) * blink * SparkSet.y;
    size = SparkSet.x < 2.5 ? 130 : 1.6;
  }
  // never smaller than a pixel: less bright instead
  float pixel = p.z * View.w * SparkSet.z * 0.75, wide = max(size, pixel);
  float thin = size / wide;
  color *= thin * thin * 0.6 + thin * 0.4;
  // room for the halo
  float grow = SparkSet.x < 1.5 ? 4 : SparkSet.x < 2.5 ? 1 : 11;
  float gone = p.z < 12 || color.r + color.g + color.b + color.a < 0.004;
  p.xy += k * wide * grow;
  o = gone ? float4(0, 0, -2, 1) : float4(p.x / View.z, p.y / View.w, p.z * 0.5, p.z);
  t = float4(k, grow, size);
  at = float4(p, 0);
}
float4 PS_Spark(float4 t : TEXCOORD0, float4 color : TEXCOORD1, float4 at : TEXCOORD2) : COLOR {
  float2 s = OnScreen(at.xyz);
  float d = Raw(s), z = Sky(d) ? 1e6 : Far(d);
  float r = length(t.xy);
  clip(1 - r);
  [branch] if (SparkKind.x > 1.5 && SparkKind.x < 2.5) {
    // the light of a firefly on the ground: by the way from the place there to the firefly
    float3 there = Place(s, min(z, 1e5)), mid = float3(at.xy - t.xy * t.w, at.z);
    float near = saturate(1 - length(there - mid) / t.w);
    return float4(color.rgb * near * near * 5, 0);
  }
  // behind something: gone, and softly
  float seen = saturate((z - at.z) / 6);
  float core = saturate(1.35 - r * t.z), halo = pow(1 - r, 3) * 0.22;
  // a firefly glows, it does not only shine
  if (SparkKind.x > 2.5) halo = pow(1 - r, 3) * 0.5;
  float3 c = color.rgb;
  [branch] if (SparkKind.x > 0.5 && SparkKind.x < 1.5 && color.a > 0.002 && ShadowSet.x > 0) {
    // dust in the sun, but not in the shade
    float4 w = float4(ToWorld(at.xyz) + float3(World[0].w, World[1].w, World[2].w), 1);
    float3 m = float3(dot(ShadowNear[0], w), dot(ShadowNear[1], w), dot(ShadowNear[2], w));
    float sun = step(m.z - 0.0003, tex2Dlod(NearMap, float4(m.x * 0.5 + 0.5, 0.5 - m.y * 0.5, 0, 0)).r) * (max(abs(m.x), abs(m.y)) < 1);
    c += SunColor.rgb * color.a * sun * saturate(ShadowSet.x);
  }
  return float4(c * (core * core + halo) * seen, 0);
}

// Light in the air. How much of a lamp's light the dust along the look sends to the eye can be written down exactly, without steps:
// the look goes past the lamp, and the closer it gets, the more there is. It ends where the wall is, so pillars stand in front of the glow
float4 PS_Air(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t);
  float3 way = Place(t, 1);
  float far_ = (Sky(d) ? 30000 : Far(d)) * length(way), time = Above.w;
  way = normalize(way);
  float3 sum = 0;
  float heat = 0;
  for (int i = 0; i < 12; i++) {
    [branch] if (i >= Light.z) break;
    float3 to = Lamp[i].xyz;
    float reach = Lamp[i].w * 1.25, along = dot(to, way), past = sqrt(max(dot(to, to) - along * along, 0));
    // hot air rises above fires: a column that gets wider
    [branch] if (LampColor[i].a > 0.05 && LampColor[i].r > LampColor[i].b * 2 && Lamp[i].w > 450 && along > 40 && far_ > along - 20) {
      float3 from_ = ToWorld(way * along - to);
      float up = from_.y + 25, wide = length(from_.xz) / (22 + max(up, 0) * 0.16);
      heat += exp(-wide * wide) * smoothstep(0, 25, up) * (1 - smoothstep(60, 190, up)) * LampColor[i].a * saturate(260 / along) * smoothstep(120, 320, along);
    }
    [branch] if (past < reach && LampColor[i].a > 0.01) {
      // only the part of the way that is within reach of the lamp
      float half_ = sqrt(reach * reach - past * past), from = max(along - half_, 0), end = min(along + half_, far_);
      [branch] if (end > from) {
        float h = past + 38, much = (atan((end - along) / h) - atan((from - along) / h)) / h, rim = 1 - past / reach;
        // smoke and dust are not even, and rise slowly
        float3 a = ToWorld(way * lerp(from, end, 0.35)) + float3(World[0].w, World[1].w, World[2].w),
               b = ToWorld(way * lerp(from, end, 0.70)) + float3(World[0].w, World[1].w, World[2].w);
        float dust = Noises(float2(a.x + a.z * 0.6, a.y - time * 13) / 85).x * 0.5 + Noises(float2(b.z - b.x * 0.5, b.y - time * 9) / 48 + 7.3).x * 0.3 +
                     Noises(float2(b.x - b.z * 0.3, a.y - time * 17) / 23 + 3.1).x * 0.2;
        sum += LampColor[i].rgb * LampColor[i].a * much * rim * rim * (0.35 + 1.3 * dust);
      }
    }
  }
  // Beams of the sun: the look goes through the air in steps, and each step asks the shadow maps whether the sun gets there
  float3 beams = 0;
  // away from the sun there are none
  [branch] if (ShadowSet.x > 0 && ShadowSet.y > 0 && dot(way, SunWay.xyz) > -0.15) {
    float3 eye = float3(World[0].w, World[1].w, World[2].w), w = ToWorld(way);
    float end = min(far_, 5200), seen = 0, full = 0, turn = Even(t / Pixel.xy), steps = floor(12 + 12 * saturate(end / 2500));
    for (int k = 0; k < 24; k++) {
      [branch] if (k >= steps) break;
      // close together near the camera
      float s = (k + turn) / steps, at = end * s * s, step_ = end * (2 * s) / steps;
      float4 q = float4(eye + w * at, 1);
      float3 m = float3(dot(ShadowNear[0], q), dot(ShadowNear[1], q), dot(ShadowNear[2], q));
      float open;
      [branch] if (max(abs(m.x), abs(m.y)) < 0.98) open = step(m.z - 0.0004, tex2Dlod(NearMap, float4(m.x * 0.5 + 0.5, 0.5 - m.y * 0.5, 0, 0)).r);
      else {
        float3 f = float3(dot(ShadowFar[0], q), dot(ShadowFar[1], q), dot(ShadowFar[2], q));
        open = max(abs(f.x), abs(f.y)) < 0.98 ? step(f.z - 0.0010, tex2Dlod(FarMap, float4(f.x * 0.5 + 0.5, 0.5 - f.y * 0.5, 0, 0)).r) : 1;
      }
      // the air is thicker near the ground and never even
      float thick =
          (0.35 + 0.65 * exp(-max(q.y - Weather.w, 0) / 700)) * (0.80 + 0.40 * Noises(float2(q.x + q.y * 0.7, q.z - q.y * 0.4) / 420 + time * 0.012).x);
      float part = thick * step_ * exp(-at / 4200);
      full += part;
      seen += open * part;
    }
    // forward: most of the light goes on in the direction that it had
    float to = dot(way, SunWay.xyz), g = 0.74, phase = (1 - g * g) / pow(max(1 + g * g - 2 * g * to, 0.01), 1.5) * 0.25;
    beams = lerp(dot(SunColor.rgb, kLight), SunColor.rgb, 0.6) * seen / 5200 * min(phase, 0.55) * 0.55 * smoothstep(-0.15, 0.75, to) *
            lerp(0.10, 1, saturate(4 * seen / max(full, 1) * (1 - seen / max(full, 1)))) * ShadowSet.y * saturate(ShadowSet.x) * (1 - 0.8 * Clouds.y);
  }
  // by day the glow drowns in the light. In rain there is more to shine on
  float day = saturate(dot(Above.rgb, float3(0.4, 0.4, 0.2)) * 2.2) * Rain.w;
  sum *= 9.5 * Inside.y * (1 - 0.95 * day) * (1 + 0.5 * Clouds.y);
  // close to a fire it must not become a wall of light, and a faint yellow would look olive
  float all_ = dot(sum, kLight);
  sum *= lerp(1, float3(0.88, 0.80, 0.70), saturate((sum.r - sum.b * 2) / max(sum.r, 0.0001))) / (1 + 5.0 * all_);
  return float4(sum + beams, saturate(heat));
}

// Fog that lies in valleys and over water, and smoke in rooms. The look goes through it in steps. Each place in it is lit by the sky, by the sun if it gets there,
// by the lamps around and by lightning. rgb: light that it sends, a: how much of what is behind it can still be seen
// height of the low land around here, how thick the fog is above it in cm, how dense, smoke inside
float4 FogSet : register(c92);
float4 PS_Fog(float2 t : TEXCOORD0) : COLOR {
  float d = Raw(t), time = Above.w;
  float3 way = Place(t, 1);
  float long_ = length(way), far_ = (Sky(d) ? 14000 : min(Far(d), 14000)) * long_;
  way /= long_;
  float3 eye = float3(World[0].w, World[1].w, World[2].w), w = ToWorld(way), light = 0;
  float through = 1, turn = Even(t / Pixel.xy), towards = dot(way, SunWay.xyz);
  float phase = 0.16 + 0.95 * pow(saturate(towards * 0.5 + 0.5), 6);
  float end = min(far_, 14000), night = Night();
  float3 sky = lerp(dot(Above.rgb, kLight), Above.rgb, 0.45) * 0.86 + float3(0.030, 0.040, 0.062) * night + float3(0.55, 0.62, 0.80) * Rain.x * Rain.w;
  // which lamps does this look come near to? Mostly none
  float lamps = 0;
  for (int m = 0; m < 6; m++) {
    [branch] if (m >= Light.z) break;
    lamps += step(length(Lamp[m].xyz - way * clamp(dot(Lamp[m].xyz, way), 0, min(end, 3500))), Lamp[m].w * 1.3);
  }
  // in a room the steps would be much smaller than anything that there is to see in the smoke
  float steps = floor(7 + 9 * saturate(end / 2500));
  for (int i = 0; i < 16; i++) {
    [branch] if (i >= steps) break;
    float s = (i + turn) / steps, at = end * s * s, step_ = end * 2 * s / steps;
    float3 q = eye + w * at;
    float over = q.y - FogSet.x;
    float low = exp(-max(over, 0) / FogSet.y) * smoothstep(-900, -200, over);
    float thick = low * FogSet.z + FogSet.w;
    [branch] if (thick > 0.000002) {
      // banks that drift, and folds in them
      float n =
          Noises(float2(q.x + time * 14, q.z + time * 6) / 1350).x * 0.55 + Noises(float2(q.x - q.y * 0.9 + time * 22, q.z + q.y * 0.6) / 430 + 7.7).x * 0.30;
      // the smallest folds are less than one step farther away
      [branch] if (at < 2500) n += Noises(float2(q.x + q.y * 1.3, q.z - q.y + time * 17) / 140 + 3.1).x * 0.15;
      else n += 0.075; thick *= lerp(smoothstep(0.34, 0.74, n) * 1.9, 0.75, saturate(at / 11000));
      float3 lit = sky * lerp(0.35, 1, Rain.w);
      [branch] if (ShadowSet.x > 0) {
        float4 q4 = float4(q, 1);
        float3 m = float3(dot(ShadowNear[0], q4), dot(ShadowNear[1], q4), dot(ShadowNear[2], q4));
        float open;
        [branch] if (max(abs(m.x), abs(m.y)) < 0.98) open = step(m.z - 0.0004, tex2Dlod(NearMap, float4(m.x * 0.5 + 0.5, 0.5 - m.y * 0.5, 0, 0)).r);
        else {
          float3 f = float3(dot(ShadowFar[0], q4), dot(ShadowFar[1], q4), dot(ShadowFar[2], q4));
          open = max(abs(f.x), abs(f.y)) < 0.98 ? step(f.z - 0.0010, tex2Dlod(FarMap, float4(f.x * 0.5 + 0.5, 0.5 - f.y * 0.5, 0, 0)).r) : 1;
        }
        lit += SunColor.rgb * open * phase * saturate(ShadowSet.x) * 1.1;
      }
      [branch] if (lamps > 0 && at < 3500) for (int k = 0; k < 6; k++) {
        [branch] if (k >= Light.z) break;
        float3 v = Lamp[k].xyz - way * at;
        float near = saturate(1 - length(v) / max(Lamp[k].w * 1.3, 1));
        lit += LampColor[k].rgb * near * near * 1.5;
      }
      float part = exp(-thick * step_);
      light += through * (1 - part) * lit;
      through *= part;
    }
    [branch] if (through < 0.03) break;
  }
  // what the fog of the game hides anyway needs no more
  return float4(min(light, 1), through);
}

// A small picture made large, after FidelityFX Super Resolution 1 (AMD, MIT license): twelve pixels around the place, and the filter is drawn out along
// the edge that runs through it. Never brighter or darker than the four nearest pixels
void Along(inout float2 way, inout float sure, float much, float a, float b, float c, float d, float e) {
  // the cross of c: a above, b left, d right, e below
  float dc = d - c, cb = c - b, x = saturate(abs(d - b) / max(max(abs(dc), abs(cb)), 0.0001));
  float ec = e - c, ca = c - a, y = saturate(abs(e - a) / max(max(abs(ec), abs(ca)), 0.0001));
  way += float2(d - b, e - a) * much;
  sure += (x * x + y * y) * much;
}
float4 PS_Larger(float2 t : TEXCOORD0) : COLOR {
  float2 at = t / Pixel.xy - 0.5, base = floor(at), f = at - base;
  float3 c[12];
  float l[12];
  static const float2 kPlace[12] = { float2(0, -1), float2(1, -1), float2(-1, 0), float2(0, 0), float2(1, 0), float2(2, 0),
                                     float2(-1, 1), float2(0, 1),  float2(1, 1),  float2(2, 1), float2(0, 2), float2(1, 2) };
  [unroll] for (int i = 0; i < 12; i++) {
    c[i] = tex2Dlod(Picture, float4((base + kPlace[i] + 0.5) * Pixel.xy, 0, 0)).rgb;
    l[i] = c[i].g + 0.5 * (c[i].r + c[i].b);
  }
  float2 way = 0;
  float sure = 0;
  Along(way, sure, (1 - f.x) * (1 - f.y), l[0], l[2], l[3], l[4], l[7]);
  Along(way, sure, f.x * (1 - f.y), l[1], l[3], l[4], l[5], l[8]);
  Along(way, sure, (1 - f.x) * f.y, l[3], l[6], l[7], l[8], l[10]);
  Along(way, sure, f.x * f.y, l[4], l[7], l[8], l[9], l[11]);
  float size = dot(way, way);
  way = size < 1.0 / 32768 ? float2(1, 0) : way / sqrt(size);
  sure = sure * 0.5;
  sure *= sure;
  float stretch = dot(way, way) / max(abs(way.x), abs(way.y));
  float2 scale = float2(1 + (stretch - 1) * sure, 1 - 0.5 * sure);
  float lobe = 0.5 + (0.25 - 0.04 - 0.5) * sure, end = 1 / lobe;
  float3 sum = 0;
  float all = 0;
  [unroll] for (int k = 0; k < 12; k++) {
    float2 o = kPlace[k] - f, v = float2(o.x * way.x + o.y * way.y, -o.x * way.y + o.y * way.x) * scale;
    float d2 = min(dot(v, v), end), b = 0.4 * d2 - 1, a = lobe * d2 - 1;
    b *= b;
    a *= a;
    float w = (1.5625 * b - 0.5625) * a;
    sum += c[k] * w;
    all += w;
  }
  float3 low = min(min(c[3], c[4]), min(c[7], c[8])), high = max(max(c[3], c[4]), max(c[7], c[8]));
  return float4(clamp(sum / all, low, high), 1);
}
// and sharper, as far as the neighbours allow
float4 PS_Crisp(float2 t : TEXCOORD0) : COLOR {
  float3 e = tex2Dlod(Picture, float4(t, 0, 0)).rgb, b = tex2Dlod(Picture, float4(t - float2(0, Pixel.y), 0, 0)).rgb,
         d = tex2Dlod(Picture, float4(t - float2(Pixel.x, 0), 0, 0)).rgb;
  float3 f = tex2Dlod(Picture, float4(t + float2(Pixel.x, 0), 0, 0)).rgb, h = tex2Dlod(Picture, float4(t + float2(0, Pixel.y), 0, 0)).rgb;
  float3 low = min(min(b, d), min(f, h)), high = max(max(b, d), max(f, h));
  float3 hitLow = min(low, e) / max(4 * high, 0.0001), hitHigh = (1 - max(high, e)) / min(4 * low - 4, -0.0001);
  float3 lobe3 = max(-hitLow, hitHigh);
  float lobe = max(-0.1875, min(max(lobe3.r, max(lobe3.g, lobe3.b)), 0)) * Pixel.z;
  return float4(((b + d + f + h) * lobe + e) / (4 * lobe + 1), 1);
}

// How bright the picture is: the mean of the logarithm, as the eye does it. The sky counts less, the middle more. Pixel.z: how much of the
// new value is taken in this picture
float4 PS_Meter(float2 t : TEXCOORD0) : COLOR {
  float sum = 0, all = 0, low = 0, lows = 0.0001;
  for (int y = 0; y < 9; y++)
    for (int x = 0; x < 12; x++) {
      float2 q = float2((x + 0.5) / 12, (y + 0.5) / 9);
      float w = (1 - 0.6 * length(q - 0.5)) * (Sky(Raw(q)) ? 0.25 : 1);
      float l = dot(tex2Dlod(Picture, float4(q, 0, 0)).rgb, kLight), k = exp(-l * 18);
      sum += log(max(l, 0.01)) * w;
      all += w;
      low += l * k;
      lows += k;
    }
  // x: the mean, y: how dark the darkest parts are
  float2 now = float2(exp(sum / all), low / lows), before = tex2Dlod(Meter, float4(0.5, 0.5, 0, 0)).rg;
  return float4(before.x > 0.001 && before.x < 1 ? lerp(before, now, saturate(Pixel.z)) : now, 0, 1);
}

// Rays: the bright sky near the sun, with holes where something stands in front of it ...
float4 PS_RayStart(float2 t : TEXCOORD0) : COLOR {
  if (!Sky(Raw(t))) return 0;
  float away = length((t - SunPlace.xy) * float2(SunPlace.w, 1));
  float near = saturate(1 - away / 0.75);
  float light = dot(tex2D(Picture, t).rgb, kLight);
  return float4((near * near * near * (0.35 + light)).xxx, 1);
}
// ... pulled away from the sun. Twice: far, then the gaps between the steps
float4 PS_Ray(float2 t : TEXCOORD0) : COLOR {
  float2 way = (SunPlace.xy - t) * Pixel.z / 20;
  float n = Even(t / Pixel.xy);
  float sum = 0, all = 0, w = 1;
  for (int i = 0; i < 20; i++) {
    sum += tex2Dlod(Picture, float4(t + way * (i + n * Pixel.w), 0, 0)).r * w;
    all += w;
    w *= 0.955;
  }
  return float4((sum / all).xxx, 1);
}

sampler FogMap : register(s8);
float4 PS_Final(float2 t : TEXCOORD0) : COLOR {
  // hot air over fires bends the picture behind it
  float heat = tex2Dlod(Air, float4(t, 0, 0)).a * Inside.z;
  [branch] if (heat > 0) {
    float2 hot = float2(t.x * SunPlace.w * 34, t.y * 34 + Above.w * 2.6);
    t += (float2(Noises(hot).x, Noises(hot + 31.7).x) - 0.5) * float2(1 / max(SunPlace.w, 0.1), 1) * 0.0045 * min(heat, 1);
  }
  float3 c = tex2D(Picture, t).rgb;
  float4 soft = tex2D(Soft, t);

  // sharpness: never beyond the neighbours, so that edges get no bright seams
  float3 a = tex2D(Picture, t + float2(Pixel.x, 0)).rgb, b = tex2D(Picture, t - float2(Pixel.x, 0)).rgb;
  float3 d = tex2D(Picture, t + float2(0, Pixel.y)).rgb, e = tex2D(Picture, t - float2(0, Pixel.y)).rgb;
  float3 lo = min(c, min(min(a, b), min(d, e))), hi = max(c, max(max(a, b), max(d, e)));
  c = clamp(c + (c * 4 - a - b - d - e) * (Frame.y > 0 ? 0.16 : 0.11) * Amount.z, lo, hi);

  // the air around lamps and fires, and beams of the sun. Air that shines also hides a little of what is behind it
  float3 shine = tex2D(Air, t).rgb;
  c = Screen(Linear(c) * (1 - 0.5 * saturate(dot(shine, kLight))) + Linear(shine));

  // fog in the valleys
  [branch] if (FogSet.y > 0) {
    float4 fog = tex2Dlod(FogMap, float4(t, 0, 0));
    c = c * fog.a + fog.rgb;
    soft.rgb = soft.rgb * fog.a + fog.rgb;
  }

  // the eye gets used to the light: a dark day gets brighter, a room full of lamps darker, and the night stays a night. White stays white
  [branch] if (Inside.w > 0) {
    float2 meter = tex2Dlod(Meter, float4(0.5, 0.5, 0, 0)).rg;
    float mean = clamp(meter.x, 0.02, 0.9), dark = Night();
    // fog lies over everything like milk. The darkest parts of the picture are allowed to be dark
    float black = min(max(meter.y - 0.075, 0) * 0.75, 0.050) * lerp(1, 0.35, dark) * saturate(Inside.w) * Rain.w;
    if (Shore.z > 0 && (Clouds.x <= 0 || Shore.w > 0)) black *= 0.25;
    c = max(c - black * saturate(1 - dot(c, kLight) * 1.6), 0);
    float want = lerp(0.155, lerp(lerp(0.32, 0.23, Dusk()), 0.14, dark), Rain.w), most = lerp(1.75, lerp(2.05, 1.35, dark), Rain.w);
    float exposure = lerp(1, clamp(pow(want * (1 - mean) / (mean * (1 - want)), 0.75), 0.62, most), saturate(Inside.w));
    // the sky of Gothic I stays as gloomy as the game has it, and its barrier keeps its lines
    // what lies in the shade under it is not darker than in the game
    if (Shore.z > 0 && (Clouds.x <= 0 || Shore.w > 0)) exposure = Sky(Raw(t)) ? min(exposure, 1) : max(exposure, lerp(1.7, 1, dark));
    float was = max(c.r, max(c.g, c.b)), is = was * exposure / (1 + was * (exposure - 1));
    c *= is / max(was, 0.0001);
    soft.rgb *= exposure / (1 + dot(soft.rgb, kLight) * (exposure - 1));
  }

  // moonlight: dark things gain most, lights stay, and some of the blue goes, so that colors can be told apart again
  if (Extra.x > 0) {
    float gain = 1 + 1.9 * Extra.x;
    c = c * gain / (1 + c * (gain - 1));
    c = lerp(c, dot(c, kLight) * float3(0.84, 1.0, 1.42), 0.22 * saturate(Extra.x));
  }

  // shadows: dark areas get lighter as a whole, bright ones stay. What counts is the surrounding, so contrast inside of them remains
  float light = dot(c, kLight), around = dot(soft.rgb, kLight);
  if (Extra.x > 0) around = around * (1 + 1.9 * Extra.x) / (1 + around * 1.9 * Extra.x);
  // the sky needs none of it, and next to dark things it would get a bright seam
  if (Sky(Raw(t))) around = light;
  around = max(around, 0.004);
  // near a strong edge the surrounding means little: half of it is something else. This keeps bright seams away from dark things
  around = lerp(around, max(light, 0.004), saturate(abs(light - around) * 3.5 - 0.15) * 0.8);
  float lifted = lerp(pow(around, 1 - 0.13 * Amount.x), around, smoothstep(0.0, 0.35, around));
  // almost black stays almost black: there is nothing to see but noise
  float gain = lerp(1, min(lifted / around, 1 + 0.6 * Amount.x), smoothstep(0.004, 0.035, around));

  // clarity: more difference between a thing and its surrounding
  float detail = light - around;
  float wanted = around * gain + detail * gain * (1 + 0.30 * Amount.y * saturate(1 - abs(detail) * 5));
  c *= clamp(wanted / max(light, 0.004), 0.5, 3.0);

  // colors: pale ones gain more than strong ones
  float grey = dot(c, kLight), strong = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
  c = max(lerp(grey.xxx, c, 1 + 0.26 * Amount.w * (1 - saturate(strong * 1.3))), 0);

  // depth: a soft S curve that only works where there is daylight, warm lights and cool shadows
  float day = smoothstep(0.10, 0.45, around);
  c = lerp(c, saturate((c - 0.32) * 1.16 + 0.32), 0.5 * day * Amount.w * (1 - saturate(Extra.x)));
  float tone = dot(saturate(c), kLight);
  c *= lerp(float3(0.975, 0.995, 1.035), float3(1.030, 1.005, 0.955), smoothstep(0.15, 0.75, tone)) * 0.9 * Amount.w * day + (1 - 0.9 * Amount.w * day);

  // what is very bright keeps its drawing: above this it gets brighter more and more slowly, and pale things get back some color
  float top = max(c.r, max(c.g, c.b));
  if (top > 0.52 && !Sky(Raw(t))) {
    float held = 0.52 + (top - 0.52) / (1 + (top - 0.52) * 1.9);
    c *= held / top;
    c = lerp(dot(c, kLight), c, 1 + 0.22 * saturate((top - 0.52) * 2.5));
  }

  // At night the eye sees hardly any color, except by a fire
  float lum = dot(c, kLight);
  c = lerp(c, lum * float3(0.82, 0.95, 1.28), 0.38 * Night() * Rain.w * (1 - smoothstep(0.18, 0.45, lum)) * saturate(1 - (c.r - c.b) * 4));
  // the lamps of a room are not the only color in it
  float room = (1 - Rain.w) * saturate(Inside.w);
  float3 white = Linear(c) * lerp(1, float3(0.90, 1.0, 1.30), room);
  white *= dot(Linear(c), float3(0.2126, 0.7152, 0.0722)) / max(dot(white, float3(0.2126, 0.7152, 0.0722)), 0.00001);
  c = Screen(white);
  c = lerp(c, dot(c, kLight), 0.10 * room);

  // glow around light, brighter without burning out
  float3 glow = soft.rgb * soft.a * 0.38 * More.x;
  if (Shore.z > 0 && (Clouds.x <= 0 || Shore.w > 0) && Sky(Raw(t))) glow *= 0.35;
  c = 1 - (1 - saturate(c)) * (1 - saturate(glow));

  // a talk: what is behind gets soft
  // (tex2Dlod: with tex2D in it the compiler works all of this out for every pixel, talk or not)
  [branch] if (Weather.z > 0) {
    float z = Sky(Raw(t)) ? 100000 : Far(Raw(t)), much = saturate((z / Weather.z - 1.7) * 0.55);
    [branch] if (much > 0) {
      float3 sum = tex2Dlod(Picture, float4(t, 0, 0)).rgb;
      float all = 1, turn = frac(Even(t / Pixel.xy) - Frame.x + 1) * 6.2831853;
      for (int i = 0; i < 20; i++) {
        float s, k;
        sincos(turn + i * 2.3999632, s, k);
        float2 q = t + float2(k, s) * Pixel.xy * sqrt((i + 0.5) / 20) * 9 * much;
        // the people in front do not run into the background
        float dq = Raw(q), w = Sky(dq) || Far(dq) > Weather.z * 1.7 ? 1 : 0;
        sum += tex2Dlod(Picture, float4(q, 0, 0)).rgb * w;
        all += w;
      }
      // only the difference: the colors have been worked on already
      float3 plain = tex2Dlod(Picture, float4(t, 0, 0)).rgb;
      c = max(c * clamp((sum / all + 0.06) / (plain + 0.06), 0.4, 2.5), 0) * saturate(much * 3) + c * (1 - saturate(much * 3));
    }
  }

  // rays. Texture 3 belongs to them now
  // things that are near keep their dark side
  if (SunPlace.z > 0) c = 1 - (1 - saturate(c)) * (1 - saturate(SunColor.rgb * tex2D(Corner, t).r * SunPlace.z * (0.45 + 0.55 * saturate(Far(Raw(t)) / 2500))));

  // a little noise, less than one step of color, hides stripes in dark skies and fog
  float n = frac(52.9829189 * frac(dot(t / Pixel.xy + More.y * 5.588238, float2(0.06711056, 0.00583715))));
  // not below zero: some renderers keep such colors and stumble over them later
  return float4(max(c + (n - 0.5) / 255, 0), 1);
}

// What flies away from a blow and shines: sparks, embers, light. See Glow in Sparks.cpp. x: 1 = the light that falls on what is around it, z: size of a pixel
float4 GlowSet : register(c98);
void VS_Glow(float2 k : POSITION, float4 at : TEXCOORD0, float4 along : TEXCOORD1, float4 tone : TEXCOORD2, out float4 o : POSITION, out float4 t : TEXCOORD0,
             out float4 color : TEXCOORD1, out float4 mid : TEXCOORD2) {
  float3 eye = float3(World[0].w, World[1].w, World[2].w), p = FromWorld(at.xyz - eye), v = FromWorld(along.xyz);
  float long_ = length(v), size = at.w;
  mid = float4(p, size);
  color = tone;
  [branch] if (along.w > 0.5) {
    // a flame: stands on its place and leans with the wind
    float3 rise = v, side_ = normalize(cross(rise, normalize(p)) + float3(0.0001, 0, 0));
    p += side_ * k.x * size + rise * (k.y * 0.5 + 0.5);
    t = float4(k.x, k.y * 0.5 + 0.5, 3, size);
  }
  else[branch] if (GlowSet.x > 0.5) {
    p.xy += k * size;
    t = float4(k, 1, size);
  }
  else {
    // never smaller than a pixel: less bright instead
    float wide = max(size, p.z * View.w * GlowSet.z * (tone.w > 0.6 ? 1.7 : 0.8)), thin = tone.w > 0.6 ? 1 : size / wide;
    color.rgb *= thin * 0.75 + thin * thin * 0.25;
    float3 ahead = long_ > 0.05 ? v / long_ : float3(0, 1, 0), side = cross(ahead, normalize(p));
    float l = length(side);
    side = l > 0.05 ? side / l : float3(1, 0, 0);
    if (long_ <= 0.05) ahead = float3(0, 1, 0);
    p += side * k.x * wide * 4 + ahead * k.y * (long_ + wide * 4);
    t = float4(k, wide * 4 / (long_ + wide * 4), size);
  }
  o = mid.z < 8 ? float4(0, 0, -2, 1) : float4(p.x / View.z, p.y / View.w, p.z * 0.5, p.z);
}
float4 PS_Glow(float4 t : TEXCOORD0, float4 color : TEXCOORD1, float4 mid : TEXCOORD2, float2 at : VPOS) : COLOR {
  // zw: the size of a pixel. Not from the angle of view: in Archolos that is wider than the picture
  float2 s = (at + HALF) * GlowSet.zw;
  float d = Raw(s), z = Sky(d) ? 1e5 : Far(d);
  [branch] if (GlowSet.x > 0.5) {
    float3 v = Place(s, z) - mid.xyz;
    float near = saturate(1 - length(v) / mid.w);
    // what faces the light gets most of it, ground that it only grazes gets little
    float3 here = Place(s, z), a = Place(s + float2(GlowSet.z, 0), Far(Raw(s + float2(GlowSet.z, 0)))) - here,
           b = Place(s + float2(0, GlowSet.w), Far(Raw(s + float2(0, GlowSet.w)))) - here, n = normalize(cross(a, b) + float3(0, 0, 0.0001));
    if (dot(n, here) > 0) n = -n;
    float faces = 0.30 + 1.25 * saturate(dot(n, -normalize(v + 0.001)));
    return float4(color.rgb * min(near * sqrt(near) * faces * 1.35, 0.95), 0);
  }
  [branch] if (t.z > 2) {
    // tongues that rise, tear off and get red. Coarse, like the fires of the game
    float2 f = float2(floor(t.x * 20 + 0.5) / 20, floor(t.y * 36 + 0.5) / 36);
    f = lerp(f, t.xy, 0.65);
    float time = GlowSet.y, own = color.a * 37;
    f.x += (Noises(float2(own, f.y * 1.5 - time * 1.9)).x - 0.5) * 1.1 * f.y;
    float n = Noises(float2(f.x * 1.5 + own, f.y * 1.9 - time * 2.7)).x * 0.62 + Noises(float2(f.x * 3.4 + own * 2, f.y * 4.2 - time * 4.3)).y * 0.38;
    float body = (1 - f.y) * 1.25 * (1 - pow(abs(f.x) * (0.75 + 0.8 * f.y), 1.6)) + (n - 0.62) * 1.25;
    float a = smoothstep(0.02, 0.42, body) * saturate((1 - abs(t.x)) * 4) * smoothstep(0, 0.22, t.y + (n - 0.5) * 0.15),
          seen_ = saturate((z - mid.z + 14) / 14);
    float3 fire = lerp(float3(0.62, 0.10, 0.012), float3(1.0, 0.46, 0.085), smoothstep(0.10, 0.45, body));
    fire = lerp(fire, float3(1.12, 0.86, 0.38), smoothstep(0.42, 0.85, body));
    return float4(fire * color.rgb * a * seen_ * 0.72, 0);
  }
  // round ends: how far it is from the line in the middle
  float over = max(abs(t.y) - (1 - t.z), 0) / max(t.z, 0.001), r = length(float2(t.x, over));
  clip(1 - r);
  // grass in front of the arms of lightning does not hide them
  float seen = max(saturate((z - mid.z + 5) / 5), saturate(color.a) * step(mid.z - z, 60)), core = saturate(1.5 - r * 4), halo = pow(1 - r, 3) * 0.26;
  return float4(color.rgb * (core + halo) * seen * (t.z < 0.9 ? 0.55 + 0.45 * t.y : 1), 0);
}
