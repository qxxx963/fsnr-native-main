#pragma once
#include "util.h"
// KAG-style scenario script (.ks)
struct Cmd {
    std::string name;                         // tag name, or "" for a text segment
    std::map<std::string, std::string> a;     // attributes
    std::string text;                         // for text segments
    int line = 0;
    std::string get(const std::string& k, const std::string& d = "") const { auto it = a.find(k); return it == a.end() ? d : it->second; }
    int geti(const std::string& k, int d = 0) const { auto it = a.find(k); return it == a.end() || it->second.empty() ? d : atoi(it->second.c_str()); }
    float getf(const std::string& k, float d = 0) const { auto it = a.find(k); return it == a.end() || it->second.empty() ? d : (float)atof(it->second.c_str()); }
    bool has(const std::string& k) const { return a.count(k) > 0; }
};
struct Script {
    std::string name;
    std::vector<Cmd> cmds;
    std::unordered_map<std::string, int> labels;   // "*page3" -> cmd index
};
bool parseScript(const std::string& name, const std::string& src, Script& out);
// parse "[tag a=b]text[tag]" into cmds (used for epk strings too)
void parseInline(const std::string& s, std::vector<Cmd>& out, int line);
