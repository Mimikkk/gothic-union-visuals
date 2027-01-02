#include "Source11.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace Source11 {

static std::string g_source;
struct Part {
  std::vector<std::string> names, words;
  std::string text;
  bool macro = false;
};

static bool Space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static bool Letter(char c) { return isalnum((unsigned char)c) || c == '_'; }
void Read(const std::string& source) { g_source = source; }

// conditions are decided here, and remarks go away
static std::string Decide(const std::string& s, const std::vector<std::string>& known) {
  std::string out;
  std::vector<int> open;  // 1 = this part counts, 0 = it does not, -1 = nothing around it counts
  auto counts = [&] {
    for (int o : open)
      if (o != 1) return false;
    return true;
  };
  for (size_t i = 0; i < s.size();) {
    size_t end = s.find('\n', i);
    if (end == std::string::npos) end = s.size();
    std::string line = s.substr(i, end - i);
    i = end + 1;
    const size_t remark = line.find("//");
    if (remark != std::string::npos) line.resize(remark);
    size_t a = 0;
    while (a < line.size() && Space(line[a])) a++;
    if (a < line.size() && line[a] == '#') {
      size_t b = a + 1;
      while (b < line.size() && Letter(line[b])) b++;
      const std::string what = line.substr(a + 1, b - a - 1);
      while (b < line.size() && Space(line[b])) b++;
      size_t c = b;
      while (c < line.size() && Letter(line[c])) c++;
      const std::string name = line.substr(b, c - b);
      const bool is = std::find(known.begin(), known.end(), name) != known.end();
      if (what == "ifdef") {
        open.push_back(is ? 1 : 0);
        continue;
      }
      if (what == "ifndef") {
        open.push_back(is ? 0 : 1);
        continue;
      }
      if (what == "else") {
        if (!open.empty()) open.back() = 1 - open.back();
        continue;
      }
      if (what == "endif") {
        if (!open.empty()) open.pop_back();
        continue;
      }
    }
    if (counts()) {
      out += line;
      out += '\n';
    }
  }
  return out;
}

static std::vector<Part> Cut(const std::string& s) {
  std::vector<Part> parts;
  Part part;
  int braces = 0, round_ = 0;
  bool value = false, any = false;
  size_t begin = 0;
  auto done = [&](size_t end) {
    if (any) {
      part.text = s.substr(begin, end - begin);
      parts.push_back(part);
    }
    part = {};
    value = any = false;
    round_ = 0;
    begin = end;
  };
  for (size_t i = 0; i < s.size();) {
    const char c = s[i];
    if (Space(c)) {
      i++;
      if (!any) begin = i;
      continue;
    }
    if (c == '#') {
      const size_t from = i;
      while (i < s.size() && s[i] != '\n') i++;
      Part m;
      m.macro = true;
      m.text = s.substr(from, i - from);
      size_t k = m.text.find("define");
      if (k != std::string::npos) {
        k += 6;
        while (k < m.text.size()) {
          if (!Letter(m.text[k])) {
            k++;
            continue;
          }
          size_t e = k;
          while (e < m.text.size() && Letter(m.text[e])) e++;
          (m.names.empty() ? m.names : m.words).push_back(m.text.substr(k, e - k));
          k = e;
        }
      }
      parts.push_back(m);
      if (!any) begin = i;
      continue;
    }
    any = true;
    if (isalpha((unsigned char)c) || c == '_') {
      const size_t from = i;
      while (i < s.size() && Letter(s[i])) i++;
      std::string word = s.substr(from, i - from);
      size_t k = i;
      while (k < s.size() && Space(s[k])) k++;
      const char next = k < s.size() ? s[k] : 0;
      if (!braces && !round_ && !value && word != "register" &&
          (strchr("([:;,=", next) || (next == '{' && !part.words.empty() && part.words.back() == "struct")))
        part.names.push_back(word);
      part.words.push_back(std::move(word));
      continue;
    }
    i++;
    if (c == '{') braces++;
    else if (c == '}') {
      if (--braces <= 0) {
        braces = 0;
        done(i);
      }
    } else if (c == '(' || c == '[') round_++;
    else if (c == ')' || c == ']') round_--;
    else if (c == '=' && !braces && !round_) value = true;
    else if (c == ',' && !braces && !round_) value = false;
    else if (c == ';' && !braces) done(i);
  }
  done(s.size());
  return parts;
}

// "float4 Name[3] : register(c12);"
struct Number {
  std::string type, name, size;
  int at = -1;
};
static bool IsNumber(const std::string& t, Number& n) {
  const size_t r = t.find("register(c");
  if (r == std::string::npos || t.find('{') != std::string::npos) return false;
  size_t i = 0;
  while (i < t.size() && Letter(t[i])) i++;
  n.type = t.substr(0, i);
  while (i < t.size() && Space(t[i])) i++;
  size_t e = i;
  while (e < t.size() && Letter(t[e])) e++;
  n.name = t.substr(i, e - i);
  if (e < t.size() && t[e] == '[') {
    const size_t c = t.find(']', e);
    n.size = t.substr(e, c - e + 1);
  }
  n.at = atoi(t.c_str() + r + 10);
  return true;
}
static bool IsPicture(const std::string& t, std::string& name, int& at) {
  if (t.compare(0, 8, "sampler ") != 0) return false;
  const size_t r = t.find("register(s"), c = t.find(':');
  if (r == std::string::npos || c == std::string::npos) return false;
  name.clear();
  for (size_t i = 8; i < c; i++)
    if (Letter(t[i])) name += t[i];
  at = atoi(t.c_str() + r + 10);
  return true;
}
static void Replace(std::string& s, const std::string& from, const std::string& to) {
  for (size_t i = 0; (i = s.find(from, i)) != std::string::npos; i += to.size()) s.replace(i, from.size(), to);
}

struct Argument {
  bool out = false;
  std::string type, name, meaning;
};
static std::vector<Argument> Arguments(const std::string& text, size_t open, size_t close) {
  std::vector<Argument> all;
  size_t i = open + 1;
  while (i < close) {
    size_t e = text.find(',', i);
    if (e == std::string::npos || e > close) e = close;
    std::vector<std::string> words;
    for (size_t k = i; k < e;) {
      if (!Letter(text[k])) {
        k++;
        continue;
      }
      size_t w = k;
      while (w < e && Letter(text[w])) w++;
      words.push_back(text.substr(k, w - k));
      k = w;
    }
    Argument a;
    size_t w = 0;
    if (!words.empty() && words[0] == "out") {
      a.out = true;
      w = 1;
    }
    if (words.size() >= w + 3) {
      a.type = words[w];
      a.name = words[w + 1];
      a.meaning = words[w + 2];
      all.push_back(a);
    }
    i = e + 1;
  }
  return all;
}

// The inputs of a shader have to stand in the same order as the outputs of the one before it, so the place on the screen always comes last
static std::string Entry(const std::string& text, const std::string& name, bool vertex, Kind kind) {
  const size_t open = text.find('('), body = text.find('{');
  const size_t close = text.rfind(')', body);
  std::vector<Argument> args = Arguments(text, open, close);
  std::string inner = text.substr(0, open), head, call, before, after;
  Replace(inner, name, name + "_inner");
  inner += "(";
  for (size_t i = 0; i < args.size(); i++) inner += (i ? ", " : "") + std::string(args[i].out ? "out " : "") + args[i].type + " " + args[i].name;
  inner += ") " + text.substr(body) + "\n";

  std::vector<std::string> in, last;
  auto add = [&](std::vector<std::string>& to, const std::string& s) { to.push_back(s); };
  for (const Argument& a : args) {
    call += (call.empty() ? "" : ", ") + a.name;
    if (kind == GAME || kind == GAME_CUT) continue;
    if (a.meaning == "VPOS") {
      add(last, "float4 " + a.name + "_place : SV_Position");
      before += "  " + a.type + " " + a.name + " = " + a.name + "_place.xy - 0.5;\n";
      continue;
    }
    if (a.meaning == "VFACE") {
      add(last, "bool " + a.name + "_front : SV_IsFrontFace");
      before += "  " + a.type + " " + a.name + " = " + a.name + "_front ? 1 : -1;\n";
      continue;
    }
    if (a.out && a.meaning == "POSITION") {
      add(last, "out " + a.type + " " + a.name + " : SV_Position");
      continue;
    }
    add(in, (a.out ? "out " : "") + a.type + " " + a.name + " : " + a.meaning);
  }
  if (kind == GAME || kind == GAME_CUT) {
    // as the vertex shaders of GD3D11 hand it on
    in = { "float2 uv : TEXCOORD0",     "float2 second : TEXCOORD1", "float4 color : TEXCOORD2",
           "float3 round_ : TEXCOORD4", "float3 p : TEXCOORD5",      "float4 place : SV_Position" };
    before = "  float4 light = float4(1, 1, 1, 1);\n";
    call = "light, uv, p, round_";
  }
  for (auto& l : last) in.push_back(l);
  std::string out = inner + "void " + name + "(";
  for (size_t i = 0; i < in.size(); i++) out += (i ? ", " : "") + in[i];
  if (vertex) return out + ") {\n" + before + "  " + name + "_inner(" + call + ");\n}\n";
  if (kind == PLAIN) return out + ", out float4 o_ : SV_Target) {\n" + before + "  o_ = " + name + "_inner(" + call + ");\n}\n";
  out += ", out float4 o0_ : SV_Target0, out float4 o1_ : SV_Target1, out float2 o2_ : SV_Target2) {\n" + before;
  // things far away go pixel by pixel, not all at once
  if (kind == GAME_CUT) out += "  float4 whole_ = Picture_t.Sample(Picture_s, uv);\n  clip(min(whole_.a - 0.5, FarEnd - 500 * whole_.r - length(p)));\n";
  out += "  float4 c_ = " + name + "_inner(" + call + ");\n";
  out += std::string("  o0_ = float4(saturate(c_.rgb), ") + (kind == SOLID ? "c_.a < 0.995 ? c_.a : SolidLight" : "color.y") +
         ");\n  o1_ = float4(normalize(SolidNormal), " + "1" + ");\n  o2_ = SolidGloss;\n}\n";
  return out;
}

std::string Make(const char* entry, bool vertex, Kind kind) {
  std::vector<std::string> known = { "DX11" };
  if (vertex) known.push_back("VERTEX");
  if (kind != PLAIN) known.push_back("GBUFFER");
  if (kind == GAME || kind == GAME_CUT) known.push_back("GAME");
  const std::vector<Part> parts = Cut(Decide(g_source, known));
  std::unordered_map<std::string, std::vector<int>> where;
  for (size_t i = 0; i < parts.size(); i++)
    for (const std::string& n : parts[i].names) where[n].push_back((int)i);
  std::vector<char> in(parts.size(), 0);
  std::vector<int> open;
  auto use = [&](const std::string& word) {
    const auto it = where.find(word);
    if (it != where.end())
      for (int i : it->second)
        if (!in[i]) {
          in[i] = 1;
          open.push_back(i);
        }
  };
  use(entry);
  if (kind != PLAIN)
    for (const char* w : { "SolidNormal", "SolidGloss", "SolidLight" }) use(w);
  if (kind == GAME_CUT) use("Picture");
  while (!open.empty()) {
    const int i = open.back();
    open.pop_back();
    for (const std::string& w : parts[i].words) use(w);
  }

  std::vector<Number> numbers;
  std::string pictures, rest;
  for (size_t i = 0; i < parts.size(); i++)
    if (in[i]) {
      const Part& p = parts[i];
      Number n;
      std::string name;
      int at = 0;
      if (IsNumber(p.text, n)) numbers.push_back(n);
      else if (IsPicture(p.text, name, at) && at > 0 && (kind == GAME || kind == GAME_CUT)) {
        const int slot = at == 1 ? 1 : at == 5 ? 2 : at == 9 ? 3 : at == 10 ? 5 : at == 14 ? 6 : 7;
        pictures += "Texture2D " + name + "_t : register(t" + std::to_string(slot) + ");\n#define " + name + "_s Own" +
                    std::to_string(at < 10    ? 5
                                   : at == 10 ? 6
                                              : 7) +
                    "\n";
      } else if (IsPicture(p.text, name, at))
        pictures += "Texture2D " + name + "_t : register(t" + std::to_string(at) + "); SamplerState " + name + "_s : register(s" + std::to_string(at) + ");\n";
      else if (std::find(p.names.begin(), p.names.end(), entry) != p.names.end()) rest += Entry(p.text, entry, vertex, kind);
      else rest += p.text + "\n";
    }
  std::sort(numbers.begin(), numbers.end(), [](const Number& a, const Number& b) { return a.at < b.at; });
  // what differs from one material to the next, and from one body to the next, has a buffer of its own
  auto slot = [&](const Number& n) {
    if (kind != GAME && kind != GAME_CUT) return (int)SLOT_ALL;
    if (n.at == 62 || n.at == 74 || n.at == 89 || n.at == 0) return (int)SLOT_MATERIAL;
    return n.at >= 100 && n.at < 127 ? (int)SLOT_BODY : (int)SLOT_WORLD;
  };
  auto place = [&](const Number& n) {
    switch (slot(n)) {
      case SLOT_MATERIAL: return n.at == 62 ? 0 : n.at == 74 ? 1 : n.at == 89 ? 2 : 3;
      case SLOT_BODY: return n.at - 100;
      default: return n.at;
    }
  };
  std::string out =
      (kind == GAME_CUT ? "cbuffer Distance : register(b3) { float FarEnd; }\n" : "") +
      std::string(
          "#define tex2D(S, u) S##_t.Sample(S##_s, u)\n#define tex2Dlod(S, u) S##_t.SampleLevel(S##_s, (u).xy, (u).w)\n#define tex2Dgrad(S, u, x, y) S##_t.SampleGrad(S##_s, u, x, y)\n");
  for (int b : { (int)SLOT_ALL, (int)SLOT_WORLD, (int)SLOT_MATERIAL, (int)SLOT_BODY }) {
    std::string inside;
    for (const Number& n : numbers)
      if (slot(n) == b) inside += "  " + n.type + " " + n.name + n.size + " : packoffset(c" + std::to_string(place(n)) + ");\n";
    if (!inside.empty()) out += "cbuffer Numbers" + std::to_string(b) + " : register(b" + std::to_string(b) + ") {\n" + inside + "}\n";
  }
  if (kind == GAME || kind == GAME_CUT) out += "SamplerState Own5 : register(s5); SamplerState Own6 : register(s6); SamplerState Own7 : register(s7);\n";
  return out + pictures + rest;
}

}  // namespace Source11
