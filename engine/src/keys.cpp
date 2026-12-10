#include "keys.h"
#include "util.h"
#include <cstring>
Keys g_keys;
bool Keys::load(const std::string& path) {
    Bytes d;
    if (!readHostFile(path, d) || d.size() != 8 + 65536 + 2 * 1042 * 4 + 0x4000 || memcmp(d.data(), "FSNRKEY2", 8)) return false;
    memcpy(fpd, d.data() + 8, 65536);
    const uint8_t* p = d.data() + 8 + 65536;
    for (int i = 0; i < 1042; i++) bf[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
    p += 1042 * 4;
    for (int i = 0; i < 1042; i++) fcdBf[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
    p += 1042 * 4;
    memcpy(fcdSalt, p, 0x4000);
    loaded = true; return true;
}
