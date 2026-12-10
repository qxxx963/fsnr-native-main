#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
// FHA resource bootstrap diagnostic. Does not execute Windows code.
struct FhaArchiveInfo {
    std::string path;
    size_t entries = 0;
    size_t scenarios = 0, textTables = 0, titleLayouts = 0;
};
struct FhaProbeResult {
    std::vector<FhaArchiveInfo> archives;
    size_t missingArchives = 0, skippedArchives = 0;
    std::vector<uint8_t> bootImage;
    std::string report;
    std::string inventory;
};
bool fhaProbe(const std::string& gameDir, FhaProbeResult& result, std::string& error);
