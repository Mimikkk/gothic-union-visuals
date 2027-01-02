#include <Windows.h>
#include <d3d11_1.h>
#include <dxgi.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <string>
#include <unordered_set>
#include "Engine.h"
#include "Hang11.h"
#include "Scene.h"
#include "Visuals.h"

#pragma comment(lib, "version.lib")

namespace ENGINE {

// A small question to the card behind each part of a picture. It answers when it has come that far, so the first one without an answer is where it stopped.
// The context may only be used by the thread that draws, but whether the card is still there can be asked from everywhere: a second thread does that, because
// GD3D11 shows its message and ends the game
static const unsigned kMarks = 512;
struct Mark11 {
  ID3D11Query* query;
  const char* name;
  unsigned picture;
};
static Mark11 g_marks[kMarks];
static std::atomic<unsigned> g_asked{ 0 }, g_done{ 0 };
static std::atomic<ULONGLONG> g_doneAt{ 0 };
static std::atomic<bool> g_told{ false };
static ID3D11Device* g_device = nullptr;
static ID3D11DeviceContext* g_context = nullptr;
static bool g_careful = false, g_alone = false;
static unsigned g_picture = 0, g_width = 0, g_height = 0;
static char g_world[80] = "", g_looking[80] = "";
static std::string g_about, g_file, g_next;
static ULONGLONG g_began = 0;
// for tests: ZVISUALS_HANG11=n: from the n-th picture on the card seems to stand still
static unsigned g_pretend = 0;
static std::atomic<bool> g_pretending{ false };

bool Hang11_Careful() { return g_careful; }

static std::string Folder() {
  char exe[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  const std::string s = exe;
  return s.substr(0, s.find_last_of("/\\") + 1);
}
static std::string Line(const char* format, ...) {
  char s[600];
  va_list a;
  va_start(a, format);
  vsnprintf(s, sizeof(s), format, a);
  va_end(a);
  return std::string(s) + "\r\n";
}
static const char* Reason(HRESULT hr) {
  switch (hr) {
    case DXGI_ERROR_DEVICE_HUNG: return "DEVICE_HUNG";
    case DXGI_ERROR_DEVICE_REMOVED: return "DEVICE_REMOVED";
    case DXGI_ERROR_DEVICE_RESET: return "DEVICE_RESET";
    case DXGI_ERROR_DRIVER_INTERNAL_ERROR: return "DRIVER_INTERNAL_ERROR";
    case DXGI_ERROR_INVALID_CALL: return "INVALID_CALL";
    case E_OUTOFMEMORY: return "OUT_OF_MEMORY";
    case S_OK: return "still there, but it does not answer";
  }
  return "?";
}
static std::string Version(const char* module) {
  char path[MAX_PATH] = {};
  const HMODULE m = GetModuleHandleA(module);
  if (!m || !GetModuleFileNameA(m, path, MAX_PATH)) return "";
  std::string s;
  DWORD none = 0;
  if (const DWORD size = GetFileVersionInfoSizeA(path, &none)) {
    std::string data(size, 0);
    VS_FIXEDFILEINFO* v = nullptr;
    UINT n = 0;
    if (GetFileVersionInfoA(path, 0, size, &data[0]) && VerQueryValueA(data.data(), "\\", (void**)&v, &n) && v) {
      char t[60];
      sprintf_s(t, " %u.%u.%u.%u", HIWORD(v->dwFileVersionMS), LOWORD(v->dwFileVersionMS), HIWORD(v->dwFileVersionLS), LOWORD(v->dwFileVersionLS));
      s = t;
    }
  }
  WIN32_FILE_ATTRIBUTE_DATA d{};
  SYSTEMTIME t{};
  if (GetFileAttributesExA(path, GetFileExInfoStandard, &d) && FileTimeToSystemTime(&d.ftLastWriteTime, &t)) {
    char x[80];
    sprintf_s(x, ", %lu bytes of %04d-%02d-%02d", d.nFileSizeLow, t.wYear, t.wMonth, t.wDay);
    s += x;
  }
  return std::string(module) + s;
}

static void Tell(HRESULT hr) {
  if (g_told.exchange(true)) return;
  const unsigned done = g_done, asked = g_asked;
  SYSTEMTIME t;
  GetLocalTime(&t);
  std::string s = Line("==== %04d-%02d-%02d %02d:%02d:%02d  zVisuals " ZV_VERSION ": the graphics card stopped, %08lX %s", t.wYear, t.wMonth, t.wDay, t.wHour,
                       t.wMinute, t.wSecond, (unsigned long)hr, Reason(hr));
  s += g_about;
  MEMORYSTATUSEX m{ sizeof(m) };
  GlobalMemoryStatusEx(&m);
  s += Line("picture %u, %u x %u, %s, %llu s after the start, %llu MB of addresses free", g_picture, g_width, g_height, g_world,
            (GetTickCount64() - g_began) / 1000, m.ullAvailVirtual >> 20);
  if (done < asked) {
    const Mark11& stuck = g_marks[done % kMarks];
    s += Line("stopped in: %s (picture %u), %s. %llu ms without an answer, %u parts are waiting", stuck.name, stuck.picture,
              g_careful ? "certain, each part was waited for" : "or in one of the next parts", GetTickCount64() - g_doneAt, asked - done);
  } else s += Line("all %u parts were done: it stopped in something that came after them", asked);
  s += Line("looking at: %s", g_looking[0] ? g_looking : "nobody");
  s += "done last:\r\n";
  for (unsigned i = done > 8 ? done - 8 : 0; i < done; i++) s += Line("  %u %s", g_marks[i % kMarks].picture, g_marks[i % kMarks].name);
  s += "waiting:\r\n";
  for (unsigned i = done; i < asked && i < done + 90; i++) s += Line("  %u %s", g_marks[i % kMarks].picture, g_marks[i % kMarks].name);
  const Settings& w = g_set;
  s += Line(
      "settings: on %d, shader %d, materials %.0f, relief %.0f, water %.0f, grass %.0f to %.0f, clutter %.0f, life %.0f, wounds %.0f, marks %.0f, ground %.0f, corners %.0f, clouds %.0f, beams %.0f",
      w.on, w.shader, w.materials * 100, w.relief * 100, w.water * 100, w.grass * 100, w.grassFar * 100, w.clutter * 100, w.life * 100, w.wounds * 100,
      w.marks * 100, w.dents * 100, w.corners * 100, w.clouds * 100, w.beams * 100);
  // the end of the log, so that one file is enough
  if (FILE* f = fopen((Folder() + "zVisuals.log").c_str(), "rb")) {
    static char text[12001];
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, std::max(size - 12000L, 0L), SEEK_SET);
    text[fread(text, 1, 12000, f)] = 0;
    fclose(f);
    s += "zVisuals.log:\r\n" + std::string(text);
  }
  s += "\r\n";
  WIN32_FILE_ATTRIBUTE_DATA d{};
  const bool full = GetFileAttributesExA(g_file.c_str(), GetFileExInfoStandard, &d) && d.nFileSizeLow > 200000;
  if (FILE* f = fopen(g_file.c_str(), full ? "wb" : "ab")) {
    fwrite(s.data(), 1, s.size(), f);
    fclose(f);
  }
  // the next start looks closer, once
  if (!g_careful)
    if (FILE* f = fopen(g_next.c_str(), "wb")) fclose(f);
  Log("!!! the graphics card stopped (%08lX %s). See zVisuals-hang.txt", (unsigned long)hr, Reason(hr));
}
static HRESULT State() { return g_pretending && GetTickCount64() - g_doneAt > 1500 ? DXGI_ERROR_DEVICE_HUNG : g_device->GetDeviceRemovedReason(); }
static DWORD WINAPI Watch(void*) {
  while (!g_told) {
    Sleep(100);
    const HRESULT hr = State();
    if (hr != S_OK) Tell(hr);
  }
  return 0;
}

void Hang11_Start(ID3D11Device* device, ID3D11DeviceContext* context) {
  if (g_device || !device || !context) return;
  g_context = context;
  g_began = g_doneAt = GetTickCount64();
  g_file = Folder() + "zVisuals-hang.txt";
  g_next = Folder() + "zVisuals-hang.next";
  char v[12] = {};
  if (GetEnvironmentVariableA("ZVISUALS_HANG11", v, sizeof(v)) > 0) g_pretend = atoi(v);
  g_careful = DeleteFileA(g_next.c_str()) || GetEnvironmentVariableA("ZVISUALS_CAREFUL11", nullptr, 0) > 0;
  IDXGIDevice* dxgi = nullptr;
  IDXGIAdapter* card = nullptr;
  if (SUCCEEDED(device->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&card))) {
    DXGI_ADAPTER_DESC d{};
    LARGE_INTEGER driver{};
    card->GetDesc(&d);
    card->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver);
    g_about += Line("card: %ls (%04X:%04X), %u MB, driver %u.%u.%u.%u", d.Description, d.VendorId, d.DeviceId, (unsigned)(d.DedicatedVideoMemory >> 20),
                    HIWORD(driver.HighPart), LOWORD(driver.HighPart), HIWORD(driver.LowPart), LOWORD(driver.LowPart));
  }
  if (card) card->Release();
  if (dxgi) dxgi->Release();
  const UINT flags = device->GetCreationFlags();
  g_about += Line("Direct3D: level %X, flags %X", device->GetFeatureLevel(), flags);
  std::string all;
  for (const char* name :
       { "ddraw.dll", "g2a_avx2.dll", "g2a_avx.dll", "g2a.dll", "g1.dll", "g1_avx.dll", "g1_avx2.dll", "g1a.dll", "g1a_avx.dll", "g1a_avx2.dll" }) {
    const std::string s = Version(name);
    if (!s.empty()) all += (all.empty() ? "" : "; ") + s;
  }
  g_about += "GD3D11: " + all + "\r\n";
  std::string log = g_about;
  for (char& c : log)
    if (c == '\r') c = ' ';
    else if (c == '\n') c = '|';
  Log("%s%s", log.c_str(), g_careful ? " careful: each part is waited for" : "");
  g_device = device;
  // a device for one thread must not be asked by another
  g_alone = (flags & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0;
  if (!g_alone)
    if (const HANDLE h = CreateThread(nullptr, 65536, Watch, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) CloseHandle(h);
}

static bool Answered(unsigned i, UINT flags) { return !g_pretending && g_context->GetData(g_marks[i % kMarks].query, nullptr, 0, flags) == S_OK; }
static void Look() {
  while (g_done < g_asked && Answered(g_done, D3D11_ASYNC_GETDATA_DONOTFLUSH)) {
    g_done++;
    g_doneAt = GetTickCount64();
  }
}
void Hang11_Mark(const char* name) {
  if (!g_device || g_told) return;
  Look();
  // a question that has no answer yet cannot be asked again, and the last ones that were done are for the report
  if (g_asked - g_done >= kMarks - 8) return;
  Mark11& m = g_marks[g_asked % kMarks];
  const D3D11_QUERY_DESC d{ D3D11_QUERY_EVENT, 0 };
  if (!m.query && FAILED(g_device->CreateQuery(&d, &m.query))) {
    m.query = nullptr;
    return;
  }
  m.name = name;
  m.picture = g_picture;
  // the time counts from when there is something to wait for
  if (g_done == g_asked) g_doneAt = GetTickCount64();
  g_context->End(m.query);
  g_asked++;
  if (g_pretend && g_picture >= g_pretend && !strcmp(name, "end of our early part")) g_pretending = true;
  if (!g_careful) return;
  bool slow = false;
  while (g_done < g_asked && !g_told) {
    if (Answered(g_done, 0)) {
      g_done++;
      g_doneAt = GetTickCount64();
      continue;
    }
    if (const HRESULT hr = State(); hr != S_OK) return Tell(hr);
    // Windows takes the card away after 2 s. This is written before, in case nothing can be written then
    if (!slow && GetTickCount64() - g_doneAt > 1200) {
      slow = true;
      Log("!!! the graphics card is busy with this for more than a second: %s (picture %u)", g_marks[g_done % kMarks].name, g_marks[g_done % kMarks].picture);
    }
    SwitchToThread();
  }
}
void Hang11_Mark(const std::string& name) {
  static std::unordered_set<std::string> all;
  if (g_device && !g_told) Hang11_Mark(all.size() < 4000 || all.count(name) ? all.insert(name).first->c_str() : "something with another name");
}
void Hang11_Looking(const char* name) {
  if (name && strcmp(name, g_looking)) strncpy_s(g_looking, name, _TRUNCATE);
}
void Hang11_World(const char* name) {
  if (name && strcmp(name, g_world)) strncpy_s(g_world, name, _TRUNCATE);
}
void Hang11_Picture(unsigned number, unsigned width, unsigned height) {
  if (!g_device) return;
  g_picture = number;
  g_width = width;
  g_height = height;
  if (g_alone && !g_told)
    if (const HRESULT hr = State(); hr != S_OK) Tell(hr);
}

}  // namespace ENGINE
