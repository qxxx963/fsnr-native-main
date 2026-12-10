#pragma once
#include "fpd.h"
#include <memory>

struct Asset {            // entry of an inner pack (pack/<x>.dat described by pack/fileinfo_<x>.txt)
    FpdArchive* ar = nullptr; FpdEntry dat; uint64_t off = 0, size = 0;
    float scale = 1.0f; std::string ext;
    bool pak = false; int ow = 0, oh = 0;   // from vita.pak: off/size are in the pak; ow/oh = design size if downscaled
};

// vita.pak (tools/mkvita.py): one flat, decrypted archive holding every file and inner-pack asset,
// with images pre-downscaled for the Vita. When present it replaces all FPD archives.
struct PakEntry { uint64_t off = 0; uint32_t size = 0; int ow = 0, oh = 0; };

class Vfs {
public:
    bool mount(const std::string& gameDir);
    bool exists(const std::string& path) const;
    bool read(const std::string& path, Bytes& out);              // e.g. "root/data/kag/x.ks"
    std::vector<std::string> list(const std::string& prefix, const std::string& suffix) const;
    std::vector<std::string> search(const std::string& sub) const;   // debug: archive paths + asset names containing sub
    const Asset* asset(const std::string& name, const char* const* exts = nullptr) const;
    bool readAsset(const Asset& a, Bytes& out);
    bool origSize(const std::string& path, int& w, int& h) const;   // design size of a downscaled pak image
    bool hasPak() const { return pak != nullptr; }
    std::string root;                                              // the mounted game data directory
private:
    bool mountArchive(const std::string& path);
    bool mountPak(const std::string& path);
    bool readPak(uint64_t off, uint32_t size, Bytes& out);
    struct PakFile* pak = nullptr; std::mutex pakMu;   // 64-bit offsets: vita.pak is > 4 GiB and Vita newlib has a 32-bit off_t
    std::unordered_map<std::string, PakEntry> pakFiles;
    std::vector<std::unique_ptr<FpdArchive>> archives;
    std::unordered_map<std::string, std::pair<FpdArchive*, FpdEntry>> files;
    std::unordered_map<std::string, std::vector<Asset>> assets;    // name -> variants (by ext)
};
extern Vfs g_vfs;
