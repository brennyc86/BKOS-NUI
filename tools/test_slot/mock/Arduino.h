#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <algorithm>
typedef uint8_t byte;
unsigned long millis();
unsigned long micros();
long random(long);
template<class T> T constrain(T x, T a, T b) { return x < a ? a : (x > b ? b : x); }
inline long constrain(long x, int a, int b) { return x < a ? a : (x > b ? b : x); }
using std::max; using std::min;
class String {
public:
  std::string s;
  String() {} String(const char* c) : s(c ? c : "") {} String(const std::string& x) : s(x) {}
  String& operator+=(const String& o) { s += o.s; return *this; }
  String& operator+=(const char* c) { s += c; return *this; }
  String& operator+=(char c) { s += c; return *this; }
  String& operator+=(int v) { s += std::to_string(v); return *this; }
  String& operator+=(unsigned v) { s += std::to_string(v); return *this; }
  String& operator+=(long v) { s += std::to_string(v); return *this; }
  String& operator+=(unsigned long v) { s += std::to_string(v); return *this; }
  String& operator=(const char* c) { s = c; return *this; }
  int indexOf(const String& o) const { auto p = s.find(o.s); return p == std::string::npos ? -1 : (int)p; }
  String substring(int a, int b) const { return String(s.substr(a, b - a)); }
  String substring(int a) const { return String(s.substr(a)); }
  int length() const { return s.size(); }
  const char* c_str() const { return s.c_str(); }
  void trim() { while (!s.empty() && (s.back()=='\r'||s.back()==' ')) s.pop_back(); while(!s.empty()&&s[0]==' ') s.erase(0,1); }
  int toInt() const { return atoi(s.c_str()); }
};
#define F(x) (x)
