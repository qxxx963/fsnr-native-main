#include "kag.h"

static void parseAttrs(const std::string& s, size_t i, Cmd& c) {
    size_t n = s.size();
    auto skipws = [&] { while (i < n && (s[i] == ' ' || s[i] == '\t')) i++; };
    skipws();
    size_t st = i; while (i < n && s[i] != ' ' && s[i] != '\t' && s[i] != ']') i++;
    c.name = s.substr(st, i - st);
    while (i < n) {
        skipws(); if (i >= n || s[i] == ']') break;
        st = i; while (i < n && s[i] != '=' && s[i] != ' ' && s[i] != '\t' && s[i] != ']') i++;
        std::string key = s.substr(st, i - st);
        std::string val = "true";
        if (i < n && s[i] == '=') {
            i++;
            if (i < n && (s[i] == '"' || s[i] == '\'')) {
                char q = s[i++]; st = i; while (i < n && s[i] != q) i++;
                val = s.substr(st, i - st); if (i < n) i++;
            } else { st = i; while (i < n && s[i] != ' ' && s[i] != '\t' && s[i] != ']') i++; val = s.substr(st, i - st); }
        }
        if (!key.empty()) c.a[key] = val;
    }
}

void parseInline(const std::string& s, std::vector<Cmd>& out, int line) {
    std::string buf; size_t i = 0;
    auto flush = [&] { if (!buf.empty()) { Cmd t; t.text = buf; t.line = line; out.push_back(t); buf.clear(); } };
    while (i < s.size()) {
        if (s[i] == '[') {
            if (i + 1 < s.size() && s[i + 1] == '[') { buf += '['; i += 2; continue; }
            size_t e = s.find(']', i);
            if (e == std::string::npos) { buf += s.substr(i); break; }
            flush();
            Cmd c; c.line = line; parseAttrs(s.substr(i + 1, e - i - 1), 0, c); out.push_back(c);
            i = e + 1;
        } else buf += s[i++];
    }
    flush();
}

bool parseScript(const std::string& name, const std::string& srcIn, Script& sc) {
    sc.name = name; sc.cmds.clear(); sc.labels.clear();
    std::string src = startsWith(srcIn, "\xEF\xBB\xBF") ? srcIn.substr(3) : srcIn;
    int ln = 0;
    for (auto& raw : split(src, "\n")) {
        ln++;
        std::string l = raw; if (!l.empty() && l.back() == '\r') l.pop_back();
        std::string t = trim(l);
        if (t.empty() || t[0] == ';') continue;
        if (t[0] == '*') { size_t b = t.find('|'); sc.labels[t.substr(0, b)] = (int)sc.cmds.size(); continue; }
        if (t[0] == '@') { Cmd c; c.line = ln; parseAttrs(t, 1, c); sc.cmds.push_back(c); continue; }
        parseInline(l, sc.cmds, ln);
    }
    return true;
}
