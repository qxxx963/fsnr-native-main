#pragma once
#include <cstdint>
#include <cstddef>
// Minimal MD5 (RFC 1321)
struct Md5 {
    uint32_t a = 0x67452301, b = 0xefcdab89, c = 0x98badcfe, d = 0x10325476;
    uint64_t len = 0; uint8_t buf[64]; size_t n = 0;
    void update(const void* p, size_t sz);
    void final(uint8_t out[16]);
private:
    void block(const uint8_t* p);
};
