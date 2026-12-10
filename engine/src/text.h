#pragma once
#include "gfx.h"
#include "json.h"
#include <SDL_ttf.h>
#include <map>

// Scenario text renderer, modelled on the PC release (KAGTextConfig.json):
// white glyphs with a dark outline, per-language tracking, previously read text dimmed,
// separate layouts for normal narration, interludes and the Tiger Dojo.
enum class TextStyle { Main = 0, Interlude = 1, Tiger = 2 };

struct TextLayout {
    std::string font; int size = 44, lineH = 74; float tracking = 0;     // tracking in px
    int left = 100, top = 82, width = 1680; bool cjk = false;
};

class TextBox {
public:
    bool init(const std::string& lang);
    void setStyle(TextStyle s);
    TextStyle style() const { return cur; }
    void clear();
    void append(const std::string& utf8);
    void newline();
    void hline(int ems);                 // [lineN]: horizontal rule N characters wide
    void setItalic(bool on) { italic = on; }
    void setColor(uint32_t rgb, bool edgeOn) { color = rgb; edge = edgeOn; }
    bool readTint = false;   // PC: already-read text prints in #CCFFCC instead of white
    void resetFont() { italic = false; color = 0xFFFFFF; edge = true; scale = 1; }
    // @large / @small / @mini: glyph scale until @rf / resetfont (PC 1.5 / 0.667 / 0.5); the current line moves by
    // fontSize*(s-1) (PC exe 0x1401799c0..0x140179d10: field 0x728 += size*s - size, size = field 0x708)
    void setScale(float s, bool shift = true) { scale = s; if (!shift) return; if (lines.empty()) lines.emplace_back(); lines.back().extra += (s - 1) * lay.size; lines.back().baked.reset(); }
    void markRead();                     // everything shown so far is drawn dimmed from now on
    void revealAll() { shown = (float)total; }
    bool revealing() const { return shown < total; }
    void update(float dt, float cps) { if (shown < total) shown = std::min<float>((float)total, shown + dt * cps); }
    // waitKind: 0 none, 1 line (click) wait, 2 page wait
    void draw(float alpha, int waitKind = 0);
    bool empty() const { return glyphCount() == 0; }
    TexPtr label(const std::string& s, int size, SDL_Color c = {255, 255, 255, 255});  // cached UI text
    // same, in a given font: a game font file name (gui/font/...) or "@menu" (port font matching the gallery menu art)
    TexPtr labelIn(const std::string& font, const std::string& s, int size, SDL_Color c = {255, 255, 255, 255});
    TTF_Font* uiFont(int size);
    float labelMidIn(const std::string& font, const std::string& s, int size);   // same for labelIn()
    float labelMid(const std::string& s, int size);   // y of the visual middle (cap-height band) inside label()'s texture
    int measure(const std::string& s, int size);                      // UI font width in px
    std::vector<std::string> wrap(const std::string& s, int size, int maxW);   // word/char wrap, '\n' breaks
    TextLayout lay;
    float dimLevel = 0.63f;

private:
    struct GlyphImg { TexPtr fill, outl; int ox = 0, oy = 0, oox = 0, ooy = 0; float adv = 0; };
    struct FontSet {
        TTF_Font* f = nullptr; TTF_Font* o = nullptr; int ascent = 0;
        std::unordered_map<uint32_t, GlyphImg> glyphs;
    };
    struct G { uint32_t cp = 0; float x = 0, w = 0, s = 1; bool italic = false, rule = false, edge = true; uint32_t color = 0xFFFFFF; };
    struct Line { std::vector<G> g; float width = 0, extra = 0; TexPtr baked; int bakedN = -1; };

    const GlyphImg& glyph(uint32_t cp);
    float advance(uint32_t cp);
    void addUnit(const std::vector<uint32_t>& u);
    void bake(Line& l);
    void drawGlyphs(const Line& l, int from, int to, float x0, float baseY, float alpha, float tint, int revealBase);
    int glyphCount() const { int n = 0; for (auto& l : lines) n += (int)l.g.size(); return n; }
    int maxLines() const { return (Gfx::H - lay.top - 20) / lay.lineH; }

    std::string lang;
    Json cfg;
    TextLayout layouts[3];
    TextStyle cur = TextStyle::Main;
    std::map<std::string, FontSet*> fonts;     // key "file:size"
    FontSet* fs = nullptr;
    std::vector<Line> lines;
    int total = 0, readUpTo = 0; float shown = 0;
    bool italic = false, edge = true; uint32_t color = 0xFFFFFF;
    float italicRate = 0.3f, scale = 1;
    TexPtr glyphLine, glyphPage;

    std::unordered_map<int, std::pair<TTF_Font*, Bytes*>> uiFonts;
    std::unordered_map<std::string, TexPtr> labels;
    FontSet* openFont(const std::string& file, int size);
};
extern TextBox g_textbox;
