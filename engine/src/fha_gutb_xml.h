#pragma once
// Convert the typed FHA GUTL/GUTC tree into the small XML-like model consumed
// by the existing PC GUT runtime. This is a structural adapter, not a renderer.
#include "fha_gutb.h"
#include <map>
#include <memory>
#include <sstream>
#include <iomanip>

struct FhaGutXmlNode {
    std::string tag, text;
    std::map<std::string, std::string> attr;
    std::vector<std::unique_ptr<FhaGutXmlNode>> kids;
    const FhaGutXmlNode* child(const std::string& name) const {
        for (const auto& k : kids) if (k->tag == name) return k.get();
        return nullptr;
    }
};

inline std::string fhaGutXmlScalar(const FhaGutNode& n) {
    if (!n.text.empty()) return n.text;
    if (!n.numeric) return {};
    std::ostringstream s;
    s << std::setprecision(15) << n.number;
    return s.str();
}

inline bool fhaGutXmlBooleanField(const std::string& key) {
    return key == "IsVisible" || key == "IsVisibled" || key == "IsHitInput" ||
           key == "IsFit" || key == "FlipH" || key == "FlipV" || key == "Bold" ||
           key == "Wapping" || key == "IsLockEdit" || key == "IsUseToggle" ||
           key == "IsClipChildren" || key == "ClipChildren";
}

inline std::string fhaGutXmlTrackType(const FhaGutNode& list) {
    const FhaGutNode* keys = list.get("Keys");
    if (!keys) return {};
    bool transform = false, alpha = false, color = false, chip = false, label = false;
    for (const auto& k : keys->children) {
        transform = transform || k.get("Position") || k.get("Scale") || k.get("Rotate") || k.get("Rot");
        alpha = alpha || k.get("Alpha");
        color = color || k.get("MulColor") || k.get("Color");
        chip = chip || k.get("ChipIndex");
        label = label || k.get("LabelType") || k.get("Label");
    }
    // The PC XML runtime names the six fixed track classes. GUTB stores the
    // common base type, so infer the class from the typed key payload.
    if (transform) return "AnimationKeyFrameListOfTransformKey";
    if (alpha) return "AnimationKeyFrameListOfAlphaKey";
    if (color) return "AnimationKeyFrameListOfColorKey";
    if (chip) return "AnimationKeyFrameListOfChipIndexKey";
    if (label) return "AnimationKeyFrameListOfLabelKey";
    return {};
}

inline std::unique_ptr<FhaGutXmlNode> fhaGutXmlConvertNode(const FhaGutNode& src) {
    auto dst = std::make_unique<FhaGutXmlNode>();
    dst->tag = src.key;
    dst->text = fhaGutXmlScalar(src);
    if (fhaGutXmlBooleanField(src.key) && src.numeric)
        dst->text = src.number != 0.0 ? "true" : "false";
    if (src.key == "AnimationKeyFrameListBase") {
        auto track = fhaGutXmlTrackType(src);
        if (!track.empty()) dst->attr["xsi:type"] = std::move(track);
    }
    for (const auto& child : src.children)
        dst->kids.push_back(fhaGutXmlConvertNode(child));
    return dst;
}

inline std::unique_ptr<FhaGutXmlNode> fhaGutbToXml(const FhaGutTree& tree) {
    if (tree.root.key.empty()) return {};
    auto doc = std::make_unique<FhaGutXmlNode>();
    doc->tag = "#doc";
    doc->kids.push_back(fhaGutXmlConvertNode(tree.root));
    return doc;
}
