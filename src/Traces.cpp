// See Traces.h. The game copies everything in its folder "current" into the slot when it saves, and back when it loads. So the file is put there
// just before a save, and read just after a load. Each world has its own part, and gets it back when the player returns to it

#include <Windows.h>
#include <Union/Hook.h>
#include <ZenGin/zGothicAPI.h>
#include "Engine.h"
#include <algorithm>
#include <cstdio>
#include <map>
#include "Dents.h"
#include "Marks.h"
#include "Scene.h"
#include "Traces.h"
#include "Visuals.h"

namespace ENGINE {

static const unsigned kSign = 0x3153565A;  // "ZVS1"
static std::map<std::string, std::string> g_worlds;
static bool g_restore = false;
static int g_loading = 0, g_loads = 0;
int Traces_Loads() { return g_loads; }
// zFastSaveLoad may save in a copy of the process. The file is written before that
static const DWORD g_process = GetCurrentProcessId();

static std::string TracesText(const zSTRING& s) {
  const char* c = const_cast<zSTRING&>(s).ToChar();
  return c ? c : "";
}
static std::string TracesFile() {
  if (!ogame || !ogame->savegameManager || !zoptions) return "";
  // -1 = current
  const std::string slot = TracesText(ogame->savegameManager->GetSlotDirName(-1)), saves = TracesText(zoptions->GetDirString(DIR_SAVEGAMES));
  if (slot.empty() || saves.empty()) return "";
  char exe[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  std::string dir = exe;
  dir.resize(dir.find_last_of("\\/") + 1);
  return dir + "../" + saves + "/" + slot + "/ZVISUALS.SAV";
}
static std::string WorldName() {
  if (!ogame || !ogame->GetGameWorld()) return "";
  std::string s = TracesText(ogame->GetGameWorld()->GetWorldFilename());
  if (const size_t at = s.find_last_of("\\/"); at != std::string::npos) s.erase(0, at + 1);
  for (char& c : s) c = (char)toupper((unsigned char)c);
  return s;
}
static void Clear() {
  Marks_Clear();
  Dents_Clear();
  Impact_Clear();
  Wounds_Clear();
}

static void Capture() {
  const std::string name = WorldName();
  // what has not been put back yet is still in the list
  if (name.empty() || g_restore || g_loading) return;
  Pack all;
  void (*const parts[])(Pack&) = { Marks_Keep, Dents_Keep, Impact_Keep, Wounds_Keep };
  for (auto part : parts) {
    Pack one;
    part(one);
    all.Text(one.d);
  }
  g_worlds[name] = all.d;
}
static void Write() {
  const std::string file = TracesFile();
  if (file.empty()) return;
  Pack all;
  all.Put(kSign);
  all.Put((unsigned)g_worlds.size());
  for (const auto& w : g_worlds) {
    all.Text(w.first);
    all.Text(w.second);
  }
  // first beside it: a save never gets half of it
  const std::string half = file + ".NEW";
  bool good = false;
  if (FILE* f = fopen(half.c_str(), "wb")) {
    good = fwrite(all.d.data(), 1, all.d.size(), f) == all.d.size();
    good = fclose(f) == 0 && good;
  }
  if (!good || !MoveFileExA(half.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    Log("!!! the traces of fights could not be saved (%u)", (unsigned)GetLastError());
    DeleteFileA(half.c_str());
  }
}
static void Read() {
  const std::string file = TracesFile();
  std::string all;
  if (FILE* f = file.empty() ? nullptr : fopen(file.c_str(), "rb")) {
    char part[4096];
    while (const size_t n = fread(part, 1, sizeof(part), f)) {
      all.append(part, n);
      if (all.size() > 64u << 20) break;
    }
    fclose(f);
  }
  if (all.empty()) return;
  Unpack from(all);
  if (from.Get<unsigned>() != kSign) return;
  const unsigned count = from.Get<unsigned>();
  for (unsigned i = 0; i < count && from.good; i++) {
    const std::string name = from.Text(), data = from.Text();
    if (from.good) g_worlds[name] = data;
  }
}

void Traces_LoadBegin() {
  if (g_loading++) return;
  Clear();
  g_worlds.clear();
  g_restore = false;
  // a save without this file must not get the one of the last game
  const std::string file = TracesFile();
  if (!file.empty()) DeleteFileA(file.c_str());
}
void Traces_LoadEnd(bool save) {
  if (--g_loading) return;
  g_loads++;
  if (save) Read();
  g_restore = true;
}
void Traces_Frame() {
  if (g_loading || !ogame || !ogame->GetGameWorld() || !ogame->GetGameWorld()->voblist_npcs || !oCNpc::player) return;
  if (!g_restore) {
    Wounds_Seat();
    return;
  }
  if (!Scene_World()) return;
  g_restore = false;
  Clear();
  const auto it = g_worlds.find(WorldName());
  if (it == g_worlds.end()) return;
  Unpack all(it->second);
  void (*const parts[])(Unpack&) = { Marks_Restore, Dents_Restore, Impact_Restore, Wounds_Restore };
  for (auto part : parts) {
    const std::string one = all.Text();
    if (!all.good) break;
    Unpack from(one);
    if (!one.empty()) part(from);
  }
  if (GetEnvironmentVariableA("ZVISUALS_TEST", nullptr, 0) > 0) Log("TEST traces of %s are back, %u bytes", it->first.c_str(), (unsigned)it->second.size());
  Wounds_Seat();
}

// The menu, quick saves and scripts end here
void __fastcall SaveGame_h(void*, void*, int, int);
static auto Hook_SaveGame = Union::CreateHook((void*)At(0x0063AD80, 0x006C5250), &SaveGame_h, Union::HookType::Hook_Detours);
static ULONGLONG g_written = 0;
static void Save() {
  if (GetCurrentProcessId() != g_process || g_loading) return;
  Capture();
  Write();
  g_written = GetTickCount64();
}
void __fastcall SaveGame_h(void* self, void* edx, int slot, int globals) {
  // globals = 0: only the world, when the player goes to another one
  if (globals && GetTickCount64() - g_written > 3000) Save();
  Hook_SaveGame(self, edx, slot, globals);
}
// ... and most of them begin here: before any other plugin copies the files
void __fastcall WriteGame_h(void*, void*, int);
static auto Hook_WriteGame = Union::CreateHook((void*)At(0x00428790, 0x0042A2D0), &WriteGame_h, Union::HookType::Hook_Detours);
void __fastcall WriteGame_h(void* self, void* edx, int slot) {
  Save();
  Hook_WriteGame(self, edx, slot);
}

void __fastcall NewGame_h(void*, void*, int, const zSTRING&);
static auto Hook_NewGame = Union::CreateHook((void*)At(0x0063C070, 0x006C65A0), &NewGame_h, Union::HookType::Hook_Detours);
void __fastcall NewGame_h(void* self, void* edx, int slot, const zSTRING& world) {
  Traces_LoadBegin();
  Hook_NewGame(self, edx, slot, world);
  Traces_LoadEnd(false);
}

void __fastcall ChangeLevel_h(void*, void*, const zSTRING&, const zSTRING&);
static auto Hook_ChangeLevel = Union::CreateHook((void*)At(0x0063CD60, 0x006C7290), &ChangeLevel_h, Union::HookType::Hook_Detours);
void __fastcall ChangeLevel_h(void* self, void* edx, const zSTRING& world, const zSTRING& start) {
  Capture();
  if (!g_loading) Clear();
  g_loading++;
  Hook_ChangeLevel(self, edx, world, start);
  g_loading--;
  if (!g_loading) g_restore = true;
}

}  // namespace ENGINE
