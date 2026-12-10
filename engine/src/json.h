#pragma once
// Minimal JSON reader (objects, arrays, strings, numbers, true/false/null) for the game's config files.
#include <map>
#include <memory>
#include <string>
#include <vector>

struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false; double n = 0; std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;     // keeps file order

    const Json& operator[](const std::string& k) const;
    const Json& operator[](size_t i) const { static Json nul; return i < a.size() ? a[i] : nul; }
    bool has(const std::string& k) const;
    size_t size() const { return type == Arr ? a.size() : o.size(); }
    double num(double def = 0) const { return type == Num ? n : def; }
    int i(int def = 0) const { return type == Num ? (int)n : def; }
    const std::string& str() const { return s; }
    bool isNull() const { return type == Null; }

    static Json parse(const std::string& text, bool* ok = nullptr);
};
