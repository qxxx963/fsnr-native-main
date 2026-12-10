// Fate/stay night REMASTERED - native reimplementation: interpreter, scene, flow and UI
#include "game.h"
#include "json.h"
#include "vfs.h"
#include "epk.h"
#include "audio.h"
#include "text.h"
#include <functional>
#include <algorithm>
#include <cmath>
#include <SDL_image.h>
#include <dirent.h>

static const char* KAG = "root/data/kag/";
#ifdef __vita__
static constexpr float kSkipPerFrame = 0.55f;   // Vita: a bit slower (user feedback: ~45 lines/s was too fast on the small screen)
#else
static constexpr float kSkipPerFrame = 0.75f;   // release-build skip: 0.75x the debug build (which advances one line per frame)
#endif
static std::string stripMarks(const std::string& s) {   // "$$$label$$$" -> "label"
    if (startsWith(s, "$$$") && endsWith(s, "$$$") && s.size() >= 6) return s.substr(3, s.size() - 6);
    return s;
}
std::string resolve(const std::string& s) {
    const std::string* t = g_text.get(stripMarks(s));
    return t ? *t : s;
}

// ======================================================================== init / saves
bool Game::init(const std::string& dataDir, const std::string& saves) {
    saveDir = saves;
    frameA = g_gfx.makeTarget(); frameB = g_gfx.makeTarget();
    loadGlobal();
    applyConfig();
    g_audio.voiceGain = [this](const std::string& v) { return cvGain(v); };
    setLang(lang);
    gut::Layout::sfx = [](const std::string& n) { g_audio.playSys(n); };
    titleUIok = titleUI.load("title_h.gut");
    titleUI.onClick = [this](gut::Node& n) { titleAction(n.tag); };
    if (!SDL_getenv("FSNR_TEST") || !strcmp(SDL_getenv("FSNR_TEST"), "boot")) {
        std::string p = std::string("root/data/bootlogo/attention") + (lang == "jp" ? "" : "_" + lang) + ".png";
        if (g_vfs.exists(p)) bootTex = g_gfx.vfsImage(p);
        if (bootTex) bootT = 0;
    }
    buildTitle();
    return true;
}

void Game::setLang(const std::string& l) {
    lang = l;
    g_text.load(lang);
    if (const char* ft = SDL_getenv("FSNR_FINDTEXT")) g_text.findText(ft);
    g_textbox.init(lang);
    textBg = g_gfx.image(lang == "us" ? "tw_ノーマル(通常)_us" : "tw_ノーマル(通常)");
    textBgInter = g_gfx.image(lang == "us" ? "tw_インタールード_us" : "tw_インタールード");
}

static std::string serialize(const Flags& f) {
    std::string s; for (auto& kv : f) s += kv.first + "=" + std::to_string(kv.second) + "\n"; return s;
}
static void deserialize(const std::string& s, Flags& f) {
    for (auto& l : split(s, "\n")) { size_t e = l.find('='); if (e != std::string::npos) f[l.substr(0, e)] = atoi(l.c_str() + e + 1); }
}
bool Game::hasSave(bool* nonPrologue, std::string* newest) const {
    // PC FUN_140253f60: any save (slots, auto, quick); bVar5 = one whose name is not a prologue save
    // ("プロローグ"). The port's saves record the chart, so "prologue" stands in for the name test
    bool any = false, outside = false; std::string best, bestTime;
    auto look = [&](const std::string& path, bool slot) {
        Bytes b; if (!readHostFile(path, b)) return;
        std::string s(b.begin(), b.end());
        auto fld = [&](const char* k) { std::string key = std::string("#") + k + "="; size_t p = s.find(key); if (p == std::string::npos) return std::string(); size_t e = s.find('\n', p); return s.substr(p + key.size(), e == std::string::npos ? std::string::npos : e - p - key.size()); };
        std::string fcf = fld("fcf");
        if (fcf.empty()) return;
        any = true;
        if (fcf != "prologue") outside = true;
        if (slot) { std::string t = fld("time"); if (best.empty() || t > bestTime) { best = path; bestTime = t; } }
    };
    look(saveDir + "auto.sav", false);
    if (DIR* d = opendir(saveDir.empty() ? "." : saveDir.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.size() > 4 && n.compare(n.size() - 4, 4, ".sav") == 0 && (startsWith(n, "slot") || n == "autoslot.sav" || n == "quickslot.sav")) look(saveDir + n, true);
        }
        closedir(d);
    }
    if (nonPrologue) *nonPrologue = outside;
    if (newest) *newest = best;
    return any;
}
void Game::autosave() {
    if (!cfg.autosave) return;
    std::string s = "#fcf=" + fc.name + "\n#node=" + std::to_string(node) + "\n" + serialize(flags);
    writeHostFile(saveDir + "auto.sav", s);
}
bool Game::loadSave() {
    Bytes b; if (!readHostFile(saveDir + "auto.sav", b)) return false;
    std::string s(b.begin(), b.end()), stem; int n = -1;
    flags.clear();
    for (auto& l : split(s, "\n")) {
        if (startsWith(l, "#fcf=")) stem = l.substr(5);
        else if (startsWith(l, "#node=")) n = atoi(l.c_str() + 6);
    }
    deserialize(s, flags);
    for (auto it = flags.begin(); it != flags.end();) if (it->first[0] == '#') it = flags.erase(it); else ++it;
    if (stem.empty()) return false;
    startFlow(stem, n);
    return true;
}
// settings table: key -> field (ints; the two autoplay delays are stored in ms)
#define CFG_INTS(X) X(txtMs) X(readMs) X(win) X(skipAll) X(skipRead) X(tintRead) X(shadow) X(fadeIn) X(fadeOut) \
    X(master) X(bgm) X(voice) X(se) X(sys) X(bgmDuck) X(voiceCut) X(voiceAuto) X(voiceWait) X(autosave) X(fit)
void Game::saveGlobal() {
    std::string s = "#lang=" + lang + "\n";
#define W(f) s += "#cfg." #f "=" + std::to_string(cfg.f) + "\n";
    CFG_INTS(W)
#undef W
    s += "#cfg.autoLine=" + std::to_string((int)std::lround(cfg.autoLine * 1000)) + "\n";
    s += "#cfg.autoPage=" + std::to_string((int)std::lround(cfg.autoPage * 1000)) + "\n";
    for (auto& kv : nodeSnap) s += "#snap." + kv.first + "=" + kv.second + "\n";
    s += serialize(gflags);
    writeHostFile(saveDir + "global.sav", s);
}
void Game::loadGlobal() {
    Bytes b; if (!readHostFile(saveDir + "global.sav", b)) return;
    std::string s(b.begin(), b.end());
    for (auto& l : split(s, "\n")) {
        if (startsWith(l, "#lang=")) lang = l.substr(6);
        else if (startsWith(l, "#cps=")) { int c = atoi(l.c_str() + 5); cfg.txtMs = cfg.readMs = c > 0 ? 1000 / c : 0; }   // old format
        else if (startsWith(l, "#win=")) cfg.win = atoi(l.c_str() + 5);
        else if (startsWith(l, "#snap.")) { size_t eq = l.find('='); if (eq != std::string::npos) nodeSnap[l.substr(6, eq - 6)] = l.substr(eq + 1); }
        else if (startsWith(l, "#cfg.")) {
            size_t eq = l.find('='); if (eq == std::string::npos) continue;
            std::string k = l.substr(5, eq - 5); int v = atoi(l.c_str() + eq + 1);
#define R(f) if (k == #f) cfg.f = v;
            CFG_INTS(R)
#undef R
            if (k == "autoLine") cfg.autoLine = v / 1000.f;
            if (k == "autoPage") cfg.autoPage = v / 1000.f;
        }
    }
    deserialize(s, gflags);
    for (auto it = gflags.begin(); it != gflags.end();) if (it->first[0] == '#') it = gflags.erase(it); else ++it;
}

// ======================================================================== flow
void Game::startFlow(const std::string& stemIn, int nodeId) {
    const std::string stem = stemIn;   // copy: may reference a node of the current chart
    if (!fc.load(stem)) { endToTitle(); return; }
    mode = MPlay;
    enterNode(nodeId >= 0 && fc.nodes.count(nodeId) ? nodeId : fc.start);
}

void Game::enterNode(int id) {
    auto it = fc.nodes.find(id);
    if (it == fc.nodes.end()) { LOGE("flow: node %d missing in %s", id, fc.name.c_str()); endToTitle(); return; }
    node = id;
    if (SDL_getenv("FSNR_FLOWDBG")) LOGI("enter %s:%d", fc.name.c_str(), id);
    nodeFlags = flags; clicks = 0; lockReveal = false;   // @locktextshowing at a scene end must not leak into the next scene
    sceneFlags = std::make_shared<const Flags>(flags); pageFresh = true;
    {   // remember the flags at this node (first visit wins: later replays via the flowchart start from it)
        std::string k = fc.name + ":" + std::to_string(id), v;
        for (auto& kv : flags) v += kv.first + "\x1f" + std::to_string(kv.second) + "\x1e";
        nodeSnap.emplace(k, v);
    }
    const FlowNode& n = it->second;
    if (n.type == FlowNode::Outer) { std::string next = n.title; startFlow(next); return; }
    autosave(); pendingAuto = cfg.autosave;
    // a new scenario starts with the default text style (PC 0x1401b2530: scale 1, white)
    g_textbox.setScale(1, false); g_textbox.setColor(0xFFFFFF, true);
    std::string f = fc.sceneFile(id);
    LOGI("flow %s node %d -> %s", fc.name.c_str(), id, f.empty() ? "(no scene)" : f.c_str());
    stack.clear(); msgq.clear();
    if (f.empty()) { finishNode(); return; }
    std::string sc = f.substr(strlen(KAG));
    // PC 0x14011ae4a..af92: entering a read scene with "Skip previously read scenes" ON asks "<title> / Skip this scene?"
    // (never for names containing "sub" or listed in KAGConfig scenario_prohibitskip / _tiger / _prologue / _epilogue)
    auto listed = [&](const char* key) {
        std::string base = sc.size() > 3 && endsWith(sc, ".ks") ? sc.substr(0, sc.size() - 3) : sc;
        for (auto& e : kagList(key)) if (e == sc || e == base || e == base + ".ks") return true;
        return false;
    };
    bool ask = cfg.skipRead && isRead(id) && !skipping() && sc.find("sub") == std::string::npos && !SDL_getenv("FSNR_SWEEP")
            && !listed("scenario_prohibitskip") && !listed("scenario_tiger") && !listed("scenario_prologue") && !listed("scenario_epilogue");
    if (ask) {
        std::string t = resolve(n.title);
        uiDialog((t.empty() ? "" : t + "\n") + uiStr("string_skip_warn", "Skip this scene?"), [this, sc] {
            ffTarget = 1 << 30;                       // run the scene invisibly (flags, variables) straight to its end
            if (!callScript(sc, "", false)) finishNode();
        }, true);
        if (!ui.empty()) {
            UIScreen& d = *ui.back();
            d.onNo = [this, sc] { if (!callScript(sc, "", false)) finishNode(); };
            if (d.nav.size() > 1) { d.sel = 1; d.L.focus(d.nav[1]); }   // PC: the cursor starts on "No"
            if (auto w = d.L.widget("dialog_1")) if (gut::Node* t = w->find("text")) t->wrap = true;   // long titles wrap (PC)
        }
        return;
    }
    if (!callScript(sc, "", false)) finishNode();
}

static Flags* pickFlags(const std::string& name, Flags& f, Flags& g) { return !name.empty() && name[0] == 'g' ? &g : &f; }

bool Game::isRead(int id) const { return gflags.count("_r:" + fc.name + ":" + std::to_string(id)) > 0; }

// While a replay / load fast-forwards, BGM commands are only noted; the track that should be playing where the
// replay lands is started then. The same track that is already playing keeps going (a rewind no longer restarts it).
void Game::ffBgmApply() {
    if (!ffBgmSet) return;
    ffBgmSet = false;
    if (ffBgm.empty()) g_audio.stopBgm(0); else g_audio.playBgm(ffBgm, 0, ffBgmLoop);
}

void Game::finishNode() {
    if (ffTarget >= 0) ffBgmApply();
    ffTarget = -1;
    if (replayFrom) { returnToTitle(); return; }
    if (node >= 0) gflags["_r:" + fc.name + ":" + std::to_string(node)] = 1;   // read-scene tracking (skip / tint)
    if (node >= 0 && fc.name != "prologue" && fc.nodes[node].type == FlowNode::Scene) achUnlock("achievement_0006");   // past the prologue
    const FlowNode& n = fc.nodes[node];
    for (auto& op : n.ops) {
        Flags& tf = *pickFlags(op.flag, flags, gflags);
        flowApply(op, tf);
        // PC 0x1400defe0 (set global flag): a nonzero g桜ノーマル / g桜トゥルー also sets g桜クリア
        if ((op.flag == "g桜ノーマル" || op.flag == "g桜トゥルー") && tf[op.flag] != 0) gflags["g桜クリア"] = 1;
    }
    if (n.type == FlowNode::Selecter && !n.choices.empty()) {
        choiceList = n.choices; hover = -1; mode = MChoice;
        if (skipMode) skipMode = false;
        {   // PC select window text = the message page on screen when the choice comes up
            logFlush(); std::string q;
            for (size_t i = std::min(pageLog, backlog.size()); i < backlog.size(); i++) q += (q.empty() ? "" : "\n") + backlog[i].text;
            openChoice(q);
        }
        return;
    }
    Flags all = flags; for (auto& kv : gflags) all[kv.first] = kv.second;
    const FlowEdge* pick = nullptr;
    if (SDL_getenv("FSNR_FLOWDBG")) for (auto& e : n.outs) for (auto& c : e.conds) LOGI("cond %s op %d val %d -> %d (target %d)", c.flag.c_str(), c.op, c.val, (int)flowCondTrue(c, all), e.target);
    for (auto& e : n.outs) if (!e.conds.empty() && std::all_of(e.conds.begin(), e.conds.end(), [&](const FlowCond& c) { return flowCondTrue(c, all); })) { pick = &e; break; }
    if (!pick) for (auto& e : n.outs) if (e.conds.empty()) { pick = &e; break; }
    if (fc.name == "prologue") {          // prologue chart has no routes: 1 -> 2 -> 3, then back to the title
        if (node >= 3) { prologueEnd(); return; }
        enterNode(node + 1); return;
    }
    if (!pick || !fc.nodes.count(pick->target)) { LOGI("flow: end of %s", fc.name.c_str()); saveGlobal(); endToTitle(); return; }
    enterNode(pick->target);
}

void Game::choose(int i) {
    if (i < 0 || i >= (int)choiceList.size()) return;
    for (auto& u : ui) if (u->kind == "choice") u->closing = true;
    mode = MPlay;
    g_textbox.clear();
    enterNode(choiceList[i].first);
}

// ======================================================================== script
bool Game::callScript(const std::string& storage, const std::string& target, bool replace) {
    std::string name = storage;
    if (!endsWith(name, ".ks")) name += ".ks";
    if (name == "タイトル.ks" || name == "title.ks") { stack.clear(); saveGlobal(); endToTitle(); return true; }
    Bytes b;
    if (!g_vfs.read(KAG + name, b)) { LOGE("script not found: %s", name.c_str()); return false; }
    {
        auto& ts = tigerScenarios();
        for (size_t i = 4; i < ts.size(); i++) if (ts[i] == name) {
            std::string k = "tigerstamp" + std::to_string(i - 3);
            if (!gflags.count(k)) { gflags[k] = 1; saveGlobal(); }
            break;
        }
    }
    auto sc = std::make_shared<Script>();
    parseScript(name, std::string(b.begin(), b.end()), *sc);
    Frame f{sc, 0};
    if (!target.empty()) { auto it = sc->labels.find(target); if (it != sc->labels.end()) f.pc = it->second; }
    if (replace && !stack.empty()) stack.back() = f; else stack.push_back(f);
    return true;
}

void Game::run() {
    int guard = 0;
    while (mode == MPlay && wait == WNone && guard++ < 5000) {
        if (!msgq.empty()) { Cmd c = msgq.front(); msgq.pop_front(); execMsg(c); continue; }
        if (stack.empty()) { finishNode(); continue; }
        Frame& f = stack.back();
        if (f.pc >= f.sc->cmds.size()) { stack.pop_back(); continue; }
        const Cmd c = f.sc->cmds[f.pc++];
        exec(c);
    }
}

void Game::textCmd(const Cmd& c) {
    // text segment from the .ks: may be a $$$label$$$ placeholder -> expand into inline commands
    std::string t = c.text;
    size_t a = t.find("$$$");
    if (a != std::string::npos) {
        size_t b = t.find("$$$", a + 3);
        if (b != std::string::npos) {
            std::string label = t.substr(a + 3, b - a - 3);
            const std::string* s = g_text.get(label);
            // per-line read tracking (PC marks each message once it has been clicked past)
            msgRead = gflags.count("_m:" + label) > 0;
            pendingMsgs.push_back(label);
            std::vector<Cmd> v;
            parseInline(s ? *s : ("<" + label + ">"), v, c.line);
            msgq.insert(msgq.begin(), v.begin(), v.end());
            return;
        }
    }
    Cmd m = c; msgq.push_front(m);
}

void Game::execMsg(const Cmd& c) {
    if (c.name.empty()) {
        std::string s = c.text;
        if (!textOn) textOn = true;   // PC: printing text brings a @textoff'd window back (scripts rely on it)
        if (lang != "us" && startsWith(s, "\xE3\x80\x80") && g_textbox.empty()) {}   // keep ideographic indent
        g_textbox.readTint = cfg.tintRead && lineRead();
        g_textbox.append(s);
        logCur += s;
        if (skipping()) g_textbox.revealAll(); else wait = WReveal;
        return;
    }
    const std::string& n = c.name;
    if (n == "lr" || n == "l") { lrNewline = n == "lr"; wait = WClick; autoT = 0; return; }
    if (n == "r" || n == "br") { g_textbox.newline(); logCur += "\n"; return; }
    if (startsWith(n, "line") && n.size() > 4 && isdigit((unsigned char)n[4])) {
        g_textbox.hline(atoi(n.c_str() + 4)); return;
    }
    if (n == "pg") { wait = WPage; autoT = 0; return; }
    if (n == "se") { exec(c); return; }
    if (n == "font" || n == "resetfont") { exec(c); return; }
    // font/nolr/wsay/ruby etc: formatting only, ignored
}

float Game::posX(const std::string& p) {
    if (p == "left" || p == "l") return 0.25f;
    if (p == "leftcenter" || p == "lc") return 0.375f;
    if (p == "rightcenter" || p == "rc") return 0.625f;
    if (p == "right" || p == "r") return 0.75f;
    return 0.5f;
}
static std::string normPos(const std::string& p) {
    if (p == "l") return "left"; if (p == "r") return "right"; if (p == "c") return "center";
    if (p == "lc") return "leftcenter"; if (p == "rc") return "rightcenter"; return p.empty() ? "center" : p;
}

// PC: a character is a numbered KAG layer, the same layers imageex / move / image address. ld picks the
// position's own layer unless layer= is given: left 0, right 1, leftcenter 2, rightcenter 3, center 4 (exe: the
// names are set up in FUN_1401819b0 and looked up per position code in FUN_1401cfe30); one character per position.
static int charLayer(const std::string& pos) {
    if (pos == "left") return 0; if (pos == "right") return 1; if (pos == "leftcenter") return 2;
    if (pos == "rightcenter") return 3; return 4;
}
// foreground slots: a numbered KAG layer (layer=N) is one slot whatever its draw order (index=); images placed
// by index alone get their own slots
static bool numeric(const std::string& v) { return !v.empty() && v.find_first_not_of("0123456789") == std::string::npos; }
static int fgKey(const Cmd& c) {
    if (numeric(c.get("layer"))) return 2000 + 10 * c.geti("layer");
    if (c.has("index")) return 100000 + c.geti("index");
    return 2000;
}
// PC (KAGParserTagMove: "cannot found layer from storage="): move / movefg / opacity find their layer by
// storage= as well as by layer= / index=
static int fgFind(const std::map<int, Spr>& fgs, const Cmd& c) {
    std::string st = c.get("storage", c.get("file"));
    int k = fgKey(c);
    bool keyed = numeric(c.get("layer")) || c.has("index");
    if (auto it = fgs.find(k); it != fgs.end() && keyed && (st.empty() || it->second.name == st)) return k;
    if (!st.empty()) for (auto& kv : fgs) if (kv.second.name == st) return kv.first;
    return fgs.count(k) ? k : -1;
}

void Game::setChar(const std::string& pos, Spr s, int layer) {
    int z = 2000 + 10 * (layer >= 0 ? layer : charLayer(pos));
    for (auto q = fgs.begin(); q != fgs.end();) if (q->first != z && q->second.pos == pos) q = fgs.erase(q); else ++q;
    s.pos = pos;
    fgs[z] = s;
}
void Game::clearChars(const std::string& pos) {
    for (auto q = fgs.begin(); q != fgs.end();) if (!q->second.pos.empty() && (pos.empty() || q->second.pos == pos)) q = fgs.erase(q); else ++q;
}

Spr Game::makeFill(const std::string& name) {
    Spr s; s.isFill = true; s.name = name; s.w = Gfx::W; s.h = Gfx::H;
    s.fill = name == "white" ? SDL_Color{255, 255, 255, 255} : name == "red" ? SDL_Color{180, 0, 0, 255} : SDL_Color{0, 0, 0, 255};
    return s;
}

Spr Game::makeSprite(const std::string& name, const std::string& pos, int z) {
    if (name == "black" || name == "white" || name == "red") { Spr s = makeFill(name); s.z = z; return s; }
    Spr s; s.name = name; s.z = z; s.t = g_gfx.image(name);
    if (!s.t) return s;
    // PC draws character sprites at their stored pixel size (the pack's per-asset scale is not applied to them),
    // bottom aligned in the 1200-px stage centred on the 1080 screen (matched against PC captures)
    s.w = (float)s.t->w; s.h = (float)s.t->h;
    s.x = Gfx::W * posX(pos) - s.w / 2;
    s.y = (Gfx::H - 1200) / 2.f + 1200 - s.h;
    if (SDL_getenv("FSNR_SPRDBG")) LOGI("sprite %s tex %dx%d scale %.3f -> %.0fx%.0f at %.0f,%.0f", name.c_str(), s.t->w, s.t->h, s.t->scale, s.w, s.h, s.x, s.y);
    return s;
}

// KAGConfig.json scenario_tiger: [0..3] specials (mini theatres 1-3, Tiger Dojo Special), [4..43] the 40 dojo lessons
const std::vector<std::string>& kagList(const std::string& key) {   // KAGConfig.json string arrays
    static std::map<std::string, std::vector<std::string>> m; static Json j; static bool loaded = false;
    if (!loaded) { loaded = true; Bytes b; if (g_vfs.read("root/data/fuzz/release/root/resident/KAGConfig.json", b)) j = Json::parse(std::string(b.begin(), b.end())); }
    auto it = m.find(key);
    if (it != m.end()) return it->second;
    auto& v = m[key]; const Json& t = j[key];
    for (size_t i = 0; i < t.size(); i++) v.push_back(t[i].str());
    return v;
}

const std::vector<std::string>& tigerScenarios() {
    static std::vector<std::string> v; static bool loaded = false;
    if (!loaded) {
        loaded = true; Bytes b;
        if (g_vfs.read("root/data/fuzz/release/root/resident/KAGConfig.json", b)) {
            Json j = Json::parse(std::string(b.begin(), b.end()));
            const Json& t = j["scenario_tiger"];
            for (size_t i = 0; i < t.size(); i++) v.push_back(t[i].str());
        }
    }
    return v;
}

static Json& colorConfig() {
    static Json j; static bool loaded = false;
    if (!loaded) { loaded = true; Bytes b; if (g_vfs.read("root/data/fuzz/release/root/resident/KAGColorConfig.json", b)) j = Json::parse(std::string(b.begin(), b.end())); }
    return j;
}

// condition = [mulR,mulG,mulB, colR,colG,colB,amt, ... (7..13 unused), scrR,scrG,scrB,scrAmt]
//   c' = screen(lerp(c*m, col, amt/255), scr*scrAmt/255), m = mul<=1 ? mul : 1/mul
//   mul>1 inverted: fits PC sunset 夕2 red (eff. gain ~0.92 vs 1.06); moonlit 月明 blue (1.28) was too bright as mul, unverified as 1/mul
static float mulEff(float m) { return m > 1 ? 1 / m : m; }

void Game::updateTint(const std::string& name) {
    tintOn = false;
    if (getenv("FSNR_NOTINT")) return;   // test hook: raw art (tone comparisons)
    if (name.empty() || (name[0] != 'i' && name[0] != 'o')) return;
    size_t a = name.rfind('('), b = name.rfind(')');
    if (a == std::string::npos || b == std::string::npos || b < a) return;
    const Json& cnd = colorConfig()["conditions"][std::string(1, name[0])][name.substr(a + 1, b - a - 1)];
    if (cnd.type != Json::Arr || cnd.size() < 7) return;
    float k = (float)cnd[6].num() / 255.f;
    for (int i = 0; i < 16; i++) tintM[i] = 0;
    tintM[15] = 1;
    for (int c = 0; c < 3; c++) {
        float m = mulEff((float)cnd[c].num(1)) * (1 - k), o = (float)cnd[3 + c].num() / 255.f * k;
        float sc = cnd.size() >= 18 ? (float)cnd[14 + c].num() / 255.f * (float)cnd[17].num() / 255.f : 0;
        tintM[c * 5] = m * (1 - sc); tintOff[c] = o * (1 - sc) + sc;
    }
    tintOff[3] = 0;
    for (int c = 0; c < 3; c++) if (std::fabs(tintM[c * 5] - 1) > 0.004f || std::fabs(tintOff[c]) > 0.004f) tintOn = true;
}

void Game::setBg(const std::string& name, bool clear) {
    updateTint(name);
    if (cinescoKeep) cinescoKeep = false; else cinesco = false;
    if (clear) fgs.clear();
    bgMag = bgMag0 = 1; dashDur = 0;
    if (name.empty() || name == "black" || name == "white" || name == "red") { bg = makeFill(name.empty() ? "black" : name); return; }
    bg = Spr(); bg.name = name; bg.t = g_gfx.image(name);
    if (!bg.t) { bg = makeFill("black"); return; }
    bg.w = (float)bg.t->w; bg.h = (float)bg.t->h;
    if (bg.w < Gfx::W) { float k = (float)Gfx::W / bg.w; bg.w *= k; bg.h *= k; }   // low-res assets
    bg.x = (Gfx::W - bg.w) / 2; bg.y = (Gfx::H - bg.h) / 2;
    g_gfx.trimCache();
}

void Game::snapshot() {
    if (frozen) return;
    compose(frameB);
}

// Visual change with optional transition (all transition rules are rendered as crossfades)
void Game::setRule(const Cmd& c) {
    std::string r = c.get("rule");
    if (r.empty() || r == "クロスフェード" || c.get("method") == "crossfade") { rule.reset(); return; }
    ruleVague = (float)std::max(1, c.geti("vague", 64));
    auto it = rules.find(r);
    if (it != rules.end()) { rule = it->second; return; }
    TexPtr R = g_gfx.image(r);
    if (!R) LOGE("rule not found: %s", r.c_str());
    rules[r] = R; rule = R;
}

// old frame (frameB) is revealed into the new one following the rule mask
void Game::drawRuleTransition(float ox, float oy) {
    float p = transT / transDur;
    float v = ruleVague / 255.f;
    g_gfx.drawRule(*frameB, *rule, SDL_FRect{ox, oy, (float)Gfx::W, (float)Gfx::H}, p * (1.f + v), v, 1.f);
}

void Game::visual(const Cmd& c, const std::function<void()>& apply, int defTime) {
    bool back = c.get("page") == "back";
    int t = c.geti("time", defTime);
    if (back) { snapshot(); frozen = true; apply(); return; }
    if (t > 0) noiseTransition();
    if (t > 0 && !skipping()) {
        setRule(c);
        snapshot(); apply(); frozen = false;
        transDur = t / 1000.f; transT = 0;
        if (c.get("nowait") != "true") wait = WTrans;
    } else { apply(); if (frozen) { frozen = false; } }
}

static bool isBgSwitch(const std::string& n) {   // i2o, o2i, i2i, a2a, ... (+T)
    std::string s = endsWith(n, "T") ? n.substr(0, n.size() - 1) : n;
    return s.size() == 3 && s[1] == '2' && strchr("ioaw", s[0]) && strchr("ioaw", s[2]);
}

// KAG foreground motions use paths such as "(0,120,255)".  The full game
// also uses multi-point splines; a linear segment is both faithful for the
// common one-point form and a safe fallback for those paths until spline
// interpolation is implemented.
static std::vector<float> movePoint(const std::string& path) {
    std::vector<float> out;
    const char* p = path.c_str();
    while (*p) {
        if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+') {
            char* end = nullptr;
            float v = strtof(p, &end);
            if (end != p) { out.push_back(v); p = end; continue; }
        }
        ++p;
    }
    return out;
}

void Game::exec(const Cmd& c0) {
    if (c0.name.empty()) { textCmd(c0); return; }
    Cmd c = c0;
    std::string n = c.name;
    if (n == "seloop_" || n == "playstop_" || n == "sestop_") n.pop_back();   // underscore variants of the sound tags
    static bool trace = SDL_getenv("FSNR_TRACE"); if (trace) LOGI("tag @%s line %d", n.c_str(), c.line);
    auto file = [&](const char* k1 = "file", const char* k2 = "storage") { std::string v = c.get(k1); return v.empty() ? c.get(k2) : v; };

    // ---- text / page ----
    if (n == "pg" || n == "pgnl" || n == "pgtg") { wait = WPage; autoT = 0; return; }
    if (n == "r" || n == "lr" || n == "l" || n == "br") { execMsg(c); return; }
    if (n == "cm" || n == "ct" || n == "er") { logFlush(); pageLog = backlog.size(); g_textbox.clear(); g_textbox.setScale(1, false); g_textbox.setColor(0xFFFFFF, true); return; }
    if (n == "textoff") { textOn = false; return; }
    if (n == "texton") { textOn = true; return; }
    if (n == "interlude_start") {
        // The original switches to its cinematic narration layer here.  The
        // scenario has just issued @textoff, so leaving this unimplemented
        // produces a black screen with invisible, blocking text.
        interlude = true;
        textOn = true;
        g_textbox.setStyle(TextStyle::Interlude);
        return;
    }
    if (n == "interlude_end") { interlude = false; g_textbox.setStyle(TextStyle::Main); return; }
    if (n == "tiger_start") { g_textbox.setStyle(TextStyle::Tiger); }       // falls through to logging for the scene part
    if (n == "tiger_end") {   // closes a Tiger Dojo lesson; no=N is that lesson's Tiger Stamp (Ending List)
        g_textbox.setStyle(TextStyle::Main);
        tigerCmd(n, c);
        return;
    }
    if (n == "interlude_in_" && interludeCard(c)) return;
    if (n == "interlude_in_" || n == "interlude_out" || n == "interlude_out_") {
        // interlude bracket transitions: the scene wipes (rule / method / time) to black; the following
        // @fadein brings the interlude picture in, and on the way out @blackout / @return takes over
        visual(c, [&] { setBg("black", true); overlayOn = false; }, 1000);
        return;
    }
    if (tigerCmd(n, c)) return;
    if (extraCmd(n, c)) return;
    if (staffCmd(n, c)) return;
    if (n == "resetfont") { g_textbox.resetFont(); return; }
    if (n == "rf") { g_textbox.setScale(1, false); g_textbox.setColor(0xFFFFFF, true); return; }   // PC 0x140179d70: scale 1, white
    if (n == "large" || n == "small" || n == "mini") { g_textbox.setScale(n == "large" ? 1.5f : n == "small" ? 2.f / 3.f : 0.5f); return; }
    if (n == "font") {
        if (c.has("italic")) g_textbox.setItalic(c.get("italic") == "true");
        if (c.has("color")) g_textbox.setColor((uint32_t)strtoul(c.get("color").c_str(), nullptr, 0) & 0xFFFFFF, c.get("edge") != "false");
        return;
    }
    if (n == "nowait" || n == "endnowait") return;

    // ---- flow ----
    if (n == "call") { std::string s = c.get("storage"); std::string t = c.get("target");
        if (s.empty()) { auto& f = stack.back(); auto it = f.sc->labels.find(t); if (it != f.sc->labels.end()) stack.push_back({f.sc, (size_t)it->second}); }
        else callScript(s, t, false);
        return; }
    if (n == "jump") { std::string s = c.get("storage"); std::string t = c.get("target");
        if (s.empty()) { auto& f = stack.back(); auto it = f.sc->labels.find(t); if (it != f.sc->labels.end()) f.pc = it->second; }
        else callScript(s, t, true);
        return; }
    if (n == "return") { if (!stack.empty()) stack.pop_back(); return; }
    if (n == "unlockachievement") { achUnlock(c.get("id")); return; }
    if (n == "eval") {
        // supports "f.x = 1", "sf.x += 2"; everything else ignored
        std::string e = c.get("exp");
        if (e.find("ラストエピソード読了") != std::string::npos) { gflags["saw_lastepisode"] = 1; achUnlock("achievement_0019"); achCheckScenarios(); }
        for (auto& part : split(e, ";")) {
            std::string p = trim(part); size_t eq = p.find('=');
            if (eq == std::string::npos || eq == 0) continue;
            bool add = p[eq - 1] == '+';
            std::string k = trim(p.substr(0, add ? eq - 1 : eq)), v = trim(p.substr(eq + 1));
            if (v.empty() || !(isdigit((unsigned char)v[0]) || v[0] == '-')) continue;
            Flags& F = startsWith(k, "sf.") ? gflags : flags;
            if (add) F[k] += atoi(v.c_str()); else F[k] = atoi(v.c_str());
        }
        return;
    }

    // ---- waits ----
    if (n == "openflowchart") { gflags["_fo:" + c.get("no")] = 1; return; }   // PC 0x1401609b0: unlocks flowchart node "no", no screen
    if (n == "resetwait") { waitBase = clockT; return; }
    if (n == "wait" || n == "waitT") {
        if (skipping()) return;
        waitT = c.geti("time") / 1000.f;
        if (c.get("mode") == "until") waitT = std::max(0.f, waitT - (clockT - waitBase));   // relative to @resetwait
        waitSkippable = c.get("canskip", "true") != "false"; wait = WTime; return;
    }
    if (n == "playmovie") {               // storage=op03.mpg -> root/data/opv/op03.ogv + .fcd
        std::string f = file(); f = f.substr(0, f.find('.'));
        // PC 0x140125aad: op01-03 play only the first time (sys+0x2c0 bits, also the Gallery unlock); the bit is
        // set before the skip check, so a movie reached while skipping counts as seen and is not shown later either
        std::string k = "mv:" + toLower(f);
        std::string lf = toLower(f); bool once = lf == "op01" || lf == "op02" || lf == "op03";
        if (once && gflags.count(k)) return;
        gflags[k] = 1;
        if (skipping()) return;
        wait = WMovie;
#if defined(__ANDROID__) || defined(__vita__)
        const char* q = "";                // 720p: software YUV decode stays cheap on phones
#else
        const char* q = "h";               // 1080p (PC: "%s%s.ogv" with a quality suffix)
#endif
        std::string stem = "root/data/opv/" + f;
        if (g_vfs.exists(stem + q + ".ogv")) stem += q;
        playMovie(stem, c.get("canskip", "true") != "false");
        return;
    }
    if (n == "wm") { if (!moves.empty() && !skipping()) wait = WMove; return; }
    if (n == "wt" || n == "wdash" || n == "wq" || n == "ws" || n == "wf") return;

    // ---- sound ----
    if (n == "play" || n == "play_") { std::string f = file(); if (endsWith(f, ".ogg")) f.resize(f.size() - 4);
        noteBgm(f);
        if (ffTarget >= 0) { ffBgmSet = true; ffBgm = f; ffBgmLoop = c.get("loop") != "false"; return; }   // applied on landing
        g_audio.playBgm(f, c.geti("time"), c.get("loop") != "false"); return; }
    if (n == "playpause") { g_audio.pauseBgm(); return; }
    if (n == "playresume") { g_audio.resumeBgm(); return; }
    if (n == "xchgbgm") { std::string f = c.get("storage"); noteBgm(f);
        if (ffTarget >= 0) { ffBgmSet = true; ffBgm = f; ffBgmLoop = true; return; }
        g_audio.xchgBgm(f, c.geti("time", 2000), c.geti("overlap", -1)); return; }
    if (n == "doublecolumn") {   // two people speaking at once: the two lines stacked in one page
        { Cmd r0; r0.name = "r"; r0.line = c.line; msgq.insert(msgq.begin(), r0); }
        Cmd lo; lo.text = c.get("lower"); lo.line = c.line; textCmd(lo);
        Cmd r; r.name = "r"; r.line = c.line; msgq.insert(msgq.begin(), r);
        Cmd up; up.text = c.get("upper"); up.line = c.line; textCmd(up);
        return; }
    if (n == "playstop" || n == "fadebgm" || n == "stopbgm") {
        if (ffTarget >= 0) { ffBgmSet = true; ffBgm.clear(); return; }
        g_audio.stopBgm(c.geti("time")); return; }
    if (n == "say") { lastVoice = logVoice = c.get("storage"); if (!skipping()) g_audio.playVoice(lastVoice); return; }
    if (n == "se" || n == "se_") { gflags["se:" + toLower(basenameNoExt(file()))] = 1; if (!skipping()) g_audio.playSe(file(), false, 0, c.getf("volume", 100) / 100.f); return; }
    if (n == "seloop") { g_audio.playSe(file(), true, c.geti("time"), c.getf("volume", 100) / 100.f); return; }
    if (n == "sestop" || n == "fadese") { g_audio.stopSe(file(), c.geti("time")); return; }

    // ---- backgrounds ----
    if (n == "bg" || n == "fadein" || isBgSwitch(n)) {
        if (endsWith(n, "T") && n != "bg") textOn = false;
        std::string f = file(); bool keep = c.has("noclear") && n != "bg" ? true : c.has("noclear");
        noteCg(f);
        visual(c, [&] { setBg(f, !keep); bg.fx = c.get("fliplr") == "true"; bg.fy = c.get("flipud") == "true"; }, isBgSwitch(n) ? 600 : 0);
        return;
    }
    if (n == "rep") {
        std::string b = c.get("bg");
        auto st = split(c.get("storages"), ","), ps = split(c.get("poss"), ","), ix = split(c.get("indexes"), ","),
             lx = split(c.get("lefts"), ","), ty = split(c.get("tops"), ","), op = split(c.get("opacities"), ",");
        visual(c, [&] {
            setBg(b, true);
            for (size_t i = 0; i < st.size(); i++) {
                if (st[i].empty()) continue;
                std::string p = normPos(i < ps.size() ? ps[i] : "center");
                Spr s = makeSprite(st[i], p, i < ix.size() ? atoi(ix[i].c_str()) : 1000);
                if (s.isFill) continue;             // "white" placeholders
                if (i < lx.size() && !lx[i].empty()) { s.x = scrX((float)atof(lx[i].c_str()), s); s.placed = true; }
                if (i < ty.size() && !ty[i].empty()) { s.y = scrY((float)atof(ty[i].c_str()), s); s.placed = true; }
                if (i < op.size() && !op[i].empty()) s.alpha = (float)atof(op[i].c_str()) / 255.f;
                if (i >= ps.size() || ps[i].empty()) { s.pos.clear(); fgs[100000 + s.z] = s; continue; }   // no pos: its own slot by index (PC)
                setChar(p, s);
            }
        });
        return;
    }
    if (n == "blackout" || n == "black" || n == "white" || n == "whiteout" || n == "flushover") {
        // flushover = white flash-over (PC: the scene washes out to white)
        std::string col = (n == "white" || n == "whiteout" || n == "flushover") ? "white" : "black";
        visual(c, [&] { setBg(col, true); overlayOn = false; }, n == "blackout" ? 1000 : 0);
        return;
    }
    if (n == "dash" || n == "dashcombo" || n == "dashcomboT") {
        std::string f = c.get("storage");
        float mag = c.getf("mag", 1), imag = c.getf("imag", mag), t = c.getf("time", 0) / 1000.f;
        float cx = c.getf("cx", 640) * 1.5f, cy = c.getf("cy", 360) * 1.5f;
        auto apply = [&, f, mag, imag, t, cx, cy] {
            if (!f.empty() && f != bg.name) setBg(f, c.get("hidefg") == "true");
            bgFx = cx; bgFy = cy; bgMag0 = imag; bgMag = mag; dashDur = skipping() ? 0 : t; dashT = 0;
        };
        if (c.get("page") == "back") { snapshot(); frozen = true; apply(); } else apply();
        return;
    }
    if (n == "stopdash") { dashDur = 0; return; }

    // ---- characters ----
    if (n == "ld" || n == "ld_auto" || n == "ld_notrans" || n == "ldT") {
        std::string f = file(); std::string p = normPos(c.get("pos"));
        int z = c.geti("index", 1000);
        visual(c, [&] {
            // layer= puts the character on that layer; without pos= it keeps the position that layer already has
            int layer = c.has("layer") ? c.geti("layer") : -1;
            std::string tag = p;
            if (layer >= 0 && !c.has("pos")) if (auto it = fgs.find(2000 + 10 * layer); it != fgs.end() && !it->second.pos.empty()) tag = it->second.pos;
            Spr s = makeSprite(f, tag, z);
            if (c.has("left")) s.x = scrX(c.getf("left"), s);
            if (c.has("top")) s.y = scrY(c.getf("top"), s);
            if (layer < 0) for (auto& kv : fgs) if (kv.second.pos == tag) { layer = (kv.first - 2000) / 10; break; }   // stays on its layer
            setChar(tag, s, layer);
        }, 0);
        if (n == "ld_notrans") { transDur = 0; if (wait == WTrans) wait = WNone; }
        return;
    }
    if (n == "ldall" || n == "ldallT") {
        static const std::pair<const char*, const char*> keys[] = {{"l", "left"}, {"r", "right"}, {"c", "center"}, {"lc", "leftcenter"}, {"rc", "rightcenter"}};
        visual(c, [&] {
            clearChars();
            for (auto& k : keys) if (c.has(k.first)) {
                std::string ik = std::string("i") + k.first;
                setChar(k.second, makeSprite(c.get(k.first), k.second, c.geti(ik, 1000)));
            }
        });
        return;
    }
    if (n == "cl" || n == "cl_auto" || n == "cl_notrans" || n == "clT" || n == "clall") {
        std::string p = c.get("pos");
        visual(c, [&] {
            bool all = p.empty() || p == "all" || n == "clall";
            clearChars(all ? "" : normPos(p));
        });
        if (n == "cl_notrans") { transDur = 0; if (wait == WTrans) wait = WNone; }
        return;
    }

    // ---- foreground images (event pictures, extra sprites) ----
    if (n == "fg" || n == "imageex" || n == "image") {
        std::string f = file("storage", "file");
        int key = fgKey(c), z = c.geti("index", key);
        if (n == "imageex" && c.get("visible") == "false") { fgs.erase(key); return; }
        visual(c, [&] {
            Spr s = makeSprite(f, normPos(c.get("pos")), z);
            if (!s.t && !s.isFill) return;
            if (c.has("magnify") && !s.isFill) { float mg = c.getf("magnify", 1); s.w *= mg; s.h *= mg; }
            if ((c.has("left") || c.has("top")) && !s.isFill) {
                s.x = scrX(c.getf("left"), s); s.y = scrY(c.getf("top"), s);
            }
            if (c.has("opacity")) s.alpha = c.getf("opacity") / 255.f;
            if (s.isFill && s.alpha <= 0) return;
            s.fx = c.get("fliplr") == "true"; s.fy = c.get("flipud") == "true";
            if (auto old = fgs.find(key); old != fgs.end()) s.pos = old->second.pos;   // new picture, same layer (PC)
            fgs[key] = s;
        });
        return;
    }
    if (n == "chgfg") {
        std::string f = file("storage", "file");
        visual(c, [&] {
            // target: the index= / layer= slot, else the sprite of the same character (name up to its pose number,
            // e.g. 藤08c(中) -> 藤), else the first picture / character
            auto who = [](const std::string& nm) { size_t d = nm.find_first_of("0123456789"); return nm.substr(0, d); };
            std::map<int, Spr>::iterator it = fgs.end();
            if (c.has("index") || numeric(c.get("layer"))) it = fgs.find(fgKey(c));
            if (it == fgs.end()) for (auto q = fgs.begin(); q != fgs.end(); ++q) if (!q->second.isFill && !who(f).empty() && who(q->second.name) == who(f)) { it = q; break; }
            if (it == fgs.end()) for (auto q = fgs.begin(); q != fgs.end(); ++q) if (!q->second.isFill && q->second.pos.empty()) { it = q; break; }
            if (it == fgs.end()) for (auto q = fgs.begin(); q != fgs.end(); ++q) if (!q->second.pos.empty()) { it = q; break; }
            if (it == fgs.end()) return;
            Spr& o = it->second;
            Spr s = makeSprite(f, o.pos.empty() ? "center" : o.pos, o.z);
            s.pos = o.pos;
            if (o.pos.empty() || o.placed) { s.x = o.x + (o.w - s.w) / 2; s.y = o.y + o.h - s.h; s.placed = o.placed; }   // keep its spot
            o = s;
        });
        return;
    }
    if (n == "clfg") {
        // clfg: foreground pictures only; characters (tagged layers) stay, as before
        std::string p = c.get("pos"); bool one = (c.has("index") || numeric(c.get("layer"))) && p != "all"; int key = fgKey(c);
        visual(c, [&] {
            if (one) { fgs.erase(key); return; }
            for (auto q = fgs.begin(); q != fgs.end();) if (q->second.pos.empty()) q = fgs.erase(q); else ++q;
        });
        return;
    }
    if (n == "move" && (c.has("base") || c.has("affine"))) {
        // PC affine move: new layer from `base`, start state (px,py,deg,mag,opacity), then each
        // affine=(x,y,deg,zoom,opacity,cx,cy) group is a keyframe; empty fields keep the previous value.
        // Positions and the anchor are in 1280x720 units; segments share `time` evenly, `accel` eases the whole run.
        // without base= the move works on the layer found by storage= (it keeps that layer's draw order)
        int z = 2000 + c.geti("layer", 0) * 10, order = z;
        std::string img = c.get("base");
        if (img.empty()) { int f = fgFind(fgs, c); if (f >= 0) { z = f; order = fgs[f].z; } img = c.get("storage"); }
        Spr s = makeSprite(img, "center", order);
        if (!s.t) return;
        if (auto old = fgs.find(z); old != fgs.end()) s.pos = old->second.pos;
        const float k = Gfx::W / 1280.f;
        Move m; m.z = z; m.bw = s.w; m.bh = s.h;
        m.cx = c.getf("cx", s.w / k / 2) * k; m.cy = c.getf("cy", s.h / k / 2) * k;
        std::array<float, 5> cur{c.getf("px", 640) * k, c.getf("py", 360) * k, c.getf("deg", 0), c.getf("mag", 1), c.getf("opacity", 255) / 255.f};
        m.kf.push_back(cur);
        std::string a = c.get("affine");
        for (size_t p = a.find('('); p != std::string::npos; p = a.find('(', p + 1)) {
            size_t e = a.find(')', p); if (e == std::string::npos) break;
            auto f = split(a.substr(p + 1, e - p - 1), ",");
            for (int i = 0; i < 7 && i < (int)f.size(); i++) {
                if (trim(f[i]).empty()) continue;
                float v = (float)atof(f[i].c_str());
                if (i < 2) cur[i] = v * k; else if (i == 2) cur[2] = v; else if (i == 3) cur[3] = v; else if (i == 4) cur[4] = v / 255.f;
                else if (i == 5) m.cx = v * k; else m.cy = v * k;
            }
            m.kf.push_back(cur);
        }
        m.duration = std::max(0.f, c.getf("time", 0) / 1000.f);
        m.accel = c.getf("accel", 0);
        fgs[z] = s;
        moves.erase(std::remove_if(moves.begin(), moves.end(), [z](const Move& old) { return old.z == z; }), moves.end());
        moves.push_back(m);
        applyMove(moves.back(), m.duration > 0 ? 0.f : 1.f);
        if (m.duration <= 0) moves.pop_back();
        return;
    }
    if (n == "move" || n == "movefg") {
        // path=(x,y,opacity[,zoom])(...) keyframes (top-left, script units via scrX/scrY), or movefg left= top= opacity=
        int key = fgFind(fgs, c);
        if (key < 0) return;
        Spr& sp = fgs[key];
        const float k = Gfx::W / 1280.f;
        Move m; m.z = key; m.bw = sp.w; m.bh = sp.h; m.cx = m.cy = 0;
        std::array<float, 5> cur{sp.x, sp.y, sp.rot, 1.f, sp.alpha};
        std::string a = c.get("path");
        float zx = 0, zy = 0;   // path x,y are left/top; mx/my is the zoom centre inside the picture (patch00m 十一日目-18)
        if (!a.empty() && sp.t && sp.t->w > 0) {
            float sc = sp.w / sp.t->w;
            m.bw = (float)sp.t->w; m.bh = (float)sp.t->h;
            zx = c.getf("mx") * k; zy = c.getf("my") * k;
            m.cx = zx; m.cy = zy;
            cur = {sp.x + zx * sc, sp.y + zy * sc, sp.rot, sc, sp.alpha};
        }
        m.kf.push_back(cur);
        if (a.empty()) {
            if (c.has("left")) cur[0] = scrX(c.getf("left"), sp);
            if (c.has("top")) cur[1] = scrY(c.getf("top"), sp);
            if (c.has("opacity")) cur[4] = c.getf("opacity") / 255.f;
            m.kf.push_back(cur);
        } else for (size_t p = a.find('('); p != std::string::npos; p = a.find('(', p + 1)) {
            size_t e = a.find(')', p); if (e == std::string::npos) break;
            auto f = split(a.substr(p + 1, e - p - 1), ",");
            if (f.size() > 0 && !trim(f[0]).empty()) cur[0] = scrX((float)atof(f[0].c_str()), sp) + zx;
            if (f.size() > 1 && !trim(f[1]).empty()) cur[1] = scrY((float)atof(f[1].c_str()), sp) + zy;
            if (f.size() > 2 && !trim(f[2]).empty()) cur[4] = (float)atof(f[2].c_str()) / 255.f;
            if (f.size() > 3 && !trim(f[3]).empty()) cur[3] = (float)atof(f[3].c_str());
            m.kf.push_back(cur);
        }
        if (m.kf.size() < 2) return;
        m.duration = std::max(0.f, c.getf("time", 0) / 1000.f);
        m.accel = c.getf("accel", 0);
        moves.erase(std::remove_if(moves.begin(), moves.end(), [key](const Move& old) { return old.z == key; }), moves.end());
        if (m.duration <= 0) { applyMove(m, 1); return; }
        moves.push_back(m);
        return;
    }
    if (n == "stopmove") { moves.clear(); if (wait == WMove) wait = WNone; return; }
    if (n == "superpose") {
        overlay = makeSprite(c.get("storage"), "center", 9000);
        if (overlay.t) { overlay.w = Gfx::W; overlay.h = Gfx::H; overlay.x = overlay.y = 0; }
        overlay.alpha = c.getf("opacity", 255) / 255.f; overlay.fx = c.get("fliplr") == "true"; overlay.fy = c.get("flipud") == "true";
        overlayOn = overlay.t != nullptr; return;
    }
    if (n == "superpose_off") { overlayOn = false; return; }

    if (n == "date_title" && dateTitle(c)) return;
    if (effectCmd(n, c)) return;
    if (hazeCmd(n, c)) return;
    if (noiseCmd(n, c)) return;
    if (pastTime(n)) return;
    if (splineCmd(n, c)) return;
    if (heartCmd(n, c)) return;
    if (miscFxCmd(n, c)) return;

    // ---- transitions ----
    if (n == "delay") { std::string sp = c.get("speed", "user"); cpsOverride = sp == "user" || atoi(sp.c_str()) <= 0 ? 0 : 1000.f / atoi(sp.c_str()); return; }
    if (n == "locktextshowing") { lockReveal = true; return; }
    if (n == "noskipmode") { noSkip = c.geti("mode") != 0; if (noSkip) { skipMode = false; } return; }
    if (n == "clickskip") { clickSkipOff = c.get("enabled", "true") == "false"; return; }
    if (n == "transex_w") n = "transexT";
    if (n == "transex" || n == "trans" || n == "redraw" || n == "transexT") {
        if (n == "transexT") textOn = false;
        int t = c.geti("time", 500);
        if (frozen) { noiseTransition(); frozen = false; if (t > 0 && !skipping()) { setRule(c); transDur = t / 1000.f; transT = 0; wait = WTrans; } }
        return;
    }

    // ---- effects ----
    if (n == "quake" || n == "quakeT" || n == "shock" || n == "shockT") {
        if (skipping()) return;
        shakeT = c.geti("time", 500) / 1000.f; shakeH = c.getf("hmax", 10) * 1.5f; shakeV = c.getf("vmax", 10) * 1.5f;
        return;
    }
    if (n == "stopquake") { shakeT = 0; return; }

    // ---- known no-ops (bookkeeping, achievements, effects not yet implemented) ----
    static const char* ignored[] = {"download", "resetvoice", "rclick", "setframebufmode", "setnocameraresetmode", "selectroute",
        "loopmove", "displayedon", "setbgmnonstopmode",
        "sethollowmode", "setantiquakemode", "fixedframemode", "invisibleframe", "visibleframe", "condoff",
        "condoffT", "backlay", nullptr};
    for (const char** p = ignored; *p; p++) if (n == *p) return;
    if (unknown.insert(n).second) LOGI("unimplemented tag @%s (line %d)", n.c_str(), c.line);
}

// ======================================================================== frame
void Game::advance() {
    if (wait == WTrans) { transT = transDur; return; }
    if (lockReveal && wait == WReveal) return;   // the lock only holds an active reveal; never a click/page wait
    if (wait == WReveal || g_textbox.revealing()) { g_textbox.revealAll(); if (wait == WReveal) wait = WNone; return; }
    if (wait == WClick || wait == WPage) { notePage(); for (auto& m : pendingMsgs) gflags["_m:" + m] = 1; pendingMsgs.clear(); }
    if (wait == WClick) { wait = WNone; clicks++; logFlush(); lastVoice.clear(); g_textbox.markRead(); if (lrNewline) g_textbox.newline(); if (cfg.voiceCut) g_audio.stopVoice(); return; }
    if (wait == WPage) { wait = WNone; clicks++; pageFresh = true; logFlush(); pageLog = backlog.size(); lastVoice.clear(); g_textbox.clear(); g_textbox.setScale(1, false); g_textbox.setColor(0xFFFFFF, true); /* PC 0x1401c26e0 on page clear */ if (cfg.voiceCut) g_audio.stopVoice(); return; }
    if (wait == WTime && waitSkippable && !clickSkipOff) { wait = WNone; return; }
}

void Game::notePage() {
    if (!pageFresh || fc.name.empty() || !sceneFlags) return;
    pageFresh = false;
    // a rewind replays pages that are still listed: keep one mark per (scene, click)
    for (auto it = pageHist.rbegin(); it != pageHist.rend() && it->fcf == fc.name && it->node == node; ++it)
        if (it->clicks == clicks) return;
    pageHist.push_back({fc.name, node, clicks, sceneFlags});
    if (pageHist.size() > 1000) pageHist.erase(pageHist.begin(), pageHist.begin() + 200);
}
void Game::prevPage() {
    if (SDL_getenv("FSNR_RWDBG")) LOGI("prevPage: fc=%s sf=%d wait=%d mode=%d ui=%zu ff=%d movie=%d hist=%zu fresh=%d", fc.name.c_str(), (int)(bool)sceneFlags, (int)wait, (int)mode, ui.size(), ffTarget, (int)movie.active(), pageHist.size(), (int)pageFresh);
    // PC: back to the first line of the previous page (from anywhere on the current one), crossing scenes
    if ((mode != MPlay && mode != MChoice) || !ui.empty() || ffTarget >= 0 || movie.active() || staff.running) return;
    if (!pageFresh && !pageHist.empty()) pageHist.pop_back();        // the page on screen
    if (pageHist.empty()) return;
    PageMark m = pageHist.back(); pageHist.pop_back();               // re-noted when the replay stops on it
    LOGI("rewind: %s node %d click %d (%zu pages left) t=%.2f", m.fcf.c_str(), m.node, m.clicks, pageHist.size(), clockT);
    if (SDL_getenv("FSNR_RWDBG")) { std::string t; for (auto& x : pageHist) t += std::to_string(x.node) + ":" + std::to_string(x.clicks) + " "; LOGI("hist %s", t.c_str()); }
    skipMode = autoMode = false;
    flags = *m.flags;
    resetScene(true);
    mode = MPlay;
    ffTarget = m.clicks;      // before startFlow: a replay never asks "Skip this scene?"; 0 too: land on the first line
    startFlow(m.fcf, m.node);
}
void Game::rewindUpdate(float dt) {
    // hold = Fast Rewind: repeat while held (interval not measured on PC)
    if (!rewindHeld) { rewindT = 0; return; }
    rewindT += dt;
    if (rewindT >= 0.5f) { rewindT -= 0.15f; prevPage(); }
}
void Game::bootUpdate(float dt) {
    bootT += dt;
    if (bootOut < 0 && bootT >= 7.f) bootOut = bootT;
    if (bootOut >= 0 && bootT >= bootOut + 2.5f) bootDone();
}
void Game::bootDone() {
    bootT = bootOut = -1; bootTex.reset();
    // PC: until the prologue has been finished once (_sys_1st_boot / prologueflag), the game goes from the
    // logos straight into the prologue instead of the title
    playMovie("root/logomv_h", true, [this] {
        if (mode != MTitle || !ui.empty()) return;
        if (!prologueSeen()) newGame(); else titleBgm();
    });
}

bool Game::prologueSeen() const {
    if (gflags.count("_gallery")) return true;
    // saves from before the port tracked _gallery: any scene read outside the prologue
    for (auto it = gflags.lower_bound("_r:"); it != gflags.end() && startsWith(it->first, "_r:"); ++it)
        if (!startsWith(it->first, "_r:prologue")) return true;
    return false;
}
unsigned Game::gameClear() const {
    // PC 0x1400defe0: gameclear bit N is set when its g-flags are 1 (bits read by the title, 0x1402541a0)
    auto on = [this](const char* k) { auto it = gflags.find(k); return it != gflags.end() && it->second == 1; };
    unsigned b = 0;
    if (on("gセイバークリア")) b |= 1;                        // Fate
    if (on("g凛クリア") && on("g凛グッド")) b |= 2;              // UBW, Sunny Day
    if (on("g凛クリア") && on("g凛トゥルー")) b |= 4;            // UBW, Brilliant Years
    if (on("g桜クリア") && on("g桜トゥルー")) b |= 8;            // HF, True
    if (on("g桜クリア") && on("g桜ノーマル")) b |= 16;           // HF, Normal
    return b;
}
void Game::newGame() {
    // PC SubFrameStory (0x140099743): no prologueflag -> prologue-00.ks; otherwise the story starts at
    // scenario_saber[0] (Fate day 1) for every route value @selectroute stored (FUN_1401b4c90 cases 0-2)
    g_audio.stopBgm(500); flags.clear(); g_textbox.clear(); setBg("black", true);
    startFlow(prologueSeen() ? "セイバールート一日目" : "prologue");
}
void Game::prologueEnd() {
    // PC FUN_1400f75a0 on leaving prologue.fcf: prologueflag (gallery) + achievement 6 + save, then back to the
    // title (it only goes on to the next chart for an @wv exit, which no script uses). prologue-00.ks ends
    // with @playmovie op01 (shown once, like every op movie)
    gflags["_gallery"] = 1;
    achUnlock("achievement_0006");
    stack.clear(); msgq.clear(); wait = WNone; g_textbox.clear();
    bool play = !gflags.count("mv:op01") && !skipping();
    gflags["mv:op01"] = 1;
    saveGlobal();
    if (!play) { endToTitle(); return; }
    g_audio.stopAll();
#if defined(__ANDROID__) || defined(__vita__)
    const char* q = "";
#else
    const char* q = "h";
#endif
    std::string stem = "root/data/opv/op01";
    if (g_vfs.exists(stem + q + ".ogv")) stem += q;
    playMovie(stem, true, [this] { endToTitle(); });
}
void Game::bootDraw() {
    float a = std::min(1.f, bootT / 1.5f);
    if (bootOut >= 0) a = std::max(0.f, 1.f - (bootT - bootOut) / 1.5f);
    g_gfx.fillRect(0, 0, Gfx::W, Gfx::H, SDL_Color{0, 0, 0, 255});
    if (bootTex && a > 0) g_gfx.draw(*bootTex, 0, 0, Gfx::W, Gfx::H, a);
}

void Game::playMovie(const std::string& stem, bool canSkip, std::function<void()> done) {
    if (!movie.open(stem)) { if (done) done(); return; }
    movieArmed = false;   // the tap that started it (its finger-up arrives after the mouse-up) must not skip it
    movieSkip = canSkip; movieDone = std::move(done);
}
void Game::endMovie() {
    movie.close();
    auto d = std::move(movieDone); movieDone = nullptr;
    if (wait == WMovie) wait = WNone;
    if (d) d();
}

void Game::update(float dt) {
    clockT += dt;
    if (fingers == 1 && maxFingers == 1 && !tMoved && mode == MPlay && ui.empty() && !winHidden) {
        tHeld += dt;
        if (tHeld > 0.45f) {
            if (!tEdge) touchFF = true;                       // hold: fast-forward (read text only)
            else if (!rewindHeld) { rewindHeld = true; rewindT = 0; prevPage(); }   // left-edge hold: fast rewind
        }
    } else if (fingers == 0) touchFF = false;
    petalsUpdate(dt);
    g_audio.tick(dt);
    if (staff.running) {
        staff.t += skipping() ? dt * 8 : dt;
        if (staff.t >= staff.dur) { staff.running = false; if (wait == WStaff) wait = WNone; }
    }
    toastUpdate(dt);
    rewindUpdate(dt);
    if (bootT >= 0) { bootUpdate(dt); return; }
    if (movie.active()) { if (!movie.update(dt)) endMovie(); return; }
    if (!ui.empty()) {
        uiUpdate(dt);
        if (mode == MTitle && titleUIok) titleUI.update(dt);
        if (!ui.empty()) return;          // the game is paused under menus
    }
    if (ffTarget >= 0 && mode == MPlay) {
        // replay the scene up to the saved click (everything instant, no voices / SE)
        for (int k = 0; k < 4000 && ffTarget >= 0 && mode == MPlay; k++) {
            if (wait == WReveal) { g_textbox.revealAll(); wait = WNone; }
            if (wait == WTrans) { transT = transDur; transDur = 0; wait = WNone; }
            if (wait == WTime || wait == WMove) wait = WNone;
            if (spline.on) spline.t = spline.dur;
            heart.on = false; flash.on = false; if (warp.kind != Warp::None) warpEnd();
            if (wait == WClick || wait == WPage) {
                notePage();
                if (clicks >= ffTarget) { ffTarget = -1; ffBgmApply(); LOGI("replay: landed on click %d (t=%.2f)", clicks, clockT); if (!lastVoice.empty()) g_audio.playVoice(lastVoice); break; }
                advance();
            }
            run();
        }
        for (auto& m : moves) m.elapsed = m.duration;
        if (ffTarget >= 0 && SDL_getenv("FSNR_RWDBG")) LOGI("replay: stalled t=%.2f wait=%d clicks=%d", clockT, (int)wait, clicks);
    }
    if (mode == MTitle && titleUIok) {
        titleUI.update(dt);
        auto t = titleUI.widget(titleW);
        if (titlePressed && !titleMenuUp && t && !t->playing && t->stoppedAt == "title_stop") { showTitleMenu(); }   // PC keeps the logo up (title_stop pose) while the menu is shown
    }
    if (mode == MTitle && titleUIok) attractUpdate(dt);
    textAlpha += (textOn ? 1 : -1) * dt * 6; textAlpha = std::clamp(textAlpha, 0.f, 1.f);
    if (shakeT > 0) shakeT -= dt;
    if (talkT < 1) talkT += dt / 0.2f;
    if (flickT < flickDur) flickT += dt;
    if (noise.onceT >= 0) { noise.onceT -= dt; if (noise.onceT < 0) noise.on = false; }
    hazeUpdate(dt);
    cardUpdate(dt);
    ctlUpdate(dt);
    splineUpdate(dt);
    heartUpdate(dt);
    if (warp.kind != Warp::None) { warp.t += skipping() ? 1e9f : dt; if (warp.t >= warp.dur) warpEnd(); }
    if (flash.on) { flash.t += dt; if (flash.t >= flash.dur * flash.count) { flash.on = false; if (wait == WMove && !waitingFx()) wait = WNone; } }
    if (dashDur > 0) { dashT += dt; if (dashT >= dashDur) { dashDur = 0; } }
    for (auto it = moves.begin(); it != moves.end();) {
        auto fg = fgs.find(it->z);
        if (fg == fgs.end()) { it = moves.erase(it); continue; }
        it->elapsed += dt;
        float p = std::min(1.f, it->elapsed / it->duration);
        // KAG accel: >0 starts slow (ease-in), <0 ends slow (ease-out), magnitude = exponent
        if (it->accel > 0) p = std::pow(p, it->accel);
        else if (it->accel < 0) p = 1 - std::pow(1 - p, -it->accel);
        if (!it->kf.empty()) applyMove(*it, p);
        else {
            fg->second.x = it->x0 + (it->x1 - it->x0) * p;
            fg->second.y = it->y0 + (it->y1 - it->y0) * p;
            fg->second.alpha = it->a0 + (it->a1 - it->a0) * p;
        }
        if (p >= 1.f) it = moves.erase(it); else ++it;
    }
    {   // Lower BGM while voices play (config)
        float d = cfg.bgmDuck && g_audio.voicePlaying() ? 0.55f : 1.f;
        if (d != g_audio.duck) { g_audio.duck = d; g_audio.applyVolumes(); }
    }
    if (mode != MPlay) return;

    if (wait == WTrans) { transT += dt * (skipping() ? 8 : 1); if (transT >= transDur) { transDur = 0; wait = WNone; } }
    if (wait == WTime) { waitT -= dt * (skipping() ? 8 : 1); if (waitT <= 0) wait = WNone; }
    if (wait == WMove && !waitingFx()) wait = WNone;
    if (wait == WReveal) { g_textbox.update(dt, skipping() ? 100000 : cpsOverride > 0 ? cpsOverride : lineRead() ? (cfg.readMs > 0 ? 1000.f / cfg.readMs : 100000.f) : cps); if (!g_textbox.revealing()) { wait = WNone; lockReveal = false; } }
    // PC default: Skip only runs through scenes already read (config: Text Fast Forward)
    if (skipMode && !cfg.skipAll && !lineRead() && !SDL_getenv("FSNR_SKIP")) skipMode = false;
    if (wait == WClick || wait == WPage) {
        notePage();
        if (skipping()) {
#ifdef NDEBUG   // release build only: cap player skip (one line per frame was too fast); test runs keep full speed
            static float skipCredit = 0; static const bool fast = SDL_getenv("FSNR_SKIP") != nullptr;
            skipCredit += kSkipPerFrame;
            if (fast || skipCredit >= 1.f) { skipCredit -= 1.f; advance(); }
#else
            advance();
#endif
            static int skipN = 0; static Uint64 skipT0 = 0;   // logcat: measured skip speed
            Uint64 now = SDL_GetTicks64();
            if (now - skipT0 > 3000) { skipT0 = now; skipN = 0; }
            if (++skipN == 1) {} else if (now - skipT0 >= 2000) { LOGI("skip rate %.1f lines/s", skipN * 1000.f / (now - skipT0)); skipT0 = now; skipN = 0; }
        }
        else if (demoP > 0) { autoT += dt; if (autoT > (wait == WPage ? demoP : demoL)) advance(); }
        else if (autoMode && !(cfg.voiceWait && g_audio.voicePlaying())) {
            autoT += dt;
            if (autoT * (autoSpeed == 3 ? 2.f : autoSpeed == 2 ? 1.3f : 1.f) > (wait == WPage ? cfg.autoPage : cfg.autoLine)) advance();
        }
    }
    run();
}

void Game::compose(TexPtr target) {
    composeFx(target);
    if (petals.on) { g_gfx.setTarget(target); petalsDraw(); g_gfx.setTarget(nullptr); }
    if (flash.on) {                             // flushcombo white layer above the scene
        float f = std::fmod(flash.t, flash.dur) / flash.dur;
        if (!flash.inOnly) f = f <= 0.5f ? f * 2 : (1 - f) * 2;
        g_gfx.setTarget(target);
        g_gfx.fillRectF(0, 0, Gfx::W, Gfx::H, Rgba{1, 1, 1, std::clamp(flash.op * f, 0.f, 1.f)});
        g_gfx.setTarget(nullptr);
    }
}

void Game::composeFx(TexPtr target) {
    bool tr = spline.on && spline.trail < 0.999f;
    if (!tr) trailFresh = true;
    float hp = heartPulse();
    bool wp = warp.kind != Warp::None;
    if (!noise.on && !tr && hp <= 0 && !wp) { composeScene(target); return; }
    if (!noiseTmp) noiseTmp = g_gfx.makeTarget();
    composeScene(noiseTmp);
    const SDL_FRect full{0, 0, (float)Gfx::W, (float)Gfx::H};
    TexPtr src = noiseTmp;
    if (tr) {                                   // motion trail: new frame over the accumulated one
        if (!trailAcc) trailAcc = g_gfx.makeTarget();
        g_gfx.setTarget(trailAcc);
        g_gfx.draw(*noiseTmp, 0, 0, Gfx::W, Gfx::H, trailFresh ? 1.f : trailA);
        trailFresh = false; src = trailAcc;
    }
    if (wp) warpDraw(src);
    if (hp > 0) {                               // heartbeat: tinted, enlarged copy over the scene
        if (!heartTmp) heartTmp = g_gfx.makeTarget();
        g_gfx.setTarget(heartTmp);
        g_gfx.clear(0, 0, 0, 1);
        g_gfx.draw(*src, 0, 0, Gfx::W, Gfx::H, 1.f);
        float sc = 1 + hp * 0.05f, w = Gfx::W * sc, h = Gfx::H * sc;
        float m[16] = {0.498f, 0, 0, 0,  0, 0.498f, 0, 0,  0, 0, 0.498f, 0,  0, 0, 0, 1};
        float off[4] = {heart.r * 0.502f, heart.g * 0.502f, heart.b * 0.502f, 0};
        g_gfx.drawMatrix(*src, {(Gfx::W - w) / 2, (Gfx::H - h) / 2, w, h}, m, off, 1, hp * 128.f / 255.f);
        src = heartTmp;
    }
    g_gfx.setTarget(target);
    if (noise.on) g_gfx.drawNoise(*src, full, noise.op, noise.dodge, noise.mono, 1280, 720);
    else { g_gfx.clear(0, 0, 0, 1); g_gfx.draw(*src, 0, 0, Gfx::W, Gfx::H, 1.f); }
    g_gfx.setTarget(nullptr);
}

void Game::composeScene(TexPtr target) {
    // layers -> (A) ; whole-screen smudge -> (B) ; colour filter -> target
    bool smWhole = smudge > 0 && !smudgeBack, smBack = smudge > 0 && smudgeBack, filt = filterActive();
    bool post = smWhole || filt;
    if ((post || smBack) && !filterTmp) { filterTmp = g_gfx.makeTarget(); filterTmp2 = g_gfx.makeTarget(); }
    const SDL_FRect full{0, 0, (float)Gfx::W, (float)Gfx::H};
    TexPtr layers = post ? filterTmp : target;
    bool hazeAll = haze.on && haze.target == "all" && haze.p.per > 0;
    TexPtr finalTarget = target;
    if (hazeAll) {
        if (!hazeTmp) hazeTmp = g_gfx.makeTarget();
        target = hazeTmp;
        if (!post) layers = target;
    }
    auto drawSpr = [this](const Spr& s, bool isBase = false) {
        if (s.isFill) { SDL_Color c = s.fill; c.a = (Uint8)(s.alpha * 255); g_gfx.fillRect(0, 0, Gfx::W, Gfx::H, c); }
        else if (s.t && hazeHits(s, isBase)) {
            HazeParams h = haze.p;   // amplitudes are in the original 800x600 screen units
            h.scaleW = (1.f / 800.f) * (Gfx::W / std::max(1.f, s.w)); h.scaleH = (1.f / 600.f) * (Gfx::H / std::max(1.f, s.h));
            g_gfx.drawHaze(*s.t, {s.x, s.y, s.w, s.h}, h, s.alpha, s.fx, s.fy);
        }
        else if (s.t && s.rot != 0)
            g_gfx.drawEx(*s.t, nullptr, {s.x, s.y, s.w, s.h}, Rgba{1, 1, 1, s.alpha}, Blend::Alpha, s.fx, s.fy,
                         s.rot * 3.14159265f / 180.f, s.x + s.w / 2, s.y + s.h / 2);
        else if (s.t) g_gfx.draw(*s.t, s.x, s.y, s.w, s.h, s.alpha, s.fx, s.fy);
    };
    // background (dash = zoom about a focal point); range=back smudge blurs only this layer
    g_gfx.setTarget(smBack ? filterTmp2 : layers);
    g_gfx.clear(0, 0, 0, 1);
    if (bg.isFill || !bg.t) drawSpr(bg, true);
    else {
        float m = dashDur > 0 ? bgMag0 + (bgMag - bgMag0) * std::min(1.f, dashT / dashDur) : bgMag;
        float bgFx = this->bgFx, bgFy = this->bgFy;
        splineAt(bgFx, bgFy, m);
        Spr b = bg;
        b.w *= m; b.h *= m; b.x = bgFx - (bgFx - bg.x) * m; b.y = bgFy - (bgFy - bg.y) * m;
        if (m != 1) { b.x = std::min(0.f, std::max(Gfx::W - b.w, b.x)); b.y = std::min(0.f, std::max(Gfx::H - b.h, b.y)); }
        // the PC tones the background with the same KAGColorConfig condition (night bgs are stored neutral grey;
        // o廃墟外観-(深夜) on PC fits mul 0.74/0.8/1 + col, セイバールート十一日目-18)
        if (tintOn && b.t && !b.isFill && b.rot == 0 && !hazeHits(b, true)) g_gfx.drawMatrix(*b.t, {b.x, b.y, b.w, b.h}, tintM, tintOff, 1, b.alpha, b.fx, b.fy);
        else drawSpr(b, true);
    }
    if (smBack) { g_gfx.setTarget(layers); g_gfx.clear(0, 0, 0, 1); g_gfx.drawBlur(*filterTmp2, full, smudge, 1); }
    std::vector<const Spr*> all;
    for (auto& kv : fgs) all.push_back(&kv.second);
    std::stable_sort(all.begin(), all.end(), [](const Spr* a, const Spr* b) { return a->z < b->z; });
    for (auto* s : all) {
        // character sprites placed by left=/top= have no pos but are toned too (their names end in (中)/(遠)/(近))
        auto sfx = [&](const char* t) { return s->name.size() >= strlen(t) && s->name.compare(s->name.size() - strlen(t), strlen(t), t) == 0; };
        bool isChar = !s->pos.empty() || sfx("(中)") || sfx("(遠)") || sfx("(近)");
        if (!lquakeName.empty() && s->name == lquakeName) {
            Spr j = *s; j.x += (float)((rand() % 2001) - 1000) / 1000.f * lqH; j.y += (float)((rand() % 2001) - 1000) / 1000.f * lqV;
            if (isChar && tintOn && j.t && !j.isFill) g_gfx.drawMatrix(*j.t, {j.x, j.y, j.w, j.h}, tintM, tintOff, 1, j.alpha, j.fx, j.fy);
            else drawSpr(j);
            continue;
        }
        if (isChar && tintOn && s->t && !s->isFill) g_gfx.drawMatrix(*s->t, {s->x, s->y, s->w, s->h}, tintM, tintOff, 1, s->alpha, s->fx, s->fy);
        else drawSpr(*s);
    }
    if (overlayOn) drawSpr(overlay);
    staffDraw();
    if (cinesco) {                            // 2.35:1 letterbox bars
        g_gfx.fillRectF(0, 0, Gfx::W, 132, Rgba{0, 0, 0, 1}, Blend::None);
        g_gfx.fillRectF(0, Gfx::H - 132, Gfx::W, 132, Rgba{0, 0, 0, 1}, Blend::None);
    }
    if (post) {
        TexPtr src = filterTmp;
        if (smWhole) {
            TexPtr dst = filt ? filterTmp2 : target;
            g_gfx.setTarget(dst); g_gfx.clear(0, 0, 0, 1);
            g_gfx.drawBlur(*src, full, smudge, 1);
            src = dst;
        }
        if (filt) {
            float m[16], off[4]; filterMatrix(m, off);
            g_gfx.setTarget(target); g_gfx.clear(0, 0, 0, 1);
            g_gfx.drawMatrix(*src, full, m, off, 1, 1);
        }
    }
    if (hazeAll) {
        HazeParams h = haze.p; h.scaleW = 1.f / 800.f; h.scaleH = 1.f / 600.f;
        g_gfx.setTarget(finalTarget); g_gfx.clear(0, 0, 0, 1);
        g_gfx.drawHaze(*hazeTmp, full, h);
    }
    g_gfx.setTarget(nullptr);
}

// ------------------------------------------------------------------ haze
// Tag parameters as parsed by the PC build (KAGLayer.cpp): waves/lwaves=(freq,phase,amp)... up to 3 each
// (default waves=(1,0,10), no lwaves), upper/center/lower + *pow power band in 600-line units, speed = period in ms
// (4096), cycle = lines per wave period (600), intime = fade-in ms (800); mode=1 doubles the speed and packs 5x
// the waves, mode=2 packs 2.5x.  The per-frame phase is 2pi * frac(t / period).
bool Game::hazeCmd(const std::string& n, const Cmd& c) {
    std::string l = n; for (auto& ch : l) ch = (char)tolower((unsigned char)ch);
    if (l == "hazetrans") {   // the haze page swap is an ordinary transition here
        int t = c.geti("time", 500);
        if (frozen) { frozen = false; if (t > 0 && !skipping()) { setRule(c); transDur = t / 1000.f; transT = 0; wait = WTrans; } }
        return true;
    }
    if (l == "stophaze" || l == "clearhaze") {
        int t = l == "stophaze" ? c.geti("time", 0) : 0;
        if (t > 0 && haze.on && !skipping()) { haze.out = true; haze.outMs = (float)t; }
        else { haze.on = false; haze.p.per = 0; }
        return true;
    }
    if (l == "haze_back" || l == "retainhaze" || l == "nohaze_next" || l == "whaze") return true;   // page bookkeeping
    if (l != "haze") return false;
    if (c.get("page") == "back" && !frozen) { snapshot(); frozen = true; }
    Haze h;
    std::string layer = c.get("layer"), st = c.get("storage");
    h.target = layer.empty() || layer == "base" ? (st.empty() ? "base" : st) : layer == "all" ? "all" : layer;
    if (!layer.empty() && layer[0] == '&') h.target = "base";
    auto triples = [&](const char* key, float (*dst)[3], int& count, bool def) {
        std::string v = c.get(key);
        if (v.empty()) { count = def ? 1 : 0; if (def) { dst[0][0] = 1; dst[0][1] = 0; dst[0][2] = 10; } return; }
        std::vector<float> nums; std::string cur;
        for (char ch : v + ",") {
            if (ch == '(' || ch == ')' || ch == ' ' || ch == ',') { if (!cur.empty()) nums.push_back((float)atof(cur.c_str())); cur.clear(); }
            else cur += ch;
        }
        count = std::min(3, (int)nums.size() / 3);
        for (int i = 0; i < count; i++) for (int k = 0; k < 3; k++) dst[i][k] = nums[i * 3 + k];
    };
    triples("waves", h.p.waves, h.p.waveCount, true);
    triples("lwaves", h.p.lwaves, h.p.lwaveCount, false);
    h.p.upper = c.has("upper") ? c.getf("upper", 0) / 600.f : -1;
    h.p.center = c.has("center") ? c.getf("center", 0) / 600.f : -1;
    h.p.lower = c.has("lower") ? c.getf("lower", 0) / 600.f : -1;
    h.p.upperPow = c.getf("upperpow", 1); h.p.centerPow = c.getf("centerpow", 1); h.p.lowerPow = c.getf("lowerpow", 1);
    h.periodMs = std::max(1.f, c.getf("speed", 4096));
    float cyc = 2 * 3.14159265f * 600.f / std::max(1.f, c.getf("cycle", 600));
    int mode = c.geti("mode", 0);
    if (mode == 1) { h.periodMs /= 2; cyc *= 5; } else if (mode == 2) cyc *= 2.5f;
    h.p.cycle = cyc;
    h.inMs = (float)c.geti("intime", 800);
    h.on = true; h.p.per = h.inMs > 0 ? 0 : 1;
    h.ms = haze.on ? haze.ms : 0;
    haze = h;
    return true;
}

bool Game::hazeHits(const Spr& s, bool isBase) const {
    if (!haze.on || haze.p.per <= 0 || haze.target == "all") return false;
    if (isBase) return haze.target == "base" || haze.target == s.name;
    return haze.target == s.name;
}

void Game::hazeUpdate(float dt) {
    if (!haze.on) return;
    haze.ms += dt * 1000.0;
    double f = haze.ms / haze.periodMs;
    haze.p.theta = (float)((f - std::floor(f)) * 2 * 3.14159265358979);
    if (haze.out) {
        haze.p.per -= dt * 1000.f / std::max(1.f, haze.outMs);
        if (haze.p.per <= 0) { haze.on = false; haze.out = false; haze.p.per = 0; }
    } else if (haze.p.per < 1) haze.p.per = std::min(1.f, haze.p.per + dt * 1000.f / std::max(1.f, haze.inMs));
}

// colour filter = cond * contrast * darken, as one affine colour matrix
void Game::filterMatrix(float m[16], float off[4]) const {
    auto ident = [](float* M, float* O) { for (int i = 0; i < 16; i++) M[i] = i % 5 == 0; for (int i = 0; i < 4; i++) O[i] = 0; };
    ident(m, off);
    auto apply = [&](const float* M2, const float* O2) {   // (m,off) = M2 * (m,off) + O2
        float r[16], o[4];
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) { r[i * 4 + j] = 0; for (int k = 0; k < 4; k++) r[i * 4 + j] += M2[i * 4 + k] * m[k * 4 + j]; }
            o[i] = O2[i]; for (int k = 0; k < 4; k++) o[i] += M2[i * 4 + k] * off[k];
        }
        memcpy(m, r, sizeof r); memcpy(off, o, sizeof o);
    };
    const float L[3] = {0.299f, 0.587f, 0.114f};
    auto lumTint = [&](float tr, float tg, float tb, float ar, float ag, float ab) {
        float M[16] = {0}, O[4] = {ar, ag, ab, 0};
        float t[3] = {tr, tg, tb};
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) M[i * 4 + j] = L[j] * t[i];
        M[15] = 1; apply(M, O);
    };
    switch (cond) {
    case CMono: lumTint(1, 1, 1, 0, 0, 0); break;
    case CSepia: lumTint(0.94f, 0.78f, 0.56f, 0.07f, 0.04f, 0.02f); break;
    case CRed: lumTint(1.0f, 0.18f, 0.16f, 0.12f, 0, 0); break;
    case CBlue: lumTint(0.2f, 0.35f, 1.0f, 0, 0.02f, 0.10f); break;
    case CGreen: lumTint(0.2f, 1.0f, 0.3f, 0, 0.08f, 0); break;
    case CNega: { float M[16] = {-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1}, O[4] = {1, 1, 1, 0}; apply(M, O); break; }
    default: break;
    }
    if (contrast > 0) {
        float k = 1 + contrast / 255.f;
        float M[16] = {k, 0, 0, 0, 0, k, 0, 0, 0, 0, k, 0, 0, 0, 0, 1}, O[4] = {0.5f - 0.5f * k, 0.5f - 0.5f * k, 0.5f - 0.5f * k, 0};
        apply(M, O);
    }
    if (darken > 0) {
        float k = std::max(0.f, 1 - darken / 255.f);
        float M[16] = {k, 0, 0, 0, 0, k, 0, 0, 0, 0, k, 0, 0, 0, 0, 1}, O[4] = {0, 0, 0, 0};
        apply(M, O);
    }
}

// Screen-filter commands.  Non-T forms change the back page (shown by the next transition);
// T forms run their own transition (method/rule/time).
bool Game::effectCmd(const std::string& n, const Cmd& c) {
    std::string b = endsWith(n, "T") ? n.substr(0, n.size() - 1) : n;
    bool T = b != n;
    auto change = [&](const std::function<void()>& f) {
        if (T) visual(c, f, 0);
        else if (c.has("time")) visual(c, f, 0);
        else { snapshot(); frozen = true; f(); }
    };
    static const std::pair<const char*, Cond> conds[] = {{"monocro", CMono}, {"sepia", CSepia}, {"nega", CNega},
                                                         {"red", CRed}, {"blue", CBlue}, {"green", CGreen}};
    for (auto& cc : conds) if (b == cc.first) { Cond v = cc.second; change([this, v] { cond = v; }); return true; }
    if (b == "condoff") { change([this] { cond = CNone; }); return true; }
    if (b == "contrast") { float l = c.getf("level", 127); change([this, l] { contrast = l; }); return true; }
    if (b == "contrastoff") { change([this] { contrast = 0; }); return true; }
    if (b == "darken") { float l = c.getf("level", 128); change([this, l] { darken = l; }); return true; }
    if (b == "darkenoff") { change([this] { darken = 0; }); return true; }
    if (b == "smudge") { float l = c.getf("level", 10); bool bk = c.get("range") == "back"; change([this, l, bk] { smudge = l; smudgeBack = bk; }); return true; }
    if (b == "smudgeoff") { change([this] { smudge = 0; }); return true; }
    if (b == "cinesco_off") { change([this] { cinesco = false; cinescoKeep = false; }); return true; }
    if (b == "cinesco") { if (!frozen) { snapshot(); frozen = true; } cinesco = true; cinescoKeep = true; return true; }
    if (n == "flickerT" || n == "flicker") {
        flickDur = c.getf("time", 300) / 1000.f; flickCount = std::max(1, c.geti("count", 1)); flickT = 0;
        if (n == "flickerT" && !skipping()) { waitT = flickDur; waitSkippable = true; wait = WTime; }
        return true;
    }
    return false;
}

void Game::drawMenu(const std::vector<std::string>& items, int sel, float y0) {
    itemRects.clear();
    float y = y0;
    for (size_t i = 0; i < items.size(); i++) {
        TexPtr t = g_textbox.label(items[i], 46);
        int w = std::max(700, t ? t->w + 120 : 700), h = 84;
        SDL_Rect r{(Gfx::W - w) / 2, (int)y, w, h};
        bool on = (int)i == sel;
        g_gfx.fillRect(r.x, r.y, r.w, r.h, on ? SDL_Color{150, 30, 40, 220} : SDL_Color{10, 10, 20, 190});
        g_gfx.fillRect(r.x, r.y, r.w, 2, {200, 180, 140, 255}); g_gfx.fillRect(r.x, r.y + r.h - 2, r.w, 2, {200, 180, 140, 255});
        if (t) g_gfx.draw(*t, (float)(Gfx::W - t->w) / 2, y + (h - t->h) / 2.f, (float)t->w, (float)t->h);
        itemRects.push_back(r);
        y += h + 16;
    }
}

int Game::hit(int x, int y) const {
    for (size_t i = 0; i < itemRects.size(); i++) { const SDL_Rect& r = itemRects[i]; if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) return (int)i; }
    return -1;
}

void Game::render() {
    g_gfx.beginFrame();
    if (bootT >= 0) { bootDraw(); return; }
    if (movie.active()) { movie.draw(); return; }
    if (mode == MTitle && titleUIok) {
        titleUI.draw();
        if (titleSettings) { g_gfx.fillRect(0, 0, Gfx::W, Gfx::H, {0, 0, 0, 150}); drawMenu(menuItems, menuSel, 320); }
        uiDraw(); toastDraw();
        return;
    }
    if (mode == MTitle || mode == MEnd) {
        TexPtr t = g_textbox.label("Fate/stay night", 120, {235, 225, 205, 255});
        if (t) g_gfx.draw(*t, (Gfx::W - t->w) / 2.f, 90, (float)t->w, (float)t->h);
        TexPtr s = g_textbox.label(mode == MEnd ? "- END -" : "REMASTERED  ·  native port", 40, {180, 160, 130, 255});
        if (s) g_gfx.draw(*s, (Gfx::W - s->w) / 2.f, 90.f + (t ? t->h : 120) + 10, (float)s->w, (float)s->h);
        if (mode == MTitle) drawMenu(menuItems, menuSel, 400);
        return;
    }
    if (!frozen) compose(frameA);
    float ox = 0, oy = 0;
    if (shakeT > 0) { ox = (float)((rand() % 2001) - 1000) / 1000.f * shakeH; oy = (float)((rand() % 2001) - 1000) / 1000.f * shakeV; }
    Tex& shown = frozen ? *frameB : *frameA;
    g_gfx.draw(shown, ox, oy, Gfx::W, Gfx::H);
    if (!frozen && transDur > 0 && transT < transDur) {
        if (rule) drawRuleTransition(ox, oy);
        else g_gfx.draw(*frameB, ox, oy, Gfx::W, Gfx::H, 1.f - transT / transDur);
    }
    if (flickT < flickDur && flickDur > 0) {   // @flicker: `count` white flashes over `time`
        float ph = flickT / flickDur * flickCount;
        float a = std::sin((ph - std::floor(ph)) * 3.14159265f);
        g_gfx.fillRectF(0, 0, Gfx::W, Gfx::H, Rgba{1, 1, 1, a * 0.85f});
    }

    cardDraw();
    if (wantThumb) { wantThumb = false; captureThumb(); }
    // autosave slot: written once the new scene shows its first page, so thumbnail and excerpt mean something
    if (pendingAuto && ui.empty() && mode == MPlay && (wait == WClick || wait == WPage) && !skipping()) {
        pendingAuto = false; auto keep = thumb; captureThumb(); saveSlot(kAutoSlot); thumb = keep;
    }
    float ta = textAlpha * (mode == MMenu ? 0.3f : 1.f) * (winHidden ? 0.f : 1.f);
    if (ta > 0 && !g_textbox.empty() && ui.empty()) {
        // interlude narration has its own (lighter, full-screen) window layer
        const TexPtr& win = interlude ? textBgInter : textBg;
        if (g_textbox.style() == TextStyle::Tiger && (talkBg || talkPrev)) {
            float f = std::clamp(talkT, 0.f, 1.f);
            if (talkPrev && f < 1) g_gfx.draw(*talkPrev, 40, 642, (float)talkPrev->w, (float)talkPrev->h, ta * (1 - f));
            if (talkBg) g_gfx.draw(*talkBg, 40, 642, (float)talkBg->w, (float)talkBg->h, ta * f);
        }
        else if (win) g_gfx.draw(*win, 0, 0, Gfx::W, Gfx::H, ta * winAlpha);
        else g_gfx.fillRect(0, 0, Gfx::W, Gfx::H, {0, 0, 0, (Uint8)(150 * ta)});
        g_textbox.draw(ta, wait == WClick ? 1 : wait == WPage ? 2 : 0);
    }
    if (mode == MChoice && ui.empty()) {   // fallback only: the select_h screen normally covers this
        g_gfx.fillRect(0, 0, Gfx::W, Gfx::H, {0, 0, 0, 120});
        std::vector<std::string> items;
        for (auto& ch : choiceList) items.push_back(resolve(ch.second));
        drawMenu(items, hover, (Gfx::H - (float)items.size() * 100) / 2);
    }
    if (mode == MMenu) { g_gfx.fillRect(0, 0, Gfx::W, Gfx::H, {0, 0, 0, 150}); drawMenu(menuItems, menuSel, 220); }
    if (ffTarget >= 0) g_gfx.fillRect(0, 0, Gfx::W, Gfx::H, {0, 0, 0, 255});
    else if (ui.empty() && ctlW && ctlW->visible) { storyUI.drawAt(*ctlW, 0, 0); }
    uiDraw(); toastDraw();
}

// ======================================================================== menus / input
void Game::showTitleMenu() {
    titleMenuUp = true;
    // PC 0x140253f60 -> [obj+0x44]: all 5 endings (or sys+0xe9) -> 6 with a save / 7 without (Last Episode);
    // else with a save -> 5 if the gallery is open (sys+0xe8, set on leaving prologue.fcf) else 4;
    // without a save -> 2 if the gallery is open else 1
    // with a save but only prologue saves -> 3 (Load/New Game/Gallery/Config/Exit, focus on New Game: +0x56)
    bool outside = false;
    bool sv = hasSave(&outside), gal = prologueSeen(), lastep = gflags.count("saw_lastepisode"), last = allClear() || lastep;
    int idx = last ? (sv ? 6 : 7) : sv ? (!gal ? 4 : outside ? 5 : 3) : (gal ? 2 : 1);
    // default focus (FUN_140255b..): {-, newgame, newgame, load, continue, continue, lastepisode, lastepisode};
    // menu 3 -> newgame; once the Last Episode was seen -> continue, else newgame
    static const char* focusTag[8] = {"btn_press", "btn_newgame", "btn_newgame", "btn_load", "btn_continue", "btn_continue", "btn_lastepisode", "btn_lastepisode"};
    std::string want = idx == 3 ? "btn_newgame" : focusTag[idx];
    std::string menu = "menu_" + std::to_string(idx) + "_1";
    for (auto& w : titleUI.widgets) if (w->name.rfind("menu_", 0) == 0) w->visible = w->name == menu;
    if (auto m = titleUI.widget(menu)) {
        if (m->hasLabel("in_start")) m->play("in_start");
        // only the focused button shows its flare (PC)
        gut::Node* first = nullptr;
        std::function<void(gut::Node&)> f = [&](gut::Node& q) {
            if (startsWith(q.tag, "btn_") && !q.action.empty()) {
                if (gut::Node* fo = q.find("focus")) if (fo != &q) fo->visible = false;
                q.hover = false;
                if (q.tag == want) first = &q;
                return;
            }
            for (auto& k : q.kids) f(*k);
        };
        f(*m);
        if (lastep) {   // PC: sys+0xe9 moves the focus to Continue, or New Game without one
            auto byTag = [&](const char* tag) { gut::Node* r = nullptr; std::function<void(gut::Node&)> g = [&](gut::Node& q) { if (!r && q.tag == tag && !q.action.empty()) r = &q; for (auto& k : q.kids) g(*k); }; g(*m); return r; };
            if (gut::Node* c = byTag("btn_continue")) first = c; else if (gut::Node* n = byTag("btn_newgame")) first = n;
        }
        if (first) titleUI.setHover(*first, true);
    }
}

void Game::titleAction(const std::string& tag) {
    if (tag == "btn_press") {
        if (titlePressed || attract) return;
        titlePressed = true;
        if (auto m = titleUI.widget("menu_0")) m->visible = false;
        if (auto t = titleUI.widget(titleW)) t->play("title_start");   // -> inmenu (see update)
        return;
    }
    if (tag == "btn_newgame") menuActivate(0);
    else if (tag == "btn_continue") menuActivate(1);
    else if (tag == "btn_load") openSlots(false);
    else if (tag == "btn_config") openConfig();
    else if (tag == "btn_gallery" || tag == "btn_extra") openGallery();
    else if (tag == "btn_lastepisode") { g_audio.stopBgm(500); flags.clear(); g_textbox.clear(); setBg("black", true); mode = MPlay; callScript("ラストエピソード", "", false); }
    else if (tag == "btn_exit") quit = true;
    else LOGI("title: unhandled button %s", tag.c_str());
}

void Game::attractUpdate(float dt) {
    // PC FUN_140254b00: on the press screen (state 2) idle time adds up; after tit_movie_start_wait_time
    // (uiconst.epk: 30 s) with any op movie seen, menu_movie (black backdrop) fades in, op%02d plays with the
    // title BGM stopped, then menu_movie fades out, the logo replays in_start, the BGM restarts and the
    // prompt (menu_0) returns. The index is a counter mod the seen-movie count, not the list entry
    auto mm = titleUI.widget("menu_movie");
    if (!mm) return;
    int seen = 0;
    for (const char* k : {"mv:op01", "mv:op02", "mv:op03"}) seen += gflags.count(k) ? 1 : 0;
    if (SDL_getenv("FSNR_ATTRACT")) seen = std::max(seen, 1);   // test: as the exe's debug_open_gallery_movie
    switch (attract) {
    case 0:
        if (titlePressed || titleSettings || !ui.empty()) { titleIdle = 0; return; }
        titleIdle += dt;
        if (titleIdle >= (SDL_getenv("FSNR_ATTRACT") ? atof(SDL_getenv("FSNR_ATTRACT")) : 30.f) && seen > 0) {
            attract = 1; mm->visible = true; mm->play("in_start");
        }
        break;
    case 1:
        if (mm->animating()) break;
        {
            char nm[16]; snprintf(nm, sizeof nm, "op%02d", attractIdx + 1);
            attractIdx = (attractIdx + 1) % seen;
#if defined(__ANDROID__) || defined(__vita__)
            const char* q = "";
#else
            const char* q = "h";
#endif
            std::string stem = std::string("root/data/opv/") + nm;
            if (g_vfs.exists(stem + q + ".ogv")) stem += q;
            g_audio.stopBgm(0);
            attract = 2;
            playMovie(stem, true, [this] {
                attract = 3;
                if (auto m = titleUI.widget("menu_movie")) m->play("out_start");
                if (auto m = titleUI.widget("menu_0")) m->visible = false;
                if (auto t = titleUI.widget(titleW)) t->play("in_start");
            });
        }
        break;
    case 3:
        if (mm->animating()) break;
        mm->visible = false; attract = 0; titleIdle = 0;
        titleBgm();
        if (auto m = titleUI.widget("menu_0")) { m->visible = true; if (m->hasLabel("in_start")) m->play("in_start"); }
        break;
    }
}
void Game::titleBgm() {   // FUN_140251f90: bgm01, or bgm45 once all five gameclear bits are set
    g_audio.playBgm(allClear() ? "bgm45" : "bgm01", 1000);
}

void Game::buildTitle() {
    titleMenuUp = false;
    if (titleSettings) {
        menuItems = {std::string("Language: ") + (lang == "us" ? "English" : lang == "jp" ? "日本語" : "中文"),
                     std::string(lang == "us" ? "Text speed: " : "文字速度: ") + std::to_string((int)cps),
                     std::string(lang == "us" ? "Window opacity: " : "ウィンドウ濃度: ") + std::to_string((int)std::lround(winAlpha * 100)) + "%",
                     lang == "us" ? "Back" : "戻る"};
        return;
    }
    if (titleUIok) {
        // PC flow: key art + logo fade in with a "press" prompt (menu_0); the first click moves to the
        // menu state (logo out, sky background, button row chosen by what is unlocked)
        // background by progress (FUN_1402541a0): all routes cleared -> title_complete (Avalon hill),
        // any route cleared -> title_clear (Unlimited Blade Works), else title_normal (night sky)
        // PC 0x1402541a0: title_complete once the Last Episode was seen (lastepflag), title_clear once all five
        // gameclear bits are set, else title_normal (finishing one route does not change it)
        titleW = gflags.count("saw_lastepisode") ? "title_complete" : allClear() ? "title_clear" : "title_normal";
        if (!titleUI.widget(titleW)) titleW = "title_normal";
        if (SDL_getenv("FSNR_FLOWDBG")) LOGI("title widget %s", titleW.c_str());
        for (auto& w : titleUI.widgets) {
            const std::string& nm = w->name;
            if (nm.rfind("menu_", 0) == 0 || nm.rfind("title_", 0) == 0) w->visible = false;
            if (nm == titleW) w->visible = true; if (nm == "version_disp") w->visible = false;   // PC (Steam build) shows no version label
            if (nm == titleW) w->play(titlePressed ? "inmenu_start" : "in_start");
        }
        titleUI.seHover = "se16_btnon_title"; titleUI.seClick = "se14_decide_title";
        if (bootT < 0 && !movie.active()) titleBgm();
        titleUI.texts["version_txt"] = "Ver 1.4.2.391";
        if (titlePressed) showTitleMenu();
        else if (auto m = titleUI.widget("menu_0")) { m->visible = true; if (m->hasLabel("in_start")) m->play("in_start"); }
    }
    menuItems.clear();
    menuItems.push_back(lang == "us" ? "New Game" : "はじめから");
    menuItems.push_back(lang == "us" ? (hasSave() ? "Continue" : "Continue (no save)") : "つづきから");
    menuItems.push_back(std::string("Language: ") + (lang == "us" ? "English" : lang == "jp" ? "日本語" : "中文"));
    menuItems.push_back(std::string(lang == "us" ? "Text speed: " : "文字速度: ") + std::to_string((int)cps));
    menuItems.push_back(std::string(lang == "us" ? "Window opacity: " : "ウィンドウ濃度: ") + std::to_string((int)std::lround(winAlpha * 100)) + "%");
    menuItems.push_back(lang == "us" ? "Quit" : "終了");
    menuSel = 0;
}
void Game::buildMenu() {
    menuItems = {lang == "us" ? "Resume" : "戻る",
                 std::string("Auto: ") + (autoMode ? "ON" : "OFF"),
                 std::string("Skip: ") + (skipMode ? "ON" : "OFF"),
                 lang == "us" ? "Return to title" : "タイトルへ",
                 lang == "us" ? "Quit" : "終了"};
    menuSel = 0;
}
void Game::menuActivate(int i) {
    if (mode == MTitle) {
        if (titleSettings) {
            if (i == 3) { titleSettings = false; buildTitle(); return; }
            i += 2;
        }
        switch (i) {
        case 0: newGame(); break;
        case 1: {   // Continue: the autosave, else the newest save slot
            std::string newest;
            if (!hasSave(nullptr, &newest)) break;
            g_audio.stopBgm(500); g_textbox.clear(); setBg("black", true);
            Bytes b;
            if (readHostFile(saveDir + "auto.sav", b) || newest.empty()) loadSave(); else { mode = MPlay; loadFile(newest); }
            break;
        }
        case 2: setLang(lang == "us" ? "jp" : lang == "jp" ? "ck" : "us"); saveGlobal(); buildTitle(); menuSel = 2; break;
        case 3: cps = cps >= 240 ? 30 : cps * 2; saveGlobal(); buildTitle(); menuSel = 3; break;
        case 4: winAlpha = winAlpha > 0.95f ? 0.85f : winAlpha > 0.8f ? 0.7f : winAlpha > 0.6f ? 0.5f : 1.0f; saveGlobal(); buildTitle(); menuSel = 4; break;
        case 5: quit = true; break;
        }
        if (titleSettings && mode == MTitle) menuSel = i - 2;
        return;
    }
    if (mode == MMenu) {
        switch (i) {
        case 0: mode = MPlay; break;
        case 1: autoMode = !autoMode; buildMenu(); menuSel = 1; break;
        case 2: skipMode = !skipMode; buildMenu(); menuSel = 2; break;
        case 3: g_audio.stopAll(); stack.clear(); msgq.clear(); wait = WNone; mode = MTitle; buildTitle(); break;
        case 4: quit = true; break;
        }
    }
}

void Game::event(const SDL_Event& e) {
    auto toggleMenu = [&] {
        if (mode == MPlay) { openSysMenu(); }
        else if (mode == MMenu) mode = MPlay;
        else if (mode == MEnd) { mode = MTitle; buildTitle(); }
    };
    if (e.type == SDL_MOUSEMOTION && SDL_getenv("FSNR_NOMOUSE")) return;   // test: ignore the host cursor
    if (e.type == SDL_QUIT) { quit = true; return; }
    if (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP || e.type == SDL_FINGERMOTION) {
        bool overlay = movie.active() || !ui.empty();
        touchEvent(e);                                   // keeps the finger count right even under menus
        if (!overlay) return;
    }
    if (bootT >= 0) {                     // attention screen: a click after 5 s starts the fade-out
        bool k = e.type == SDL_KEYDOWN || e.type == SDL_MOUSEBUTTONUP || e.type == SDL_FINGERUP;
        if (k && bootOut < 0 && bootT >= 5.f) bootOut = bootT;
        return;
    }
    if (movie.active()) {                 // click / Esc / Enter skips a skippable movie
        bool k = e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE);
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_FINGERDOWN) movieArmed = true;
        if (movieSkip && (k || (movieArmed && (e.type == SDL_MOUSEBUTTONUP || e.type == SDL_FINGERUP)))) endMovie();
        return;
    }
    if (e.type == SDL_KEYDOWN || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_FINGERDOWN || e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_MOUSEWHEEL) titleIdle = 0;
    if (!ui.empty() && uiEvent(e)) return;
    if (ffTarget >= 0) return;
    switch (e.type) {
    case SDL_QUIT: quit = true; break;
    case SDL_APP_WILLENTERBACKGROUND: saveGlobal(); break;
    case SDL_KEYDOWN:
        if (e.key.keysym.sym == SDLK_LCTRL || e.key.keysym.sym == SDLK_RCTRL) ctrlHeld = true;
        if (e.key.repeat) break;
        if (e.key.keysym.sym == SDLK_LSHIFT || e.key.keysym.sym == SDLK_RSHIFT || e.key.keysym.sym == SDLK_LESS) { rewindHeld = true; rewindT = 0; prevPage(); break; }
        if (mode == MPlay && winHidden) { winHidden = false; break; }
        if (mode == MPlay && ui.empty()) playKey(e.key.keysym.sym);
        switch (e.key.keysym.sym) {
        case SDLK_ESCAPE: case SDLK_AC_BACK:
            if (mode == MTitle && titleSettings) { titleSettings = false; buildTitle(); break; }
            toggleMenu(); break;
        case SDLK_a: if (mode == MPlay) autoCycle(); break;
        case SDLK_LEFT: case SDLK_RIGHT:
            if (mode == MTitle && titleUIok && !titleSettings && titlePressed) titleNav(e.key.keysym.sym == SDLK_RIGHT ? 1 : -1, 0);
            break;
        case SDLK_UP: if (mode == MTitle && titleUIok && !titleSettings && titlePressed) { titleNav(0, -1); break; }
                      if (!menuItems.empty() && (mode == MTitle || mode == MMenu)) menuSel = (menuSel + (int)menuItems.size() - 1) % (int)menuItems.size();
                      if (mode == MChoice) hover = std::max(0, hover - 1); break;
        case SDLK_DOWN: if (mode == MTitle && titleUIok && !titleSettings && titlePressed) { titleNav(0, 1); break; }
                        if (!menuItems.empty() && (mode == MTitle || mode == MMenu)) menuSel = (menuSel + 1) % (int)menuItems.size();
                        if (mode == MChoice) hover = std::min((int)choiceList.size() - 1, hover + 1); break;
        case SDLK_RETURN: case SDLK_SPACE: case SDLK_KP_ENTER:
            if (mode == MTitle && titleUIok && !titleSettings) {
                gut::Node* f = titleUI.lastHover && titleUI.lastHover->hover && startsWith(titleUI.lastHover->tag, "btn_") ? titleUI.lastHover : nullptr;
                if (!titlePressed) titleAction("btn_press"); else if (f) titleAction(f->tag); else menuActivate(hasSave() ? 1 : 0);
            }
            else if (mode == MTitle || mode == MMenu) menuActivate(menuSel);
            else if (mode == MChoice) { if (hover >= 0) choose(hover); }
            else if (mode == MEnd) { mode = MTitle; buildTitle(); }
            else advance();
            break;
        default: break;
        }
        break;
    case SDL_KEYUP:
        if (e.key.keysym.sym == SDLK_LCTRL || e.key.keysym.sym == SDLK_RCTRL) ctrlHeld = false;
        if (e.key.keysym.sym == SDLK_LSHIFT || e.key.keysym.sym == SDLK_RSHIFT || e.key.keysym.sym == SDLK_LESS) rewindHeld = false;
        break;
    case SDL_MOUSEMOTION: {
        if (mode == MTitle && titleUIok && !titleSettings) { titleUI.mouseMove((float)e.motion.x, (float)e.motion.y); break; }
        int h = hit(e.motion.x, e.motion.y);
        if (mode == MChoice) hover = h; else if ((mode == MTitle || mode == MMenu) && h >= 0) menuSel = h;
        break; }
    case SDL_MOUSEWHEEL:
        if (mode == MPlay && winHidden) { winHidden = false; break; }
        if (mode == MPlay && e.wheel.y > 0) openBacklog();
        else if (mode == MPlay && e.wheel.y < 0) advance();
        break;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT && mode == MTitle && titleUIok && !titleSettings) titleUI.mouseUp((float)e.button.x, (float)e.button.y);
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.which == SDL_TOUCH_MOUSEID && e.button.button != SDL_BUTTON_LEFT) break;
        if (e.button.which == SDL_TOUCH_MOUSEID && mode == MPlay) break;      // touch in play: gestures (touchEvent)
        if (mode == MPlay && winHidden) { winHidden = false; break; }
        if (e.button.button == SDL_BUTTON_RIGHT) { toggleMenu(); break; }
        if (e.button.button != SDL_BUTTON_LEFT) break;
        if (mode == MTitle && titleUIok && !titleSettings) { titleUI.mouseMove((float)e.button.x, (float)e.button.y); titleUI.mouseDown((float)e.button.x, (float)e.button.y); break; }
        if (mode == MTitle || mode == MMenu) { int h = hit(e.button.x, e.button.y); if (h >= 0) menuActivate(h); }
        else if (mode == MChoice) { int h = hit(e.button.x, e.button.y); if (h >= 0) choose(h); }
        else if (mode == MEnd) { mode = MTitle; buildTitle(); }
        else if (mode == MPlay) advance();
        break;
    default: break;
    }
}

// PC key bindings (Control screen of the PC release)
void Game::playKey(SDL_Keycode k) {
    switch (k) {
    case SDLK_r: case SDLK_PAGEUP: openBacklog(); break;
    case SDLK_DOWN: if (mode == MPlay) advance(); break;
    case SDLK_BACKSPACE: case SDLK_DELETE: winHidden = true; break;
    case SDLK_x: openSysMenu(); break;
    case SDLK_s: if (!replayFrom) openSlots(true); break;
    case SDLK_l: if (!replayFrom) openSlots(false); break;
    case SDLK_f: if (!replayFrom) openFlowchart(); break;
    case SDLK_c: openConfig(); break;
    case SDLK_p: uiDialog(replayFrom ? "string_scene_replay_end_confirm" : "string_back_title_warn", [this] { returnToTitle(); }); break;
    case SDLK_F6: quickSave(); break;
    case SDLK_F7: quickLoad(); break;
    case SDLK_0: autoMode = false; break;
    case SDLK_1: case SDLK_2: case SDLK_3: autoMode = true; autoSpeed = k - SDLK_0; break;
    default: break;
    }
}
// PC key guide: F6 / F7 (pad START / BACK); messages string_msg_qsave / string_qload_warn / string_msg_qload
void Game::quickSave() {
    if (mode != MPlay || !ui.empty() || replayFrom) return;
    auto keep = thumb; captureThumb();
    if (saveSlot(kQuickSlot)) toast("string_msg_qsave");
    thumb = keep;
}
void Game::quickLoad() {
    if (!slotInfo(kQuickSlot).used || replayFrom) return;
    uiDialog("string_qload_warn", [this] { if (loadSlot(kQuickSlot)) toast("string_msg_qload"); }, true);
}

static const float kTouchRewindEdge = 0.08f;   // left 8% of the screen: tap = previous page, hold = fast rewind

void Game::touchEvent(const SDL_Event& e) {
    // gestures only in play; menus, title and choices use the synthesized mouse events
    if (e.type == SDL_FINGERDOWN) {
        if (fingers++ == 0) { maxFingers = 1; tx0 = e.tfinger.x; ty0 = e.tfinger.y; tdx = tdy = 0; tHeld = 0; tMoved = false; touchFF = false; tEdge = tx0 < kTouchRewindEdge; }
        maxFingers = std::max(maxFingers, fingers);
        return;
    }
    if (e.type == SDL_FINGERMOTION) {
        if (fingers == 1) { tdx = e.tfinger.x - tx0; tdy = e.tfinger.y - ty0; if (std::hypot(tdx, tdy) > 0.04f) tMoved = true; }
        return;
    }
    // finger up
    fingers = std::max(0, fingers - 1);
    if (fingers > 0) return;
    bool held = touchFF; touchFF = false;
    bool rewound = tEdge && rewindHeld; if (tEdge) rewindHeld = false;
    if (rewound) return;                                      // the hold was a fast rewind
    if (mode != MPlay || !ui.empty() || ffTarget >= 0) return;
    if (held) return;                                         // the hold was a fast-forward
    if (maxFingers >= 2) { if (winHidden) winHidden = false; else openSysMenu(); return; }
    if (winHidden) { winHidden = false; return; }
    const float sw = 0.12f;
    if (tMoved && std::fabs(tdy) > sw && std::fabs(tdy) > std::fabs(tdx)) {
        if (tdy > 0) openBacklog(); else winHidden = true;
        return;
    }
    if (tMoved && std::fabs(tdx) > sw) {
        if (tdx < 0) { autoMode = !autoMode; autoSpeed = 1; skipMode = false; } else { skipMode = !skipMode; autoMode = false; }
        return;
    }
    if (tMoved) return;
    if (tEdge && maxFingers == 1 && !winHidden) { prevPage(); return; }   // left-edge tap: previous page (PC Shift / <)
    if (skipMode || autoMode) { skipMode = autoMode = false; return; }   // a tap stops auto / skip
    advance();
}

// affine keyframe move (@move base=): p in [0,1] over the whole path
void Game::applyMove(const Move& m, float p) {
    auto fg = fgs.find(m.z);
    if (fg == fgs.end() || m.kf.empty()) return;
    size_t segs = m.kf.size() - 1;
    std::array<float, 5> v = m.kf.back();
    if (segs > 0 && p < 1) {
        float f = p * segs; size_t i = std::min(segs - 1, (size_t)f); f -= i;
        for (int j = 0; j < 5; j++) v[j] = m.kf[i][j] + (m.kf[i + 1][j] - m.kf[i][j]) * f;
    }
    Spr& s = fg->second;
    s.w = m.bw * v[3]; s.h = m.bh * v[3];
    // rotation is applied about the sprite centre; place the anchor (cx, cy) at (x, y)
    s.x = v[0] - m.cx * v[3]; s.y = v[1] - m.cy * v[3];
    if (v[2] != 0) {
        float r = v[2] * 3.14159265f / 180.f, dx = (m.cx - m.bw / 2) * v[3], dy = (m.cy - m.bh / 2) * v[3];
        float rx = dx * std::cos(r) - dy * std::sin(r), ry = dx * std::sin(r) + dy * std::cos(r);
        s.x += dx - rx; s.y += dy - ry;
    }
    s.rot = v[2]; s.alpha = v[4];
}

// ======================================================================== test hooks
void Game::testHook(int frame) {
    if (SDL_getenv("FSNR_DBGSTATE") && frame % 200 == 0) LOGI("state f=%d mode=%d wait=%d stack=%zu ui=%zu top=%s replay=%d", frame, (int)mode, (int)wait, stack.size(), ui.size(), ui.empty() ? "-" : ui.back()->kind.c_str(), replayFrom);
    if (const char* m = SDL_getenv("FSNR_MENU_AT"); m && frame == atoi(m)) openSysMenu();   // test: system menu mid-scene
    if (const char* ps = SDL_getenv("FSNR_PAD")) {   // test: "frame:button,..." pad presses (a b x y up down left right start back lb rb rs); shot pad_<frame>.png after
        static const std::map<std::string, int> btn{{"a", SDL_CONTROLLER_BUTTON_A}, {"b", SDL_CONTROLLER_BUTTON_B}, {"x", SDL_CONTROLLER_BUTTON_X}, {"y", SDL_CONTROLLER_BUTTON_Y},
            {"up", SDL_CONTROLLER_BUTTON_DPAD_UP}, {"down", SDL_CONTROLLER_BUTTON_DPAD_DOWN}, {"left", SDL_CONTROLLER_BUTTON_DPAD_LEFT}, {"right", SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
            {"start", SDL_CONTROLLER_BUTTON_START}, {"back", SDL_CONTROLLER_BUTTON_BACK}, {"lb", SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {"rb", SDL_CONTROLLER_BUTTON_RIGHTSHOULDER}, {"rs", SDL_CONTROLLER_BUTTON_RIGHTSTICK}};
        for (auto& it : split(ps, ",")) {
            auto kv = split(it, ":"); if (kv.size() != 2) continue;
            int f = atoi(kv[0].c_str());
            if (frame == f) {
                if (kv[1] == "ff") { ctrlHeld = !ctrlHeld; continue; }   // fast-forward toggle (badge test)
                auto b = btn.find(kv[1]); if (b == btn.end()) continue;
                SDL_Event e{}; e.type = SDL_CONTROLLERBUTTONDOWN; e.cbutton.button = (Uint8)b->second; padEvent(e);
                e.type = SDL_CONTROLLERBUTTONUP; padEvent(e);
                LOGI("padtest f=%d %s mode=%d ui=%s auto=%d hidden=%d", f, kv[1].c_str(), (int)mode, ui.empty() ? "-" : ui.back()->kind.c_str(), (int)autoMode, (int)winHidden);
            }
            if (frame == f + 30) saveShot(("pad_" + std::to_string(f) + ".png").c_str());
        }
    }
    static const char* t = SDL_getenv("FSNR_TEST");
    static const char* shots = SDL_getenv("FSNR_SHOTS");
    if (!t) return;
    if (frame == 2) {
        if (!strcmp(t, "new") || !strcmp(t, "uitest")) menuActivate(0);
        else if (!strcmp(t, "continue")) menuActivate(1);
        else if (startsWith(t, "ks:")) { auto p = split(t + 3, "#"); mode = MPlay; callScript(p[0], p.size() > 1 ? "*" + p[1] : "", false); }
        else if (startsWith(t, "load:")) { mode = MPlay; loadSlot(atoi(t + 5)); }
        else if (startsWith(t, "flow:")) { auto p = split(t + 5, "#"); flags.clear(); startFlow(p[0], p.size() > 1 ? atoi(p[1].c_str()) : -1); }
        autoMode = true;
    }
    if (const char* fd = SDL_getenv("FSNR_FGDUMP"); fd && frame == atoi(fd)) for (auto& kv : fgs) LOGI("fg %d z=%d %s x=%.0f y=%.0f w=%.0f h=%.0f a=%.2f pos=%s", kv.first, kv.second.z, kv.second.name.c_str(), kv.second.x, kv.second.y, kv.second.w, kv.second.h, kv.second.alpha, kv.second.pos.c_str());
    if (const char* ex = SDL_getenv("FSNR_EXEC")) {   // inject inline tags ("[haze layer=base]") into the running scene
        static int at = SDL_getenv("FSNR_EXEC_AT") ? atoi(SDL_getenv("FSNR_EXEC_AT")) : 240;
        if (frame == at) { inject(ex); if (wait == WClick || wait == WPage || wait == WReveal) wait = WNone; run(); }
    }
    if (const char* tc = SDL_getenv("FSNR_TAGCHECK"); tc && frame == 200) {   // exec each listed tag bare; log unknowns
        for (auto& nm : split(tc, ",")) { Cmd c; c.name = nm; exec(c); wait = WNone; movie.close(); }
    }
    if (const char* ul = SDL_getenv("FSNR_UNLOCK"); ul && frame == 30)   // test: "tag k=v;tag k=v" straight to the unlock handler
        for (auto& t : split(ul, ";")) { auto w = split(t, " "); Cmd c; c.name = w[0]; for (size_t i = 1; i < w.size(); i++) { auto e = w[i].find('='); if (e != std::string::npos) c.a[w[i].substr(0, e)] = w[i].substr(e + 1); } if (!extraCmd(c.name, c)) gflags[c.name] = 1; }
    if (const char* rw = SDL_getenv("FSNR_REWIND")) for (auto& f : split(rw, ",")) if (frame == atoi(f.c_str())) prevPage();   // test: Previous Page at these frames
    if (const char* g = SDL_getenv("FSNR_GFLAG"); g && frame == 1) for (auto& k : split(g, ",")) gflags[k] = 1;   // test: grant global flags
    if (const char* a = SDL_getenv("FSNR_UIACT2"); a && frame == atoi(SDL_getenv("FSNR_UIACT2_AT") ? SDL_getenv("FSNR_UIACT2_AT") : "260") && !ui.empty()) uiAction(*ui.back(), a);
    if (const char* a = SDL_getenv("FSNR_UIACT"); a && frame == atoi(SDL_getenv("FSNR_UIACT_AT") ? SDL_getenv("FSNR_UIACT_AT") : "200") && !ui.empty()) uiAction(*ui.back(), a);
    if (const char* u = SDL_getenv("FSNR_UI"); u && frame == (SDL_getenv("FSNR_UI_AT") ? atoi(SDL_getenv("FSNR_UI_AT")) : 300)) {
        if (!strcmp(u, "dialog")) uiDialog("string_skip_warn", nullptr); else if (!strcmp(u, "flow")) openFlowchart(); else if (!strcmp(u, "menu")) openSysMenu(); else if (!strcmp(u, "log")) openBacklog(); else if (!strcmp(u, "keys")) openKeyguide();
        else if (!strncmp(u, "gut:", 4)) openExtraScreen("extra", std::string(u + 4) + ".gut");
        else if (!strcmp(u, "gallery")) openGallery(); else if (!strcmp(u, "load")) openSlots(false); else if (!strcmp(u, "save")) openSlots(true); else if (!strcmp(u, "servant")) openServant(); else if (!strcmp(u, "weapon")) openWeapon();
        else if (!strcmp(u, "library")) openLibrary(); else if (!strcmp(u, "music")) openMusic(); else if (!strcmp(u, "picture")) openPicture();
        else if (!strcmp(u, "movies")) openMovies(); else if (!strcmp(u, "config")) openConfig(); else if (!strcmp(u, "endings")) openEndings();
    }
    if (const char* tp = SDL_getenv("FSNR_TITLEPRESS"); tp && frame == atoi(tp) && mode == MTitle) titleAction("btn_press");   // test: tap the title
    if (const char* tp = SDL_getenv("FSNR_TAP")) for (auto& t : split(tp, ";")) {   // test: "frame:x,y" finger taps (0..1 coords)
        auto a = split(t, ":"); if (a.size() < 2 || atoi(a[0].c_str()) != frame) continue;
        auto xy = split(a[1], ","); float x = (float)atof(xy[0].c_str()), y = xy.size() > 1 ? (float)atof(xy[1].c_str()) : .5f;
        int px = (int)(x * Gfx::W), py = (int)(y * Gfx::H);
        { SDL_Event e{}; e.type = SDL_MOUSEMOTION; e.motion.which = SDL_TOUCH_MOUSEID; e.motion.x = px; e.motion.y = py; event(e); }
        for (Uint32 ty : {(Uint32)SDL_MOUSEBUTTONDOWN, (Uint32)SDL_MOUSEBUTTONUP}) { SDL_Event e{}; e.type = ty; e.button.which = SDL_TOUCH_MOUSEID; e.button.button = SDL_BUTTON_LEFT; e.button.x = px; e.button.y = py; e.button.clicks = 1; event(e); }
        { SDL_Event e{}; e.type = SDL_FINGERUP; e.tfinger.fingerId = 9; e.tfinger.x = x; e.tfinger.y = y; event(e); }   // Android: finger-up follows the synthesized mouse-up
        LOGI("taptest f=%d %.2f,%.2f ui=%s movie=%d", frame, x, y, ui.empty() ? "-" : ui.back()->kind.c_str(), (int)movie.active());
    }
    if (SDL_getenv("FSNR_TOUCHSEQ")) {   // synthetic gestures: hold, swipe down, two-finger tap
        auto f = [this](Uint32 ty, SDL_FingerID id, float x, float y) { SDL_Event e{}; e.type = ty; e.tfinger.fingerId = id; e.tfinger.x = x; e.tfinger.y = y; event(e); };
        if (frame == 600) { autoMode = false; f(SDL_FINGERDOWN, 1, .5f, .5f); }
        if (frame == 700) LOGI("touchtest: hold ff=%d skipping=%d node=%d read=%d", (int)touchFF, (int)skipping(), node, (int)isRead(node));
        if (frame == 760) f(SDL_FINGERUP, 1, .5f, .5f);
        if (frame == 800) { f(SDL_FINGERDOWN, 1, .5f, .3f); f(SDL_FINGERMOTION, 1, .5f, .6f); f(SDL_FINGERUP, 1, .5f, .6f); LOGI("touchtest: swipe down ui=%s", ui.empty() ? "-" : ui.back()->kind.c_str()); }
        if (frame == 830) uiPop();
        if (frame == 900) { f(SDL_FINGERDOWN, 1, .4f, .5f); f(SDL_FINGERDOWN, 2, .6f, .5f); f(SDL_FINGERUP, 2, .6f, .5f); f(SDL_FINGERUP, 1, .4f, .5f); LOGI("touchtest: 2-finger ui=%s", ui.empty() ? "-" : ui.back()->kind.c_str()); }
        if (frame == 930) uiPop();
        if (frame == 1000) { f(SDL_FINGERDOWN, 1, .5f, .7f); f(SDL_FINGERMOTION, 1, .5f, .4f); f(SDL_FINGERUP, 1, .5f, .4f); LOGI("touchtest: swipe up hidden=%d", (int)winHidden); }
        if (frame == 1030) { f(SDL_FINGERDOWN, 1, .5f, .5f); f(SDL_FINGERUP, 1, .5f, .5f); LOGI("touchtest: tap hidden=%d", (int)winHidden); }
        if (frame >= 1040 && frame <= 1180 && frame % 4 == 0) { f(SDL_FINGERDOWN, 1, .5f, .5f); f(SDL_FINGERUP, 1, .5f, .5f); }
        if (frame == 1200) { f(SDL_FINGERDOWN, 1, .03f, .5f); f(SDL_FINGERUP, 1, .03f, .5f); LOGI("touchtest: edge tap hist=%zu", pageHist.size()); }
        if (frame == 1300) f(SDL_FINGERDOWN, 1, .03f, .5f);
        if (frame == 1450) { f(SDL_FINGERUP, 1, .03f, .5f); LOGI("touchtest: edge hold released rewindHeld=%d", (int)rewindHeld); }
    }
    if (!strcmp(t, "titleclick") && frame == 60) titleAction("btn_press");
    if (!strcmp(t, "cfgtest") && frame == 60) titleAction("btn_press");
    if (!strcmp(t, "cfgtest") && frame == 120) openConfig();
    if (!strcmp(t, "cfgtest") && !ui.empty() && ui.back()->kind == "config") {
        UIScreen& u = *ui.back();
        if (frame == 240) cfgPage(u, 1);
        if (frame == 360) cfgPage(u, 2);
        if (frame == 400 && getenv("FSNR_CFGSCROLL")) u.scrollTarget = (float)atoi(getenv("FSNR_CFGSCROLL"));
        if (frame == 480) cfgPage(u, 3);
        if (frame == 540) cfgPage(u, 1);
        if (frame == 560) { u.scrollTarget = 400; }
    }
    if (!strcmp(t, "cfgclick")) {   // real mouse events through the config screen (design coords)
        auto mouse = [this](Uint32 type, float dx, float dy) {
            SDL_Event e{}; e.type = type;
            int x = (int)(dx * 1.5f), y = (int)((dy - 120) * 1.5f);
            if (type == SDL_MOUSEMOTION) { e.motion.x = x; e.motion.y = y; }
            else { e.button.x = x; e.button.y = y; e.button.button = SDL_BUTTON_LEFT; }
            event(e);
        };
        auto click = [&](float x, float y) { mouse(SDL_MOUSEMOTION, x, y); mouse(SDL_MOUSEBUTTONDOWN, x, y); mouse(SDL_MOUSEBUTTONUP, x, y); };
        if (frame == 60) titleAction("btn_press");
        if (frame == 120) openConfig();
        if (frame == 170) click(475 + 340 + 75, 258 + 21);          // Text Display Speed: Slow
        if (frame == 190) click(475 + 75, 386 + 21);                 // Autosave: ON
        if (frame == 230) click(478 + 60, 415 + 120 + 17);          // Advanced Settings
        if (frame == 300) { mouse(SDL_MOUSEBUTTONDOWN, 242 + 231 + 57 + 100, 120 + 159 + 344 + 15);   // window opacity knob drag
                            mouse(SDL_MOUSEMOTION, 242 + 231 + 57 + 300, 120 + 159 + 344 + 15); }
        if (frame == 310) mouse(SDL_MOUSEBUTTONUP, 242 + 231 + 57 + 300, 120 + 159 + 344 + 15);
        if (frame == 330) click(170 + 262 + 80, 120 + 123 + 17);    // tab 2 (Sound)
    }
    if (!ui.empty() && ui.back()->kind == "dialog" && frame % 90 == 0 && (SDL_getenv("FSNR_YES") || SDL_getenv("FSNR_NO"))) {
        auto y = SDL_getenv("FSNR_NO") ? ui.back()->onNo : ui.back()->onYes; uiPop(); if (y) y();   // test: answer
    }
    if (SDL_getenv("FSNR_STALL") && mode == MPlay && !stack.empty()) {   // test: same script position for 900 frames = stuck
        static std::string lastK; static int same = 0;
        std::string k = stack.back().sc->name + ":" + std::to_string(stack.back().pc) + ":" + std::to_string((int)wait) + ":" + std::to_string(msgq.size());
        if (k == lastK) { if (++same == 900) { LOGI("STALL %s wait=%d ui=%zu reveal=%d lock=%d", k.c_str(), (int)wait, ui.size(), (int)g_textbox.revealing(), (int)lockReveal); quit = true; } } else { lastK = k; same = 0; }
    }
    static bool skipEnv = SDL_getenv("FSNR_SKIP") != nullptr;
    static int skipUntil = SDL_getenv("FSNR_SKIP_UNTIL") ? atoi(SDL_getenv("FSNR_SKIP_UNTIL")) : 0;   // test: stop skipping at this frame
    if (skipEnv && mode == MPlay && (!skipUntil || frame < skipUntil)) skipMode = true;
    if (skipUntil && frame == skipUntil) skipMode = false;
    if (skipEnv && reachedEnd && SDL_getenv("FSNR_SWEEP")) { LOGI("test: sweep done at frame %d", frame); quit = true; }   // scene sweep: stop at script end
    if (mode == MChoice && frame % 60 == 30 && !SDL_getenv("FSNR_PAD")) {   // FSNR_CHOICE="1,0,2": option index per successive choice (default 0)
        static int nth = 0; int pick = 0;
        if (const char* cs = SDL_getenv("FSNR_CHOICE")) { auto v = split(cs, ","); if (nth < (int)v.size()) pick = std::clamp(atoi(v[nth].c_str()), 0, (int)choiceList.size() - 1); }
        nth++; LOGI("test: choosing %d %s", pick, resolve(choiceList[pick].second).c_str());
        if (!ui.empty() && ui.back()->kind == "choice") uiAction(*ui.back(), "select_" + std::to_string(pick)); else choose(pick); }
    if (!strcmp(t, "uitest")) {
        switch (frame) {
        case 2: break;
        case 400: openSysMenu(); break;
        case 520: openSlots(true); break;
        case 640: uiAction(*ui.back(), "slot:0"); break;
        case 700: uiPop(); break;
        case 760: uiPop(); break;
        case 880: openBacklog(); break;
        case 1000: uiPop(); break;
        case 1060: openSlots(false); break;
        case 1180: loadSlot(0); break;
        case 1300: openSysMenu(); break;
        case 1360: uiAction(*ui.back(), "end_game"); break;
        }
    }
    if (ui.empty() && mode == MPlay && (wait == WClick || wait == WPage) && frame % 20 == 0 && !SDL_getenv("FSNR_TOUCHSEQ")) advance();
    static int shotEvery = SDL_getenv("FSNR_SHOT_EVERY") ? std::max(1, atoi(SDL_getenv("FSNR_SHOT_EVERY"))) : 60;
    if (shots && (frame % shotEvery == 0 || (mode == MChoice && frame % 60 == 29))) {
        char path[512]; snprintf(path, sizeof path, "%s/shot%05d.bmp", shots, frame);
        saveShot(path);
    }
}

void Game::saveShot(const char* path) {
    std::vector<uint8_t> px;
    if (!g_gfx.readFrame(px)) return;
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(px.data(), Gfx::W, Gfx::H, 32, Gfx::W * 4, SDL_PIXELFORMAT_ABGR8888);
    if (s) { SDL_SaveBMP(s, path); SDL_FreeSurface(s); }
}
