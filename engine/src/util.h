#pragma once
#include <SDL.h>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <map>

#define LOGI(...) SDL_Log(__VA_ARGS__)
#define LOGE(...) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)

using Bytes = std::vector<uint8_t>;

std::vector<std::string> split(const std::string& s, const std::string& sep);
std::string trim(const std::string& s);
bool startsWith(const std::string& s, const std::string& p);
bool endsWith(const std::string& s, const std::string& p);
std::string toLower(std::string s);
std::string basenameNoExt(const std::string& path);
// decode one UTF-8 codepoint at s[i], advance i
uint32_t utf8Next(const std::string& s, size_t& i);
size_t utf8Len(const std::string& s);
bool readHostFile(const std::string& path, Bytes& out);
bool writeHostFile(const std::string& path, const std::string& data);
