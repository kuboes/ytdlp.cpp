#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
static int g_pass = 0, g_fail = 0;
#define CHECK(cond) do { if (cond) { ++g_pass; } else { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { auto _a = (a); auto _b = (b); if (_a == _b) { ++g_pass; } else { ++g_fail; std::printf("FAIL %s:%d: %s != %s\n", __FILE__, __LINE__, #a, #b); } } while (0)
#define CHECK_NEAR(a, b, eps) do { double _a = (a); double _b = (b); if (std::fabs(_a - _b) <= (eps)) { ++g_pass; } else { ++g_fail; std::printf("FAIL %s:%d: %f != %f (eps %f)\n", __FILE__, __LINE__, _a, _b, (double)(eps)); } } while (0)
#define CHECK_THROWS(expr) do { bool _t = false; try { (void)(expr); } catch (...) { _t = true; } if (_t) { ++g_pass; } else { ++g_fail; std::printf("FAIL %s:%d: expected throw: %s\n", __FILE__, __LINE__, #expr); } } while (0)
static inline std::string hex_str(const std::vector<uint8_t>& v) {
    static const char* h = "0123456789abcdef"; std::string s; s.reserve(v.size()*2);
    for (auto b : v) { s += h[b>>4]; s += h[b&15]; } return s;
}
static inline std::vector<uint8_t> from_hex(const std::string& s) {
    std::vector<uint8_t> v; auto val = [](char c)->int { return c<='9'?c-'0':(c<='f'?c-'a'+10:c-'A'+10); };
    for (size_t i = 0; i + 1 < s.size(); i += 2) v.push_back((uint8_t)(val(s[i])*16 + val(s[i+1]))); return v;
}
static inline int test_finish(const char* name) {
    std::printf("%s: %d passed, %d failed\n", name, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
