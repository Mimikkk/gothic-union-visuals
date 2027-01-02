// F7: all settings with sliders, while the game can be seen behind them. What is moved changes the picture at once.
//
// It is drawn like the window of Questie: one texture with the letters, one call, with the device of the engine. So it works with every
// renderer, and nothing of our shaders touches it.

#include <Windows.h>
#include <Union/Hook.h>
#include <ZenGin/zGothicAPI.h>
#include "Engine.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
#include "Life.h"
#include "Profile.h"
#include "Scene.h"
#include "Traces.h"
#include "Visuals.h"

namespace ENGINE {

// ================================================================ what can be set
struct Entry {
  // nullptr: a title
  const char* key;
  float Settings::* value;
  bool Settings::* flag;
  const wchar_t *name[2], *hint[2];
  // the clock of the game: neither value nor flag
  bool clock = false;
  // the weather: nor this one
  bool sky = false;
  // all settings at once, and the button that writes them into a file
  bool preset = false, file = false;
  bool Own() const { return clock || sky || preset || file; }
};
#define T(en, pl) { nullptr, nullptr, nullptr, { L##en, L##pl }, { L"", L"" } }
#define P(key, member, en, pl, hen, hpl)                                  \
  {                                                                       \
    key, &Settings::member, nullptr, { L##en, L##pl }, { L##hen, L##hpl } \
  }
#define F(key, member, en, pl, hen, hpl)                                  \
  {                                                                       \
    key, nullptr, &Settings::member, { L##en, L##pl }, { L##hen, L##hpl } \
  }
static const Entry kEntries[] = {
  T("Presets", "Presety"),
  { "Preset", nullptr, nullptr, { L"Preset", L"Preset" }, { L"", L"" }, false, false, true },
  { "PresetFile",
    nullptr,
    nullptr,
    { L"For others", L"Dla innych" },
    { L"Writes the settings of now into a file that anybody can use", L"Zapisuje obecne ustawienia do pliku, który można wysłać innym" },
    false,
    false,
    false,
    true },
  T("General", "Ogólne"),
  F("Enabled", on, "zVisuals", "zVisuals", "Everything on or off. F8 does the same until the game ends",
    "Włącza i wyłącza wszystko. F8 robi to samo, ale tylko do końca gry"),
  F("Shader", shader, "Shader effects", "Efekty shadera", "Off: only the light of the night is left", "Wyłączone: zostaje tylko światło nocy"),
  T("Time and weather", "Pora dnia i pogoda"),
  { "Hour",
    nullptr,
    nullptr,
    { L"Hour in the game", L"Godzina w grze" },
    { L"Moves the clock of this game. Right button: back to the hour it was", L"Przestawia zegar tej gry. Prawy przycisk: poprzednia godzina" },
    true },
  { "Weather",
    nullptr,
    nullptr,
    { L"Weather", L"Pogoda" },
    { L"Changes it at once, until the game ends. Saves keep the weather of the game", L"Zmienia od razu, do końca gry. Zapisy zachowują pogodę z gry" },
    false,
    true },
  T("Picture", "Obraz"),
  P("Exposure", daylight, "Exposure", "Ekspozycja", "The eye gets used to dark and bright places", "Oko przyzwyczaja się do ciemnych i jasnych miejsc"),
  P("Colors", colors, "Colors", "Kolory", "Stronger pale colors, warm lights, cool shadows", "Mocniejsze blade kolory, ciepłe światła, chłodne cienie"),
  P("Shadows", shadows, "Brighter shadows", "Rozjaśnienie cieni", "Lifts dark areas as a whole", "Rozjaśnia ciemne miejsca, zachowując ich kontrast"),
  P("Clarity", clarity, "Clarity", "Wyrazistość", "Things stand out from what is around them", "Rzeczy mocniej odcinają się od otoczenia"),
  P("Sharpness", sharpness, "Sharpness", "Ostrość", "Sharper details", "Ostrzejsze szczegóły"),
  P("Glow", glow, "Glow", "Poświata", "A soft shine around lights", "Miękka poświata wokół świateł"),
  P("SmoothEdges", edges, "Smooth edges", "Wygładzanie krawędzi", "Mixes the steps of edges", "Wygładza schodki na krawędziach"),
  P("SmoothOverTime", steady, "Smooth over time", "Wygładzanie w czasie", "Fine lines stop flickering (TAA)", "Cienkie linie przestają migotać (TAA)"),
  P("RenderScale", scale, "Resolution of the world (FSR)", "Rozdzielczość świata (FSR)",
    "Below 100 the world has fewer pixels and is made sharp again: more frames. At least 50",
    "Poniżej 100 świat ma mniej pikseli i jest wyostrzany: więcej klatek. Najmniej 50"),
  P("SoftTalks", talk, "Soft background in talks", "Rozmycie tła w rozmowach", "The background gets soft during a talk", "Tło rozmywa się podczas rozmowy"),
  T("Light and shadow", "Światło i cień"),
  P("SunShadows", sunShadows, "Sun shadows", "Cienie słońca", "Real shadows of trees, houses and people", "Prawdziwe cienie drzew, domów i ludzi"),
  P("AmbientOcclusion", corners, "Ambient occlusion", "Cienie w zakamarkach", "Soft shade in corners and where things stand",
    "Miękki cień w kątach i tam, gdzie coś stoi"),
  P("ReflectedLight", bounce, "Reflected light", "Światło odbite", "Surfaces throw their color on their surroundings",
    "Powierzchnie rzucają swój kolor na otoczenie"),
  P("LampLight", lamps, "Lamp light", "Światło lamp", "Lamps, torches and fires light everything around", "Lampy, pochodnie i ogniska oświetlają otoczenie"),
  P("FireShadows", fireShadows, "Fire shadows", "Cienie od ognia", "The nearest fires throw dancing shadows", "Najbliższe ogniska rzucają tańczące cienie"),
  P("InsideLight", inside, "Light in caves and houses", "Światło w jaskiniach i domach", "Caves and houses are a little brighter",
    "Jaskinie i domy są trochę jaśniejsze"),
  P("NightLight", night, "Night light", "Światło nocy", "Cool moonlight outdoors", "Chłodne światło księżyca na dworze"),
  P("SunRays", rays, "Sun rays", "Promienie słońca", "Rays around the sun, faint ones around the moon", "Promienie wokół słońca, słabsze wokół księżyca"),
  P("SunBeams", beams, "Sun beams", "Snopy światła", "Beams of light between trees and houses", "Snopy światła między drzewami i domami"),
  P("ContactShadows", contact, "Smallest shadows", "Najmniejsze cienie", "Belts, hilts and blades of grass throw shadows",
    "Paski, rękojeści i źdźbła trawy rzucają cienie"),
  T("Sky and weather", "Niebo i pogoda"),
#if defined(__G1)
  F("ValleySky", valley, "Sky of the Mining Valley", "Niebo Górniczej Doliny", "The sky of the game with its barrier. Off: the clouds of zVisuals",
    "Niebo gry razem z barierą. Wyłączone: chmury zVisuals"),
  P("ViewDistance", view, "View distance", "Zasięg widzenia", "0: as in the game. 100: the whole map. Less also means more fog",
    "0: jak w grze. 100: cała mapa. Mniej to także więcej mgły"),
  P("Clouds", clouds, "Clouds", "Chmury", "With the sky of the valley: only the shadows of clouds", "Przy niebie doliny: tylko cienie chmur na ziemi"),
#else
  P("Clouds", clouds, "Clouds", "Chmury", "Clouds with volume, lit by the sun", "Przestrzenne chmury oświetlone słońcem"),
#endif
  P("SoftSky", sky, "Soft sky", "Gładkie niebo", "A sky without hard patches, and brighter stars", "Niebo bez ostrych plam i jaśniejsze gwiazdy"),
  P("SunnyAir", air, "Sunny air", "Powietrze w słońcu", "The air takes the color of the sun", "Powietrze nabiera koloru słońca"),
  P("MorningMist", mist, "Morning mist", "Poranna mgła", "Low mist in the morning and after rain", "Niska mgła rano i po deszczu"),
  P("ValleyFog", fog, "Fog in valleys, smoke", "Mgła w dolinach i dym", "Fog lies in low places, smoke in rooms, and lamps light them",
    "Mgła leży w dolinach, dym w izbach, a lampy je oświetlają"),
  P("Wind", wind, "Wind", "Wiatr", "Branches sway, leaves tremble", "Gałęzie się kołyszą, liście drżą"),
  T("Water", "Woda"),
  P("Water", water, "Water and its mirror", "Woda i lustro wody", "Waves, foam, reflections and depth", "Fale, piana, odbicia i głębia"),
  P("Waves", waves, "Waves and wakes", "Fale i kręgi na wodzie", "Open waves, and rings that run away from swimmers and rain",
    "Prawdziwe fale oraz kręgi od pływaków i deszczu"),
  P("WetGround", wet, "Wet ground", "Mokra ziemia", "Puddles and dark ground after rain", "Kałuże i ciemna ziemia po deszczu"),
  T("Ground and surfaces", "Ziemia i powierzchnie"),
  P("Grass", grass, "Grass", "Trawa", "Grass and plants on the ground", "Trawa i rośliny na ziemi"),
  P("GrassDistance", grassFar, "Distance of the grass", "Zasięg trawy", "How far away grass is drawn. 100 = about 90 m. More takes memory and time",
    "Jak daleko widać trawę. 100 = około 90 m. Więcej zajmuje pamięć i spowalnia grę"),
  P("GroundCover", litter, "Stones and leaves", "Kamyki i liście", "Small stones and leaves on the ground", "Małe kamienie i liście na ziemi"),
  P("Clutter", clutter, "Undergrowth", "Runo i drobiazgi", "Ferns, bushes, mushrooms, ivy, reeds, dripstone, footprints",
    "Paprocie, krzewy, grzyby, bluszcz, trzcina, stalaktyty, ślady stóp"),
  P("Life", life, "Small animals", "Drobne zwierzęta", "They live where they belong and flee: butterflies, moths, birds, crabs, frogs, hares, bats and more",
    "Żyją tam, gdzie ich miejsce, i uciekają: motyle, ćmy, ptaki, kraby, żaby, zające, nietoperze i inne"),
  P("RockShape", rocks, "Shape of rocks", "Kształt skał", "Cliffs, walls and roofs are not flat any more", "Skały, mury i dachy nie są już płaskie"),
  P("GroundShape", ground, "Shape of the ground", "Kształt terenu", "Meadows, sand and paths have bumps and hollows",
    "Łąki, piasek i ścieżki mają garby i dołki"),
  P("RoundBodies", round, "Rounder bodies", "Gładsze postacie i pnie", "People, animals and trunks close by lose their corners",
    "Ludzie, zwierzęta i pnie z bliska tracą kanty"),
  P("Relief", relief, "Relief", "Wypukłość tekstur", "Stones, planks and ground get depth", "Kamienie, deski i ziemia mają głębię"),
  P("SurfaceDetail", detail, "Surface detail", "Drobna faktura", "Fine grain of stone, wood and soil from close by",
    "Drobna faktura kamienia, drewna i ziemi z bliska"),
  P("Gloss", gloss, "Gloss", "Połysk", "Metal and wet stone shine a little", "Metal i mokry kamień lekko błyszczą"),
  P("Materials", materials, "Materials", "Materiały", "Steel, leather, wood and wet stone shine in their own way",
    "Stal, skóra, drewno i mokry kamień błyszczą każde inaczej"),
  P("Skin", skin, "Skin and hair", "Skóra i włosy", "Light goes a little way into skin, and shines around the edges of people",
    "Światło wnika w skórę i obrysowuje postacie"),
  T("Fights", "Walka"),
  P("Wounds", wounds, "Wounds", "Rany", "Blows leave wounds, fire burns and cold freezes", "Ciosy zostawiają rany, ogień przypala, a lód mrozi"),
  P("Marks", marks, "Traces of fights", "Ślady walki", "Grass and plants get bloody, burnt or white with frost, and so do ground and walls. Red footprints",
    "Trawa i rośliny są zakrwawione, spalone albo oszronione, tak samo ziemia i ściany. Krwawe ślady stóp"),
  P("GroundDamage", dents, "Torn ground and burning grass", "Rozorana ziemia i płonąca trawa", "Craters, furrows and footprints. Fire spreads through meadows",
    "Kratery, bruzdy i ślady stóp. Ogień rozchodzi się po łąkach"),
  P("Impact", impact, "Force of blows and spells", "Siła ciosów i czarów", "Splinters, dust, embers, cut grass, flashes",
    "Drzazgi, kurz, żar, ścięta trawa, błyski"),
  P("HitFeel", shake, "Feel of a hit", "Odczucie trafienia", "The blade stops in the body, and whoever is hit gives way",
    "Ostrze zatrzymuje się w ciele, a trafiony się ugina"),
  F("Parry", parry, "Parries and sparks of steel", "Parowanie i iskry stali", "Blades lock in a parry, and steel throws sparks",
    "Ostrza zwierają się przy parowaniu, a stal sypie iskrami"),
  T("Air and fire", "Powietrze i ogień"),
  P("GlowingAir", glowAir, "Glowing air", "Świecące powietrze", "The air around fires and spells glows", "Powietrze wokół ognia i czarów świeci"),
  P("Sparks", sparks, "Sparks", "Iskry", "Sparks rise from fires and torches", "Iskry lecą z ognisk i pochodni"),
  P("HeatHaze", haze, "Heat haze", "Drgające powietrze", "The air above fires shimmers", "Powietrze nad ogniem drga"),
  P("Dust", dust, "Dust", "Kurz", "Dust in the light of lamps and the sun", "Kurz w świetle lamp i słońca"),
  P("Fireflies", fireflies, "Fireflies", "Świetliki", "At night in forests", "Nocą w lasach"),
};
#undef T
#undef P
#undef F
static constexpr int kCount = sizeof(kEntries) / sizeof(kEntries[0]);

// The language of the scripts of the game. They are the only place where every translation and every mod say what they speak: words that only one language has
bool Polish() {
  static int pl = -1;
  if (pl >= 0) return pl != 0;
  char forced[8] = {};
  if (GetEnvironmentVariableA("ZVISUALS_LANGUAGE", forced, sizeof(forced))) return (pl = !_stricmp(forced, "pl")) != 0;
  if (!parser || parser->symtab.table.GetNum() < 100) return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_POLISH;
  int polish = 0, other = 0;
  auto& table = parser->symtab.table;
  for (int i = 0; i < table.GetNum(); i++) {
    zCPar_Symbol* s = table[i];
    if (!s || s->type != zPAR_TYPE_STRING || !s->stringdata) continue;
    for (int k = 0; k < (int)s->ele; k++) {
      const char* text = s->stringdata[k].ToChar();
      if (!text) continue;
      // code page 1250: with the letters that Polish has
      for (const char* word : { " si\xEA", " nie ", " jest " }) polish += strstr(text, word) != nullptr;
      for (const char* word : { " the ", " you ", " nicht ", " ist ", " der ", " \xED\xE5 ", " non ", " es " }) other += strstr(text, word) != nullptr;
    }
  }
  pl = polish > other;
  Log("language: %s (%d to %d)", pl ? "Polish" : "English", polish, other);
  return pl != 0;
}
// as the game speaks. The button in the window changes it: PanelLanguage = -1 as the game, 0 English, 1 Polish
static int g_language = -1;
static int Language() {
  if (g_language < 0) {
    const int chosen = zoptions->ReadInt(zSTRING("VISUALS"), "PanelLanguage", -1);
    g_language = chosen < 0 ? Polish() : chosen > 0;
  }
  return g_language;
}
static const wchar_t* Say(const wchar_t* en, const wchar_t* pl) { return Language() ? pl : en; }

// ================================================================ letters
struct Corner {
  float x, y, z, rhw;
  DWORD color, specular;
  float u, v;
};
struct Letter {
  float u, v, w, advance;
};
struct Font {
  std::unordered_map<wchar_t, Letter> letters;
  float high = 0;
};
static Font g_fonts[2];
static zCTexture* g_atlas = nullptr;
static int g_side = 0;
static float g_scale = 0;
static std::vector<Corner> g_corners;

static bool MakeAtlas(float scale) {
  g_side = scale > 1.05f ? 1024 : 512;
  BITMAPINFO info{};
  info.bmiHeader = { sizeof(BITMAPINFOHEADER), g_side, -g_side, 1, 32, BI_RGB };
  void* bits = nullptr;
  const HDC dc = CreateCompatibleDC(nullptr);
  const HBITMAP map = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!dc || !map) {
    if (map) DeleteObject(map);
    if (dc) DeleteDC(dc);
    return false;
  }
  const HGDIOBJ oldMap = SelectObject(dc, map);
  SetTextColor(dc, RGB(255, 255, 255));
  SetBkMode(dc, TRANSPARENT);
  // a white spot for everything without letters
  for (int y = 0; y < 8; y++)
    for (int x = 0; x < 8; x++) ((DWORD*)bits)[y * g_side + x] = 0xFFFFFF;
  std::wstring all;
  for (wchar_t c = 32; c < 127; c++) all += c;
  all += L"ąćęłńóśźżĄĆĘŁŃÓŚŹŻ„”±";
  std::wstring names;
  int x = 12, y = 1;
  bool fits = true;
  for (int f = 0; f < 2; f++) {
    Font& font = g_fonts[f];
    font.letters.clear();
    // a preset has the name of its file, and that may come from anywhere
    if (!f) {
      for (wchar_t c = 0xC0; c <= 0xFF; c++)
        if (all.find(c) == std::wstring::npos) names += c;
      for (wchar_t c = 0x410; c <= 0x44F; c++) names += c;
      names += L"\x401\x451";
    }
    const HFONT made = CreateFontW(-(int)lroundf((f ? 17 : 15) * scale), 0, 0, 0, f ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                   CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    const HGDIOBJ oldFont = SelectObject(dc, made);
    TEXTMETRICW m{};
    GetTextMetricsW(dc, &m);
    font.high = (float)m.tmHeight;
    for (wchar_t c : f ? all : all + names) {
      SIZE s{};
      GetTextExtentPoint32W(dc, &c, 1, &s);
      if (x + s.cx + 6 > g_side) {
        x = 1;
        y += m.tmHeight + 2;
      }
      if (y + m.tmHeight + 2 > g_side) {
        fits = false;
        break;
      }
      TextOutW(dc, x + 2, y, &c, 1);
      font.letters[c] = { (float)x, (float)y, (float)s.cx + 4, (float)s.cx };
      x += s.cx + 6;
    }
    x = 1;
    y += m.tmHeight + 2;
    SelectObject(dc, oldFont);
    DeleteObject(made);
  }
  GdiFlush();
  if (!fits) Log("!!! panel: not all letters fit");

  // DXT3: 4 bits of alpha for each pixel, and one color, white
  zCTextureConvert* memory = zrenderer->CreateTextureConvert();
  zCTexture* texture = zrenderer->CreateTexture();
  bool fine = memory && texture;
  if (fine) {
    zCTextureInfo want;
    want.texFormat = zRND_TEX_FORMAT_DXT3;
    want.sizeX = want.refSizeX = want.sizeY = want.refSizeY = g_side;
    want.numMipMap = 1;
    memory->Lock(2);
    void* to = nullptr;
    int pitch = 0;
    fine = memory->SetTextureInfo(want) && memory->GetTextureBuffer(0, to, pitch) && to;
    if (fine) {
      BYTE* out = (BYTE*)to;
      for (int by = 0; by < g_side; by += 4)
        for (int bx = 0; bx < g_side; bx += 4, out += 16) {
          for (int r = 0; r < 4; r++) {
            WORD row = 0;
            for (int k = 0; k < 4; k++) row |= (WORD)((((DWORD*)bits)[(by + r) * g_side + bx + k] >> 8 & 255) * 15 / 255) << (k * 4);
            memcpy(out + r * 2, &row, 2);
          }
          const WORD color[4] = { 0xFFFF, 0xFFFF, 0, 0 };
          memcpy(out + 8, color, 8);
        }
    }
    memory->Unlock();
    // the engine must not look for a file with it
    texture->cacheState = zRES_CACHED_IN;
    fine = fine && zCTextureExchange::CopyContents(memory, texture);
  }
  if (memory) delete memory;
  SelectObject(dc, oldMap);
  DeleteObject(map);
  DeleteDC(dc);
  if (!fine) {
    if (texture) texture->Release();
    return false;
  }
  texture->hasAlpha = TRUE;
  if (g_atlas) g_atlas->Release();
  g_atlas = texture;
  g_scale = scale;
  return true;
}

// ================================================================ drawing
static void Quad(float x, float y, float w, float h, float u, float v, float uw, float vh, DWORD color) {
  const float s = 1.0f / g_side;
  const Corner c[4] = { { x - 0.5f, y - 0.5f, 0, 1, color, 0, u * s, v * s },
                        { x + w - 0.5f, y - 0.5f, 0, 1, color, 0, (u + uw) * s, v * s },
                        { x + w - 0.5f, y + h - 0.5f, 0, 1, color, 0, (u + uw) * s, (v + vh) * s },
                        { x - 0.5f, y + h - 0.5f, 0, 1, color, 0, u * s, (v + vh) * s } };
  for (int i : { 0, 1, 2, 0, 2, 3 }) g_corners.push_back(c[i]);
}
static void Box(float x, float y, float w, float h, DWORD color) {
  if (w > 0 && h > 0) Quad(roundf(x), roundf(y), roundf(w), roundf(h), 3, 3, 2, 2, color);
}
static float Wide(const std::wstring& text, int font) {
  float w = 0;
  for (wchar_t c : text) {
    const auto it = g_fonts[font].letters.find(c);
    if (it != g_fonts[font].letters.end()) w += it->second.advance;
  }
  return w;
}
static void Write(float x, float y, const std::wstring& text, int font, DWORD color) {
  x = roundf(x);
  y = roundf(y);
  for (wchar_t c : text) {
    const auto it = g_fonts[font].letters.find(c);
    if (it == g_fonts[font].letters.end()) continue;
    const Letter& l = it->second;
    if (c != L' ') Quad(x - 2, y, l.w, g_fonts[font].high, l.u, l.v, l.w, g_fonts[font].high, color);
    x += l.advance;
  }
}

// GD3D11 leaves out lists of triangles. It says who it is by the functions it has for plugins
static bool OnlyFans() {
  static const bool only = [] {
    const HMODULE m = GetModuleHandleA("ddraw.dll");
    if (m && GetProcAddress(m, "GDX_SetFogColor")) return true;
    for (const char* n : { "g2a.dll", "g2a_avx.dll", "g2a_avx2.dll", "g1.dll", "g1_avx.dll" })
      if (GetModuleHandleA(n)) return true;
    return false;
  }();
  return only;
}
// Every state is set with the functions of the engine, so that it knows about them
static void Show() {
  IDirect3DDevice7* device = zCRnd_D3D::xd3d_pd3dDevice7;
  if (!device || !g_atlas || g_corners.empty()) return;
  const zTRnd_AlphaBlendFunc oldBlend = zrenderer->GetAlphaBlendFunc();
  const zTRnd_ZBufferCmp oldCompare = zrenderer->GetZBufferCompare();
  const int oldWrite = zrenderer->GetZBufferWriteEnabled();
  zrenderer->SetAlphaBlendFunc(zRND_ALPHA_FUNC_BLEND);
  zrenderer->SetZBufferCompare(zRND_ZBUFFER_CMP_ALWAYS);
  zrenderer->SetZBufferWriteEnabled(FALSE);
  zCRnd_D3D* d3d = (zCRnd_D3D*)zrenderer;
  const struct {
    D3DRENDERSTATETYPE state;
    unsigned long value;
  } states[] = {
    { D3DRENDERSTATE_ALPHABLENDENABLE, TRUE },
    { D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA },
    { D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA },
    { D3DRENDERSTATE_ALPHATESTENABLE, FALSE },
    { D3DRENDERSTATE_ZENABLE, TRUE },
    { D3DRENDERSTATE_ZWRITEENABLE, FALSE },
    { D3DRENDERSTATE_ZFUNC, D3DCMP_ALWAYS },
    { D3DRENDERSTATE_CULLMODE, D3DCULL_NONE },
    { D3DRENDERSTATE_FOGENABLE, FALSE },
    { D3DRENDERSTATE_SPECULARENABLE, FALSE },
    { D3DRENDERSTATE_LIGHTING, FALSE },
  };
  constexpr int kStates = sizeof(states) / sizeof(states[0]);
  unsigned long before[kStates];
  for (int i = 0; i < kStates; i++) {
    before[i] = d3d->xd3d_actRenderState[states[i].state];
    d3d->XD3D_SetRenderState(states[i].state, states[i].value);
  }
  const struct {
    D3DTEXTURESTAGESTATETYPE state;
    unsigned long value;
  } stages[] = {
    { D3DTSS_COLOROP, D3DTOP_MODULATE },
    { D3DTSS_COLORARG1, D3DTA_TEXTURE },
    { D3DTSS_COLORARG2, D3DTA_DIFFUSE },
    { D3DTSS_ALPHAOP, D3DTOP_MODULATE },
    { D3DTSS_ALPHAARG1, D3DTA_TEXTURE },
    { D3DTSS_ALPHAARG2, D3DTA_DIFFUSE },
    { D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP },
    { D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP },
    { D3DTSS_MINFILTER, D3DTFN_LINEAR },
    { D3DTSS_MAGFILTER, D3DTFG_LINEAR },
    { D3DTSS_TEXCOORDINDEX, 0 },
    { D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE },
  };
  constexpr int kStages = sizeof(stages) / sizeof(stages[0]);
  unsigned long stageBefore[kStages], second[2] = {};
  for (int i = 0; i < kStages; i++) {
    // GD3D11 does not answer: then what the engine normally has
    stageBefore[i] = stages[i].state == D3DTSS_ADDRESSU || stages[i].state == D3DTSS_ADDRESSV ? D3DTADDRESS_WRAP : stages[i].value;
    device->GetTextureStageState(0, stages[i].state, &stageBefore[i]);
    device->SetTextureStageState(0, stages[i].state, stages[i].value);
  }
  device->GetTextureStageState(1, D3DTSS_COLOROP, &second[0]);
  device->GetTextureStageState(1, D3DTSS_ALPHAOP, &second[1]);
  device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
  device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
  d3d->SetTexture(0, g_atlas);
  constexpr size_t kMost = 3 * 2000;
  for (size_t at = 0; at < g_corners.size(); at += OnlyFans() ? 6 : kMost) {
    if (OnlyFans()) {
      Corner p[4] = { g_corners[at], g_corners[at + 1], g_corners[at + 2], g_corners[at + 5] };
      device->DrawPrimitive(D3DPT_TRIANGLEFAN, D3DFVF_TLVERTEX, p, 4, 0);
    } else device->DrawPrimitive(D3DPT_TRIANGLELIST, D3DFVF_TLVERTEX, &g_corners[at], (DWORD)std::min(kMost, g_corners.size() - at), 0);
  }
  d3d->SetTexture(0, nullptr);
  for (int i = 0; i < kStages; i++) device->SetTextureStageState(0, stages[i].state, stageBefore[i]);
  device->SetTextureStageState(1, D3DTSS_COLOROP, second[0] ? second[0] : D3DTOP_DISABLE);
  device->SetTextureStageState(1, D3DTSS_ALPHAOP, second[1] ? second[1] : D3DTOP_DISABLE);
  for (int i = 0; i < kStates; i++) d3d->XD3D_SetRenderState(states[i].state, before[i]);
  zrenderer->SetAlphaBlendFunc(oldBlend);
  zrenderer->SetZBufferCompare(oldCompare);
  zrenderer->SetZBufferWriteEnabled(oldWrite);
}

// ================================================================ the window
static bool g_open = false, g_paused = false, g_left = false, g_clicked = false, g_right = false, g_byKeys = false;
static int g_bars = 0, g_drag = -1, g_chosen = 1;
static float g_x = 0, g_y = 0, g_scroll = 0, g_grab = 0;
// what it was when the window was opened, and what a switched off effect goes back to
static Settings g_before;
static float g_last[kCount];
static const int kBar = 1000;

static bool Test() {
  static const bool test = GetEnvironmentVariableA("ZVISUALS_PANEL", nullptr, 0) > 0;
  return test;
}
// for tests: ZVISUALS_COSTS=n (-1: only the parts) opens the panel, waits for the mean, measures every setting n times, writes all of it into the log and closes
static int CostTest() {
  static const int rounds = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_COSTS", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  return rounds;
}

// ---- the clock. While it is moved only the light follows. The people get their daily routine for the new hour when the window closes, because
// that takes a moment
static int g_minutesBefore = -1, g_minutesOpened = -1, g_weatherBefore = 0;
static int Minutes() {
  oCWorldTimer* timer = ogame ? ogame->GetWorldTimer() : nullptr;
  int hour = 0, minute = 0;
  if (timer) timer->GetTime(hour, minute);
  return hour * 60 + minute;
}
static void SetMinutes(int minutes) {
  minutes = std::clamp(minutes, 0, 24 * 60 - 1);
  if (oCWorldTimer* timer = ogame ? ogame->GetWorldTimer() : nullptr)
    if (minutes != Minutes()) {
      timer->SetTime(minutes / 60, minutes % 60);
      // the clock counts in parts of an hour, and a rounded one would show the minute before
      if (Minutes() != minutes) timer->SetFullTime(timer->GetFullTime() + 400);
    }
}
static void ClockDone() {
  const int now = Minutes();
  if (g_minutesOpened < 0 || !ogame || now == g_minutesOpened) return;
  ogame->SetTime(ogame->GetWorldTimer()->GetDay(), now / 60, now % 60);
  Log("panel: clock %d:%02d, was %d:%02d", now / 60, now % 60, g_minutesOpened / 60, g_minutesOpened % 60);
  g_minutesOpened = now;
}

static void Set(int i, float value) {
  const Entry& e = kEntries[i];
  if (!e.key) return;
  if (e.Own()) return;
  if (e.flag) {
    g_wanted.*e.flag = value > 0;
    return;
  }
  value = std::clamp(value, 0.0f, 2.0f);
  if (value > 0) g_last[i] = value;
  g_wanted.*e.value = value;
}
static bool IsOn(int i) {
  const Entry& e = kEntries[i];
  return e.Own() || (e.flag ? g_wanted.*e.flag : g_wanted.*e.value > 0);
}
// what a setting is at first. The exposure makes the picture too bright for many
static float Usual(int i) { return kEntries[i].value == &Settings::daylight || kEntries[i].flag == &Settings::parry ? 0.0f : 1.0f; }

// ---- presets. Some are built in, any number can lie as files in System\zVisuals-presets. They look like [VISUALS] in Gothic.ini, so that part of it works as well.
// What a file does not name gets its usual value: the same file gives everybody the same picture
struct Preset {
  std::wstring name[2], hint[2];
  Settings all;
};
static std::vector<Preset> g_presets;
// the settings of the player that are no preset: nobody loses them by looking at the others
static Settings g_own;
static bool g_hasOwn = false;
static std::wstring g_told;
// for the log
static std::string Plain(const std::wstring& text) {
  char s[600] = {};
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, s, sizeof(s) - 1, nullptr, nullptr);
  return s;
}
static std::wstring PresetFolder() {
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::wstring path = exe;
  return path.substr(0, path.find_last_of(L"/\\") + 1) + L"zVisuals-presets\\";
}
static int NumberOf(const Settings& s, const Entry& e) { return e.flag ? (s.*e.flag ? 1 : 0) : (int)lroundf(s.*e.value * 100); }
static void Put(Settings& s, const Entry& e, int number) {
  if (e.flag) s.*e.flag = number > 0;
  else s.*e.value = std::clamp(number, 0, 200) / 100.0f;
}
static bool Same(const Settings& a, const Settings& b) {
  for (const Entry& e : kEntries)
    if (e.key && !e.Own() && NumberOf(a, e) != NumberOf(b, e)) return false;
  return true;
}
// two files may have the same settings: the one that was chosen counts
static int g_presetAt = -1;
static int PresetNow() {
  if (g_presetAt >= 0 && g_presetAt < (int)g_presets.size() && Same(g_presets[g_presetAt].all, g_wanted)) return g_presetAt;
  for (size_t i = 0; i < g_presets.size(); i++)
    if (Same(g_presets[i].all, g_wanted)) return (int)i;
  return -1;
}
static Settings Usual() {
  Settings s = g_wanted;
  for (int i = 0; i < kCount; i++)
    if (kEntries[i].key && !kEntries[i].Own()) Put(s, kEntries[i], (int)lroundf(Usual(i) * 100));
  return s;
}
// how many settings the text has
static int ReadPreset(const std::string& text, Settings& to) {
  int found = 0;
  bool ours = true;
  for (size_t at = 0; at < text.size();) {
    const size_t end = std::min(text.find_first_of("\r\n", at), text.size());
    std::string line = text.substr(at, end - at);
    at = end + 1;
    line.erase(0, std::min(line.find_first_not_of(" \t\xEF\xBB\xBF"), line.size()));
    if (line.empty() || line[0] == ';') continue;
    if (line[0] == '[') {
      ours = _strnicmp(line.c_str(), "[VISUALS]", 9) == 0;
      continue;
    }
    const size_t is = line.find('=');
    if (!ours || is == std::string::npos) continue;
    std::string key = line.substr(0, is);
    key.erase(key.find_last_not_of(" \t") + 1);
    for (const Entry& e : kEntries)
      if (e.key && !e.Own() && !_stricmp(e.key, key.c_str())) {
        Put(to, e, atoi(line.c_str() + is + 1));
        found++;
      }
  }
  return found;
}
static void ReadPresets() {
  g_presets.clear();
  g_presetAt = -1;
  Settings all = g_wanted, grass = g_wanted;
  for (const Entry& e : kEntries) {
    if (!e.key || e.Own()) continue;
    Put(all, e, 100);
    // the last two take nothing away: all pixels, and the sky of the game
    bool stays = e.flag == &Settings::on || e.flag == &Settings::shader || e.flag == &Settings::valley;
    for (float Settings::* v : { &Settings::grass, &Settings::grassFar, &Settings::scale }) stays |= e.value == v;
    Put(grass, e, stays ? 100 : 0);
  }
  g_presets.push_back({ { L"Everything", L"Wszystko" },
                        { L"All effects, also exposure and parries, which are off at first", L"Wszystkie efekty, także ekspozycja i parowanie" },
                        all });
  g_presets.push_back({ { L"Only grass", L"Tylko trawa" }, { L"The game as it was, with grass", L"Gra jak dawniej, tylko z trawą" }, grass });
  g_presets.push_back({ { L"Default", L"Domyślny" },
                        { L"As after the installation: without exposure and parries", L"Jak po instalacji: bez ekspozycji i parowania" },
                        Usual() });
  const std::wstring folder = PresetFolder();
  std::vector<std::wstring> files;
  WIN32_FIND_DATAW f{};
  const HANDLE h = FindFirstFileW((folder + L"*.ini").c_str(), &f);
  if (h == INVALID_HANDLE_VALUE) return;
  do
    if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !f.nFileSizeHigh && f.nFileSizeLow <= 0x40000) files.push_back(f.cFileName);
  while (files.size() < 200 && FindNextFileW(h, &f));
  FindClose(h);
  std::sort(files.begin(), files.end(), [](const std::wstring& a, const std::wstring& b) {
    return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(), -1, b.c_str(), -1) == CSTR_LESS_THAN;
  });
  for (const std::wstring& name : files) {
    FILE* const in = _wfopen((folder + name).c_str(), L"rb");
    if (!in) continue;
    std::string text(0x40000, 0);
    text.resize(fread(&text[0], 1, text.size(), in));
    fclose(in);
    Settings s = Usual();
    const int found = ReadPreset(text, s);
    Log("panel: preset %s has %d settings", Plain(name).c_str(), found);
    if (!found) continue;
    const std::wstring plain = name.substr(0, name.size() - 4), hint = L"System\\zVisuals-presets\\" + name;
    if (plain == L"Previous")
      g_presets.push_back(
          { { L"Previous settings", L"Poprzednie ustawienia" }, { L"Your own, before you chose a preset", L"Twoje własne, sprzed wybrania presetu" }, s });
    else g_presets.push_back({ { plain, plain }, { hint, hint }, s });
  }
}
static bool WritePreset(const std::wstring& name, const Settings& s) {
  const std::wstring folder = PresetFolder();
  CreateDirectoryW(folder.c_str(), nullptr);
  FILE* const out = _wfopen((folder + name + L".ini").c_str(), L"wb");
  if (!out) {
    Log("!!! panel: preset %s cannot be written", Plain(name).c_str());
    return false;
  }
  fputs(
      "; A preset of zVisuals " ZV_VERSION
      ". Put this file into System\\zVisuals-presets of Gothic and choose it with F7.\r\n; Its name in the game is that of the file. 0 = off, 100 = normal, up to 200\r\n[VISUALS]\r\n",
      out);
  for (const Entry& e : kEntries)
    if (e.key && !e.Own()) fprintf(out, "%s=%d\r\n", e.key, NumberOf(s, e) * (e.flag == &Settings::valley ? 100 : 1));
  fclose(out);
  Log("panel: preset %s written", Plain(name).c_str());
  return true;
}
static void NextPreset(int way) {
  const int count = (int)g_presets.size();
  int at = PresetNow();
  if (at < 0) {
    g_own = g_wanted;
    g_hasOwn = true;
    at = count;
  }
  const int all = count + (g_hasOwn ? 1 : 0);
  at = (at + way + all) % all;
  g_presetAt = at < count ? at : -1;
  g_wanted = at < count ? g_presets[at].all : g_own;
}
static void SharePreset() {
  if (const int at = PresetNow(); at >= 0) {
    g_told = Say(L"There is a preset with these settings: ", L"Takie ustawienia ma już preset: ") + g_presets[at].name[Language()];
    return;
  }
  const std::wstring folder = PresetFolder();
  std::wstring name;
  for (int i = 1; i < 1000; i++) {
    name = L"Preset " + std::to_wstring(i);
    if (GetFileAttributesW((folder + name + L".ini").c_str()) == INVALID_FILE_ATTRIBUTES) break;
  }
  if (!WritePreset(name, g_wanted)) {
    g_told = Say(L"The file cannot be written", L"Nie da się zapisać pliku");
    return;
  }
  g_told = Say(L"Written: System\\zVisuals-presets\\", L"Zapisano: System\\zVisuals-presets\\") + name + L".ini";
  ReadPresets();
  // the own settings are that file now
  g_hasOwn = false;
}
static void Switch(int i) {
  if (kEntries[i].preset) NextPreset(1);
  else if (kEntries[i].file) SharePreset();
  else if (kEntries[i].sky) SetWeather((Weather() + 1) % 4);
  else if (kEntries[i].key && !kEntries[i].clock) Set(i, IsOn(i) ? 0 : kEntries[i].flag ? 1 : g_last[i] > 0 ? g_last[i] : 1);
}

// into the options of the game, which it writes when it ends, and into the file, for the case that it does not end by itself
static void Save() {
  char exe[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  std::string path = exe;
  path = path.substr(0, path.find_last_of("/\\") + 1) + "Gothic.ini";
  int changed = 0;
  for (const Entry& e : kEntries) {
    if (!e.key || e.Own()) continue;
    if (e.flag ? g_wanted.*e.flag == g_before.*e.flag : fabsf(g_wanted.*e.value - g_before.*e.value) < 0.004f) continue;
    const int value = e.flag ? (g_wanted.*e.flag ? 1 : 0) : (int)lroundf(g_wanted.*e.value * 100);
    // ValleySky is read as percent
    const int written = e.flag == &Settings::valley ? value * 100 : value;
    zoptions->WriteInt(zSTRING("VISUALS"), e.key, written, 0);
    WritePrivateProfileStringA("VISUALS", e.key, std::to_string(written).c_str(), path.c_str());
    Log("panel: %s = %d", e.key, written);
    changed++;
  }
  // whoever tries a preset can go back to what was there before, also on another day
  if (changed && PresetNow() >= 0 && std::none_of(g_presets.begin(), g_presets.end(), [](const Preset& p) { return Same(p.all, g_before); }))
    WritePreset(L"Previous", g_before);
  if (changed) g_before = g_wanted;
}

// ================================================================ what it costs
// ---- each setting by itself: a few pictures without it, between pictures with it. So also those count that are only a part of a large shader or of the
// drawing of the game. It goes on until somebody stops it, and gets more exact with each round
static const int kSkip = 7, kEach = 22;
struct CostOf {
  double gpu = 0, cpu = 0;
  int n = 0;
};
static CostOf g_costOf[kCount], g_costOfAll;
// how much two measurements of the same differ
static double g_noiseSum[2] = {};
static int g_noiseCount = 0;
static bool g_probing = false, g_costsShown = true, g_costsBySetting = false;
static int g_phase = 0, g_phaseFrame = 0, g_rounds = 0;
static std::vector<int> g_steps;
// what was off in which phase, and what was measured in it
static std::unordered_map<int, int> g_phaseOf;
static std::unordered_map<int, std::pair<std::vector<float>, std::vector<float>>> g_samples;
static bool CanProbe(int i) {
  const Entry& e = kEntries[i];
  if (!e.key || !e.value || g_wanted.*e.value <= 0) return false;
  // these would build everything anew, or cost nothing
  for (float Settings::* v : { &Settings::scale, &Settings::grassFar, &Settings::night })
    if (e.value == v) return false;
  return true;
}
static void ProbeEnd() {
  g_probing = false;
  g_samples.clear();
  g_phaseOf.clear();
  g_lifeRests = false;
  Profile_Tag(0);
  Profile_Probes().clear();
}
static void ProbeBegin() {
  ProbeEnd();
  for (CostOf& c : g_costOf) c = {};
  g_costOfAll = {};
  g_noiseSum[0] = g_noiseSum[1] = g_noiseCount = 0;
  g_steps = { -1 };
  for (int i = 0; i < kCount; i++)
    if (CanProbe(i)) g_steps.push_back(i);
  g_phase = g_phaseFrame = g_rounds = 0;
  g_probing = true;
}
// Something else may use the graphics card at the same time, and that only ever adds: the quicker ones tell the truth
static float Typical(std::vector<float> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  const size_t n = std::max<size_t>(v.size() * 2 / 5, 1);
  float sum = 0;
  for (size_t i = 0; i < n; i++) sum += v[i];
  return sum / n;
}
static void ProbeCollect() {
  for (const Probe& p : Profile_Probes()) {
    auto& s = g_samples[p.tag];
    s.first.push_back(p.gpu);
    s.second.push_back(p.cpu);
    // the phases have the numbers 1, 2, 3...; the odd ones have everything. One is done when the next but one after it begins to come in
    const int off = p.tag - 2;
    if (off < 2 || off % 2 || !g_samples.count(off) || !g_samples.count(off - 1) || !g_samples.count(off + 1)) continue;
    auto &without = g_samples[off], &before = g_samples[off - 1], &after = g_samples[off + 1];
    CostOf& to = g_phaseOf[off] < 0 ? g_costOfAll : g_costOf[g_phaseOf[off]];
    const float g[3] = { Typical(before.first), Typical(after.first), Typical(without.first) },
                p_[3] = { Typical(before.second), Typical(after.second), Typical(without.second) };
    to.gpu += (g[0] + g[1]) / 2 - g[2];
    to.cpu += (p_[0] + p_[1]) / 2 - p_[2];
    g_noiseSum[0] += fabsf(g[0] - g[1]);
    g_noiseSum[1] += fabsf(p_[0] - p_[1]);
    g_noiseCount++;
    to.n++;
    g_samples.erase(off - 1);
    g_samples.erase(off);
    g_phaseOf.erase(off);
  }
  Profile_Probes().clear();
}
bool Panel_Probe() {
  g_lifeRests = false;
  if (!g_probing) return false;
  ProbeCollect();
  if (++g_phaseFrame > kSkip + kEach) {
    g_phaseFrame = 1;
    g_phase++;
    if (g_phase % (2 * (int)g_steps.size()) == 0) g_rounds++;
  }
  Profile_Tag(g_phaseFrame > kSkip ? g_phase + 1 : 0);
  if (g_phase % 2 == 0) return false;
  const int step = g_steps[g_phase / 2 % g_steps.size()];
  g_phaseOf[g_phase + 1] = step;
  if (step < 0) return true;
  // they would be gone afterwards, so they only rest
  if (kEntries[step].value == &Settings::life) g_lifeRests = true;
  else g_set.*kEntries[step].value = 0;
  return false;
}
static void CostsToLog() {
  const Costs& c = Profile_Costs();
  if (c.pictures < 30) return;
  float gpu[2] = {}, cpu[2] = {};
  for (int i = 0; i < COSTS; i++)
    if (Cost_Counts(i)) {
      gpu[!Cost_Game(i)] += c.row[i].gpuMean;
      cpu[!Cost_Game(i)] += c.row[i].cpuMean;
    }
  Log("COSTS of %d pictures, %.2f ms each. Graphics card: game %.2f, zVisuals %.2f ms. Processor: game %.2f, zVisuals %.2f ms", c.pictures, c.pictureMean,
      gpu[0], gpu[1], cpu[0], cpu[1]);
  for (int i = 0; i < COSTS; i++)
    if (c.row[i].gpuMean > 0.0005f || c.row[i].cpuMean > 0.0005f)
      Log("COSTS %-32s gpu %6.3f  cpu %6.3f ms", Plain(kCosts[i].name[0]).c_str(), c.row[i].gpuMean, c.row[i].cpuMean);
  if (g_costOfAll.n) Log("COSTS without zVisuals: gpu %6.3f  cpu %6.3f ms less", g_costOfAll.gpu / g_costOfAll.n, g_costOfAll.cpu / g_costOfAll.n);
  for (int i = 0; i < kCount; i++)
    if (g_costOf[i].n)
      Log("COSTS without %-18s gpu %6.3f  cpu %6.3f ms less (%d)", kEntries[i].key, g_costOf[i].gpu / g_costOf[i].n, g_costOf[i].cpu / g_costOf[i].n,
          g_costOf[i].n);
}

static void Close(bool unpause) {
  if (!g_open) return;
  g_open = false;
  if (g_probing) ProbeEnd();
  CostsToLog();
  Profile_Watch(false);
  g_drag = -1;
  if (unpause && g_paused && ogame) ogame->Unpause();
  if (ogame) ogame->SetShowPlayerStatus(g_bars);
  g_paused = false;
  ClockDone();
  zinput->ClearKeyBuffer();
  Save();
}

// Gets every key while the window is open, so that the game sees none
struct Catcher : zCInputCallback {
  int HandleEvent(int key) override;
};
static Catcher* g_catcher = nullptr;
static ULONGLONG g_openedAt = 0;
static void Choose(int way) {
  do g_chosen = (g_chosen + way + kCount) % kCount;
  while (!kEntries[g_chosen].key);
  g_byKeys = true;
}
int Catcher::HandleEvent(int key) {
  if (!g_open) return FALSE;
  const Entry& e = kEntries[g_chosen];
  switch (key) {
    case KEY_ESCAPE: Close(true); break;
    case KEY_F7:
      if (GetTickCount64() - g_openedAt > 250) Close(true);
      break;
    case KEY_UPARROW: Choose(-1); break;
    case KEY_DOWNARROW: Choose(1); break;
    case KEY_LEFTARROW:
      if (e.preset) NextPreset(-1);
      else if (e.clock) SetMinutes((Minutes() - 1) / 15 * 15);
      else if (e.sky) SetWeather(std::max(Weather() - 1, 0));
      else Set(g_chosen, e.value ? roundf(g_wanted.*e.value * 20 - 1) / 20 : 0);
      break;
    case KEY_RIGHTARROW:
      if (e.preset) NextPreset(1);
      else if (e.clock) SetMinutes((Minutes() + 15) / 15 * 15);
      else if (e.sky) SetWeather(std::min(Weather() + 1, 3));
      else Set(g_chosen, e.value ? roundf(g_wanted.*e.value * 20 + 1) / 20 : 1);
      break;
    case KEY_RETURN:
    case KEY_SPACE: Switch(g_chosen); break;
    case KEY_BACKSPACE:
      if (e.preset) g_wanted = g_before;
      else if (e.clock) SetMinutes(g_minutesBefore);
      else if (e.sky) SetWeather(0);
      else Set(g_chosen, Usual(g_chosen));
      break;
    case MOUSE_WHEELUP:
      g_scroll -= 3;
      g_byKeys = false;
      break;
    case MOUSE_WHEELDOWN:
      g_scroll += 3;
      g_byKeys = false;
      break;
    case MOUSE_BUTTONRIGHT: g_right = true; break;
    default: break;
  }
  return TRUE;
}
static void Open() {
  if (!g_catcher) g_catcher = new Catcher;
  g_catcher->SetEnableHandleEvent(TRUE);
  g_catcher->SetHandleEventTop();
  g_paused = !ogame->IsOnPause();
#if defined(__G1)
  if (g_paused) ogame->Pause();
#else
  if (g_paused) ogame->Pause(FALSE);
#endif
  if (g_paused && ogame->pause_screen) screen->RemoveItem(ogame->pause_screen);
  g_bars = ogame->GetShowPlayerStatus();
  ogame->SetShowPlayerStatus(FALSE);
  if (g_x <= 0) {
    g_x = zrenderer->vid_ydim * 0.3f;
    g_y = zrenderer->vid_ydim * 0.3f;
  }
  g_before = g_wanted;
  g_hasOwn = false;
  g_told.clear();
  ReadPresets();
  for (int i = 0; i < kCount; i++)
    if (kEntries[i].value && g_wanted.*kEntries[i].value > 0) g_last[i] = g_wanted.*kEntries[i].value;
  g_minutesBefore = g_minutesOpened = Minutes();
  g_weatherBefore = Weather();
  g_openedAt = GetTickCount64();
  g_costsShown = zoptions->ReadInt(zSTRING("VISUALS"), "PanelCosts", 1) != 0;
  Profile_Watch(true);
  g_open = true;
}

static bool Button(float x, float y, float w, float h, const wchar_t* text) {
  const bool over = g_x >= x && g_x < x + w && g_y >= y && g_y < y + h;
  Box(x, y, w, h, over ? 0xFF6E5A34 : 0xFF3A3228);
  Write(x + (w - Wide(text, 0)) / 2, y + (h - g_fonts[0].high) / 2, text, 0, 0xFFF0E6D2);
  return over && g_clicked;
}

static std::wstring Number(double value, int digits = 2) {
  wchar_t text[32];
  swprintf(text, 32, L"%.*f", digits, value);
  if (Language())
    for (wchar_t* c = text; *c; c++)
      if (*c == L'.') *c = L',';
  // no -0,00
  return text[0] == L'-' && std::all_of(text + 1, text + wcslen(text), [](wchar_t c) { return c == L'0' || c == L',' || c == L'.'; }) ? text + 1 : text;
}
static void DrawCosts(float s) {
  static const DWORD kGold = 0xFFC9A050, kGray = 0xFF7B7468, kBlue = 0xFF5F86A8, kBright = 0xFFF0E6D2, kTitle = 0xFFF2D9A0, kPale = 0xFF9C917E;
  const float left = 16 * s + 500 * s, W = std::min(590 * s, zrenderer->vid_xdim - left - 32 * s), pad = 14 * s, Y = 16 * s, row = 20 * s, head = 40 * s;
  if (W < 300 * s) return;
  if (!g_costsShown) {
    if (Button(zrenderer->vid_xdim - 16 * s - 150 * s, Y, 150 * s, 28 * s, Say(L"Show costs", L"Pokaż koszty"))) {
      g_costsShown = true;
      zoptions->WriteInt(zSTRING("VISUALS"), "PanelCosts", 1, 0);
    }
    return;
  }
  const float X = zrenderer->vid_xdim - 16 * s - W;
  const Costs& c = Profile_Costs();
  const int L = Language();

  // the order changes once in a second, so that it can be read
  struct Line {
    int what;
    double gpu, gpuMean, cpu, cpuMean;
    bool game;
  };
  static std::vector<int> order[2];
  static ULONGLONG sorted = 0;
  float gpu[2] = {}, cpu[2] = {}, gpuNow[2] = {}, cpuNow[2] = {};
  for (int i = 0; i < COSTS; i++)
    if (Cost_Counts(i)) {
      const int ours = !Cost_Game(i);
      gpu[ours] += c.row[i].gpuMean;
      cpu[ours] += c.row[i].cpuMean;
      gpuNow[ours] += c.row[i].gpu;
      cpuNow[ours] += c.row[i].cpu;
    }
  const double allGpu = std::max(gpu[0] + gpu[1], 0.001f), allCpu = std::max(cpu[0] + cpu[1], 0.001f);
  if (GetTickCount64() - sorted > 1000 || (c.pictures < 30 && !order[0].empty() && order[0].size() < 5)) {
    sorted = GetTickCount64();
    for (auto& o : order) o.clear();
    for (int i = 0; i < COSTS; i++)
      if (Cost_Counts(i) && (c.row[i].gpuMean >= 0.005f || c.row[i].cpuMean >= 0.005f)) order[0].push_back(i);
    std::sort(order[0].begin(), order[0].end(), [&](int a, int b) { return c.row[a].gpuMean + c.row[a].cpuMean > c.row[b].gpuMean + c.row[b].cpuMean; });
    for (int i = 0; i < kCount; i++)
      if (g_costOf[i].n) order[1].push_back(i);
    std::sort(order[1].begin(), order[1].end(),
              [&](int a, int b) { return (g_costOf[a].gpu + g_costOf[a].cpu) / g_costOf[a].n > (g_costOf[b].gpu + g_costOf[b].cpu) / g_costOf[b].n; });
  }
  const std::vector<int>& lines = order[g_costsBySetting];
  const float above = head + 134 * s, below = 56 * s;
  const int room = std::max((int)((zrenderer->vid_ydim - 32 * s - above - below) / row), 1), shown = std::min((int)lines.size(), room);
  const float tall = above + std::max(shown, g_costsBySetting ? 6 : 12) * row + below;
  Box(X - 1, Y - 1, W + 2, tall + 2, 0xFF6E5A34);
  Box(X, Y, W, tall, 0xE6181512);
  Box(X, Y, W, head, 0xFF2A241C);
  const auto middle = [&](float y, float h) { return y + (h - g_fonts[0].high) / 2; };
  const auto right = [&](float x, float y, const std::wstring& text, DWORD color) { Write(x - Wide(text, 0), y, text, 0, color); };
  Write(X + pad, Y + (head - g_fonts[1].high) / 2, Say(L"Costs of a picture", L"Koszty klatki"), 1, kTitle);
  const float hideW = 60 * s, tabW = 118 * s;
  float at = X + W - pad - hideW;
  if (Button(at, Y + 8 * s, hideW, head - 16 * s, Say(L"Hide", L"Ukryj"))) {
    g_costsShown = false;
    zoptions->WriteInt(zSTRING("VISUALS"), "PanelCosts", 0, 0);
  }
  for (int tab = 1; tab >= 0; tab--) {
    at -= tabW + 6 * s;
    if (Button(at, Y + 8 * s, tabW, head - 16 * s, tab ? Say(L"By setting", L"Ustawienia") : Say(L"By part", L"Części obrazu"))) {
      g_costsBySetting = tab;
      if (tab && !g_probing && !g_costOfAll.n) ProbeBegin();
    }
    if (g_costsBySetting == (tab != 0)) Box(at, Y + head - 10 * s, tabW, 2 * s, kTitle);
  }

  // the whole picture: how much of it each of the two works
  float y = Y + head + 8 * s;
  Write(X + pad, y, Number(c.picture > 0 ? 1000 / c.picture : 0, 0) + Say(L" pictures per second", L" kl./s") + L"   (" + Number(c.picture, 1) + L" ms)", 1,
        kBright);
  right(X + W - pad, y,
        std::wstring(Say(L"mean ", L"średnio ")) + Number(c.pictureMean > 0 ? 1000 / c.pictureMean : 0, 0) + Say(L", of ", L", z ") +
            std::to_wstring(c.pictures) + Say(L" pictures", L" klatek"),
        kPale);
  y += 26 * s;
  const float *const now[2] = { gpuNow, cpuNow }, *const mean[2] = { gpu, cpu };
  for (int k = 0; k < 2; k++) {
    const float whole = std::max(c.pictureMean, mean[k][0] + mean[k][1]), barX = X + pad + 118 * s, barW = W - 2 * pad - 118 * s;
    Write(X + pad, y, k ? Say(L"Processor", L"Procesor") : Say(L"Graphics card", L"Karta graficzna"), 0, kBright);
    Box(barX, y + 3 * s, barW, 13 * s, 0xFF2A241C);
    if (whole > 0) {
      Box(barX, y + 3 * s, barW * mean[k][0] / whole, 13 * s, kGray);
      Box(barX + barW * mean[k][0] / whole, y + 3 * s, barW * mean[k][1] / whole, 13 * s, k ? kBlue : kGold);
    }
    const float sum = std::max(mean[k][0] + mean[k][1], 0.001f);
    const std::wstring text = std::wstring(Say(L"game ", L"gra ")) + Number(mean[k][0]) + L"   zVisuals " + Number(mean[k][1]) + L" ms = " +
                              Number(mean[k][1] / sum * 100, 0) + Say(L"% of the work, now ", L"% pracy, teraz ") + Number(now[k][1]) + L" ms";
    Write(barX, y + 18 * s, text, 0, kPale);
    y += 40 * s;
  }
  Box(X + pad, y, W - 2 * pad, 1, 0xFF4A3F2C);
  y += 2 * s;
  // the columns
  const float each = 56 * s, last = X + W - pad;
  const auto column = [&](int i) { return last - (5 - i) * each; };
  const DWORD blue = 0xFF9DBAD2;
  if (!g_costsBySetting) {
    const wchar_t* const titles[6] = { L"GPU", Say(L"mean", L"średnio"), L"%", L"CPU", Say(L"mean", L"średnio"), L"%" };
    for (int i = 0; i < 6; i++) right(column(i), y, titles[i], i < 3 ? kTitle : blue);
  } else {
    const wchar_t* const titles[4] = { L"GPU", L"%", L"CPU", L"%" };
    for (int i = 0; i < 4; i++) right(column(i + 2), y, titles[i], i < 2 ? kTitle : blue);
    Write(X + pad, y, Say(L"less work without it", L"o tyle mniej pracy bez niego"), 0, kPale);
  }
  y += row + 2 * s;
  const float firstY = y;
  for (int i = 0; i < shown; i++, y += row) {
    const int what = lines[i];
    const bool setting = g_costsBySetting, game = !setting && Cost_Game(what);
    const double g = setting ? g_costOf[what].gpu / g_costOf[what].n : c.row[what].gpuMean,
                 p = setting ? g_costOf[what].cpu / g_costOf[what].n : c.row[what].cpuMean;
    const float full = W - 2 * pad + 8 * s;
    Box(X + pad - 4 * s, y + s, full * (float)std::clamp(g / allGpu, 0.0, 1.0), row - 5 * s, game ? 0x407B7468 : 0x50C9A050);
    Box(X + pad - 4 * s, y + row - 4 * s, full * (float)std::clamp(p / allCpu, 0.0, 1.0), 2 * s, 0xB05F86A8);
    const float t = middle(y, row - 3 * s);
    const DWORD color = game || (setting && g_noiseCount && fabs(g) < g_noiseSum[0] / g_noiseCount / sqrt((double)g_costOf[what].n) &&
                                 fabs(p) < g_noiseSum[1] / g_noiseCount / sqrt((double)g_costOf[what].n))
                            ? kPale
                            : kBright;
    if (setting) {
      const bool over = g_x >= X && g_x < X + W && g_y >= y && g_y < y + row;
      if (over) {
        Box(X + pad - 4 * s, y, full, row - s, 0x30FFFFFF);
        if (g_clicked) {
          g_chosen = what;
          g_byKeys = true;
        }
      }
      Write(X + pad, t, kEntries[what].name[L], 0, color);
      right(column(2), t, Number(g), color);
      right(column(3), t, Number(g / allGpu * 100, 1), kTitle);
      right(column(4), t, Number(p), color);
      right(column(5), t, Number(p / allCpu * 100, 1), blue);
      continue;
    }
    Write(X + pad, t, kCosts[what].name[L], 0, color);
    right(column(0), t, Number(c.row[what].gpu), color);
    right(column(1), t, Number(g), color);
    right(column(2), t, Number(g / allGpu * 100, 1), kTitle);
    right(column(3), t, Number(c.row[what].cpu), color);
    right(column(4), t, Number(p), color);
    right(column(5), t, Number(p / allCpu * 100, 1), blue);
  }

  y = Y + tall - below + 10 * s;
  Box(X + pad, y - 3 * s, W - 2 * pad, 1, 0xFF4A3F2C);
  if (!g_costsBySetting) {
    Write(X + pad, y,
          Say(L"Relief, materials and the like are drawn together with the world of the game.", L"Wypukłość, materiały itp. rysują się razem ze światem gry."),
          0, kPale);
    Write(X + pad, y + 19 * s,
          Say(L"\"By setting\" shows each of them alone. The mean begins again after a change.",
              L"„Ustawienia” pokażą każde osobno. Po zmianie ustawień średnia liczy się od nowa."),
          0, kPale);
    if (c.pictures == 0) Write(X + pad, firstY, Say(L"Measuring...", L"Mierzę..."), 0, kBright);
    return;
  }
  const float bw = 150 * s;
  if (Button(X + W - pad - bw, y + 4 * s, bw, 28 * s, g_probing ? Say(L"Stop", L"Zatrzymaj") : Say(L"Measure again", L"Zmierz ponownie"))) {
    if (g_probing) ProbeEnd();
    else ProbeBegin();
  }
  std::wstring told = g_costOfAll.n ? std::wstring(Say(L"All of zVisuals: ", L"Całe zVisuals: ")) + L"GPU " + Number(g_costOfAll.gpu / g_costOfAll.n) +
                                          L", CPU " + Number(g_costOfAll.cpu / g_costOfAll.n) + L" ms   \u00B1" +
                                          Number(g_noiseSum[0] / std::max(g_noiseCount, 1) / sqrt((double)g_costOfAll.n))
                                    : std::wstring(Say(L"Switches one effect off after the other", L"Wyłącza na chwilę jeden efekt po drugim"));
  Write(X + pad, y, told, 0, kBright);
  if (g_probing) {
    const int count = 2 * (int)g_steps.size(), in = g_phase % count;
    Write(X + pad, y + 19 * s, std::wstring(Say(L"Round ", L"Runda ")) + std::to_wstring(g_rounds + 1) + L":", 0, kPale);
    const float from = X + pad + 80 * s, wide = W - 2 * pad - bw - 100 * s;
    Box(from, y + 26 * s, wide, 5 * s, 0xFF3A3228);
    Box(from, y + 26 * s, wide * in / count, 5 * s, kGold);
  } else Write(X + pad, y + 19 * s, Say(L"Click a line to find its slider", L"Kliknięcie wiersza pokazuje jego suwak"), 0, kPale);
}

static void Draw() {
  const float H = (float)zrenderer->vid_ydim, s = std::clamp(H / 1080.0f, 0.75f, 2.2f);
  if ((!g_atlas || g_scale != s) && !MakeAtlas(s)) {
    static int failed = 0;
    if (failed++ == 0) Log("!!! panel: no texture for the letters");
    if (failed > 200) Close(true);
    return;
  }
  g_corners.clear();
  const float X = 16 * s, Y = 16 * s, W = 500 * s, tall = H - 32 * s, head = 40 * s, foot = 92 * s, row = 27 * s, pad = 14 * s;
  Box(X - 1, Y - 1, W + 2, tall + 2, 0xFF6E5A34);
  Box(X, Y, W, tall, 0xE6181512);
  Box(X, Y, W, head, 0xFF2A241C);
  Write(X + pad, Y + (head - g_fonts[1].high) / 2, Say(L"zVisuals - settings", L"zVisuals - ustawienia"), 1, 0xFFF2D9A0);
  const wchar_t* keys = Say(L"F7 closes, F8 compares", L"F7 zamyka, F8 porównuje");
  const float flagW = 34 * s;
  if (Button(X + W - pad - flagW, Y + 8 * s, flagW, head - 16 * s, Language() ? L"EN" : L"PL")) {
    g_language = !Language();
    zoptions->WriteInt(zSTRING("VISUALS"), "PanelLanguage", g_language, 0);
  }
  Write(X + W - pad - flagW - 10 * s - Wide(keys, 0), Y + (head - g_fonts[0].high) / 2, keys, 0, 0xFF9C917E);

  // the list: only whole rows are shown
  const float top = Y + head + 6 * s, room = tall - head - foot - 12 * s;
  const int seen = std::max((int)(room / row), 1), most = std::max(kCount - seen, 0);
  if (g_byKeys) {
    if (g_chosen < g_scroll + 1) g_scroll = (float)g_chosen - 1;
    if (g_chosen > g_scroll + seen - 1) g_scroll = (float)(g_chosen - seen + 1);
  }
  // the bar at the side
  const float barX = X + W - 10 * s, barH = seen * row, thumb = barH * seen / kCount;
  if (most > 0) {
    float at = top + (barH - thumb) * std::clamp(g_scroll / most, 0.0f, 1.0f);
    if (g_clicked && g_x >= barX - 6 * s && g_x < X + W && g_y >= top && g_y < top + barH) {
      g_drag = kBar;
      g_grab = g_y >= at && g_y < at + thumb ? g_y - at : thumb / 2;
      g_byKeys = false;
    }
    if (g_drag == kBar) g_scroll = (g_y - g_grab - top) / (barH - thumb) * most;
    g_scroll = std::clamp(g_scroll, 0.0f, (float)most);
    at = top + (barH - thumb) * g_scroll / most;
    Box(barX, top, 5 * s, barH, 0xFF2A241C);
    Box(barX, at, 5 * s, thumb, g_drag == kBar ? 0xFFF2D9A0 : 0xFF8A7446);
  } else g_scroll = 0;

  const float slideX = X + W * 0.53f, slideW = W * 0.33f;
  const int first = (int)lroundf(g_scroll);
  for (int i = first; i < std::min(first + seen, kCount); i++) {
    const Entry& e = kEntries[i];
    const float y = top + (i - first) * row, mid = y + row / 2, textY = y + (row - g_fonts[0].high) / 2;
    if (!e.key) {
      Write(X + pad, y + (row - g_fonts[1].high) / 2, e.name[Language()], 1, 0xFFE0B867);
      Box(X + pad, y + row - 2 * s, W - 2 * pad - 10 * s, 1, 0xFF4A3F2C);
      continue;
    }
    const bool over = g_drag < 0 && g_x >= X && g_x < barX - 6 * s && g_y >= y && g_y < y + row;
    static float lastX = 0, lastY = 0;
    if (over && (g_x != lastX || g_y != lastY || g_clicked)) {
      g_chosen = i;
      g_byKeys = false;
      lastX = g_x;
      lastY = g_y;
    }
    if (g_chosen == i) Box(X + 4 * s, y, barX - X - 12 * s, row, 0x40C9A050);
    if (e.clock) {
      Write(X + pad + 24 * s, textY, e.name[Language()], 0, 0xFFF0E6D2);
      if (over && g_right) SetMinutes(g_minutesBefore);
      if (over && g_clicked && g_x >= slideX - 8 * s) g_drag = i;
      if (g_drag == i) {
        SetMinutes((int)lroundf(std::clamp((g_x - slideX) / slideW, 0.0f, 1.0f) * 96) * 15);
        g_chosen = i;
      }
      const int now = Minutes();
      const float to = slideX + slideW * now / 1440;
      Box(slideX, mid - 2 * s, slideW, 4 * s, 0xFF3A3228);
      // night, morning, day, evening
      Box(slideX + slideW * 6 / 24, mid - 2 * s, slideW * 14 / 24, 4 * s, 0xFFC9A050);
      for (int h = 6; h < 24; h += 6) Box(slideX + slideW * h / 24, mid - 5 * s, 1, 10 * s, 0xFF6E5A34);
      Box(to - 4 * s, mid - 8 * s, 8 * s, 16 * s, g_drag == i ? 0xFFFFFFFF : 0xFFF2D9A0);
      wchar_t text[8];
      swprintf(text, 8, L"%d:%02d", now / 60, now % 60);
      Write(barX - 14 * s - Wide(text, 0), textY, text, 0, 0xFFF0E6D2);
      continue;
    }
    if (e.preset || e.file) {
      Write(X + pad + 24 * s, textY, e.name[Language()], 0, 0xFFF0E6D2);
      const float from = X + W * 0.30f, to = barX - 18 * s, arrow = 28 * s;
      if (e.file) {
        if (Button(from, y + 2 * s, to - from, row - 4 * s, Say(L"Write into a file", L"Zapisz do pliku"))) SharePreset();
        continue;
      }
      if (over && g_right) g_wanted = g_before;
      if (Button(from, y + 2 * s, arrow, row - 4 * s, L"<")) NextPreset(-1);
      if (Button(to - arrow, y + 2 * s, arrow, row - 4 * s, L">")) NextPreset(1);
      const float nameX = from + arrow + 4 * s, nameW = to - from - 2 * arrow - 8 * s;
      Box(nameX, y + 2 * s, nameW, row - 4 * s, 0xFF2A241C);
      const int now = PresetNow();
      std::wstring name = now >= 0 ? g_presets[now].name[Language()] : Say(L"Own settings", L"Własne ustawienia");
      if (Wide(name, 0) > nameW - 8 * s) {
        while (!name.empty() && Wide(name + L"...", 0) > nameW - 8 * s) name.pop_back();
        name += L"...";
      }
      Write(nameX + (nameW - Wide(name, 0)) / 2, textY, name, 0, now >= 0 ? 0xFFF2D9A0 : 0xFFF0E6D2);
      continue;
    }
    if (e.sky) {
      Write(X + pad + 24 * s, textY, e.name[Language()], 0, 0xFFF0E6D2);
      if (over && g_right) SetWeather(0);
      const wchar_t* const kinds[4] = { Say(L"Game", L"Z gry"), Say(L"Clear", L"Sucho"), Say(L"Rain", L"Deszcz"), Say(L"Storm", L"Burza") };
      const float from = X + W * 0.36f, each = (barX - 14 * s - from) / 4;
      for (int k = 0; k < 4; k++) {
        if (Button(from + k * each, y + 2 * s, each - 4 * s, row - 4 * s, kinds[k])) SetWeather(k);
        if (Weather() == k) Box(from + k * each, y + row - 5 * s, each - 4 * s, 3 * s, 0xFFF2D9A0);
      }
      continue;
    }
    const bool on = IsOn(i);
    const float side = 15 * s, boxX = X + pad, boxY = mid - side / 2;
    Box(boxX, boxY, side, side, 0xFF8A7446);
    Box(boxX + s, boxY + s, side - 2 * s, side - 2 * s, 0xFF1E1A15);
    if (on) Box(boxX + 4 * s, boxY + 4 * s, side - 8 * s, side - 8 * s, 0xFFF2D9A0);
    Write(boxX + side + 9 * s, textY, e.name[Language()], 0, on ? 0xFFF0E6D2 : 0xFF8C8373);
    if (over && g_right) Set(i, Usual(i));
    if (!e.value) {
      if (over && g_clicked) Switch(i);
      continue;
    }
    if (over && g_clicked) {
      if (g_x >= slideX - 8 * s) {
        g_drag = i;
      } else Switch(i);
    }
    if (g_drag == i) {
      float v = roundf(std::clamp((g_x - slideX) / slideW, 0.0f, 1.0f) * 200) / 100;
      // the middle is easy to find
      if (fabsf(v - 1) < 0.035f) v = 1;
      Set(i, v);
      g_chosen = i;
    }
    const float value = g_wanted.*e.value, at = slideX + slideW * value / 2;
    Box(slideX, mid - 2 * s, slideW, 4 * s, 0xFF3A3228);
    Box(slideX, mid - 2 * s, at - slideX, 4 * s, 0xFFC9A050);
    Box(slideX + slideW / 2, mid - 5 * s, 1, 10 * s, 0xFF6E5A34);
    Box(at - 4 * s, mid - 8 * s, 8 * s, 16 * s, g_drag == i ? 0xFFFFFFFF : 0xFFF2D9A0);
    const std::wstring number = std::to_wstring((int)lroundf(value * 100));
    Write(barX - 14 * s - Wide(number, 0), textY, number, 0, 0xFFF0E6D2);
  }

  // what the chosen one does, and what counts for all
  const float footY = Y + tall - foot;
  Box(X, footY, W, foot, 0xFF2A241C);
  std::wstring hint = kEntries[g_chosen].hint[Language()];
  if (kEntries[g_chosen].file && !g_told.empty()) hint = g_told;
  if (kEntries[g_chosen].preset) {
    const int now = PresetNow();
    hint = now >= 0 ? g_presets[now].hint[Language()]
                    : Say(L"Files from others belong into System\\zVisuals-presets", L"Pliki od innych wrzuć do System\\zVisuals-presets");
  }
  Write(X + pad, footY + 7 * s, hint, 0, 0xFFF2D9A0);
  Write(X + pad, footY + 27 * s, Say(L"Right button: default. Saved when the panel closes", L"Prawy przycisk: wartość domyślna. Zapis przy zamknięciu panelu"),
        0, 0xFF9C917E);
  const float by = footY + foot - 34 * s, bh = 26 * s, bw = (W - 2 * pad - 16 * s) / 3;
  if (Button(X + pad, by, bw, bh, Say(L"Defaults", L"Domyślne")))
    for (int i = 0; i < kCount; i++) Set(i, Usual(i));
  if (Button(X + pad + bw + 8 * s, by, bw, bh, Say(L"Undo changes", L"Cofnij zmiany"))) {
    g_wanted = g_before;
    SetMinutes(g_minutesBefore);
    SetWeather(g_weatherBefore);
  }
  const bool leave = Button(X + pad + 2 * (bw + 8 * s), by, bw, bh, Say(L"Save and close", L"Zapisz i zamknij"));

  DrawCosts(s);

  // the pointer
  for (int i = 0; i < 14; i++) {
    Box(g_x, g_y + i * s, (i + 2) * 0.72f * s, s + 1, 0xFF000000);
    if (i > 1) Box(g_x + s, g_y + i * s, (i - 1) * 0.72f * s, s + 1, 0xFFFFFFFF);
  }
  Show();
  if (leave) Close(true);
}

// for tests: ZVISUALS_PANEL = opens it, moves things as a hand would do it, and saves what can be seen
static bool TestHand() {
  static int frame = 0;
  static float s = 0;
  s = std::clamp(zrenderer->vid_ydim / 1080.0f, 0.75f, 2.2f);
  const float X = 16 * s, W = 500 * s, top = 16 * s + 46 * s, row = 27 * s;
  auto place = [&](const char* key) {
    for (int i = 0; i < kCount; i++)
      if (kEntries[i].key && !strcmp(kEntries[i].key, key)) {
        const float most = (float)std::max(kCount - (int)((zrenderer->vid_ydim - 32 * s - 144 * s) / row), 0);
        g_scroll = std::clamp(i - 8.0f, 0.0f, most);
        g_y = top + (i - lroundf(g_scroll) + 0.5f) * row;
        return i;
      }
    return 0;
  };
  static int water = 0, grass = 0;
  bool down = false;
  frame++;
  if (frame == 1) {
    water = place("Water");
    g_x = X + W * 0.53f + W * 0.33f * 0.5f;
  }
  if (frame > 60 && frame < 100) {
    down = true;
    g_x = X + W * 0.53f + W * 0.33f * std::max(0.5f - (frame - 60) * 0.02f, 0.0f);
  }
  if (frame == 160) {
    Log("TEST panel: water is %.2f, should be 0", g_wanted.water);
    grass = place("Grass");
    g_x = X + 20 * s;
  }
  if (frame == 165) down = true;
  if (frame == 220) {
    Log("TEST panel: grass is %.2f, should be 0", g_wanted.grass);
    down = true;
  }
  if (frame == 230) g_right = true;
  if (frame == 280) {
    Log("TEST panel: grass is %.2f, should be 1", g_wanted.grass);
    place("Water");
  }
  if (frame == 281) g_right = true;
  if (frame == 340) Log("TEST panel: water is %.2f, should be 1", g_wanted.water);
  if (frame == 341) Set(water, 0.6f);
  if (frame == 342) {
    SetMinutes(21 * 60 + 45);
    Log("TEST panel: clock %d, should be 1305", Minutes());
  }
  if (frame == 343) {
    place("Hour");
    const float was = g_wanted.daylight;
    for (int i = 0; i < kCount; i++)
      if (kEntries[i].value == &Settings::daylight) {
        Set(i, 1);
        Set(i, Usual(i));
      }
    Log("TEST panel: exposure was %.2f, default %.2f, should be 0", was, g_wanted.daylight);
  }
  // the third of the four buttons is rain, a right click gives the weather back to the game, and then a storm that has time to come
  const float kinds = X + W * 0.36f, each = (X + W - 24 * s - kinds) / 4;
  if (frame == 401) {
    place("Weather");
    g_x = kinds + each * 2.5f;
  }
  if (frame == 405) down = true;
  if (frame == 410) {
    Log("TEST panel: weather %d, should be 2", Weather());
    g_right = true;
  }
  if (frame == 415) {
    Log("TEST panel: weather %d, should be 0", Weather());
    g_x = kinds + each * 3.5f;
  }
  if (frame == 420) down = true;
  if (frame == 425) Log("TEST panel: weather %d, should be 3", Weather());
  if (frame == 500) {
    Log("TEST panel: parry %d, should be 0", g_wanted.parry);
    place("Parry");
    g_x = X + 20 * s;
  }
  if (frame == 505) down = true;
  if (frame == 560) {
    Log("TEST panel: parry %d, should be 1", g_wanted.parry);
    g_right = true;
  }
  if (frame == 565) { Log("TEST panel: parry %d after a right click, should be 0", g_wanted.parry); }
  if (frame == 570) down = true;
  // presets with the arrow at the right: what is there now, everything, only grass. Then one's own again, which go into a file, and only grass stays
  auto told = [&](const char* what) {
    const int now = PresetNow();
    Log("TEST preset: %s: %s of %u, water %.2f, grass %.2f, exposure %.2f, parry %d, scale %.2f", what,
        now >= 0 ? Plain(g_presets[now].name[0]).c_str() : "own", (unsigned)g_presets.size(), g_wanted.water, g_wanted.grass, g_wanted.daylight, g_wanted.parry,
        g_wanted.scale);
  };
  const float next = X + W - 28 * s - 14 * s;
  if (frame == 600) {
    place("Preset");
    g_x = next;
    told("at first, should be own");
  }
  if (frame == 605) down = true;
  if (frame == 640) {
    told("should be everything");
    down = true;
  }
  if (frame == 700) {
    told("should be only grass");
    g_x = X + W * 0.30f + 14 * s;
  }
  if (frame == 705 || frame == 710) down = true;
  if (frame == 715) {
    told("should be own");
    place("PresetFile");
    g_x = next - 60 * s;
  }
  if (frame == 720) down = true;
  if (frame == 730) {
    told("should be a file");
    down = true;
  }
  if (frame == 760) {
    place("Preset");
    g_x = next;
    for (int i = 0; i < 20 && PresetNow() != 1; i++) NextPreset(1);
    told("should be only grass");
  }
  if (frame == 800) {
    g_catcher->HandleEvent(KEY_ESCAPE);
    Log("TEST panel: %s, game %s", g_open ? "STILL OPEN" : "closed", ogame->IsOnPause() ? "STILL PAUSED" : "goes on");
  }
  return down;
}
static void Picture() {
  static int frame = 0;
  frame++;
  for (int at : { 55, 155, 215, 341, 395, 550, 635, 695, 728, 755, 790 })
    if (frame == at) {
      char path[64];
      sprintf(path, "zVisuals-panel-%03d.bmp", at);
      Post_Save(path);
    }
}

// How many pixels one step of the mouse is worth, like the pointer of Windows: with its speed, and with more for a quick hand if that is on there
static float PointerSpeed(float steps, float ms) {
  static const struct Pointer {
    float speed = 1;
    bool quick = true;
    Pointer() {
      int n = 10, more[3] = { 0, 0, 1 };
      SystemParametersInfoA(SPI_GETMOUSESPEED, 0, &n, 0);
      SystemParametersInfoA(SPI_GETMOUSE, 0, more, 0);
      speed = n <= 2 ? n / 32.0f : n <= 10 ? (n - 2) / 8.0f : (n - 6) / 4.0f;
      quick = more[2] != 0;
    }
  } p;
  return p.speed * (p.quick ? std::clamp(0.9f + 0.6f * steps / std::max(ms, 1.0f), 0.9f, 3.2f) : 1.5f);
}
static void MovePointer() {
  static LARGE_INTEGER before{}, frequency{};
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
  const float ms = std::min(50.0f, (now.QuadPart - before.QuadPart) * 1000.0f / frequency.QuadPart);
  before = now;
  float x = 0, y = 0, z = 0, sx = 1, sy = 1;
  zinput->GetMousePos(x, y, z);
  // how fast the game turns is not how fast a pointer should be
  zinput->GetMouseSensitivity(sx, sy);
  x /= std::max(sx, 0.01f);
  y /= std::max(sy, 0.01f);
  const float k = PointerSpeed(sqrtf(x * x + y * y), ms) * zrenderer->vid_ydim / 1080.0f;
  g_x = std::clamp(g_x + x * k, 0.0f, (float)zrenderer->vid_xdim - 1);
  g_y = std::clamp(g_y + y * k, 0.0f, (float)zrenderer->vid_ydim - 1);
}

static zCView* g_view = nullptr;
static void CostFrame() {
  static ULONGLONG since = 0;
  static int part = 0;
  const ULONGLONG now = GetTickCount64();
  if (!since) since = now;
  if (part == 0 && now - since > 12000) {
    part = 1;
    Post_Save("zVisuals-costs-parts.bmp");
  } else if (part == 1) {
    if (CostTest() < 0) part = 4;
    else {
      part = 2;
      g_costsBySetting = true;
      ProbeBegin();
    }
  } else if (part == 2 && g_rounds >= CostTest()) {
    part = 3;
    g_phaseFrame = 0;
  } else if (part == 3 && ++g_phaseFrame > 3) {
    part = 4;
    Post_Save("zVisuals-costs-settings.bmp");
  } else if (part == 4) {
    part = 5;
    Close(true);
    Log("TEST costs done");
  }
}

static void __fastcall Blit_h(void*, void*) {
  if (!g_open || !zrenderer || !ogame) return;
  // somebody else has ended the pause
  if (g_paused && !ogame->IsOnPause()) {
    Close(false);
    return;
  }
  bool left;
  if (Test()) left = TestHand();
  else if (CostTest()) left = false;
  else {
    MovePointer();
    left = zinput->GetMouseButtonPressedLeft() != 0;
  }
  if (!g_open) return;
  // what was measured with other settings says nothing about these
  static Settings measured;
  if (!Same(measured, g_wanted)) {
    measured = g_wanted;
    Profile_Again();
  }
  if (g_costing) Profile_Mark("interface");
  g_clicked = left && !g_left;
  if (!left) g_drag = -1;
  g_left = left;
  Draw();
  if (g_costing) Profile_Mark("panel");
  g_right = false;
  if (Test()) Picture();
  if (CostTest()) CostFrame();
}

// A view of the engine with a drawing function of our own. The entry in front of the first function says which class it has: other plugins
// ask for it with dynamic_cast
static void PrepareView() {
  static void* entries[65];
  g_view = new zCView(0, 0, 8192, 8192);
  memcpy(entries, *(void***)g_view - 1, sizeof(entries));
  // zCView::Blit is the tenth function in Gothic I and the eleventh in Gothic II
  entries[1 + At(9, 10)] = (void*)&Blit_h;
  *(void***)g_view = entries + 1;
}

// A load while the window is open: the pause would stay, and the new world would never begin
void __fastcall LoadSavegame_h(void*, void*, int, int);
static auto Hook_LoadSavegame = Union::CreateHook((void*)At(0x0063C2A0, 0x006C67D0), &LoadSavegame_h, Union::HookType::Hook_Detours);
void __fastcall LoadSavegame_h(void* self, void* edx, int slot, int again) {
  Close(true);
  Traces_LoadBegin();
  Hook_LoadSavegame(self, edx, slot, again);
  Traces_LoadEnd(true);
}

bool Panel_Open() { return g_open; }
// before the game draws its picture
void Panel_Frame() {
  if (!screen || !ogame || !oCNpc::player || !zoptions || !zinput) return;
  static bool was = false;
  static int frames = 0;
  const bool down = Test() || CostTest() ? ++frames == 300 : (GetAsyncKeyState(VK_F7) & 0x8000) && GetActiveWindow();
  if (down && !was && !g_open && !ogame->IsOnPause() && oCInformationManager::GetInformationManager().HasFinished()) {
    if (!g_view) PrepareView();
    Open();
  }
  was = down;
  if (!g_view) return;
  // the last one in the list lies on top
  screen->RemoveItem(g_view);
  if (g_open) screen->InsertItem(g_view);
}

}  // namespace ENGINE
