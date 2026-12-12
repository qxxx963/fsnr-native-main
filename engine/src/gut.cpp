#include "epk.h"
#include "gut.h"
#include "fha_gutb.h"
#include "fha_gutb_xml.h"
#include "vfs.h"
#include "text.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace gut {
static const std::string GUI = "root/data/fuzz/release/root/resident/gui/";

// ------------------------------------------------------------------ minimal XML DOM
struct X {
    std::string tag, text; std::map<std::string, std::string> attr;
    std::vector<std::unique_ptr<X>> kids;
    const X* child(const char* t) const { for (auto& k : kids) if (k->tag == t) return k.get(); return nullptr; }
    std::string get(const char* t, const std::string& def = "") const { auto* c = child(t); return c ? c->text : def; }
    float f(const char* t, float def = 0) const { auto* c = child(t); return c && !c->text.empty() ? (float)atof(c->text.c_str()) : def; }
    bool b(const char* t, bool def) const { auto* c = child(t); return c ? c->text == "true" : def; }
    std::string type() const { auto it = attr.find("xsi:type"); return it == attr.end() ? "" : it->second; }
};
static void unescape(std::string& s) {
    if (s.find('&') == std::string::npos) return;
    std::string o; o.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { o += s[i]; continue; }
        size_t e = s.find(';', i); if (e == std::string::npos) { o += s[i]; continue; }
        std::string ent = s.substr(i + 1, e - i - 1);
        if (ent == "amp") o += '&'; else if (ent == "lt") o += '<'; else if (ent == "gt") o += '>';
        else if (ent == "quot") o += '"'; else if (ent == "apos") o += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            unsigned c = ent[1] == 'x' ? (unsigned)strtoul(ent.c_str() + 2, nullptr, 16) : (unsigned)atoi(ent.c_str() + 1);
            if (c < 0x80) o += (char)c; else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
            else { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
        }
        i = e;
    }
    s = o;
}
static std::unique_ptr<X> parseXml(const std::string& s) {
    auto root = std::make_unique<X>(); root->tag = "#doc";
    std::vector<X*> st{root.get()};
    size_t i = 0, n = s.size();
    while (i < n) {
        if (s[i] != '<') {
            size_t e = s.find('<', i); if (e == std::string::npos) e = n;
            std::string t = s.substr(i, e - i);
            size_t a = t.find_first_not_of(" \t\r\n"), b = t.find_last_not_of(" \t\r\n");
            if (a != std::string::npos) { t = t.substr(a, b - a + 1); unescape(t); st.back()->text += t; }
            i = e; continue;
        }
        if (s.compare(i, 4, "<!--") == 0) { size_t e = s.find("-->", i); i = e == std::string::npos ? n : e + 3; continue; }
        if (s[i + 1] == '?' || s[i + 1] == '!') { size_t e = s.find('>', i); i = e == std::string::npos ? n : e + 1; continue; }
        if (s[i + 1] == '/') { if (st.size() > 1) st.pop_back(); size_t e = s.find('>', i); i = e == std::string::npos ? n : e + 1; continue; }
        size_t e = s.find('>', i); if (e == std::string::npos) break;
        bool self = s[e - 1] == '/';
        std::string body = s.substr(i + 1, e - i - 1 - (self ? 1 : 0));
        auto x = std::make_unique<X>();
        size_t sp = body.find_first_of(" \t\r\n");
        x->tag = body.substr(0, sp);
        while (sp != std::string::npos && sp < body.size()) {
            size_t eq = body.find('=', sp); if (eq == std::string::npos) break;
            size_t k0 = body.find_first_not_of(" \t\r\n", sp);
            std::string k = body.substr(k0, eq - k0);
            size_t q0 = body.find('"', eq), q1 = q0 == std::string::npos ? q0 : body.find('"', q0 + 1);
            if (q1 == std::string::npos) break;
            x->attr[k] = body.substr(q0 + 1, q1 - q0 - 1);
            sp = q1 + 1;
        }
        X* raw = x.get();
        st.back()->kids.push_back(std::move(x));
        if (!self) st.push_back(raw);
        i = e + 1;
    }
    return root;
}

static std::unique_ptr<X> fromGutXml(const FhaGutXmlNode& src) {
    auto x = std::make_unique<X>();
    x->tag = src.tag; x->text = src.text; x->attr = src.attr;
    for (const auto& k : src.kids) x->kids.push_back(fromGutXml(*k));
    return x;
}
static std::unique_ptr<X> parseGutb(const Bytes& b) {
    FhaGutTree tree;
    if (!tree.parse(b)) { LOGE("gut: invalid GUTB: %s", tree.error.c_str()); return {}; }
    auto converted = fhaGutbToXml(tree);
    return converted ? fromGutXml(*converted) : std::unique_ptr<X>{};
}
static std::unique_ptr<X> parseDocument(const Bytes& b) {
    if (b.size() >= 4 && (!memcmp(b.data(), "GUTL", 4) || !memcmp(b.data(), "GUTC", 4))) return parseGutb(b);
    return parseXml(std::string(b.begin(), b.end()));
}

// ------------------------------------------------------------------ model
static int interpOf(const std::string& s) {
    if (s == "Linear") return 1; if (s == "SlowInFastOut") return 2; if (s == "FastInSlowOut") return 3; if (s == "SlowInSlowOut") return 4;
    return 0;
}
static Rgba colorOf(const X* c, Rgba def) {
    if (!c) return def;
    return Rgba{c->f("R", def.r), c->f("G", def.g), c->f("B", def.b), c->f("A", def.a)};   // .gut colours are 0..1 floats
}
static Rgba hexColor(const std::string& v, Rgba def) {
    if (v.empty()) return def;
    unsigned long c = strtoul(v.c_str() + (v[0] == '#' ? 1 : 0), nullptr, 16);
    if (v.size() > 7) return Rgba{((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, ((c >> 24) & 255) / 255.f};
    return Rgba{((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, 1};
}

static bool isNodeTag(const std::string& t) {
    return t.size() > 4 && (t.compare(t.size() - 4, 4, "Node") == 0 || t.find("RefNodeOf") != std::string::npos);
}

static void readTimeline(Node& n, const X* tl) {
    if (!tl) return;
    const X* c = tl->child("KeyFrameListContainer");
    if (!c) return;
    for (auto& list : c->kids) {
        std::string lt = list->type();
        const X* keys = list->child("Keys");
        if (!keys) continue;
        for (auto& k : keys->kids) {
            Key K; K.frame = (int)k->f("Frame"); K.interp = interpOf(k->get("InterpolationType"));
            if (lt == "AnimationKeyFrameListOfTransformKey") {
                if (auto* p = k->child("Position")) { Key P = K; P.v[0] = p->f("X"); P.v[1] = p->f("Y"); n.kPos.push_back(P); }
                if (auto* s = k->child("Scale")) { Key S = K; S.v[0] = s->f("X", 1); S.v[1] = s->f("Y", 1); n.kScale.push_back(S); }
                if (k->child("Rotate") || k->child("Rot")) { Key R = K; R.v[0] = k->f("Rotate", k->f("Rot")); n.kRot.push_back(R); }
            } else if (lt == "AnimationKeyFrameListOfAlphaKey") { K.v[0] = k->f("Alpha", 1); n.kAlpha.push_back(K); }
            else if (lt == "AnimationKeyFrameListOfColorKey") {
                Rgba c = colorOf(k->child("MulColor") ? k->child("MulColor") : k->child("Color"), Rgba{1, 1, 1, 1});
                K.v[0] = c.r; K.v[1] = c.g; K.v[2] = c.b; K.v[3] = c.a; n.kColor.push_back(K);
            } else if (lt == "AnimationKeyFrameListOfChipIndexKey") { K.v[0] = k->f("ChipIndex"); n.kChip.push_back(K); }
            else if (lt == "AnimationKeyFrameListOfLabelKey") {
                Label L; L.frame = K.frame; std::string t = k->get("LabelType");
                L.type = t == "Play" ? 0 : t == "Stop" ? 1 : t == "Jump" ? 2 : 3;
                L.name = k->get("Label"); L.jump = k->get("JumpLabel");
                n.labels.push_back(L);
            }
        }
    }
    std::stable_sort(n.labels.begin(), n.labels.end(), [](const Label& a, const Label& b) { return a.frame < b.frame; });
}

static NodeP readNode(const X* x, Node* parent) {
    auto n = std::make_shared<Node>();
    n->parent = parent;
    n->type = x->tag; n->xsi = x->type();
    n->name = x->get("Name"); n->tag = x->get("Tag");
    if (auto* p = x->child("Position")) { n->x = p->f("X"); n->y = p->f("Y"); }
    if (auto* s = x->child("Size")) { n->w = s->f("Width"); n->h = s->f("Height"); }
    if (auto* c = x->child("Center")) { n->cx = c->f("X"); n->cy = c->f("Y"); }
    if (auto* s = x->child("Scale")) { n->sx = s->f("X", 1); n->sy = s->f("Y", 1); }
    n->rot = x->f("Rotate", x->f("Rot", 0));
    n->alpha = x->f("Alpha", 1);
    n->visible = x->b("IsVisible", true);
    n->flipH = x->b("FlipH", false); n->flipV = x->b("FlipV", false);
    n->hit = x->b("IsHitInput", false);
    n->fit = x->b("IsFit", false);
    n->toggle = x->b("IsUseToggle", false);
    n->image = x->get("ImageAssetLabel");
    n->mul = colorOf(x->child("MulColor"), Rgba{1, 1, 1, 1});
    n->add = colorOf(x->child("AddColor"), Rgba{0, 0, 0, 0});
    n->chip = (int)x->f("ChipIndex", 0);
    std::string bm = toLower(x->get("BlendMode")); n->blend = bm == "add" ? 1 : (bm == "multiply" || bm == "mul") ? 2 : bm == "screen" ? 3 : 0;
    if (n->type == "NineGridNode") {
        n->nine = true;
        if (auto* r = x->child("RectOffset")) { n->ngL = r->f("Left"); n->ngT = r->f("Top"); n->ngR = r->f("Right"); n->ngB = r->f("Bottom"); }
    }
    if (n->type == "TextNode") {
        n->text = x->get("DummyText"); n->fontSize = x->f("FontSizeUS", x->f("FontSize", 24));
        std::string al = x->get("Alignment"); n->align = al.find("Center") != std::string::npos ? 1 : al.find("Right") != std::string::npos ? 2 : 0;
        n->bottom = al.find("Bottom") != std::string::npos;
        n->textColor = hexColor(x->get("TextColorValue"), Rgba{1, 1, 1, 1});
        // Font_us.cfg: Common_B = UD Kakugo DB (bold digits), Mincho_B = Bembo Bold (serif page headers); the other
        // labels keep the UI font
        std::string fn = x->get("FontName");
        if (fn == "Common_B") n->font = "FOT-UDKakugo_LargePr6-DB.otf"; else if (fn == "Mincho_B") n->font = "BemboBookMTPro-Bold.otf";
        n->shadowA = x->f("ShadowAlpha", 0); n->shadowD = x->f("ShadowDistance", 0); n->shadowAng = x->f("ShadowAngle", 0);
        n->bold = x->get("Bold") == "true";
    }
    n->bind = x->get("BindDirect"); n->textName = x->get("TextName");
    if (n->type == "TextNode") n->wrap = x->get("Wapping") == "true";
    n->action = x->get("ActionParam");
    n->filePath = x->get("FilePath");
    n->selfLabel = x->get("Label");
    if (auto* r = x->child("Reference")) n->refLabel = r->get("Label");
    readTimeline(*n, x->child("TimeLine"));
    for (const char* sect : {"Children", "Components"}) {
        const X* c = x->child(sect);
        if (!c) continue;
        for (auto& k : c->kids) if (isNodeTag(k->tag)) {
            NodeP child = readNode(k.get(), n.get());
            if (!strcmp(sect, "Children")) n->kids.push_back(child); else n->templates.push_back(child);
        }
    }
    return n;
}

// A component reference instance takes its content from the template with the referenced label
// (searched in the enclosing widgets' <Components>), keeping its own position, timeline and action.
static Node* findTemplate(Node* from, const std::string& label) {
    for (Node* p = from; p; p = p->parent)
        for (auto& t : p->templates) if (t->selfLabel == label) return t.get();
    return nullptr;
}
static void resolveRefs(Node& n) {
    for (auto& k : n.kids) {
        if (k->type.find("RefNodeOfComponentReferenceWidget") != std::string::npos && !k->refLabel.empty() && k->kids.empty()) {
            if (Node* t = findTemplate(&n, k->refLabel)) {
                // template may itself be a reference to a component file (ButtonComponentRefNodeOfComponentReferenceFile)
                for (auto& tk : t->kids) {
                    auto c = std::make_shared<Node>(*tk); c->parent = k.get(); k->kids.push_back(c);
                }
                if (k->labels.empty() && !t->labels.empty()) { k->labels = t->labels; k->compClock = true; }
                if (k->kPos.empty() && k->kAlpha.empty()) { /* instance keeps its own (often empty) tracks */ }
                if (k->action.empty()) k->action = t->action;
                if (k->tag.empty()) k->tag = t->tag;
                k->templates = t->templates;
                if (k->xsi.empty()) k->xsi = t->xsi.empty() ? t->type : t->xsi;
                // the template's own button timeline (off/on/down labels) lives on its root
                if (k->labels.empty() || !k->hasLabel("off")) { if (k->labels.empty() && !t->labels.empty()) k->compClock = true; for (auto& l : t->labels) k->labels.push_back(l); }
                for (auto& key : t->kAlpha) (void)key;
            }
        }
        // fix up parent pointers of copied subtrees
        std::function<void(Node&)> fix = [&](Node& p) { for (auto& c : p.kids) { c->parent = &p; fix(*c); } };
        fix(*k);
        resolveRefs(*k);
    }
}

// ------------------------------------------------------------------ animation
static float ease(float t, int interp) {
    switch (interp) {
    case 0: return 0;
    case 2: return t * t;
    case 3: return 1 - (1 - t) * (1 - t);
    case 4: return t * t * (3 - 2 * t);
    default: return t;
    }
}
static bool sample(const std::vector<Key>& keys, float f, float* out, int nv) {
    if (keys.empty()) return false;
    if (f <= keys.front().frame) { for (int i = 0; i < nv; i++) out[i] = keys.front().v[i]; return true; }
    for (size_t i = 0; i + 1 < keys.size(); i++) {
        const Key& a = keys[i]; const Key& b = keys[i + 1];
        if (f < b.frame) {
            float t = b.frame > a.frame ? (f - a.frame) / (b.frame - a.frame) : 1;
            t = ease(t, a.interp);
            for (int j = 0; j < nv; j++) out[j] = a.v[j] + (b.v[j] - a.v[j]) * t;
            return true;
        }
    }
    for (int i = 0; i < nv; i++) out[i] = keys.back().v[i];
    return true;
}
static const Node* clockOwner(const Node& n) {
    for (const Node* p = &n; p; p = p->parent) if (!p->labels.empty()) return p;
    return nullptr;
}
State evaluate(const Node& n) {
    State s{n.x, n.y, n.sx, n.sy, n.rot, n.alpha, n.mul, n.chip};
    // a component instance's own tracks sit on its parent's timeline; its labels (off/on...) only drive its contents
    const Node* o = n.compClock && n.parent ? clockOwner(*n.parent) : clockOwner(n);
    float f = o ? o->clock : 0;
    float v[4];
    if (sample(n.kPos, f, v, 2)) { s.x = v[0]; s.y = v[1]; }
    if (sample(n.kScale, f, v, 2)) { s.sx = v[0]; s.sy = v[1]; }
    if (sample(n.kRot, f, v, 1)) s.rot = v[0];
    if (sample(n.kAlpha, f, v, 1)) s.alpha = v[0];
    if (sample(n.kColor, f, v, 4)) s.mul = Rgba{v[0], v[1], v[2], v[3]};
    if (sample(n.kChip, f, v, 1)) s.chip = (int)v[0];
    return s;
}

std::string g_lang = "us";
NodeP clone(const Node& n, Node* parent) {
    auto c = std::make_shared<Node>(n);
    c->parent = parent;
    c->kids.clear();
    for (auto& k : n.kids) c->kids.push_back(clone(*k, c.get()));
    return c;
}

Node* Node::find(const std::string& k) {
    if (name == k || tag == k) return this;
    for (auto& c : kids) if (Node* r = c->find(k)) return r;
    return nullptr;
}
void Node::play(const std::string& l) {
    for (auto& x : labels) if (x.name == l) {
        clock = (float)x.frame; playing = x.type == 0; stoppedAt = x.type == 1 ? l : "";
        return;
    }
}
bool Node::animating() const { return playing; }

void Layout::updateNode(Node& n, float dt) {
    if (!n.labels.empty() && n.playing) {
        float from = n.clock, to = n.clock + dt * 30;
        bool done = false;
        for (auto& l : n.labels) {
            if (l.frame > from && l.frame <= to) {
                if (l.type == 1) { n.clock = (float)l.frame; n.playing = false; n.stoppedAt = l.name; done = true; break; }
                if (l.type == 2) { n.play(l.jump); done = true; break; }
            }
        }
        if (!done) {
            n.clock = to;
            int last = n.labels.back().frame;
            // keyed tracks may extend past the last label: stop at the end of everything
            if (n.clock > last + 600) n.playing = false;
        }
    }
    for (auto& c : n.kids) updateNode(*c, dt);
}

// ------------------------------------------------------------------ assets / loading
static std::map<std::string, std::string> g_compPaths;   // assets declared inside component files
static std::map<std::string, Image> g_compChips;
Image* Layout::image(const std::string& label) {
    auto it = images.find(label);
    if (it != images.end()) return &it->second;
    Image im;
    if (startsWith(label, "asset:")) {       // inner-pack asset only (flowchart scene thumbnails)
        std::string a = label.substr(6);
        if (g_vfs.asset(a)) { im.tex = g_gfx.image(a); if (im.tex) im.scale = im.tex->scale; }
        if (!im.tex) LOGE("gut: asset '%s' not found", a.c_str());
        return &(images[label] = im);
    }
    std::string p = assetPaths.count(label) ? assetPaths[label] : g_compPaths.count(label) ? g_compPaths[label] : "";
    std::vector<std::string> tries;
    auto add2x = [&](const std::string& q) {
        size_t d = q.rfind('.');
        if (d != std::string::npos) {
            const std::string stem=q.substr(0,d),ext=q.substr(d);
            // FHA's resident GUI is indexed by .png names, while the shipped
            // texture payloads are commonly WebP (including @2x/@4x variants).
            tries.push_back(stem + "@2x.webp");
            tries.push_back(stem + ".webp");
            tries.push_back(stem + "@4x.webp");
            tries.push_back(stem + "@2x" + ext);
        }
        tries.push_back(q);
    };
    if (!p.empty()) {
        // localized variant first (e.g. common/icon_savelavel_us.png)
        size_t d = p.rfind('.');
        if (d != std::string::npos && g_lang != "jp") add2x(GUI + "textures/" + p.substr(0, d) + "_" + g_lang + p.substr(d));
        add2x(GUI + "textures/" + p);
    }
    // servant pictures (40_skill_NN_xx / 40_chara_NNx / 41_atrus_..) live in per-servant folders 40_charaN/
    if (startsWith(label, "40_skill_") || startsWith(label, "40_chara_")) {
        int sv = atoi(label.c_str() + 9);
        add2x(GUI + "textures/40_chara" + std::to_string(sv) + "/" + label + ".png");
    }
    for (const char* dir : {"common/", "01_main/", "02_title/", "03_scenario/", "06_flow/", "07_config/", "08_date/", "10_extra/", "20_gallery/", "30_memory/", ""})
        add2x(GUI + "textures/" + dir + label + ".png");
    for (auto& t : tries) {
        if (!g_vfs.exists(t)) continue;
        im.tex = g_gfx.vfsImage(t);
        if (im.tex) { im.scale = t.find("@4x") != std::string::npos ? 3.0f : t.find("@2x") != std::string::npos ? 1.5f : 1.0f; break; }
    }
    if (!im.tex && g_vfs.asset(label)) { im.tex = g_gfx.image(label); if (im.tex) im.scale = im.tex->scale; }   // inner-pack asset (scene thumbnails)
    if (!im.tex) LOGE("gut: image '%s' not found", label.c_str());
    return &(images[label] = im);
}

// image assets declared inside component files (chip tables of icons used only by components)
static void readAssets(const X* list, std::map<std::string, std::string>& paths, std::map<std::string, Image>& imgs) {
    for (auto& a : list->kids) {
        std::string l = a->get("Label");
        if (l.empty()) continue;
        paths.emplace(l, a->get("Path"));
        if (auto* cl = a->child("ChipList")) {
            Image im;
            for (auto& c : cl->kids) {
                Chip ch{0, 0, 0, 0};
                if (auto* p = c->child("Position")) { ch.x = p->f("X"); ch.y = p->f("Y"); }
                if (auto* sz = c->child("Size")) { ch.w = sz->f("Width"); ch.h = sz->f("Height"); }
                im.chips.push_back(ch);
            }
            if (!im.chips.empty()) imgs.emplace(l + "#chips", im);
        }
    }
}

// <...ComponentReferenceFile> nodes pull their content from gui/components/<FilePath>
static void expandFileRefs(Node& n, int depth) {
    if (depth < 8 && n.kids.empty() && !n.filePath.empty() && (n.xsi.find("ReferenceFile") != std::string::npos || n.type.find("ReferenceFile") != std::string::npos)) {
        static std::map<std::string, std::shared_ptr<X>> cache;
        auto& doc = cache[n.filePath];
        if (!doc) {
            Bytes b;
            bool loaded = g_vfs.read(GUI + "components/" + n.filePath, b) && !b.empty();
            if (!loaded) {
                std::string binaryName = n.filePath;
                if (binaryName.size() >= 4 && binaryName.compare(binaryName.size()-4,4,".gut") == 0)
                    binaryName.replace(binaryName.size()-4,4,".gutb");
                else if (binaryName.size() < 5 || binaryName.compare(binaryName.size()-5,5,".gutb") != 0)
                    binaryName += ".gutb";
                loaded = g_vfs.read(GUI + "components/" + binaryName, b);
            }
            if (loaded) {
                auto parsed = parseDocument(b);
                doc = parsed ? std::shared_ptr<X>(parsed.release()) : std::make_shared<X>();
            } else doc = std::make_shared<X>();
            std::function<void(const X&, int)> scan = [&](const X& x, int d) {
                for (auto& k : x.kids) {
                    if (k->tag == "ImageAssetList") { if (auto* ia = k->child("ImageAssets")) readAssets(ia, g_compPaths, g_compChips); }
                    else if (d < 2) scan(*k, d + 1);
                }
            };
            scan(*doc, 0);
        }
        const X* root = nullptr;
        for (auto& k : doc->kids) if (isNodeTag(k->tag)) root = k.get();
        if (root) {
            NodeP c = readNode(root, n.parent);
            for (auto& k : c->kids) { k->parent = &n; n.kids.push_back(k); }
            for (auto& t : c->templates) n.templates.push_back(t);
            if (n.labels.empty()) n.labels = c->labels;
            if (n.kAlpha.empty()) n.kAlpha = c->kAlpha;
            if (n.kScale.empty()) n.kScale = c->kScale;
            if (n.kColor.empty()) n.kColor = c->kColor;
            if (n.action.empty()) n.action = c->action;
            n.xsi = c->xsi.empty() ? n.xsi : c->xsi;
        } else LOGE("gut: component %s missing or invalid", n.filePath.c_str());
    }
    for (auto& t : n.templates) expandFileRefs(*t, depth + 1);
    for (auto& k : n.kids) expandFileRefs(*k, depth + 1);
}

bool Layout::load(const std::string& file) {
    widgets.clear(); assetPaths.clear(); images.clear();
    Bytes b;
    const std::string dirs[] = {"layers_cm/", "layers/", "layers_xs/"};
    bool loaded = false;
    for (const auto& dir : dirs) {
        if (g_vfs.read(GUI + dir + file, b) && !b.empty()) { loaded = true; break; }
        std::string binaryName = file;
        if (binaryName.size() >= 4 && binaryName.compare(binaryName.size()-4,4,".gut") == 0)
            binaryName.replace(binaryName.size()-4,4,".gutb");
        else if (binaryName.size() < 5 || binaryName.compare(binaryName.size()-5,5,".gutb") != 0)
            binaryName += ".gutb";
        if (binaryName != file && g_vfs.read(GUI + dir + binaryName, b) && !b.empty()) { loaded = true; break; }
    }
    if (!loaded) { LOGE("gut: %s missing", file.c_str()); return false; }
    auto doc = parseDocument(b);
    if (!doc) { LOGE("gut: %s parse failed", file.c_str()); return false; }
    const X* app = doc->child("AppDocument");
    if (!app) return false;
    if (auto* ia = app->child("ImageAssets")) {
        for (auto& a : ia->kids) {
            std::string l = a->get("Label");
            assetPaths[l] = a->get("Path");
            if (auto* cl = a->child("ChipList")) {
                Image im;   // sprite-sheet cells, looked up as "<label>#chips"
                for (auto& c : cl->kids) {
                    Chip ch{0, 0, 0, 0};
                    if (auto* p = c->child("Position")) { ch.x = p->f("X"); ch.y = p->f("Y"); }
                    if (auto* s = c->child("Size")) { ch.w = s->f("Width"); ch.h = s->f("Height"); }
                    im.chips.push_back(ch);
                }
                if (!im.chips.empty()) images[l + "#chips"] = im;
            }
        }
    }
    auto common = std::make_shared<Node>();
    if (auto* cw = app->child("CommonWidget")) common = readNode(cw, nullptr);
    if (auto* ws = app->child("Widgets")) {
        for (auto& w : ws->kids) if (isNodeTag(w->tag)) {
            NodeP n = readNode(w.get(), nullptr);
            // templates from the common widget are reachable from every widget
            for (auto& t : common->templates) n->templates.push_back(t);
            expandFileRefs(*n, 0);
            for (auto& t : common->templates) expandFileRefs(*t, 0);
            resolveRefs(*n);
            // IsFit nodes take their parent's size; the stored Size is an editor leftover
            // (a 272x96 collision on a 150x42 button), Position is kept as an inset on each side
            std::function<void(Node&)> fit = [&](Node& p) {
                for (auto& c : p.kids) {
                    if (c->fit && p.w > 0 && p.h > 0) { c->w = std::max(0.f, p.w - 2 * c->x); c->h = std::max(0.f, p.h - 2 * c->y); }
                    fit(*c);
                }
            };
            fit(*n);
            // initial timeline state: run auto-start labels, else hold the first label
            std::function<void(Node&)> init = [&](Node& x) {
                if (!x.labels.empty()) {
                    const Label& f = x.labels.front();
                    if (f.type == 0 && (f.name == "start" || f.name == "play" || f.name == "play_label")) x.play(f.name);
                    else if (x.hasLabel("off")) x.play("off");
                    else { x.clock = (float)f.frame; x.playing = false; }
                }
                // a button's "select" child is the pressed/selected overlay: hidden until used
                if (isButton(x)) for (auto& c : x.kids) if (c->name == "select" || c->tag == "select") c->visible = false;
                for (auto& c : x.kids) init(*c);
            };
            init(*n);
            widgets.push_back(n);
        }
    }
    if (onLoaded) onLoaded(*this);
    return true;
}

NodeP Layout::widget(const std::string& name) {
    for (auto& w : widgets) if (w->name == name || w->tag == name) return w;
    return nullptr;
}

void Layout::update(float dt) { for (auto& w : widgets) updateNode(*w, dt); }

// ------------------------------------------------------------------ drawing
void Layout::drawNode(Node& n, float px, float py, float pa, float psx, float psy) {
    if (!n.visible) return;
    State s = evaluate(n);
    float a = pa * s.alpha;
    if (a <= 0.002f) return;
    // position in design space (parent scale applies to child offsets; own scale about Center)
    float ox = px + s.x * psx, oy = py + s.y * psy;
    float sx = psx * s.sx, sy = psy * s.sy;
    float x0 = ox + n.cx * psx - n.cx * sx, y0 = oy + n.cy * psy - n.cy * sy;
    float w = n.w * sx, h = n.h * sy;
    if (!n.image.empty() && (n.type == "ImageNode" || n.type == "NineGridNode" || n.type == "PadImageNode")) {
        Image* im = image(n.image);
        auto chipIt = images.find(n.image + "#chips");
        if (chipIt == images.end()) if (auto g = g_compChips.find(n.image + "#chips"); g != g_compChips.end()) chipIt = images.insert(*g).first;
        if (SDL_getenv("FSNR_DBGIMG") && n.image == SDL_getenv("FSNR_DBGIMG")) { static int k = 0; if (k++ % 60 == 0) LOGI("dbgimg %s x=%.0f y=%.0f tex=%d a=%.2f mul=%.2f,%.2f,%.2f blend=%d w=%.0f h=%.0f", n.image.c_str(), x0, y0, im && im->tex ? 1 : 0, a, s.mul.r, s.mul.g, s.mul.b, n.blend, w, h); }
        if (im && im->tex) {
            float X0, Y0; Layout::toScreen(x0, y0, X0, Y0);
            float W = w * 1.5f, H = h * 1.5f;
            Rgba c{s.mul.r, s.mul.g, s.mul.b, a * s.mul.a};
            Blend bl = n.blend == 1 ? Blend::Add : n.blend == 2 ? Blend::Multiply : n.blend == 3 ? Blend::Screen : Blend::Alpha;
            const Tex& t = *im->tex;
            float ts = im->scale;   // texture pixels per design pixel
            if (n.nine && n.ngL + n.ngR > 0) {
                float L = n.ngL, T = n.ngT, R = n.ngR, B = n.ngB;
                float tw = t.w / ts, th = t.h / ts;   // texture size in design px
                float xs[4] = {0, L, w - R, w}, ys[4] = {0, T, h - B, h};
                float us[4] = {0, L, tw - R, tw}, vs[4] = {0, T, th - B, th};
                for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
                    SDL_FRect src{us[i] * ts, vs[j] * ts, (us[i + 1] - us[i]) * ts, (vs[j + 1] - vs[j]) * ts};
                    if (src.w <= 0 || src.h <= 0) continue;
                    SDL_FRect dst{X0 + xs[i] * 1.5f, Y0 + ys[j] * 1.5f, (xs[i + 1] - xs[i]) * 1.5f, (ys[j + 1] - ys[j]) * 1.5f};
                    g_gfx.drawEx(t, &src, dst, c, bl);
                }
            } else if (chipIt != images.end() && !chipIt->second.chips.empty()) {
                const Chip& ch = chipIt->second.chips[std::clamp(s.chip, 0, (int)chipIt->second.chips.size() - 1)];
                SDL_FRect src{ch.x * ts, ch.y * ts, ch.w * ts, ch.h * ts};
                g_gfx.drawEx(t, &src, SDL_FRect{X0, Y0, W, H}, c, bl, n.flipH, n.flipV, s.rot);
            } else {
                g_gfx.drawEx(t, nullptr, SDL_FRect{X0, Y0, W, H}, c, bl, n.flipH, n.flipV, s.rot);
            }
        }
    }
    if (n.type == "TextNode") {
        std::string txt = !n.rt.empty() ? n.rt : texts.count(n.tag) ? texts[n.tag] : texts.count(n.name) ? texts[n.name] : nodeText(n);
        if (!txt.empty()) {
            Rgba tc = textColors.count(n.tag) ? textColors[n.tag] : n.textColor;
            SDL_Color col{(Uint8)(tc.r * 255), (Uint8)(tc.g * 255), (Uint8)(tc.b * 255), 255};
            int px = (int)std::lround(n.fontSize * 1.5f);
            // tab / newline separated lines, stacked and centred vertically in the node
            std::vector<std::string> ls;
            size_t p = 0;
            while (true) { size_t e = txt.find_first_of("\t\n", p); ls.push_back(txt.substr(p, e == std::string::npos ? e : e - p)); if (e == std::string::npos) break; p = e + 1; }
            float X0, Y0; Layout::toScreen(x0, y0, X0, Y0);
            float W = w * 1.5f, H = h * 1.5f, lh = px * 1.35f;
            if (n.wrap) {   // paragraphs: wrap every line to the node width, start at the top
                std::vector<std::string> wl;
                for (auto& l : ls) { if (l.empty()) { wl.push_back(""); continue; } for (auto& q : g_textbox.wrap(l, px, (int)W)) wl.push_back(q); }
                ls.swap(wl);
            }
            float y = n.wrap ? Y0 : n.bottom ? Y0 + H - lh * ls.size() : Y0 + (H - lh * ls.size()) / 2;
            for (auto& l : ls) {
                TexPtr t = g_textbox.labelIn(n.font, l, px, col);
                if (t) {
                    float tx = n.align == 1 ? X0 + (W - t->w) / 2 : n.align == 2 ? X0 + W - t->w : X0;
                    float ty = y + lh / 2 - g_textbox.labelMidIn(n.font, l, px);
                    if (n.shadowA > 0) if (TexPtr sh = g_textbox.labelIn(n.font, l, px, SDL_Color{0, 0, 0, 255})) {
                        if (n.shadowD <= 0) {   // distance 0: a soft dark halo around the glyphs
                            static const float ring[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {.7f, .7f}, {-.7f, .7f}, {.7f, -.7f}, {-.7f, -.7f}};
                            for (float r : {4.5f, 3.f, 1.5f}) for (auto& o : ring) g_gfx.draw(*sh, tx + o[0] * r, ty + o[1] * r, (float)t->w, (float)t->h, a * n.shadowA * 0.6f);
                        } else {
                            float rad = n.shadowAng * 3.14159265f / 180.f, d = n.shadowD * 1.5f;
                            g_gfx.draw(*sh, tx + std::cos(rad) * d, ty + std::sin(rad) * d, (float)t->w, (float)t->h, a * n.shadowA);
                        }
                    }
                    g_gfx.draw(*t, tx, ty, (float)t->w, (float)t->h, a * tc.a);
                    if (n.bold) g_gfx.draw(*t, tx + 1, ty, (float)t->w, (float)t->h, a * tc.a);   // Bold: double strike
                }
                y += lh;
            }
        }
    }
    if (n.clip) {
        float X0, Y0; Layout::toScreen(x0, y0, X0, Y0);
        SDL_Rect r{(int)X0, (int)Y0, (int)std::ceil(w * 1.5f), (int)std::ceil(h * 1.5f)};
        g_gfx.clip(&r);
        for (auto& c : n.kids) drawNode(*c, x0, y0, a, sx, sy);
        g_gfx.clip(nullptr);
        return;
    }
    for (auto& c : n.kids) drawNode(*c, x0, y0, a, sx, sy);
}

void Layout::draw(float alpha) {
    for (auto& w : widgets) drawNode(*w, 0, 0, alpha, 1, 1);
}

// ------------------------------------------------------------------ input
std::string nodeText(const Node& n) {
    if (!n.rt.empty()) return n.rt;
    const std::string* b = nullptr;
    if (!n.bind.empty()) b = g_text.get(n.bind);
    else if (n.parent && !n.parent->bind.empty() && n.parent->textName == n.name) b = g_text.get(n.parent->bind);   // button label
    return b ? *b : "";
}
float textHeight(const Node& n, const std::string& txt) {
    int px = (int)std::lround(n.fontSize * 1.5f);
    float W = n.w * 1.5f, lh = px * 1.35f; int lines = 0;
    size_t p = 0;
    while (true) {
        size_t e = txt.find_first_of("\t\n", p);
        std::string l = txt.substr(p, e == std::string::npos ? e : e - p);
        lines += l.empty() ? 1 : (int)g_textbox.wrap(l, px, (int)W).size();
        if (e == std::string::npos) break; p = e + 1;
    }
    return lines * lh / 1.5f;
}

bool Layout::isButton(const Node& n) {
    return n.xsi == "ButtonComponentNode" || n.type.find("ButtonComponent") != std::string::npos;
}
Node* Layout::hitTest(Node& n, float px, float py, float x, float y) {
    if (!n.visible) return nullptr;
    State s = evaluate(n);
    if (s.alpha <= 0.01f && !isButton(n)) return nullptr;
    float ox = px + s.x, oy = py + s.y;
    if (n.clip && (x < ox || y < oy || x >= ox + n.w || y >= oy + n.h)) return nullptr;
    for (auto it = n.kids.rbegin(); it != n.kids.rend(); ++it)
        if (Node* r = hitTest(**it, ox, oy, x, y)) return r;
    if (isButton(n) && !n.disabled) {
        Node* col = nullptr;
        for (auto& c : n.kids) if (c->type == "CollisionNode") { col = c.get(); break; }
        float cx = ox + (col ? col->x : 0), cy = oy + (col ? col->y : 0), cw = col ? col->w : n.w, ch = col ? col->h : n.h;
        if (x >= cx && x < cx + cw && y >= cy && y < cy + ch) return &n;
    }
    return nullptr;
}
static Node* hitAll(Layout& L, std::vector<NodeP>& ws, float x, float y, Node* (Layout::*fn)(Node&, float, float, float, float)) {
    for (auto it = ws.rbegin(); it != ws.rend(); ++it) if (Node* r = (L.*fn)(**it, 0, 0, x, y)) return r;
    return nullptr;
}
void Layout::setHover(Node& n, bool on) {
    if (n.hover == on || n.disabled) return;
    n.hover = on;
    if (n.toggle) {   // toggles keep their selected look; hover only shows the focus cursor
        if (Node* f = n.find("focus")) if (f != &n) {
            f->visible = on;
            std::function<void(Node&)> start = [&](Node& q) { for (auto& l : q.labels) if (l.type == 0) { q.play(l.name); break; } for (auto& c : q.kids) start(*c); };
            if (on) start(*f);
        }
        return;
    }
    // the off / on_start timeline may sit on the button or on its image children (e.g. main_sel)
    std::function<void(Node&, bool)> states = [&](Node& q, bool root) {
        if (!root && (q.name == "focus" || q.tag == "focus" || isButton(q))) return;
        if (on) { if (q.hasLabel("on_start")) q.play("on_start"); }
        else { if (q.hasLabel("off")) q.play("off"); }
        for (auto& c : q.kids) states(*c, false);
    };
    states(n, true);
    if (Node* f = n.find("focus")) {
        if (f != &n) {
            f->visible = on;
            for (auto& l : f->labels) if (l.type == 0) { if (on) f->play(l.name); break; }
            std::function<void(Node&)> start = [&](Node& q) { for (auto& l : q.labels) if (l.type == 0) { q.play(l.name); break; } for (auto& c : q.kids) start(*c); };
            if (on) start(*f);
        }
    }
}
void Layout::setToggle(Node& n, bool on) {
    n.on = on;
    std::function<void(Node&, bool)> states = [&](Node& q, bool root) {
        if (!root && (q.name == "focus" || q.tag == "focus" || isButton(q))) return;
        if (on) { if (q.hasLabel("on_start")) q.play("on_start"); }
        else { if (q.hasLabel("off")) q.play("off"); }
        for (auto& c : q.kids) states(*c, false);
    };
    states(n, true);
}
void Layout::focus(Node* b) {
    // force every button into a definite state (fresh buttons still show their focus child)
    std::function<void(Node&)> walk = [&](Node& n) { if (isButton(n) && !n.disabled) { n.hover = &n != b; setHover(n, &n == b); } for (auto& c : n.kids) walk(*c); };
    for (auto& w : widgets) walk(*w);
}
bool Layout::mouseMove(float x, float y) {
    float dx = x / 1.5f, dy = y / 1.5f + 120;
    Node* h = hitAll(*this, widgets, dx, dy, &Layout::hitTest);
    std::function<void(Node&)> walk = [&](Node& n) { if (isButton(n)) setHover(n, &n == h); for (auto& c : n.kids) walk(*c); };
    for (auto& w : widgets) if (w->visible) walk(*w);
    if (h && h != lastHover && sfx && !seHover.empty()) sfx(seHover);
    lastHover = h;
    return h != nullptr;
}
bool Layout::mouseDown(float x, float y) {
    float dx = x / 1.5f, dy = y / 1.5f + 120;
    pressed = hitAll(*this, widgets, dx, dy, &Layout::hitTest);
    if (pressed && pressed->hasLabel("down_start")) pressed->play("down_start");
    return pressed != nullptr;
}
bool Layout::mouseUp(float x, float y) {
    float dx = x / 1.5f, dy = y / 1.5f + 120;
    Node* h = hitAll(*this, widgets, dx, dy, &Layout::hitTest);
    Node* p = pressed; pressed = nullptr;
    if (p && p == h) { if (p->toggle) setToggle(*p, !p->on); if (sfx && !seClick.empty()) sfx(seClick); if (onClick) onClick(*p); return true; }
    return false;
}

std::function<void(const std::string&)> Layout::sfx;
}  // namespace gut
