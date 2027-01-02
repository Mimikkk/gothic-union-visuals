// Compiles all shaders for Direct3D 11 and 9 without a game: shaders src\Shader.hlsl [part of a name] [folder for the results]
// Says for each a number made of its machine code. Two versions with the same numbers draw the same.
#define NOMINMAX
#include <windows.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../src/Source11.h"
#include "../src/Shaders11.h"

struct Job {
  const char* entry;
  bool vertex;
  int kind;  // of Source11, or -1 for Direct3D 9
};
// these are only there for Direct3D 9, see kPixelShaders and kVertexShaders in Post.cpp
static const Job kOnly9[] = {
  { "PS_Relief", false, -1 }, { "PS_ReliefLit", false, -1 }, { "PS_Leaf", false, -1 }, { "VS_Plant", true, -1 }, { "VS_WorldLeaf", true, -1 }
};

int main(int argc, char** argv) {
  std::ifstream f(argc > 1 ? argv[1] : "src/Shader.hlsl", std::ios::binary);
  const std::string source(std::istreambuf_iterator<char>(f), {});
  if (source.empty()) return puts("no shader file"), 1;
  Source11::Read(source);
  const std::string only = argc > 2 ? argv[2] : "", folder = argc > 3 ? argv[3] : "";

  std::vector<Job> jobs(std::begin(kOnly9), std::end(kOnly9));
  for (const Shader11& s : kShaders11) {
    jobs.push_back({ s.entry, s.vertex, s.kind });
    bool known = false;
    for (const Job& j : jobs) known |= j.kind < 0 && !strcmp(j.entry, s.entry);
    // PS_Copy has its place only in Direct3D 11
    if (!known && strcmp(s.entry, "PS_Copy")) jobs.push_back({ s.entry, s.vertex, -1 });
  }

  std::atomic<size_t> next{ 0 };
  std::vector<std::string> said(jobs.size());
  std::atomic<int> bad{ 0 };
  std::vector<std::thread> all;
  for (unsigned t = 0; t < std::max(2u, std::thread::hardware_concurrency() / 2); t++)
    all.emplace_back([&] {
      for (size_t i; (i = next++) < jobs.size();) {
        const Job& j = jobs[i];
        if (!strstr(j.entry, only.c_str())) continue;
        // as in Post.cpp
        const std::string text = j.kind >= 0 ? Source11::Make(j.entry, j.vertex, (Source11::Kind)j.kind) : (j.vertex ? "#define VERTEX\n" : "") + source;
        const char* model = j.kind >= 0 ? (j.vertex ? "vs_5_0" : "ps_5_0") : j.vertex ? "vs_3_0" : !strcmp(j.entry, "PS_Relief") ? "ps_2_a" : "ps_3_0";
        const UINT level = j.kind < 0 && !strcmp(j.entry, "PS_Body") ? D3DCOMPILE_OPTIMIZATION_LEVEL1 : D3DCOMPILE_OPTIMIZATION_LEVEL3;
        ID3DBlob *code = nullptr, *errors = nullptr;
        const HRESULT hr = D3DCompile(text.data(), text.size(), "zVisuals.hlsl", nullptr, nullptr, j.entry, model, level, 0, &code, &errors);
        unsigned long long sum = 14695981039346656037ull;
        const auto* bytes = code ? (const unsigned char*)code->GetBufferPointer() : nullptr;
        const size_t size = code ? code->GetBufferSize() : 0;
        for (size_t k = 0; k < size; k++) sum = (sum ^ bytes[k]) * 1099511628211ull;
        char line[200];
        snprintf(line, sizeof line, "%-14s %-6s %2d %s %6u bytes %016llx", j.entry, model, j.kind, SUCCEEDED(hr) ? "ok    " : "FAILED", (unsigned)size, sum);
        said[i] = line;
        if (FAILED(hr)) {
          bad++;
          said[i] += "\n" + std::string(errors ? (const char*)errors->GetBufferPointer() : "?").substr(0, 900);
        }
        if (!folder.empty()) std::ofstream(folder + "/" + j.entry + "-" + std::to_string(j.kind) + ".hlsl", std::ios::binary) << text;
        if (code) code->Release();
        if (errors) errors->Release();
      }
    });
  for (auto& t : all) t.join();
  for (const std::string& s : said)
    if (!s.empty()) puts(s.c_str());
  printf("%d of %zu failed\n", bad.load(), jobs.size());
  return bad != 0;
}
