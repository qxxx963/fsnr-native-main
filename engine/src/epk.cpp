#include "epk.h"
#include "keys.h"
#include "vfs.h"
#include <cstring>
#include "md5.h"
TextDb g_text;

namespace {
// Blowfish as implemented (with its quirks) by the game: S-boxes overlap with a stride of 4 words,
// F(x) = (S0+S1) ^ S2 ^ S3.  Verified bit-exact against the original code under emulation.
struct BF {
    uint32_t m[1044];
    uint32_t F(uint32_t x) const {
        return (m[0x12 + (x >> 24)] + m[0x16 + ((x >> 16) & 0xff)]) ^ m[0x1a + ((x >> 8) & 0xff)] ^ m[0x1e + (x & 0xff)];
    }
    void enc(uint32_t& L, uint32_t& R) const {
        uint32_t l = L, r = R;
        for (int i = 0; i < 16; i++) { l ^= m[i]; r ^= F(l); std::swap(l, r); }
        std::swap(l, r); L = l ^ m[17]; R = r ^ m[16];
    }
    void dec(uint32_t& L, uint32_t& R) const {
        uint32_t l = L, r = R;
        for (int i = 17; i > 1; i--) { l ^= m[i]; r ^= F(l); std::swap(l, r); }
        std::swap(l, r); L = l ^ m[0]; R = r ^ m[1];
    }
    // T = P[18] + S[1024] init table from fsnr.keys (generated from the user's own game files)
    BF(const std::string& key, const uint32_t* T = g_keys.bf) {
        const uint32_t* S = T;
        memset(m, 0, sizeof m); memcpy(m, T, 18 * 4);
        int n = 18;
        for (int k = 0; k < 4; k++) for (int j = 0; j < 256; j++) m[0x12 + 4 * k + j] = S[n++];
        size_t L = key.size(), i = 0;
        for (int p = 0; p < 18; p++) {
            uint32_t w = 0;
            for (int b = 0; b < 4; b++) { w = w << 8 | (uint8_t)key[i]; i = i + 1 < L ? i + 1 : 0; }
            m[p] ^= w;
        }
        uint32_t l = 0, r = 0;
        for (int p = 0; p < 18; p += 2) { enc(l, r); m[p] = l; m[p + 1] = r; }
        for (int k = 0; k < 4; k++) for (int j = 0; j < 128; j++) { enc(l, r); m[0x12 + 4*k + 2*j] = l; m[0x13 + 4*k + 2*j] = r; }
    }
};
}

static void bfDecryptEcb(const BF& bf, uint8_t* data, size_t n) {
    for (size_t o = 0; o + 8 <= n; o += 8) {
        uint8_t* p = data + o;
        uint32_t l = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
        uint32_t r = (uint32_t)p[4] << 24 | p[5] << 16 | p[6] << 8 | p[7];
        bf.dec(l, r);
        for (int k = 0; k < 4; k++) { p[k] = l >> (24 - 8 * k); p[4 + k] = r >> (24 - 8 * k); }
    }
}

// FCD payload: key = MD5(seed[12] + salt[16K]) (salt from fzmedia.dll)
void fcdDecrypt(const uint8_t seed[12], uint8_t* data, size_t n) {
    Md5 h; h.update(seed, 12); h.update(g_keys.fcdSalt, sizeof g_keys.fcdSalt);
    uint8_t k[16]; h.final(k);
    BF bf(std::string((const char*)k, 16), g_keys.fcdBf);
    bfDecryptEcb(bf, data, n);
}

bool epkDecrypt(const std::string& name, Bytes& d) {
    if (d.size() < 0x30 || ((d.size() - 0x30) & 3)) return false;
    size_t n = d.size() - 0x30;
    const uint8_t* tr = d.data() + n;
    uint32_t plen = (uint32_t)tr[16] << 24 | tr[17] << 16 | tr[18] << 8 | tr[19];
    BF bf(name);
    bfDecryptEcb(bf, d.data(), n);
    // (tail of n%8 bytes is left as-is, matching the game)
    if (plen > n) return false;
    d.resize(plen);
    return true;
}

void TextDb::loadDir(const std::string& prefix) {
    int files = 0;
    for (auto& path : g_vfs.list(prefix, ".epk")) {
        if (path.find('/', prefix.size()) != std::string::npos) continue;   // only direct children
        Bytes d;
        if (!g_vfs.read(path, d) || !epkDecrypt(basenameNoExt(path), d)) { LOGE("epk fail %s", path.c_str()); continue; }
        std::string s(d.begin(), d.end());
        if (!startsWith(s, "DAT")) continue;
        files++;
        size_t pos = 0;
        while (pos < s.size()) {
            size_t e = s.find('\n', pos); if (e == std::string::npos) e = s.size();
            std::string line = s.substr(pos, e - pos); pos = e + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // id::$$$label$$$::text::
            size_t a = line.find("::$$$");
            if (a == std::string::npos) {   // uistring.epk style: id::label::text::
                size_t p1 = line.find("::"); if (p1 == std::string::npos) continue;
                size_t p2 = line.find("::", p1 + 2); if (p2 == std::string::npos) continue;
                std::string text = line.substr(p2 + 2);
                if (endsWith(text, "::")) text.resize(text.size() - 2);
                map[line.substr(p1 + 2, p2 - p1 - 2)] = text;
                continue;
            }
            size_t b = line.find("$$$::", a + 5); if (b == std::string::npos) continue;
            std::string label = line.substr(a + 5, b - a - 5);
            std::string text = line.substr(b + 5);
            if (endsWith(text, "::")) text.resize(text.size() - 2);
            map[label] = text;
        }
    }
    LOGI("text: %d epk files from %s", files, prefix.c_str());
}

void TextDb::load(const std::string& lang) {
    map.clear();
    loadDir("root/data/epk/");
    if (lang != "jp") loadDir("root/data/locale/" + lang + "/epk/");
    LOGI("text db: %d strings (%s)", (int)map.size(), lang.c_str());
}

const std::string* TextDb::get(const std::string& label) const {
    auto it = map.find(label); return it == map.end() ? nullptr : &it->second;
}
