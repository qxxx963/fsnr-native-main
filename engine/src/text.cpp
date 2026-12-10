#include "text.h"
#include "vfs.h"
#include <algorithm>
#include <cmath>
TextBox g_textbox;
static const char* FONT_DIR = "root/data/fuzz/release/root/resident/gui/font/";
static const char* CFG = "root/data/fuzz/release/root/resident/KAGTextConfig.json";

// The PC build positions text a few pixels left of leftMargin (outline / bearing compensation);
// measured against reference captures.
static const int LEFT_FIX = -6;
static const float BASELINE = 0.92f;      // baseline position inside a line box (fraction of lineHeight)

// Font files are 0.1-16 MB; every TTF_Font (one per size) shares one copy of its file, kept for the whole run.
static const Bytes* fontFile(const std::string& file) {
    static std::map<std::string, Bytes> files;      // node-based: data pointers stay valid
    auto it = files.find(file);
    if (it == files.end()) {
        it = files.emplace(file, Bytes()).first;
        if (!g_vfs.read(FONT_DIR + file, it->second)) it->second.clear();
    }
    return it->second.empty() ? nullptr : &it->second;
}
static TTF_Font* openShared(const Bytes* b, int size) {
    return b ? TTF_OpenFontRW(SDL_RWFromConstMem(b->data(), (int)b->size()), 1, size) : nullptr;
}

TextBox::FontSet* TextBox::openFont(const std::string& file, int size) {
    std::string key = file + ":" + std::to_string(size);
    auto it = fonts.find(key);
    if (it != fonts.end()) return it->second;
    auto* f = new FontSet();
    const Bytes* data = fontFile(file);
    if (!data) { LOGE("font missing %s", file.c_str()); delete f; fonts[key] = nullptr; return nullptr; }
    f->f = openShared(data, size);
    f->o = openShared(data, size);
    if (!f->f || !f->o) { LOGE("font: %s", TTF_GetError()); delete f; fonts[key] = nullptr; return nullptr; }
    TTF_SetFontOutline(f->o, 2);
    TTF_SetFontHinting(f->f, TTF_HINTING_LIGHT); TTF_SetFontHinting(f->o, TTF_HINTING_LIGHT);
    f->ascent = TTF_FontAscent(f->f);
    fonts[key] = f;
    return f;
}

bool TextBox::init(const std::string& l) {
    if (!TTF_WasInit()) TTF_Init();
    lang = l;
    Bytes b;
    if (cfg.isNull() && g_vfs.read(CFG, b)) cfg = Json::parse(std::string(b.begin(), b.end()));
    const Json& L = cfg[lang];
    static const char* fk[3] = {"main_font", "interlude_font", "tiger_font"};
    static const char* wk[3] = {"scenario_window", "interlude_window", "tiger_window"};
    std::string defFont = lang == "us" ? "HelveticaNeueWorld-55Roman.otf" : lang == "ck" ? "TT-arshanghaisongg30_db.ttf" : "FOT-TsukuMinPr6N-M.otf";
    for (int i = 0; i < 3; i++) {
        const Json& F = L[fk[i]]; const Json& W = L[wk[i]];
        TextLayout t;
        t.font = F["file"].str().empty() ? (i == 2 && lang == "jp" ? "FOT-TsukuGoPr5-D.otf" : defFont) : F["file"].str();
        t.size = F["textSize_px"].i(44); t.lineH = F["lineHeight_px"].i(74);
        t.tracking = (float)F["tracking_em"].num(0) / 1000.f * t.size;
        t.left = W["left_px"].i(0) + W["leftMargin_px"].i(100) + LEFT_FIX;
        t.top = W["top_px"].i(0) + W["topMargin_px"].i(82);
        t.width = W["lineWidth_px"].i(1680);
        t.cjk = lang != "us";
        layouts[i] = t;
    }
    italicRate = (float)cfg["common"]["italic_rate"].num(0.3);
    for (auto& kv : uiFonts) { TTF_CloseFont(kv.second.first); delete kv.second.second; }
    uiFonts.clear(); labels.clear();
    if (!glyphLine) { glyphLine = g_gfx.image("linebreak_a"); glyphPage = g_gfx.image("pagebreak_a"); }
    cur = TextStyle::Main;
    lay = layouts[0];
    fs = openFont(lay.font, lay.size);
    clear();
    return fs != nullptr;
}

void TextBox::setStyle(TextStyle s) {
    if (s == cur && fs) return;
    cur = s; lay = layouts[(int)s];
    fs = openFont(lay.font, lay.size);
    if (!fs) fs = openFont(layouts[0].font, layouts[0].size);
    clear();
}

void TextBox::clear() { lines.clear(); lines.emplace_back(); total = 0; shown = 0; readUpTo = 0; }

void TextBox::markRead() { readUpTo = (int)shown; }

// ---------------------------------------------------------------- glyphs
const TextBox::GlyphImg& TextBox::glyph(uint32_t cp) {
    auto it = fs->glyphs.find(cp);
    if (it != fs->glyphs.end()) return it->second;
    GlyphImg g;
    int minx, maxx, miny, maxy, adv;
    if (TTF_GlyphMetrics32(fs->f, cp, &minx, &maxx, &miny, &maxy, &adv) == 0) g.adv = (float)adv;
    if (cp > ' ') {
        SDL_Color white{255, 255, 255, 255}, dark{0, 0, 0, 255};
        g.fill = g_gfx.fromSurface(TTF_RenderGlyph32_Blended(fs->f, cp, white));
        g.outl = g_gfx.fromSurface(TTF_RenderGlyph32_Blended(fs->o, cp, dark));
        g.ox = 0; g.oy = 0; g.oox = -2; g.ooy = -2;    // outline surfaces are padded by the outline width
    }
    return fs->glyphs.emplace(cp, g).first->second;
}

float TextBox::advance(uint32_t cp) { return glyph(cp).adv + lay.tracking; }

static bool isCjk(uint32_t c) { return c >= 0x2E80; }
static bool noLineStart(uint32_t c) {     // kinsoku: characters that may not begin a line
    static const uint32_t k[] = {0x3001, 0x3002, 0xFF0C, 0xFF0E, 0x300D, 0x300F, 0xFF09, 0x3011, 0xFF01, 0xFF1F,
                                 0x2026, 0x30FC, 0x2015, 0x3063, 0x30C3, 0x3041, 0x3043, 0x3045, 0x3047, 0x3049};
    for (auto x : k) if (x == c) return true;
    return c == ',' || c == '.' || c == '!' || c == '?' || c == ')' || c == '"' || c == 0x201D || c == 0x2019;
}

void TextBox::newline() {
    lines.emplace_back();
    if ((int)lines.size() > maxLines()) {           // page overflow: start a fresh page
        Line keep = lines.back(); lines.clear(); lines.push_back(keep);
        total = 0; shown = 0; readUpTo = 0;
    }
}

void TextBox::addUnit(const std::vector<uint32_t>& u) {
    if (!fs || u.empty()) return;
    Line* l = &lines.back();
    float w = 0, wTrim = 0;
    for (size_t i = 0; i < u.size(); i++) { w += advance(u[i]) * scale; if (u[i] != ' ') wTrim = w; }
    if (!l->g.empty() && l->width + wTrim > lay.width && !(lay.cjk && noLineStart(u[0]))) {
        newline(); l = &lines.back();
    }
    for (uint32_t cp : u) {
        if (l->g.empty() && cp == ' ') continue;               // no leading spaces after a wrap
        G g; g.cp = cp; g.x = l->width; g.s = scale; g.w = advance(cp) * scale; g.italic = italic; g.color = readTint && color == 0xFFFFFF ? 0xCCFFCC : color; g.edge = edge;
        l->g.push_back(g); l->width += g.w; total++;
    }
    l->baked.reset(); l->bakedN = -1;
}

void TextBox::append(const std::string& s) {
    // split into units: a CJK char, or a latin word including trailing spaces
    size_t i = 0;
    while (i < s.size()) {
        std::vector<uint32_t> u;
        uint32_t c = utf8Next(s, i);
        u.push_back(c);
        if (!isCjk(c) && c != ' ') {
            while (i < s.size()) {
                size_t j = i; uint32_t d = utf8Next(s, j);
                if (isCjk(d) || d == ' ') break;
                u.push_back(d); i = j;
            }
            while (i < s.size() && s[i] == ' ') { u.push_back(' '); i++; }
        }
        addUnit(u);
    }
}

void TextBox::hline(int ems) {
    if (!fs) return;
    Line* l = &lines.back();
    float w = ems * (float)lay.size;
    if (!l->g.empty() && l->width + w > lay.width) { newline(); l = &lines.back(); }
    G g; g.cp = 0x2015; g.rule = true; g.color = color; g.edge = edge; g.x = l->width + lay.tracking; g.w = w;
    l->g.push_back(g); l->width += w + lay.tracking * 2; total++;
    l->baked.reset(); l->bakedN = -1;
}

// ---------------------------------------------------------------- drawing
void TextBox::drawGlyphs(const Line& l, int from, int to, float x0, float baseY, float alpha, float tint, int revealBase) {
    // two passes (outline, fill) so outlines never cover neighbouring glyphs
    for (int pass = 0; pass < 2; pass++) {
        for (int i = from; i < to; i++) {
            const G& g = l.g[i];
            float a = alpha;
            if (revealBase >= 0) a *= std::clamp(shown - (revealBase + i), 0.f, 1.f);
            if (a <= 0) continue;
            float x = x0 + g.x;
            if (pass == 0 && !g.edge) continue;
            Rgba fc{tint * ((g.color >> 16) & 255) / 255.f, tint * ((g.color >> 8) & 255) / 255.f, tint * (g.color & 255) / 255.f, a};
            if (g.rule) {
                float y = baseY - lay.size * 0.30f;
                if (pass == 0) g_gfx.fillRectF(x - 1, y - 2.5f, g.w + 2, 5, Rgba{0, 0, 0, a * 0.85f});
                else g_gfx.fillRectF(x, y - 1, g.w, 2, fc);
                continue;
            }
            const GlyphImg& gi = glyph(g.cp);
            const TexPtr& t = pass == 0 ? gi.outl : gi.fill;
            if (!t) continue;
            float gs = g.s, gw = t->w * gs, gh = t->h * gs;
            float gx = x + (pass == 0 ? gi.oox : gi.ox) * gs, gy = baseY + (-fs->ascent + (pass == 0 ? gi.ooy : gi.oy)) * gs;
            Rgba c = pass == 0 ? Rgba{1, 1, 1, a * 0.9f} : fc;
            if (g.italic) {
                float sh = italicRate * gh, by = baseY - gy;       // shear about the baseline
                float top = sh * by / gh, bot = -sh * (gh - by) / gh;
                float xy[8] = {gx + top, gy, gx + top + gw, gy, gx + bot, gy + gh, gx + bot + gw, gy + gh};
                g_gfx.drawQuad(*t, nullptr, xy, c);
            } else g_gfx.drawEx(*t, nullptr, SDL_FRect{gx, gy, gw, gh}, c);
        }
    }
}

// a fully revealed line is rendered once into a texture (white) and then tinted per segment
void TextBox::bake(Line& l) {
    float w = l.width + lay.size, h = (float)lay.lineH + l.extra + 24;
    l.baked = g_gfx.makeTarget((int)std::ceil(w), (int)h);
    g_gfx.setTarget(l.baked);
    g_gfx.clear(0, 0, 0, 0);
    float sv = shown; shown = 1e9f;
    drawGlyphs(l, 0, (int)l.g.size(), 12, 12 + l.extra + lay.lineH * BASELINE, 1, 1, -1);
    shown = sv;
    g_gfx.setTarget(nullptr);
    l.bakedN = (int)l.g.size();
}

void TextBox::draw(float alpha, int waitKind) {
    if (!fs) return;
    int base = 0;
    float y = (float)lay.top, endX = (float)lay.left, endBase = y + lay.lineH * BASELINE;
    for (auto& l : lines) {
        int n = (int)l.g.size();
        float baseY = y + l.extra + lay.lineH * BASELINE;
        int vis = std::clamp((int)std::ceil(shown) - base, 0, n);
        if (vis > 0) {
            int dimN = std::clamp(readUpTo - base, 0, n);
            bool complete = base + n <= (int)shown;
            if (complete && n > 0) {
                if (!l.baked || l.bakedN != n) bake(l);
                float split = dimN >= n ? l.width + lay.size : dimN > 0 ? l.g[dimN].x : 0;
                float bx = lay.left - 12.f, by = y - 12.f;
                if (split > 0) {
                    SDL_FRect src{0, 0, split + 12, (float)l.baked->h};
                    g_gfx.drawEx(*l.baked, &src, SDL_FRect{bx, by, src.w, src.h}, Rgba{dimLevel, dimLevel, dimLevel, alpha});
                }
                if (split < l.width + lay.size) {
                    SDL_FRect src{split + 12, 0, (float)l.baked->w - split - 12, (float)l.baked->h};
                    g_gfx.drawEx(*l.baked, &src, SDL_FRect{bx + split + 12, by, src.w, src.h}, Rgba{1, 1, 1, alpha});
                }
            } else {
                if (dimN > 0) drawGlyphs(l, 0, std::min(dimN, vis), (float)lay.left, baseY, alpha, dimLevel, base);
                drawGlyphs(l, std::min(dimN, vis), vis, (float)lay.left, baseY, alpha, 1, base);
            }
            endX = lay.left + (vis > 0 ? l.g[vis - 1].x + l.g[vis - 1].w : 0); endBase = baseY;
        }
        base += n;
        y += lay.lineH + l.extra;
    }
    // click-wait glyph: 30-frame 64x64 strips (ornament for line waits, turning book for page waits)
    if (waitKind && !revealing()) {
        const TexPtr& gt = waitKind == 2 ? glyphPage : glyphLine;
        if (gt && gt->w >= 64) {
            int frames = gt->w / 64;
            int f = (int)(SDL_GetTicks() / 33) % frames;
            float sz = lay.size * 1.05f;
            SDL_FRect src{(float)f * 64, 0, 64, 64};
            g_gfx.drawEx(*gt, &src, SDL_FRect{endX + lay.size * 0.2f, endBase - sz * 0.78f, sz, sz}, Rgba{1, 1, 1, alpha});
        }
    }
}

TTF_Font* TextBox::uiFont(int size) {
    auto fi = uiFonts.find(size);
    if (fi == uiFonts.end()) {
        fi = uiFonts.emplace(size, std::make_pair(openShared(fontFile(layouts[0].font), size), (Bytes*)nullptr)).first;
    }
    return fi->second.first;
}

static TTF_Font* labelFont(TextBox& tb, const std::string& s, int size);
int TextBox::measure(const std::string& s, int size) {
    TTF_Font* f = labelFont(*this, s, size); int w = 0, h = 0;   // same font choice as label(): wrapping matches drawing
    if (f && !s.empty()) TTF_SizeUTF8(f, s.c_str(), &w, &h);
    return w;
}

std::vector<std::string> TextBox::wrap(const std::string& text, int size, int maxW) {
    std::vector<std::string> out;
    for (auto& para : split(text, "\n")) {
        std::string line;
        size_t i = 0;
        while (i < para.size()) {
            // next unit: a word (+ trailing space) for latin text, a single character for CJK
            size_t j = i;
            unsigned char c0 = (unsigned char)para[i];
            if (c0 >= 0xE0) j = i + 3;
            else if (c0 >= 0xC0) j = i + 2;
            else { while (j < para.size() && para[j] != ' ' && (unsigned char)para[j] < 0xE0) j++; while (j < para.size() && para[j] == ' ') j++; if (j == i) j++; }
            std::string unit = para.substr(i, j - i);
            if (!line.empty() && measure(line + unit, size) > maxW) {
                while (!line.empty() && line.back() == ' ') line.pop_back();
                out.push_back(line); line.clear();
                while (!unit.empty() && unit[0] == ' ') unit.erase(0, 1);
            }
            line += unit; i = j;
        }
        out.push_back(line);
    }
    return out;
}

// fonts for text the current UI font cannot show (e.g. the language names 日本語 / 中文 in the English UI)
static TTF_Font* fallbackFont(const char* file, int size) {
    static std::map<std::pair<std::string, int>, std::pair<TTF_Font*, Bytes*>> cache;
    auto key = std::make_pair(std::string(file), size);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second.first;
    TTF_Font* f = openShared(fontFile(file), size);
    cache[key] = {f, nullptr};
    return f;
}
static bool covers(TTF_Font* f, const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i]; Uint32 cp; int n;
        if (c < 0x80) { cp = c; n = 1; } else if ((c >> 5) == 6) { cp = c & 0x1f; n = 2; } else if ((c >> 4) == 14) { cp = c & 0x0f; n = 3; } else { cp = c & 0x07; n = 4; }
        for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3f);
        i += n;
        if (cp >= 0x80 && cp != 0x3000 && !TTF_GlyphIsProvided32(f, cp)) return false;
    }
    return true;
}

static TTF_Font* labelFont(TextBox& tb, const std::string& s, int size) {
    TTF_Font* font = tb.uiFont(size);
    if (font && !covers(font, s))
        for (const char* fb : {"FOT-TsukuGoPr5-D.otf", "TT-arshanghaisongg30_db.ttf"})
            if (TTF_Font* f = fallbackFont(fb, size)) { font = f; if (covers(f, s)) break; }
    return font;
}
float TextBox::labelMid(const std::string& s, int size) {
    TTF_Font* font = labelFont(*this, s, size);
    if (!font) return size * 0.5f;
    int minx, maxx, miny, maxy, adv;
    if (TTF_GlyphMetrics32(font, 'H', &minx, &maxx, &miny, &maxy, &adv) != 0 || maxy <= 0) maxy = (int)(size * 0.7f);
    return TTF_FontAscent(font) - maxy * 0.5f;   // baseline minus half the cap height
}
#include "font_cantarell.inc"
// the font labelIn() renders with: "@menu" = embedded Cantarell Light, else a game font file; null = use label()
static TTF_Font* labelInFont(const std::string& font, const std::string& s, int size) {
    if (font.empty()) return nullptr;
    TTF_Font* f = nullptr;
    if (font == "@menu") {
        static std::map<int, TTF_Font*> cache;
        auto& e = cache[size];
        if (!e) e = TTF_OpenFontRW(SDL_RWFromConstMem(kCantarellLight, (int)sizeof kCantarellLight), 1, size);
        f = e;
    } else f = fallbackFont(font.c_str(), size);
    return f && covers(f, s) ? f : nullptr;
}
float TextBox::labelMidIn(const std::string& font, const std::string& s, int size) {
    TTF_Font* f = labelInFont(font, s, size);
    if (!f) return labelMid(s, size);
    int minx, maxx, miny, maxy, adv;
    if (TTF_GlyphMetrics32(f, 'H', &minx, &maxx, &miny, &maxy, &adv) != 0 || maxy <= 0) maxy = (int)(size * 0.7f);
    return TTF_FontAscent(f) - maxy * 0.5f;
}
TexPtr TextBox::labelIn(const std::string& font, const std::string& s, int size, SDL_Color c) {
    if (font.empty()) return label(s, size, c);
    char key[96]; snprintf(key, sizeof key, "%s|%d:%02x%02x%02x:", font.c_str(), size, c.r, c.g, c.b);
    std::string k = key + s;
    auto it = labels.find(k); if (it != labels.end()) return it->second;
    TTF_Font* f = labelInFont(font, s, size);
    if (!f) return label(s, size, c);
    TexPtr t = s.empty() ? nullptr : g_gfx.fromSurface(TTF_RenderUTF8_Blended(f, s.c_str(), c));
    if (labels.size() > 600) labels.clear();
    labels[k] = t; return t;
}
TexPtr TextBox::label(const std::string& s, int size, SDL_Color c) {
    char key[64]; snprintf(key, sizeof key, "%d:%02x%02x%02x:", size, c.r, c.g, c.b);
    std::string k = key + s;
    auto it = labels.find(k); if (it != labels.end()) return it->second;
    TTF_Font* font = labelFont(*this, s, size);
    TexPtr t = s.empty() || !font ? nullptr : g_gfx.fromSurface(TTF_RenderUTF8_Blended(font, s.c_str(), c));
    if (labels.size() > 600) labels.clear();
    labels[k] = t; return t;
}
