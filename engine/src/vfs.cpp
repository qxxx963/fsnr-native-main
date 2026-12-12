#include "vfs.h"
#include "keys.h"
#include <cstdlib>
#include <cstring>
#include <SDL.h>
Vfs g_vfs;

// FHA's iOS bootstrap derives the FPD XOR table from the user's local PC EXE.
// Mount the same archives through the existing VFS so the PC GUT runtime can
// consume original GUTB layouts, textures and fonts without a second parser.
bool fsnrMountFhaVfs(const std::string& gameDir,const uint8_t* fpdKey) {
    if (!fpdKey) return false;
    memcpy(g_keys.fpd, fpdKey, sizeof(g_keys.fpd));
    g_keys.loaded = true;
    (void)g_vfs.mount(gameDir);
    return g_vfs.exists("root/data/fuzz/release/root/resident/gui/layers/title_h.gutb");
}

#ifdef __vita__
#include <psp2/io/fcntl.h>
struct PakFile { SceUID fd; };
static PakFile* pfOpen(const char* path) {
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    return fd < 0 ? nullptr : new PakFile{fd};
}
static uint64_t pfSize(PakFile* f) { SceOff e = sceIoLseek(f->fd, 0, SCE_SEEK_END); return e < 0 ? 0 : (uint64_t)e; }
static bool pfRead(PakFile* f, uint64_t off, void* dst, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    while (n) {
        int r = sceIoPread(f->fd, d, n > (1u << 24) ? (1u << 24) : n, (SceOff)off);
        if (r <= 0) return false;
        d += r; off += (uint64_t)r; n -= (size_t)r;
    }
    return true;
}
static void pfClose(PakFile* f) { sceIoClose(f->fd); delete f; }
#else
struct PakFile { FILE* f; };
static PakFile* pfOpen(const char* path) { FILE* f = fopen(path, "rb"); return f ? new PakFile{f} : nullptr; }
static uint64_t pfSize(PakFile* f) { fseeko(f->f, 0, SEEK_END); return (uint64_t)ftello(f->f); }
static bool pfRead(PakFile* f, uint64_t off, void* dst, size_t n) {
    return fseeko(f->f, (off_t)off, SEEK_SET) == 0 && fread(dst, 1, n, f->f) == n;
}
static void pfClose(PakFile* f) { fclose(f->f); delete f; }
#endif

// little endian: "FSNRVPAK" u32 version u32 nFiles u32 nAssets u64 indexOff | data | index
//   file:  u16 len, path, u64 off, u32 size, u16 ow, u16 oh
//   asset: u16 len, name (lower case), u8 len, ext, u64 off, u32 size, f32 scale, u16 ow, u16 oh
bool Vfs::mountPak(const std::string& path) {
    PakFile* f = pfOpen(path.c_str());
    if (!f) return false;
    uint8_t h[28];
    if (!pfRead(f, 0, h, 28) || memcmp(h, "FSNRVPAK", 8)) { LOGE("%s: not a vita pak", path.c_str()); pfClose(f); return false; }
    auto u16 = [](const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; };
    auto u32 = [](const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; };
    auto u64 = [&](const uint8_t* p) { return (uint64_t)u32(p) | (uint64_t)u32(p + 4) << 32; };
    uint32_t nf = u32(h + 12), na = u32(h + 16); uint64_t io = u64(h + 20);
    uint64_t end = pfSize(f);
    if (io > end) { LOGE("%s: index at %llu past end %llu (truncated copy?)", path.c_str(), (unsigned long long)io, (unsigned long long)end); pfClose(f); return false; }
    Bytes idx((size_t)(end - io));
    if (!pfRead(f, io, idx.data(), idx.size())) { LOGE("%s: index read failed", path.c_str()); pfClose(f); return false; }
    const uint8_t* p = idx.data(); const uint8_t* e = p + idx.size();
    for (uint32_t i = 0; i < nf && p + 2 <= e; i++) {
        uint32_t l = u16(p); p += 2;
        std::string n((const char*)p, l); p += l;
        PakEntry pe; pe.off = u64(p); pe.size = u32(p + 8); pe.ow = (int)u16(p + 12); pe.oh = (int)u16(p + 14); p += 16;
        pakFiles[n] = pe;
    }
    for (uint32_t i = 0; i < na && p + 2 <= e; i++) {
        uint32_t l = u16(p); p += 2;
        std::string n((const char*)p, l); p += l;
        uint32_t el = *p++; std::string ext((const char*)p, el); p += el;
        Asset as; as.pak = true; as.off = u64(p); as.size = u32(p + 8);
        float sc; memcpy(&sc, p + 12, 4); as.scale = sc > 0 ? sc : 1;
        as.ow = (int)u16(p + 16); as.oh = (int)u16(p + 18); p += 20;
        as.ext = ext;
        assets[n].push_back(as);
    }
    pak = f;
    LOGI("vita pak %s: %u files, %u assets", path.c_str(), nf, na);
    return true;
}

bool Vfs::readPak(uint64_t off, uint32_t size, Bytes& out) {
    std::lock_guard<std::mutex> lk(pakMu);
    out.resize(size);
    return pfRead(pak, off, out.data(), size);
}

bool Vfs::origSize(const std::string& path, int& w, int& h) const {
    auto it = pakFiles.find(path);
    if (it == pakFiles.end() || !it->second.ow) return false;
    w = it->second.ow; h = it->second.oh; return true;
}

bool Vfs::mountArchive(const std::string& path) {
    auto a = std::make_unique<FpdArchive>();
    if (!a->open(path)) return false;
    FpdArchive* ar = a.get();
    for (auto& kv : ar->entries) files[kv.first] = {ar, kv.second};
    // inner packs
    for (auto& kv : ar->entries) {
        const std::string& n = kv.first;
        if (!startsWith(n, "pack/fileinfo_") || !endsWith(n, ".txt")) continue;
        Bytes txt; if (!ar->readAll(kv.second, txt)) continue;
        std::string s(txt.begin(), txt.end());
        int cnt = 0;
        for (auto& line : split(s, "\n")) {
            auto f = split(trim(line), "::");
            if (f.size() < 8) continue;
            auto it = ar->entries.find("pack/" + f[2]);
            if (it == ar->entries.end()) continue;
            Asset as; as.ar = ar; as.dat = it->second;
            as.off = strtoull(f[3].c_str(), nullptr, 10); as.size = strtoull(f[4].c_str(), nullptr, 10);
            as.scale = (float)atof(f[7].c_str()); if (as.scale <= 0) as.scale = 1;
            as.ext = f[1];
            auto& v = assets[toLower(f[0])];
            bool replaced = false;
            for (auto& o : v) if (o.ext == as.ext) { o = as; replaced = true; }
            if (!replaced) v.push_back(as);
            cnt++;
        }
        LOGI("  inner pack %s: %d assets", n.c_str(), cnt);
    }
    archives.push_back(std::move(a));
    return true;
}

bool Vfs::mount(const std::string& dir) {
    root = dir;
    if (mountPak(dir + "/vita.pak")) return exists("root/data/kag/prologue.fcf");
    // order matters: later archives override earlier ones (patches last)
    const char* names[] = {"boot.dat", "smashboot.dat", "pldep.dat",
        "obb/pack00d.bin", "obb/pack00m.bin", "obb/pack01d.bin", "obb/pack10d.bin", "obb/pack11d.bin",
        "obb/pack12d.bin", "obb/patch00d.bin", "obb/patch00m.bin", "obb/patch01d.bin"};
    int ok = 0;
    for (auto n : names) {
        std::string p = dir + "/" + n;
        SDL_RWops* t = SDL_RWFromFile(p.c_str(), "rb");
        if (!t && startsWith(n, "obb/")) {          // also accept a flat layout (all files next to boot.dat)
            p = dir + "/" + std::string(n + 4);
            t = SDL_RWFromFile(p.c_str(), "rb");
        }
        if (!t) { LOGE("missing %s", (dir + "/" + n).c_str()); continue; }
        SDL_RWclose(t);
        if (mountArchive(p)) ok++;
    }
    return ok > 0 && exists("root/data/kag/prologue.fcf");
}

bool Vfs::exists(const std::string& p) const { return files.count(p) > 0 || pakFiles.count(p) > 0; }

bool Vfs::read(const std::string& p, Bytes& out) {
    if (pak) { auto pi = pakFiles.find(p); if (pi != pakFiles.end()) return readPak(pi->second.off, pi->second.size, out); }
    auto it = files.find(p);
    if (it == files.end()) return false;
    return it->second.first->readAll(it->second.second, out);
}

std::vector<std::string> Vfs::list(const std::string& prefix, const std::string& suffix) const {
    std::vector<std::string> r;
    for (auto& kv : files) if (startsWith(kv.first, prefix) && endsWith(kv.first, suffix)) r.push_back(kv.first);
    for (auto& kv : pakFiles) if (startsWith(kv.first, prefix) && endsWith(kv.first, suffix)) r.push_back(kv.first);
    return r;
}

const Asset* Vfs::asset(const std::string& name, const char* const* exts) const {
    auto it = assets.find(toLower(name));
    if (it == assets.end()) return nullptr;
    if (!exts) return &it->second.back();
    for (const char* const* e = exts; *e; e++)
        for (auto& a : it->second) if (a.ext == *e) return &a;
    return nullptr;
}

bool Vfs::readAsset(const Asset& a, Bytes& out) {
    if (a.pak) return pak && readPak(a.off, (uint32_t)a.size, out);
    out.resize(a.size);
    return a.ar->readRange(a.dat, a.off, out.data(), a.size);
}

std::vector<std::string> Vfs::search(const std::string& sub) const {
    std::vector<std::string> r; std::string q = toLower(sub);
    for (auto& kv : files) if (toLower(kv.first).find(q) != std::string::npos) r.push_back(kv.first);
    for (auto& kv : pakFiles) if (toLower(kv.first).find(q) != std::string::npos) r.push_back(kv.first);
    for (auto& kv : assets) if (kv.first.find(q) != std::string::npos) r.push_back("asset:" + kv.first);
    return r;
}
