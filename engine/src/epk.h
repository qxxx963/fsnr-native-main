#pragma once
#include "util.h"
// EPK: encrypted text tables (dialogue etc). label "$$$message_xxxx$$$" -> text
class TextDb {
public:
    void load(const std::string& lang);               // "us", "jp", "ck"
    const std::string* get(const std::string& label) const;
    size_t size() const { return map.size(); }
    void findText(const std::string& needle) const { for (auto& kv : map) if (kv.second.find(needle) != std::string::npos || (needle[0] == '@' && kv.first.find(needle.substr(1)) != std::string::npos)) SDL_Log("findtext %s = %s", kv.first.c_str(), kv.second.substr(0, 90).c_str()); }   // "@xyz": match labels
private:
    void loadDir(const std::string& prefix);
    std::unordered_map<std::string, std::string> map;
};
bool epkDecrypt(const std::string& name, Bytes& data);
void fcdDecrypt(const uint8_t seed[12], uint8_t* data, size_t n);
extern TextDb g_text;
