#include "fpd.h"
#include "keys.h"
#include <zlib.h>
#include <cstring>

static uint64_t be64(const uint8_t* p) { uint64_t v = 0; for (int i = 0; i < 8; i++) v = v << 8 | p[i]; return v; }
static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

void fpdXor(uint8_t* p, size_t n, uint64_t keypos) {
    const uint8_t* k = g_keys.fpd;
    for (size_t i = 0; i < n; i++) p[i] ^= k[(keypos + i) & 0xffff];
}

static bool inflateAll(const uint8_t* src, size_t n, Bytes& out, size_t hint) {
    z_stream z{}; if (inflateInit(&z) != Z_OK) return false;
    out.resize(hint ? hint : n * 4);
    z.next_in = (Bytef*)src; z.avail_in = (uInt)n;
    int r;
    do {
        if (z.total_out >= out.size()) out.resize(out.size() * 2);
        z.next_out = out.data() + z.total_out; z.avail_out = (uInt)(out.size() - z.total_out);
        r = inflate(&z, Z_NO_FLUSH);
    } while (r == Z_OK);
    out.resize(z.total_out); inflateEnd(&z);
    return r == Z_STREAM_END;
}

FpdArchive::~FpdArchive() { if (rw) SDL_RWclose(rw); }

bool FpdArchive::open(const std::string& p) {
    path = p;
    rw = SDL_RWFromFile(p.c_str(), "rb");
    if (!rw) return false;
    uint8_t h[0x38];
    if (SDL_RWread(rw, h, 1, 0x38) != 0x38 || memcmp(h, "FPD\0", 4)) { LOGE("not FPD: %s", p.c_str()); return false; }
    uint32_t ver = be32(h + 4);
    uint64_t count = be64(h + 8); base = be64(h + 0x10);
    Bytes idx(base - 0x38);
    if (SDL_RWread(rw, idx.data(), 1, idx.size()) != idx.size()) return false;
    fpdXor(idx.data(), idx.size(), 0);
    Bytes names;
    if (ver >= 2) { if (!inflateAll(idx.data() + count * 32, idx.size() - count * 32, names, 0)) return false; }
    else names.assign(idx.begin() + count * 32, idx.end());
    for (uint64_t i = 0; i < count; i++) {
        const uint8_t* e = idx.data() + i * 32;
        uint64_t no = be64(e);
        FpdEntry fe{be64(e + 8), be64(e + 16), be64(e + 24)};
        if (no >= names.size()) continue;
        entries[std::string((const char*)names.data() + no)] = fe;
    }
    LOGI("mounted %s: %d entries", p.c_str(), (int)entries.size());
    return true;
}

bool FpdArchive::readRange(const FpdEntry& e, uint64_t pos, void* buf, size_t len) {
    if (pos + len > e.size) return false;
    std::lock_guard<std::mutex> lk(mtx);
    if (SDL_RWseek(rw, (Sint64)(base + e.off + pos), RW_SEEK_SET) < 0) return false;
    if (SDL_RWread(rw, buf, 1, len) != len) return false;
    fpdXor((uint8_t*)buf, len, pos);
    return true;
}

bool FpdArchive::readAll(const FpdEntry& e, Bytes& out) {
    Bytes d(e.size);
    if (!readRange(e, 0, d.data(), d.size())) return false;
    if (!e.raw) { out.swap(d); return true; }
    return inflateAll(d.data(), d.size(), out, e.raw);
}
