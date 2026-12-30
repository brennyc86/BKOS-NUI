#pragma once
#include <map>
#include <string>
#include <stdarg.h>
extern std::map<std::string, std::string> fs_data;
class File {
public:
  std::string pad; bool schrijf = false; std::string buf; size_t pos = 0; bool ok = false;
  operator bool() const { return ok; }
  int available() { return pos < buf.size(); }
  String readStringUntil(char c) { size_t e = buf.find(c, pos); std::string r = buf.substr(pos, e == std::string::npos ? std::string::npos : e - pos); pos = e == std::string::npos ? buf.size() : e + 1; return String(r); }
  int printf(const char* f, ...) { char t[512]; va_list a; va_start(a, f); int n = vsnprintf(t, sizeof t, f, a); va_end(a); buf += t; return n; }
  void close() { if (schrijf && ok) fs_data[pad] = buf; ok = false; }
};
struct FSmock {
  File open(const char* p, const char* m) { File f; f.pad = p; f.ok = true; if (m[0] == 'w') f.schrijf = true; else { if (!fs_data.count(p)) { f.ok = false; return f; } f.buf = fs_data[p]; } return f; }
  bool exists(const char* p) { return fs_data.count(p) > 0; }
  bool remove(const char* p) { return fs_data.erase(p) > 0; }
};
extern FSmock SPIFFS;
