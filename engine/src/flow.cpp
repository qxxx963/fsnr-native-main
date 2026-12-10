#include "flow.h"
#include "vfs.h"
#include <set>

static FlowCond parseCond(const std::string& s) {
    FlowCond c; auto p = split(s, "//");
    c.flag = p[0]; if (p.size() > 1) c.op = atoi(p[1].c_str()); if (p.size() > 2) c.val = atoi(p[2].c_str());
    return c;
}

bool Flowchart::load(const std::string& stem) {
    name = stem; nodes.clear(); start = -1;
    Bytes d;
    if (!g_vfs.read("root/data/kag/" + stem + ".fcf", d)) { LOGE("no flowchart %s", stem.c_str()); return false; }
    std::string s(d.begin(), d.end());
    if (startsWith(s, "\xEF\xBB\xBF")) s = s.substr(3);
    std::set<int> hasIncoming;
    for (auto& raw : split(s, "\n")) {
        std::string l = trim(raw);
        size_t sc = l.find(';'); if (sc == std::string::npos) continue;
        auto f = split(l.substr(sc + 1), "'");
        if (f.size() < 2) continue;
        const std::string& type = f[0];
        if (type == "ROUTE") {
            if (f.size() >= 14) hasIncoming.insert(atoi(f[13].c_str()));
            continue;
        }
        FlowNode n; n.id = atoi(f[1].c_str());
        if (f.size() > 10) n.title = f[10];
        if (type == "SCENE" && f.size() > 11) {
            n.type = FlowNode::Scene;
            int nout = atoi(f[11].c_str()); size_t i = 12;
            for (int k = 0; k < nout && i < f.size(); k++, i++) {
                auto p = split(f[i], ":"); FlowEdge e;
                int nc = atoi(p[0].c_str());
                for (int c = 0; c < nc && 1 + c < (int)p.size(); c++) e.conds.push_back(parseCond(p[1 + c]));
                if (p.size() >= 2) e.target = atoi(p[p.size() - 2].c_str());
                n.outs.push_back(e);
            }
            if (i < f.size()) {
                auto p = split(f[i], ":");
                int nop = atoi(p[0].c_str());
                for (int k = 0; k < nop && 1 + k < (int)p.size(); k++) n.ops.push_back(parseCond(p[1 + k]));
            }
        } else if (type == "SELECTER" && f.size() > 11) {
            n.type = FlowNode::Selecter;
            int nc = atoi(f[11].c_str());
            for (int k = 0; k < nc && 14 + 3 * k < (int)f.size() + 0; k++) {
                size_t b = 12 + 3 * k; if (b + 2 >= f.size()) break;
                n.choices.push_back({atoi(f[b].c_str()), f[b + 2]});
            }
        } else if (type == "OUTERLABEL") {
            n.type = FlowNode::Outer;
        } else continue;
        nodes[n.id] = n;
    }
    if (stem == "prologue") start = 1;
    else for (auto& kv : nodes) if (!hasIncoming.count(kv.first)) { start = kv.first; break; }
    if (start < 0 && !nodes.empty()) start = nodes.begin()->first;
    LOGI("flowchart %s: %d nodes, start %d", stem.c_str(), (int)nodes.size(), start);
    return true;
}

std::string Flowchart::sceneFile(int id) const {
    char buf[512];
    if (name == "prologue") snprintf(buf, sizeof buf, "root/data/kag/プロローグ%d日目.ks", id);
    else snprintf(buf, sizeof buf, "root/data/kag/%s-%02d.ks", name.c_str(), id);
    return g_vfs.exists(buf) ? buf : "";
}

bool flowCondTrue(const FlowCond& c, const Flags& f) {
    auto it = f.find(c.flag); int v = it == f.end() ? 0 : it->second;
    switch (c.op) {
        case 0: return v == c.val; case 1: return v != c.val; case 2: return v < c.val;
        case 3: return v <= c.val; case 4: return v > c.val; case 5: return v >= c.val;
    }
    return false;
}
void flowApply(const FlowCond& op, Flags& f) {
    int& v = f[op.flag];
    // ops are flag//value//opcode (conditions are flag//op//value): 1 add, 2 subtract, 3 set
    switch (op.val) { case 1: v += op.op; break; case 2: v -= op.op; break; default: v = op.op; }
}
