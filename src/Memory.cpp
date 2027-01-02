// The game has 2 GB of addresses, and the graphics driver takes them in pieces of 32 MB. When no such piece is left, it ends the game: most
// often after switching to another window, when it makes its buffers again.
//
// The exe says that every thread needs 8 MB for its stack. There are 45 to 80 threads, of the driver, the sound, Union and the plugins, and
// together they use 3 MB of 350 to 430. So:
//  - threads that start later get 1 MB, as in nearly every other program
//  - threads that run already give back what lies below their first megabyte
// Then another thread looks how large the largest free piece is. When it gets small nothing new grows, and at last our effects make room.

#include <Windows.h>
#include <winternl.h>
#include <TlHelp32.h>
#include <algorithm>
#include <string>
#include <vector>
#include "Visuals.h"

namespace ENGINE {

static const SIZE_T kStack = 1 << 20;
static volatile LONG g_largest = 2048, g_freeAll = 2048, g_pieces = 64;
static SIZE_T g_before = 0;
static bool g_small = false;
static std::vector<void*>* g_back = nullptr;
static LONG g_taken = 0;

static void Look(SIZE_T& all, SIZE_T& largest, LONG* pieces = nullptr) {
  all = largest = 0;
  MEMORY_BASIC_INFORMATION m{};
  for (char* a = nullptr; VirtualQuery(a, &m, sizeof(m)); a = (char*)m.BaseAddress + m.RegionSize) {
    if (m.State == MEM_FREE) {
      if (pieces) *pieces += (LONG)(m.RegionSize >> 25);
      all += m.RegionSize;
      largest = std::max(largest, m.RegionSize);
    }
    if ((ULONG_PTR)m.BaseAddress + m.RegionSize < (ULONG_PTR)m.BaseAddress) break;
  }
}

static IMAGE_NT_HEADERS* Header() {
  char* const exe = (char*)GetModuleHandleA(nullptr);
  return (IMAGE_NT_HEADERS*)(exe + ((IMAGE_DOS_HEADER*)exe)->e_lfanew);
}

// Threads that run already. VirtualFree only gives back whole blocks, the function below it also takes a part of one.
// The thread keeps at least its first megabyte, and 256 KB more than it has ever used. Gives how many bytes are free now
static SIZE_T ShrinkOthers(SIZE_T usual, int& count) {
  typedef LONG(NTAPI * FreeFn)(HANDLE, PVOID*, PSIZE_T, ULONG);
  typedef LONG(NTAPI * InfoFn)(HANDLE, int, PVOID, ULONG, PULONG);
  struct Basic {
    LONG status;
    char* teb;
    ULONG_PTR rest[5];
  };
  const HMODULE nt = GetModuleHandleA("ntdll.dll");
  const auto release = (FreeFn)GetProcAddress(nt, "NtFreeVirtualMemory");
  const auto info = (InfoFn)GetProcAddress(nt, "NtQueryInformationThread");
  const HANDLE list = release && info ? CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0) : INVALID_HANDLE_VALUE;
  if (list == INVALID_HANDLE_VALUE) return 0;
  SIZE_T sum = 0;
  THREADENTRY32 t{ sizeof(t) };
  for (BOOL more = Thread32First(list, &t); more; more = Thread32Next(list, &t)) {
    // the thread of the game itself keeps everything: scripts and the world go deep
    if (t.th32OwnerProcessID != GetCurrentProcessId() || t.th32ThreadID == GetCurrentThreadId()) continue;
    const HANDLE h = OpenThread(THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME, FALSE, t.th32ThreadID);
    if (!h) continue;
    if (SuspendThread(h) != (DWORD)-1) {
      Basic b{};
      if (info(h, 0, &b, sizeof(b), nullptr) >= 0 && b.teb) {
        // TEB: where the stack begins, how deep it has been used, where its block ends
        char *const top = *(char**)(b.teb + 4), *const used = *(char**)(b.teb + 8), *&bottom = *(char**)(b.teb + 0xE0C);
        char* const keep = (char*)((ULONG_PTR)std::min(top - kStack, used - (256 << 10)) & ~(ULONG_PTR)0xFFFF);
        MEMORY_BASIC_INFORMATION m{};
        // only those of the usual size: who asked for another one knows why
        if (top > bottom && (SIZE_T)(top - bottom) == usual && keep > bottom && VirtualQuery(bottom, &m, sizeof(m)) && m.AllocationBase == bottom &&
            m.State == MEM_RESERVE && (char*)m.BaseAddress + m.RegionSize >= keep) {
          PVOID at = bottom;
          SIZE_T size = keep - bottom;
          // when the thread ends, Windows frees the block that begins here
          if (release(GetCurrentProcess(), &at, &size, MEM_RELEASE) >= 0) {
            bottom = keep;
            sum += size;
            count++;
          }
        }
      }
      ResumeThread(h);
    }
    CloseHandle(h);
  }
  CloseHandle(list);
  return sum;
}

static SIZE_T g_usual = 0, g_given = 0;
static int g_threads = 0;

// Gothic.ini, [VISUALS] SaveMemory=0 switches it off. The options of the game do not exist yet
static bool Wanted() {
  char exe[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  const std::string s = exe;
  return GetPrivateProfileIntA("VISUALS", "SaveMemory", 1, (s.substr(0, s.find_last_of("/\\") + 1) + "Gothic.ini").c_str()) != 0;
}

// ZVISUALS_MEMLOG: who has the addresses, whenever 24 MB have come or gone
static void Tell(LONG all, LONG largest, LONG pieces) {
  static const bool on = GetEnvironmentVariableA("ZVISUALS_MEMLOG", nullptr, 0) > 0;
  static LONG last = 100000;
  if (!on || std::abs(all - last) < 24) return;
  last = all;
  SIZE_T sum[4] = {}, blocks[6] = {}, reserved = 0;
  MEMORY_BASIC_INFORMATION m{};
  char* base = nullptr;
  SIZE_T block = 0;
  DWORD type = 0;
  auto close = [&] {
    if (type == MEM_PRIVATE) {
      const SIZE_T mb = block >> 20;
      blocks[mb >= 64 ? 5 : mb >= 32 ? 4 : mb >= 16 ? 3 : mb >= 4 ? 2 : mb >= 1 ? 1 : 0] += block;
    }
  };
  for (char* a = nullptr; VirtualQuery(a, &m, sizeof(m)); a = (char*)m.BaseAddress + m.RegionSize) {
    if (m.State != MEM_FREE) {
      sum[m.Type == MEM_IMAGE ? 0 : m.Type == MEM_MAPPED ? 1 : 2] += m.RegionSize;
      if (m.State == MEM_RESERVE) reserved += m.RegionSize;
      if ((char*)m.AllocationBase != base) {
        close();
        base = (char*)m.AllocationBase;
        block = 0;
        type = m.Type;
      }
      block += m.RegionSize;
    }
    if ((ULONG_PTR)m.BaseAddress + m.RegionSize < (ULONG_PTR)m.BaseAddress) break;
  }
  close();
  Log("MEM free %ld, largest %ld, pieces %ld | dll %u mapped %u private %u (reserved %u) | blocks <1: %u, <4: %u, <16: %u, <32: %u, <64: %u, more: %u", all,
      largest, pieces, (unsigned)(sum[0] >> 20), (unsigned)(sum[1] >> 20), (unsigned)(sum[2] >> 20), (unsigned)(reserved >> 20), (unsigned)(blocks[0] >> 20),
      (unsigned)(blocks[1] >> 20), (unsigned)(blocks[2] >> 20), (unsigned)(blocks[3] >> 20), (unsigned)(blocks[4] >> 20), (unsigned)(blocks[5] >> 20));
}
static DWORD WINAPI Watcher(void*) {
  static const DWORD wait = GetEnvironmentVariableA("ZVISUALS_MEMLOG", nullptr, 0) > 0 ? 50 : 500;
  for (;; Sleep(wait)) {
    SIZE_T all, largest;
    LONG many = 0;
    Look(all, largest, &many);
    g_pieces = many;
    g_freeAll = (LONG)(all >> 20);
    g_largest = (LONG)(largest >> 20);
    Tell(g_freeAll, g_largest, g_pieces);
  }
}

// as early as possible, from DllMain
void Memory_Start() {
  // ZVISUALS_HIGH=n: only n MB are left below 2 GB. Everything that comes later lies above, where old programs make mistakes
  if (char v[8] = {}; GetEnvironmentVariableA("ZVISUALS_HIGH", v, sizeof(v)) > 0) {
    SIZE_T all = 0, largest = 0, left = (SIZE_T)atoi(v) << 20, taken = 0;
    for (SIZE_T size = 64 << 20; size >= 1 << 20; size /= 2)
      for (;;) {
        Look(all, largest);
        char* const p = (char*)VirtualAlloc(nullptr, size, MEM_RESERVE, PAGE_NOACCESS);
        if (!p) break;
        if ((ULONG_PTR)p >= 0x7F000000) {
          VirtualFree(p, 0, MEM_RELEASE);
          break;
        }
        taken += size;
        if (left >= size) {
          left -= size;
          static std::vector<void*> back;
          back.push_back(p);
          g_back = &back;
        }
      }
    if (g_back)
      for (void* p : *g_back) VirtualFree(p, 0, MEM_RELEASE);
    g_taken = (LONG)(taken >> 20);
  }
  if (!Wanted()) return;
  SIZE_T largest;
  Look(g_before, largest);
  auto& reserve = Header()->OptionalHeader.SizeOfStackReserve;
  g_usual = reserve;
  if (g_usual > kStack) {
    // Windows reads this number for each new thread
    DWORD old = 0;
    if (VirtualProtect(&reserve, sizeof(reserve), PAGE_READWRITE, &old)) {
      reserve = kStack;
      VirtualProtect(&reserve, sizeof(reserve), old, &old);
      g_small = true;
    }
    g_given = ShrinkOthers(g_usual, g_threads);
  }
  if (const HANDLE h = CreateThread(nullptr, 64 << 10, Watcher, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) {
    SetThreadPriority(h, THREAD_PRIORITY_LOWEST);
    CloseHandle(h);
  }
}

// what is not needed right now goes sooner
bool Memory_Scarce() { return g_freeAll < 700; }

// One large piece less is no harm as long as several of the driver (32 MB) still fit. Without that, there was no grass after a start that had to compile the shaders
bool Memory_Tight() { return g_largest < 64 && g_pieces < 3; }

// for each picture. True: our effects have to make room
bool Memory_Out() {
  static bool told = false, out = false;
  static LONG said = 100000;
  static ULONGLONG since = 0;
  if (!told) {
    told = true;
    SIZE_T all, largest;
    Look(all, largest);
    if (g_taken) Log("TEST %ld MB below 2 GB were taken away", g_taken);
    Log("memory: %s, %d threads gave back %u MB. Free: %u MB, largest piece %u MB", g_small ? "stacks of 1 MB" : "stacks as they were", g_threads,
        (unsigned)(g_given >> 20), (unsigned)(all >> 20), (unsigned)(largest >> 20));
  }
  const LONG largest = g_largest;
  const ULONGLONG now = GetTickCount64();
  if (largest < said - 40) {
    said = largest;
    Log("memory: %ld MB free, largest piece %ld MB", g_freeAll, largest);
  }
  // Not how large the largest one is, but how many pieces of the driver still fit: one of 35 MB can stand beside ten others
  static int times = 0;
  if (!out && g_pieces < 2) {
    out = true;
    since = now;
    times++;
    Log("!!! memory: only %ld pieces for the driver left, the largest has %ld MB. The effects make room", g_pieces, largest);
  } else if (out && g_pieces >= (times > 2 ? 8 : 4) && now - since > 5000) {
    out = false;
    Log("memory: enough again, %ld pieces, the largest has %ld MB", g_pieces, largest);
  }
  return out;
}

}  // namespace ENGINE
