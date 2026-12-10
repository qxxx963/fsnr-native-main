#pragma once
// Runtime for the PC release's GUI layouts (.gut XML, "GUI Tool" format):
// node tree (widgets, images, nine-grids, text, collision, components/buttons, component references),
// keyframe timelines (transform/alpha/colour/chip tracks, Play/Stop/Jump labels) and button interaction.
// Design space is 1280x960 with the 16:9 area at y=120..840; it is mapped onto the 1920x1080 frame.
#include "gfx.h"
#include <functional>
#include <map>
#include <memory>

namespace gut {

struct Key { int frame = 0; int interp = 0; float v[4] = {0, 0, 0, 0}; };   // interp: 0 none 1 linear 2 ease-in 3 ease-out 4 smooth
struct Label { int frame = 0; int type = 0; std::string name, jump; };         // type: 0 play 1 stop 2 jump 3 trigger
struct Chip { float x, y, w, h; };

struct Node {
    std::string type, xsi, name, tag, image, text, action, refLabel, selfLabel, filePath;
    float x = 0, y = 0, w = 0, h = 0, cx = 0, cy = 0, sx = 1, sy = 1, rot = 0, alpha = 1;
    Rgba mul{1, 1, 1, 1}, add{0, 0, 0, 0}, textColor{1, 1, 1, 1};
    std::string font;   // TextNode font file override (TextBox::labelIn); from FontName Common_B / Mincho_B, or set by the port
    float shadowA = 0, shadowD = 0, shadowAng = 0; bool bold = false;   // TextNode shadow (distance 0 = halo) / Bold
    bool visible = true, flipH = false, flipV = false, hit = false, nine = false;
    float ngL = 0, ngT = 0, ngR = 0, ngB = 0; int chip = 0;
    float fontSize = 24; int align = 0; bool bottom = false;   // Alignment *Bottom: last line sits on the node's bottom edge
    int blend = 0;
    // timeline
    std::vector<Key> kPos, kScale, kRot, kAlpha, kColor, kChip;
    std::vector<Label> labels;
    // runtime clock (nodes owning labels)
    float clock = 0; bool playing = false; std::string stoppedAt;
    bool hover = false, disabled = false;
    // runtime extensions: per-node text, toggle (selected) buttons, clipped scroll containers
    std::string rt;                         // TextNode text set by the game (wins over Layout::texts)
    std::string bind, textName;             // BindDirect string label (uistring) / button's TextName child
    bool compClock = false;                 // labels came from the referenced component (own tracks use the parent clock)
    bool wrap = false;                      // TextNode Wapping: word-wrap to the node width, top aligned
    bool toggle = false, on = false;        // IsUseToggle buttons: on_start/off = selected, focus child = hover
    bool clip = false;                      // clip children (and hits) to this node's rect
    bool fit = false;                       // IsFit: stretch to the parent's rect (Position = inset)
    std::vector<std::shared_ptr<Node>> kids;
    std::vector<std::shared_ptr<Node>> templates;          // <Components> (reference targets)
    Node* parent = nullptr;

    Node* find(const std::string& nameOrTag);
    void play(const std::string& label);                   // jump to label; Play labels run, Stop labels hold
    bool hasLabel(const std::string& l) const { for (auto& x : labels) if (x.name == l) return true; return false; }
    bool animating() const;
};
using NodeP = std::shared_ptr<Node>;
NodeP clone(const Node& n, Node* parent);
float textHeight(const Node& n, const std::string& txt);   // design-unit height of a wrapped TextNode
std::string nodeText(const Node& n);                       // rt, else the BindDirect string              // deep copy (list item instances)
extern std::string g_lang;                              // texture locale suffix: "us" -> name_us.png

struct Image { TexPtr tex; float scale = 1; std::vector<Chip> chips; };

class Layout {
public:
    bool load(const std::string& file);                    // e.g. "title_h.gut" (layers_cm, then layers)
    NodeP widget(const std::string& name);                 // top-level widget
    std::vector<NodeP> widgets;
    void update(float dt);
    void draw(float alpha = 1);
    // input (logical 1920x1080 coordinates); returns the action/tag of a clicked button
    std::function<void(Node& button)> onClick;
    std::string seHover = "se15_btnon", seClick = "se01_decide";   // system sounds (the exe plays them from code)
    Node* lastHover = nullptr;
    static std::function<void(const std::string&)> sfx;
    std::function<void(Layout&)> onLoaded;               // called at the end of load()
    bool mouseMove(float x, float y);
    bool mouseDown(float x, float y);
    bool mouseUp(float x, float y);
    static void toScreen(float dx, float dy, float& sx, float& sy) { sx = dx * 1.5f; sy = (dy - 120) * 1.5f; }
    std::map<std::string, std::string> texts;              // TextNode tag/name -> text override
    Image* image(const std::string& label);
    // draw one node subtree with its origin at design position (x, y) - list items, overlays
    void drawAt(Node& n, float x, float y, float alpha = 1) { drawNode(n, x, y, alpha, 1, 1); }
    void tick(Node& n, float dt) { updateNode(n, dt); }   // advance a detached subtree (list items)
    void focus(Node* button);                              // keyboard focus: hover state on exactly this button
    static void setHover(Node& n, bool on);
    static void setToggle(Node& n, bool on);           // selected state of a toggle button
    static bool isButton(const Node& n);
    static void toDesign(float sx, float sy, float& dx, float& dy) { dx = sx / 1.5f; dy = sy / 1.5f + 120; }
    std::map<std::string, Rgba> textColors;
    void addImage(const std::string& label, const Image& im) { images[label] = im; }
    void adopt(const Layout& o) { for (auto& kv : o.assetPaths) assetPaths.insert(kv); for (auto& kv : o.images) images.insert(kv); }   // grafted subtrees resolve their images                // TextNode tag/name -> colour override
private:
    std::map<std::string, std::string> assetPaths;
    std::map<std::string, Image> images;
    Node* pressed = nullptr;
    void drawNode(Node& n, float px, float py, float pa, float psx, float psy);
    Node* hitTest(Node& n, float px, float py, float x, float y);
    void updateNode(Node& n, float dt);
};

// evaluate animated properties of n at its owner's clock
struct State { float x, y, sx, sy, rot, alpha; Rgba mul; int chip; };
State evaluate(const Node& n);

}  // namespace gut
