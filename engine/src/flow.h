#pragma once
#include "util.h"
// Flowchart (.fcf): scene graph with choices, conditions and flag operations
struct FlowCond { std::string flag; int op = 0; int val = 0; };
struct FlowEdge { std::vector<FlowCond> conds; int target = -1; };
struct FlowNode {
    enum Type { Scene, Selecter, Outer, Other } type = Other;
    int id = -1;
    std::string title;                                   // $$$flowtext$$$ label or outer fcf name
    std::vector<FlowEdge> outs;
    std::vector<std::pair<int, std::string>> choices;    // (target, text label)
    std::vector<FlowCond> ops;                           // flag ops applied after the scene
};
struct Flowchart {
    std::string name;                                    // file stem, e.g. "セイバールート一日目"
    std::map<int, FlowNode> nodes;
    int start = -1;
    bool load(const std::string& stem);
    std::string sceneFile(int id) const;                 // vfs path of the scene script or ""
};
using Flags = std::map<std::string, int>;
bool flowCondTrue(const FlowCond& c, const Flags& f);
void flowApply(const FlowCond& op, Flags& f);
