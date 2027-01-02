#include <Windows.h>
#include <d3d9.h>
#include <intrin.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include <tuple>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#include "Hang11.h"
#include "Profile.h"
#include "Visuals.h"

namespace ENGINE {

const CostName kCosts[COSTS] = {
  { "world", { L"World of the game", L"Świat gry" } },
  { "water polygons", { L"Water of the game", L"Woda gry" } },
  { "smoke etc.", { L"Smoke, rain, moving people", L"Dym, deszcz, ruch postaci" } },
  { "interface", { L"Interface of the game", L"Interfejs gry" } },
  { "logic", { L"Logic of the game", L"Logika gry" } },
  { "rock", { L"Shape of rocks", L"Kształt skał" } },
  { "ground", { L"Shape of the ground", L"Kształt terenu" } },
  { "grass", { L"Grass", L"Trawa" } },
  { "litter", { L"Stones and leaves", L"Kamyki i liście" } },
  { "clutter", { L"Undergrowth and animals", L"Runo i zwierzęta" } },
  { "pieces", { L"Splinters, cut bodies, ice", L"Odłamki, rany otwarte, lód" } },
  { "copy", { L"Copies of the picture", L"Kopie obrazu" } },
  { "heights", { L"Heights for the relief", L"Mapy wysokości" } },
  { "dents", { L"Torn ground", L"Rozorana ziemia" } },
  { "marks", { L"Traces of fights", L"Ślady walki" } },
  { "sun", { L"Sun shadows", L"Cienie słońca" } },
  { "half", { L"Base for shade and light", L"Podstawa cieni i odbić" } },
  { "fire", { L"Fire shadows", L"Cienie od ognia" } },
  { "corner", { L"Ambient occlusion, reflections", L"Zakamarki i światło odbite" } },
  { "wet", { L"Wet ground", L"Mokra ziemia" } },
  { "clouds", { L"Clouds", L"Chmury" } },
  { "light", { L"Light, sky, mist", L"Światło, niebo, mgła" } },
  { "water", { L"Water and its mirror", L"Woda i lustro wody" } },
  { "around", { L"Surroundings for mirrors", L"Otoczenie do odbić" } },
  { "mist", { L"Spray of waterfalls", L"Mgiełka wodospadów" } },
  { "edges", { L"Smooth edges", L"Wygładzanie krawędzi" } },
  { "glow", { L"Glow", L"Poświata" } },
  { "rays", { L"Sun rays", L"Promienie słońca" } },
  { "air", { L"Beams, glowing air", L"Snopy, świecące powietrze" } },
  { "fog", { L"Fog in valleys, smoke", L"Mgła w dolinach i dym" } },
  { "final", { L"Colors, sharpness", L"Kolory, ostrość" } },
  { "sparks", { L"Sparks, dust, fireflies", L"Iskry, kurz, świetliki" } },
  { "larger", { L"FSR", L"FSR" } },
  { "surfaces", { L"Relief and materials: setup", L"Wypukłość: przygotowanie" } },
  { "round", { L"Rounder bodies", L"Gładsze postacie i pnie" } },
  { "bodies", { L"Wounds and skin", L"Rany i skóra" } },
  { "life", { L"Small animals: movement", L"Ruch małych zwierząt" } },
  { "lamps", { L"Search for lamps, sun, place", L"Szukanie lamp, słońce" } },
  { "fight", { L"Fights, tracks", L"Walka i ślady" } },
  { "water list", { L"Sorting of water", L"Sortowanie wody" } },
  { "wait", { L"Waiting", L"Czekanie" } },
  { "panel", { L"This panel", L"Ten panel" } },
};

// slept: how long the thread of the game stood still before this mark
struct Mark {
  const char* name;
  int row;
  IDirect3DQuery9* query;
  float cpu, slept;
};
struct Picture {
  std::vector<Mark> marks;
  size_t used = 0;
  IDirect3DQuery9* frequency = nullptr;
  float cpu[COSTS] = {};
  float whole = 0;
  int tag = 0;
  bool full = false;
};
static const int kLate = 6;
static Picture g_pictures[kLate];
static int g_now = 0;
static IDirect3DDevice9* g_dev = nullptr;
static bool g_watched = false;
static Costs g_costs;
static double g_sums[COSTS][2] = {}, g_sumPicture = 0;
static int g_tag = 0;
static std::vector<Probe> g_probes;

// for tests: each mark by itself
struct Sum {
  double cpu = 0, gpu = 0;
  int n = 0;
};
static std::vector<std::string> g_order;
static std::map<std::string, Sum> g_marks;

static bool Logging() {
  static const bool on = GetEnvironmentVariableA("ZVISUALS_PROFILE", nullptr, 0) > 0;
  return on;
}
bool Profile_On() { return g_watched || Logging(); }

// ---- the clock: the counter of the processor, because it is asked thousands of times in a picture
bool g_costing = false;
static unsigned long long g_since = 0, g_begun = 0;
static unsigned long long g_ran = 0, g_marked = 0;
// pictures ago in which the game slept: a limit for the pictures in a second sleeps in the middle of a picture, in SystemPack for example
static int g_limited = 0;
static int g_owner = -1;
static double g_segment = 0, g_work[COSTS] = {};
static DWORD g_thread = 0;
static double Tick() {
  static double ms = 0;
  static LARGE_INTEGER first{};
  static unsigned long long from = 0;
  static int asked = 0;
  if (!first.QuadPart) {
    QueryPerformanceCounter(&first);
    from = __rdtsc();
  }
  if (ms == 0 || asked++ % 64 == 0) {
    LARGE_INTEGER now, f;
    QueryPerformanceFrequency(&f);
    do QueryPerformanceCounter(&now);
    while ((now.QuadPart - first.QuadPart) * 1000 < f.QuadPart * 2);
    ms = (double)(now.QuadPart - first.QuadPart) * 1000 / f.QuadPart / (double)(__rdtsc() - from);
  }
  return ms;
}
static void Flush() {
  const unsigned long long t = __rdtsc();
  (g_owner < 0 ? g_segment : g_work[g_owner]) += (double)(t - g_since);
  g_since = t;
}
int Cost_Switch(int row) {
  if (GetCurrentThreadId() != g_thread) return -2;
  Flush();
  const int was = g_owner;
  g_owner = row;
  return was;
}

void Profile_Drop() {
  for (Picture& p : g_pictures) {
    for (Mark& m : p.marks)
      if (m.query) m.query->Release();
    p.marks.clear();
    p.used = 0;
    p.full = false;
    if (p.frequency) {
      p.frequency->Release();
      p.frequency = nullptr;
    }
  }
  g_dev = nullptr;
  g_costing = false;
}
const Costs& Profile_Costs() { return g_costs; }
std::vector<Probe>& Profile_Probes() { return g_probes; }
void Profile_Tag(int tag) { g_tag = tag; }
void Profile_Again() {
  memset(g_sums, 0, sizeof(g_sums));
  g_sumPicture = 0;
  g_costs.pictures = 0;
}
void Profile_Watch(bool on) {
  if (on && !g_watched) {
    g_costs = {};
    Profile_Again();
    g_probes.clear();
    for (Picture& p : g_pictures) p.full = false;
  }
  g_watched = on;
  if (!Profile_On()) g_costing = false;
}

static int RowOf(const char* name) {
  for (int i = 0; i < COSTS; i++)
    if (!strcmp(kCosts[i].mark, name)) return i;
  static const struct {
    const char* name;
    CostRow row;
  } more[] = { { "before", COST_COPY },    { "late copy", COST_COPY }, { "corner blur", COST_CORNER }, { "water copy", COST_WATER },
               { "fire blur", COST_FIRE }, { "sun people", COST_SUN }, { "rest", COST_LOGIC } };
  for (auto& m : more)
    if (!strcmp(m.name, name)) return m.row;
  return COST_WORLD;
}
static void Collect(Picture& p) {
  if (!p.full) return;
  p.full = false;
  if (p.used < 2 || !p.frequency) return;
  UINT64 frequency = 0;
  if (p.frequency->GetData(&frequency, 8, 0) != S_OK || !frequency) return;
  float gpu[COSTS] = {};
  static std::vector<UINT64> times;
  times.assign(p.used, 0);
  for (size_t i = 0; i < p.used; i++)
    if (p.marks[i].query->GetData(&times[i], 8, 0) != S_OK) return;
  for (size_t i = 1; i < p.used; i++) {
    const float ms = times[i] > times[i - 1] ? (float)((double)(times[i] - times[i - 1]) / frequency * 1000) : 0;
    // a card that was asked in the middle of a change of its clock
    if (ms > 1000) return;
    gpu[p.marks[i].row] += ms;
  }
  // While the game sleeps the graphics card has nothing to do, and that stands between two marks, wherever the last work was sent. So it would be the cost of anything
  for (size_t k = 1; k < p.used; k++)
    if (p.marks[k].slept > 0) {
      size_t most = k;
      float gap = 0;
      for (size_t i = 1; i <= std::min(k + 1, p.used - 1); i++)
        if (const float ms = times[i] > times[i - 1] ? (float)((double)(times[i] - times[i - 1]) / frequency * 1000) : 0; ms > gap) {
          gap = ms;
          most = i;
        }
      const float idle = std::min(gap, p.marks[k].slept);
      gpu[p.marks[most].row] -= idle;
      gpu[COST_WAIT] += idle;
      break;
    }
  // what the graphics card does while the game thinks is nothing: it waits
  gpu[COST_WAIT] += gpu[COST_LOGIC];
  gpu[COST_LOGIC] = 0;
  const float soft = 1 - expf(-std::min(p.whole, 200.0f) / 400);
  g_costs.pictures++;
  const bool first = g_costs.pictures == 1 && g_costs.picture == 0;
  auto add = [&](float value, float& now, float& mean, double& sum) {
    now = first ? value : now + (value - now) * soft;
    sum += value;
    mean = (float)(sum / g_costs.pictures);
  };
  float all[2] = {};
  for (int i = 0; i < COSTS; i++) {
    add(gpu[i], g_costs.row[i].gpu, g_costs.row[i].gpuMean, g_sums[i][0]);
    add(p.cpu[i], g_costs.row[i].cpu, g_costs.row[i].cpuMean, g_sums[i][1]);
    if (Cost_Counts(i)) {
      all[0] += gpu[i];
      all[1] += p.cpu[i];
    }
  }
  add(p.whole, g_costs.picture, g_costs.pictureMean, g_sumPicture);
  if (p.tag && g_probes.size() < 4000) g_probes.push_back({ p.tag, all[0], all[1] });
  if (!Logging()) return;
  auto tell = [&](const char* name, float g, float c) {
    Sum& s = g_marks[name];
    if (!s.n++) g_order.push_back(name);
    s.gpu += g;
    s.cpu += c;
  };
  for (size_t i = 1; i < p.used; i++)
    tell(p.marks[i].name, times[i] > times[i - 1] ? (float)((double)(times[i] - times[i - 1]) / frequency * 1000) : 0, p.marks[i].cpu);
  for (int i = COST_SURFACES; i < COST_WAIT; i++)
    if (p.cpu[i] > 0) tell(kCosts[i].mark, 0, p.cpu[i]);
}

// ZVISUALS_SAMPLE: where the processor is, a thousand times a second, for each row: zVisuals-samples.txt has row, module, place in it, who called, how often.
// Only for tests. The names of our own places are in zVisuals.map
namespace {
struct Sample {
  int owner;
  DWORD at, from;
  DWORD chain[14];
};
std::vector<std::pair<int, Sample>> g_chains;
std::mutex g_sampleLock;
std::vector<Sample> g_taken;
std::map<std::tuple<int, DWORD, DWORD>, int> g_sampled;
DWORD g_mainLow = 0, g_mainHigh = 0, g_ownLow = 0, g_ownHigh = 0;
}
static bool Sampling() {
  static const bool on = GetEnvironmentVariableA("ZVISUALS_SAMPLE", nullptr, 0) > 0;
  return on;
}
static DWORD WINAPI SampleThread(void* main) {
  timeBeginPeriod(1);
  for (;;) {
    Sleep(1);
    if (!g_costing) continue;
    CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL;
    if (SuspendThread((HANDLE)main) == (DWORD)-1) continue;
    Sample s{ -1, 0, 0, {} };
    if (GetThreadContext((HANDLE)main, &c)) {
      s.owner = g_owner;
      s.at = c.Eip;
      // the closest thing on the stack that looks like a way back into the game
      const DWORD* stack = (const DWORD*)c.Esp;
      MEMORY_BASIC_INFORMATION m{};
      if (VirtualQuery(stack, &m, sizeof(m))) {
        const int many = std::min<int>(300, (int)(((BYTE*)m.BaseAddress + m.RegionSize - (BYTE*)stack) / 4));
        for (int i = 0; i < many; i++)
          if (stack[i] > g_mainLow && stack[i] < g_mainHigh) {
            s.from = stack[i];
            break;
          }
        // all of them that stand behind a call
        const int more = std::min<int>(1500, (int)(((BYTE*)m.BaseAddress + m.RegionSize - (BYTE*)stack) / 4));
        for (int i = 0, n = 0; i < more && n < 14; i++) {
          const DWORD a = stack[i];
          const bool game = a > g_mainLow + 8 && a<g_mainHigh, own = a> g_ownLow + 0x1100 && a < g_ownHigh;
          if (!game && !own) continue;
          const BYTE* p = (const BYTE*)a;
          if (p[-5] == 0xE8 || p[-2] == 0xFF || p[-3] == 0xFF || p[-6] == 0xFF) s.chain[n++] = a;
        }
      }
    }
    ResumeThread((HANDLE)main);
    if (s.at) {
      std::lock_guard<std::mutex> lock(g_sampleLock);
      g_taken.push_back(s);
    }
  }
}
static void SampleMark(int row) {
  std::lock_guard<std::mutex> lock(g_sampleLock);
  for (const Sample& s : g_taken)
    if (s.owner < 0 && row == COST_SMOKE && g_chains.size() < 3000) g_chains.push_back({ row, s });
  for (const Sample& s : g_taken) g_sampled[{ s.owner < 0 ? row : s.owner, s.at, s.from }]++;
  g_taken.clear();
}
static void SampleWrite() {
  FILE* f = fopen("zVisuals-samples.txt", "w");
  if (!f) return;
  for (auto& s : g_sampled) {
    char name[MAX_PATH] = "?";
    HMODULE m = nullptr;
    const DWORD at = std::get<1>(s.first);
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &m))
      GetModuleFileNameA(m, name, MAX_PATH);
    const char* plain = strrchr(name, '\\');
    fprintf(f, "%s\t%s\t%08lX\t%08lX\t%d\n", kCosts[std::get<0>(s.first)].mark, plain ? plain + 1 : name, at - (DWORD)m, std::get<2>(s.first), s.second);
  }
  fclose(f);
  g_sampled.clear();
  if (FILE* c = fopen("zVisuals-stacks.txt", "w")) {
    for (auto& s : g_chains) {
      fprintf(c, "%08lX:", s.second.at);
      for (DWORD a : s.second.chain)
        if (a) {
          if (a > g_ownLow && a < g_ownHigh) fprintf(c, " zV+%lX", a - g_ownLow);
          else fprintf(c, " %lX", a);
        }
      fprintf(c, "\n");
    }
    fclose(c);
  }
  g_chains.clear();
}

void Profile_Mark(const char* name) {
  Hang11_Mark(name);
  if (!g_dev || !g_costing || GetCurrentThreadId() != g_thread) return;
  Picture& p = g_pictures[g_now];
  if (p.used >= 120) return;
  if (p.used == p.marks.size()) {
    Mark m{};
    if (FAILED(g_dev->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &m.query))) return;
    p.marks.push_back(m);
  }
  Flush();
  Mark& m = p.marks[p.used++];
  m.name = name;
  m.row = RowOf(name);
  if (Sampling()) SampleMark(m.row);
  m.cpu = (float)(g_segment * Tick());
  m.slept = 0;
  unsigned long long ran = 0;
  if (QueryThreadCycleTime(GetCurrentThread(), &ran)) {
    // the counter of the thread stands still while it sleeps
    const float all = (float)((g_since - g_marked) * Tick()), worked = (float)((ran - g_ran) * Tick());
    if (g_marked && m.row != COST_WAIT && all - worked > 1) {
      m.slept = std::min(all - worked, m.cpu);
      m.cpu -= m.slept;
      p.cpu[COST_WAIT] += m.slept;
      g_limited = 60;
    }
    g_ran = ran;
    g_marked = g_since;
  }
  p.cpu[m.row] += m.cpu;
  g_segment = 0;
  m.query->Issue(D3DISSUE_END);
}

// Before the game may sleep: what is there goes to the graphics card, so that it is done meanwhile and not afterwards
void Profile_Send() {
  if (!g_dev || !g_costing || g_limited <= 0 || GetCurrentThreadId() != g_thread) return;
  Picture& p = g_pictures[g_now];
  UINT64 t;
  if (p.used) p.marks[p.used - 1].query->GetData(&t, 8, D3DGETDATA_FLUSH);
}

static void Weathers() {
  static int count = 0;
  // ZVISUALS_WEATHER=1..3: that weather. 9 = one after the other, each measured by itself when it has settled
  static const int wanted = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ZVISUALS_WEATHER", v, sizeof(v)) > 0 ? atoi(v) : 0;
  }();
  static ULONGLONG changed = 0;
  if (wanted && !changed) {
    SetWeather(wanted == 9 ? 1 : wanted);
    changed = GetTickCount64();
  }
  static bool settled = false;
  if (!settled) {
    if (GetTickCount64() - changed < 7000) return;
    settled = true;
    count = 0;
    g_marks.clear();
    g_order.clear();
    return;
  }
  if (++count % 600) return;
  if (Sampling()) SampleWrite();
  Log("PROFILE ==== weather %d, %s", Weather(), g_set.on ? "on" : "off");
  double cpu = 0, gpu = 0;
  int most = 1;
  for (auto& s : g_marks) most = std::max(most, s.second.n);
  for (const std::string& name : g_order) {
    const Sum& s = g_marks[name];
    Log("PROFILE %-14s cpu %6.3f ms  gpu %6.3f ms  (%d)", name.c_str(), s.cpu / most, s.gpu / most, s.n);
    const int row = RowOf(name.c_str());
    if (Cost_Counts(row)) {
      cpu += s.cpu / most;
      if (row != COST_LOGIC) gpu += s.gpu / most;
    }
  }
  Log("PROFILE %-14s cpu %6.3f ms  gpu %6.3f ms", "ALL", cpu, gpu);
  g_marks.clear();
  g_order.clear();
  if (wanted == 9) {
    SetWeather(Weather() % 3 + 1);
    changed = GetTickCount64();
    settled = false;
  }
}

void Profile_Start(IDirect3DDevice9* device) {
  if (!Profile_On() || !device) {
    g_costing = false;
    return;
  }
  const unsigned long long now = __rdtsc();
  if (g_dev && g_costing) {
    Profile_Mark("logic");
    Picture& p = g_pictures[g_now];
    for (int i = 0; i < COSTS; i++) {
      p.cpu[i] += (float)(g_work[i] * Tick());
      g_work[i] = 0;
    }
    p.whole = (float)((now - g_begun) * Tick());
    p.full = true;
    // a picture that stood still: which part of it
    if (Logging())
      for (size_t i = 1; i < p.used; i++)
        if (p.marks[i].cpu > 15) Log("PROFILE slow: %s %.1f ms", p.marks[i].name, p.marks[i].cpu);
  }
  g_begun = now;
  g_limited--;
  g_dev = device;
  g_thread = GetCurrentThreadId();
  static bool sampler = false;
  if (Sampling() && !sampler) {
    sampler = true;
    const auto* base = (const BYTE*)GetModuleHandleA(nullptr);
    const auto* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    g_mainLow = (DWORD)base + nt->OptionalHeader.BaseOfCode;
    g_mainHigh = g_mainLow + nt->OptionalHeader.SizeOfCode;
    HMODULE own = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&SampleThread, &own);
    g_ownLow = (DWORD)own;
    g_ownHigh = g_ownLow + ((const IMAGE_NT_HEADERS*)((const BYTE*)own + ((const IMAGE_DOS_HEADER*)own)->e_lfanew))->OptionalHeader.SizeOfCode;
    HANDLE main = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 1 << 16, SampleThread, main, 0, nullptr);
  }
  g_now = (g_now + 1) % kLate;
  Picture& p = g_pictures[g_now];
  Collect(p);
  p.used = 0;
  p.tag = g_tag;
  memset(p.cpu, 0, sizeof(p.cpu));
  memset(g_work, 0, sizeof(g_work));
  if (!p.frequency && FAILED(device->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &p.frequency))) p.frequency = nullptr;
  if (p.frequency) p.frequency->Issue(D3DISSUE_END);
  g_costing = true;
  g_owner = -1;
  g_segment = 0;
  g_since = __rdtsc();
  Profile_Mark("logic");
  if (Logging()) Weathers();
}

}  // namespace ENGINE
