#pragma once
#include <cstdint>
#include <string>
// Tables generated from the user's own game executable by tools/genkeys.py
struct Keys {
    uint8_t fpd[65536];
    uint32_t bf[1042];   // blowfish init table (P[18] + S[1024]) for EPK text, host order
    uint32_t fcdBf[1042];// blowfish init table for FCD audio
    uint8_t fcdSalt[0x4000];
    bool loaded = false;
    bool load(const std::string& path);
};
extern Keys g_keys;
