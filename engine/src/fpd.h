#pragma once
#include "util.h"
#include <cstdio>
#include <mutex>

struct FpdEntry { uint64_t off = 0, size = 0, raw = 0; };

// FPD archive ("smash" engine). See docs/FORMATS.md
class FpdArchive {
public:
    ~FpdArchive();
    bool open(const std::string& path);
    // Read [pos, pos+len) of a stored (raw==0) entry, decrypting. Thread safe.
    bool readRange(const FpdEntry& e, uint64_t pos, void* buf, size_t len);
    bool readAll(const FpdEntry& e, Bytes& out);
    std::unordered_map<std::string, FpdEntry> entries;   // key: path without leading "root/"? -> full path
    std::string path;
private:
    SDL_RWops* rw = nullptr;
    uint64_t base = 0;
    std::mutex mtx;
};
void fpdXor(uint8_t* p, size_t n, uint64_t keypos);
