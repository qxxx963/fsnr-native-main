#include "json.h"
#include <cstdlib>
#include <cstring>

const Json& Json::operator[](const std::string& k) const {
    static Json nul;
    for (auto& kv : o) if (kv.first == k) return kv.second;
    return nul;
}
bool Json::has(const std::string& k) const { for (auto& kv : o) if (kv.first == k) return true; return false; }

namespace {
struct P {
    const char* p; const char* e; bool ok = true;
    void ws() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
    static void utf8(std::string& o, unsigned c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    }
    std::string str() {
        std::string o; p++;
        while (p < e && *p != '"') {
            if (*p == '\\' && p + 1 < e) {
                p++;
                switch (*p) {
                case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break;
                case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                case 'u': {
                    unsigned c = (unsigned)strtoul(std::string(p + 1, 4).c_str(), nullptr, 16); p += 4;
                    if (c >= 0xD800 && c < 0xDC00 && p + 6 < e && p[1] == '\\' && p[2] == 'u') {
                        unsigned lo = (unsigned)strtoul(std::string(p + 3, 4).c_str(), nullptr, 16); p += 6;
                        c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(o, c); break;
                }
                default: o += *p;
                }
                p++;
            } else o += *p++;
        }
        p++;
        return o;
    }
    Json val() {
        Json j; ws();
        if (p >= e) { ok = false; return j; }
        if (*p == '{') {
            j.type = Json::Obj; p++; ws();
            if (*p == '}') { p++; return j; }
            while (p < e) {
                ws(); if (*p != '"') { ok = false; return j; }
                std::string k = str(); ws();
                if (*p != ':') { ok = false; return j; }
                p++; j.o.emplace_back(k, val()); ws();
                if (*p == ',') { p++; continue; }
                if (*p == '}') { p++; break; }
                ok = false; break;
            }
        } else if (*p == '[') {
            j.type = Json::Arr; p++; ws();
            if (*p == ']') { p++; return j; }
            while (p < e) {
                j.a.push_back(val()); ws();
                if (*p == ',') { p++; continue; }
                if (*p == ']') { p++; break; }
                ok = false; break;
            }
        } else if (*p == '"') { j.type = Json::Str; j.s = str(); }
        else if (!strncmp(p, "true", 4)) { j.type = Json::Bool; j.b = true; p += 4; }
        else if (!strncmp(p, "false", 5)) { j.type = Json::Bool; p += 5; }
        else if (!strncmp(p, "null", 4)) { p += 4; }
        else { char* end; j.n = strtod(p, &end); if (end == p) { ok = false; p++; } else { j.type = Json::Num; p = end; } }
        return j;
    }
};
}

Json Json::parse(const std::string& text, bool* ok) {
    P ps{text.data(), text.data() + text.size()};
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF) ps.p += 3;   // BOM
    Json j = ps.val();
    if (ok) *ok = ps.ok;
    return j;
}
