// Compiles all shaders for Direct3D 11 without a game: cl /std:c++20 /O2 /EHsc test.cpp ..\..\src\Source11.cpp d3dcompiler.lib
#include <windows.h>
#include <d3dcompiler.h>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include "../../src/Source11.h"
#include "../../src/Shaders11.h"
int main(int argc, char** argv) {
  std::ifstream f("src/Shader.hlsl", std::ios::binary);
  Source11::Read(std::string(std::istreambuf_iterator<char>(f), {}));
  const char* only = argc > 1 ? argv[1] : nullptr;
  std::atomic<int> next{ 0 }, bad{ 0 };
  std::mutex say;
  std::vector<std::thread> all;
  for (int t = 0; t < 10; t++) all.emplace_back([&] {
    for (int i; (i = next++) < (int)(sizeof(kShaders11) / sizeof(kShaders11[0]));) {
      const Shader11& s = kShaders11[i];
      if (only && !strstr(s.entry, only)) continue;
      const std::string text = Source11::Make(s.entry, s.vertex, s.kind);
      ID3DBlob* code = nullptr, * errors = nullptr;
      const DWORD begin = GetTickCount();
      const HRESULT hr = D3DCompile(text.data(), text.size(), s.entry, nullptr, nullptr, s.entry, s.vertex ? "vs_5_0" : "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
      std::lock_guard<std::mutex> lock(say);
      printf("%-14s %d %s %u bytes, %u ms\n", s.entry, s.kind, SUCCEEDED(hr) ? "ok" : "FAILED", code ? (unsigned)code->GetBufferSize() : 0, (unsigned)(GetTickCount() - begin));
      if (FAILED(hr)) { bad++; printf("%.900s\n", errors ? (char*)errors->GetBufferPointer() : "?"); }
      if (FAILED(hr) || only) { std::ofstream((std::string("build/") + s.entry + "-" + std::to_string(s.kind) + ".hlsl").c_str(), std::ios::binary) << text; }
    }
  });
  for (auto& t : all) t.join();
  printf("%d failed\n", bad.load());
  return bad;
}
