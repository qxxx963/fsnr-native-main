#pragma once
// Minimal, uncompressed ZIP writer for the two text-only diagnostic reports.
// Existing zlib dependency supplies CRC-32. No game files are exported.
#include <zlib.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fha_report_zip {
inline void u16(std::ostream& f, uint16_t v) {
    const unsigned char b[] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8)};
    f.write(reinterpret_cast<const char*>(b), sizeof b);
}
inline void u32(std::ostream& f, uint32_t v) {
    u16(f, static_cast<uint16_t>(v)); u16(f, static_cast<uint16_t>(v >> 16));
}
struct Entry { std::string name; uint32_t crc=0, size=0, offset=0; };
inline uint32_t position(std::ostream& f) {
    const auto p = f.tellp();
    if (p < 0 || p > std::streamoff(0xffffffffu)) throw std::runtime_error("ZIP 写入失败或文件过大");
    return static_cast<uint32_t>(p);
}
inline bool create(const std::string& dir, const std::string& output, std::string& error) {
    const std::string temp = output + ".tmp";
    error.clear();
    try {
        std::array<Entry,2> files{{{"fha-probe.txt"},{"fha-inventory.tsv"}}};
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("无法创建报告压缩包，请检查剩余空间");
        for (auto& e : files) {
            std::ifstream in(dir+"/"+e.name, std::ios::binary | std::ios::ate);
            if (!in) throw std::runtime_error("缺少报告："+e.name+"，请先检测游戏数据");
            const auto n = in.tellg();
            if (n < 0 || n > std::streamoff(64*1024*1024)) throw std::runtime_error("报告文件大小异常："+e.name);
            e.size=static_cast<uint32_t>(n); in.seekg(0);
            std::vector<unsigned char> bytes(e.size);
            if (e.size && !in.read(reinterpret_cast<char*>(bytes.data()), e.size)) throw std::runtime_error("无法读取报告："+e.name);
            e.crc=static_cast<uint32_t>(crc32(crc32(0L,Z_NULL,0), bytes.data(),e.size));
            e.offset=position(out);
            u32(out,0x04034b50); u16(out,20); u16(out,0x0800); u16(out,0);
            u16(out,0); u16(out,0x21); // DOS date: 1980-01-01
            u32(out,e.crc); u32(out,e.size); u32(out,e.size);
            u16(out,static_cast<uint16_t>(e.name.size())); u16(out,0);
            out.write(e.name.data(),e.name.size());
            if(e.size) out.write(reinterpret_cast<const char*>(bytes.data()),e.size);
            if(!out) throw std::runtime_error("压缩包写入失败，请检查剩余空间");
        }
        const auto start=position(out);
        for(const auto& e: files) {
            u32(out,0x02014b50); u16(out,20); u16(out,20); u16(out,0x0800); u16(out,0);
            u16(out,0); u16(out,0x21); u32(out,e.crc); u32(out,e.size); u32(out,e.size);
            u16(out,static_cast<uint16_t>(e.name.size())); u16(out,0); u16(out,0);
            u16(out,0); u16(out,0); u32(out,0); u32(out,e.offset);
            out.write(e.name.data(),e.name.size());
        }
        const auto end=position(out);
        u32(out,0x06054b50); u16(out,0); u16(out,0); u16(out,2); u16(out,2);
        u32(out,end-start); u32(out,start); u16(out,0);
        out.close();
        if(!out || std::rename(temp.c_str(),output.c_str())!=0) throw std::runtime_error("无法保存报告压缩包，请检查剩余空间");
        return true;
    } catch(const std::exception& e) {
        std::remove(temp.c_str()); error=e.what(); return false;
    }
}
} // namespace fha_report_zip
