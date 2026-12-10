#include "util.h"
#include <cstdio>
#include <algorithm>

std::vector<std::string> split(const std::string& s, const std::string& sep) {
    std::vector<std::string> r; size_t a = 0, b;
    while ((b = s.find(sep, a)) != std::string::npos) { r.push_back(s.substr(a, b - a)); a = b + sep.size(); }
    r.push_back(s.substr(a));
    return r;
}
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') a++;
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}
bool startsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
bool endsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}
std::string toLower(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string basenameNoExt(const std::string& path) {
    size_t s = path.find_last_of('/'); std::string b = s == std::string::npos ? path : path.substr(s + 1);
    size_t d = b.find_last_of('.'); return d == std::string::npos ? b : b.substr(0, d);
}
uint32_t utf8Next(const std::string& s, size_t& i) {
    unsigned char c = s[i];
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1f) : n == 3 ? (c & 0x0f) : (c & 0x07);
    for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | (s[i + k] & 0x3f);
    i += n; return cp;
}
size_t utf8Len(const std::string& s) { size_t i = 0, n = 0; while (i < s.size()) { utf8Next(s, i); n++; } return n; }
bool readHostFile(const std::string& path, Bytes& out) {
    SDL_RWops* rw = SDL_RWFromFile(path.c_str(), "rb");
    if (!rw) return false;
    Sint64 n = SDL_RWsize(rw); out.resize(n > 0 ? (size_t)n : 0);
    size_t got = n > 0 ? SDL_RWread(rw, out.data(), 1, (size_t)n) : 0;
    SDL_RWclose(rw); return got == out.size();
}
bool writeHostFile(const std::string& path, const std::string& data) {
    std::string tmp = path + ".tmp";
    SDL_RWops* rw = SDL_RWFromFile(tmp.c_str(), "wb");
    if (!rw) return false;
    bool ok = SDL_RWwrite(rw, data.data(), 1, data.size()) == data.size();
    SDL_RWclose(rw);
    if (ok) { std::remove(path.c_str()); ok = std::rename(tmp.c_str(), path.c_str()) == 0; }
    return ok;
}
