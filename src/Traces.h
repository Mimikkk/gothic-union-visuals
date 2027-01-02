#pragma once
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>
// What fights leave behind belongs to a save: ZVISUALS.SAV in its folder. Traces.cpp decides when, each part packs what is its own
namespace ENGINE {
struct Pack {
  std::string d;
  template <class T> void Put(const T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    d.append((const char*)&v, sizeof(T));
  }
  void Text(const std::string& s) {
    Put((unsigned)s.size());
    d += s;
  }
  // its size goes first: a file from another version is noticed and left out
  template <class T> void All(const std::vector<T>& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    Put((unsigned)sizeof(T));
    Put((unsigned)v.size());
    if (!v.empty()) d.append((const char*)v.data(), v.size() * sizeof(T));
  }
};
struct Unpack {
  const char *p, *end;
  bool good = true;
  explicit Unpack(const std::string& s) : p(s.data()), end(s.data() + s.size()) {}
  template <class T> T Get() {
    T v{};
    if (!good || (size_t)(end - p) < sizeof(T)) {
      good = false;
      return v;
    }
    memcpy(&v, p, sizeof(T));
    p += sizeof(T);
    return v;
  }
  std::string Text() {
    const unsigned n = Get<unsigned>();
    if (!good || n > (size_t)(end - p)) {
      good = false;
      return "";
    }
    std::string s(p, n);
    p += n;
    return s;
  }
  template <class T> std::vector<T> All() {
    std::vector<T> v;
    const unsigned size = Get<unsigned>(), n = Get<unsigned>();
    if (!good || size != sizeof(T) || n > (size_t)(end - p) / sizeof(T)) {
      good = false;
      return v;
    }
    v.resize(n);
    if (n) memcpy(v.data(), p, n * sizeof(T));
    p += n * sizeof(T);
    return v;
  }
};
// Keep: into a save. Clear: another game begins. Restore: after Clear, when the world is there
void Marks_Keep(Pack& to);
void Marks_Restore(Unpack& from);
void Dents_Keep(Pack& to);
void Dents_Restore(Unpack& from);
void Impact_Keep(Pack& to);
void Impact_Restore(Unpack& from);
void Impact_Clear();
void Wounds_Keep(Pack& to);
void Wounds_Restore(Unpack& from);
void Wounds_Clear();
// who of the wounded has turned up by now
void Wounds_Seat();

void Traces_LoadBegin();
void Traces_LoadEnd(bool save);
// how many games were loaded, for tests
int Traces_Loads();
// before each picture
void Traces_Frame();
}
