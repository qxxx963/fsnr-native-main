// Original in-game GUI, driven by the PC release's .gut layouts:
// system menu (storymenu_h over the commenubg_h starfield), save / load slots with thumbnails
// (savegame_h / loadgame_h), backlog (history_h), confirmation dialogs (dialog_h).
#include "game.h"
#include "vfs.h"
#include "text.h"
#include "audio.h"
#include "epk.h"
#include <algorithm>
#include <cmath>
#include <ctime>

using gut::Node;

std::string Game::uiStr(const std::string& label, const std::string& def) const {
    const std::string* s = g_text.get(label);
    return s ? *s : def;
}

// per-character voices (config2_h gp_voice/cv_line_01..27, in the order of m_cnfs_vc_*); speaker = voice file code
static const char* kCvRow[27] = {"em", "se", "ri", "sa", "ir", "ta", "ar", "la", "ra", "ca", "ko", "ba", "gi", "as", "ek", "kk", "sh", "so", "is", "zo", "ay", "mi", "mk", "hi", "sr", "rz", "ot"};
static const char* kCvSample[27] = {"savep_shi_0000", "savep_sav_0000", "savep_rin_0000", "savep_sak_0000", "savep_iri_0000", "savep_tig_0000",
    "sav0703_arc_0000", "sav0300_ran_0000", "sav0907_rad_0000", "sav0606_cas_0000", "sav0608_koj_0000", "sav0305_bas_0000", "sav1309_gil_0000",
    "sak0721_has_0000", "sav0100_kir_0000", "sav0302_kot_0000", "sav0103_sin_0000", "sav0103_kuz_0000", "sav0103_ise_0000", "sav0312_zok_0000",
    "sav0207_mit_0000", "prg01_sae_0000", "prg01_mak_0000", "sak0522_kag_0000", "sav1101_ser_0000", "sav1101_riz_0000", ""};
static int cvRowOf(const std::string& voice) {
    static const std::map<std::string, int> code = {{"shi", 0}, {"sav", 1}, {"sao", 1}, {"rin", 2}, {"sak", 3}, {"iri", 4}, {"tig", 5}, {"dtg", 5},
        {"arc", 6}, {"ran", 7}, {"rad", 8}, {"cas", 9}, {"dcs", 9}, {"koj", 10}, {"bas", 11}, {"gil", 12}, {"has", 13}, {"kir", 14}, {"kot", 15},
        {"sin", 16}, {"kuz", 17}, {"ise", 18}, {"zok", 19}, {"mit", 20}, {"sae", 21}, {"mak", 22}, {"kag", 23}, {"ser", 24}, {"riz", 25}};
    std::string b = voice.substr(voice.find_last_of('/') + 1);
    size_t a = b.find('_'), e = a == std::string::npos ? a : b.find('_', a + 1);
    if (e == std::string::npos) return 26;
    auto it = code.find(b.substr(a + 1, e - a - 1));
    return it == code.end() ? 26 : it->second;
}
static void playAll(Node& n, const char* label) {
    if (n.hasLabel(label)) n.play(label);
    for (auto& k : n.kids) playAll(*k, label);
}
static void dumpTree(Node& n, int d, int maxd) {
    if (d > maxd) return;
    LOGI("tree %*s%s [%s] img=%s pos=(%.0f,%.0f) size=(%.0f,%.0f) sc=(%.2f,%.2f) vis=%d a=%.2f ev=(%.0f,%.0f,%.2f) act=%s", d * 2, "", n.name.c_str(), n.type.c_str(), n.image.c_str(),
         n.x, n.y, n.w, n.h, n.sx, n.sy, (int)n.visible, gut::evaluate(n).alpha, gut::evaluate(n).x, gut::evaluate(n).y, gut::evaluate(n).sx, n.action.c_str());
    if (!n.labels.empty()) { std::string ls; for (auto& l : n.labels) ls += l.name + "@" + std::to_string(l.frame) + "/" + std::to_string(l.type) + " "; LOGI("tree %*s  labels: %s", d * 2, "", ls.c_str()); }
    for (auto& c : n.kids) dumpTree(*c, d + 1, maxd);
}
static void hide(gut::Layout& L, const char* widget) { if (auto w = L.widget(widget)) w->visible = false; }
static void hideIn(Node* root, const char* name) { if (root) if (Node* n = root->find(name)) n->visible = false; }

// the animated starfield behind every system screen (PC: commenubg_h, frame "commenubg")
static void starBackground(UIScreen& s) {
    s.hasBg = s.bg.load("commenubg_h.gut");
    if (auto w = s.bg.widget("menu_bg")) for (const char* n : {"black", "img_capture", "img_capture_dbg"}) hideIn(w.get(), n);
}

UIScreen& Game::uiPush(const std::string& kind) {
    ui.push_back(std::make_unique<UIScreen>());
    UIScreen& s = *ui.back();
    s.kind = kind;
    s.L.onLoaded = [](gut::Layout& L) { for (auto& w : L.widgets) playAll(*w, "in_start"); L.focus(nullptr); };
    s.L.onClick = [this, &s](Node& n) { uiAction(s, n.action.empty() ? n.tag : n.action); };
    return s;
}

void Game::uiPop() {
    for (auto it = ui.rbegin(); it != ui.rend(); ++it) if (!(*it)->closing) { (*it)->closing = true; return; }
}

// absolute design position / alpha of a node (its animated tracks plus all ancestors)
static void absState(const Node* n, float& x, float& y, float& a) {
    x = y = 0; a = 1;
    for (; n; n = n->parent) { gut::State st = gut::evaluate(*n); x += st.x; y += st.y; a *= st.alpha; }
}
static void listGeometry(UIScreen& s, float& alpha) {
    alpha = 1;
    if (!s.listNode) return;
    float x, y; absState(s.listNode, x, y, alpha);
    s.listX = x; s.listY = y;
}

static void focusSel(UIScreen& s) {
    if (s.sel >= 0 && s.sel < (int)s.nav.size()) s.L.focus(s.nav[s.sel]); else s.L.focus(nullptr);
}

// key hint bar (menu_signal): each hint holds one variant per input (pad, key, pad_l, pad_r, k_pad), all drawn
// at once unless filtered; keep only the keyboard one, and drop the bar on touch screens like the other menus do
void Game::keyHints(UIScreen& s) {
    auto m = s.L.widget("menu_signal");
    if (!m) return;
    if (touchUI()) { m->visible = false; return; }
    std::function<void(Node&)> f = [&](Node& q) { for (auto& k : q.kids) { if (startsWith(k->name, "sig")) { for (auto& v : k->kids) v->visible = v->name == "key"; } else f(*k); } };
    f(*m);
}

// ------------------------------------------------------------------ system menu
void Game::openSysMenu() {
    wantThumb = true;                       // thumbnail for a save made from this menu = the scene right now
    g_audio.stopVoice();
    UIScreen& s = uiPush("menu");
    starBackground(s);
    s.L.load("storymenu_h.gut");
    keyHints(s);
    if (auto w = s.L.widget("menu_bg")) { hideIn(w.get(), "00_configback"); hideIn(w.get(), "title"); }
    auto root = s.L.widget("menu_root");
    if (!root) return;
    // Servant / Weapon libraries are not unlocked in a fresh game; hidden entries close up (54 px rows)
    const char* order[] = {"btn_save", "btn_load", "btn_flowchart", "btn_servant", "btn_weapon", "btn_config", "btn_keyguide", "btn_to_title"};
    float y = 232;
    for (const char* name : order) {
        Node* b = root->find(name);
        if (!b) continue;
        if ((!strcmp(name, "btn_servant") || !strcmp(name, "btn_weapon")) && !flags.count("sv:menu")) { b->visible = false; continue; }
        // PC flashback menu: Save / Load greyed out, no Flowchart / Servant / Weapon
        if (replayFrom && (!strcmp(name, "btn_flowchart") || !strcmp(name, "btn_servant") || !strcmp(name, "btn_weapon"))) { b->visible = false; continue; }
        b->y = y; b->kPos.clear(); y += 54;
        if (replayFrom && (!strcmp(name, "btn_save") || !strcmp(name, "btn_load"))) {
            if (b->hasLabel("disable")) b->play("disable");
            b->disabled = true; continue;
        }
        s.nav.push_back(b);
    }
    playAll(*root, "in_start");
    s.sel = 0; focusSel(s);
}

// ------------------------------------------------------------------ dialogs
void Game::uiDialog(const std::string& textLabel, std::function<void()> yes, bool yesNo) {
    UIScreen& s = uiPush("dialog");
    s.L.load("dialog_h.gut");
    std::string want = yesNo ? "dialog_1" : "dialog_3";
    for (auto& w : s.L.widgets) w->visible = w->name == want;
    s.L.texts["win_comment"] = uiStr(textLabel, textLabel);
    s.onYes = std::move(yes);
    if (auto w = s.L.widget(want)) {
        for (const char* b : {"00_button_yes", "00_button_no", "00_button_ok"}) if (Node* n = w->find(b)) s.nav.push_back(n);
        playAll(*w, "in_start");
    }
    s.sel = 0; focusSel(s);
}

// in-story choice (PC MenuApi: pushView "select_%02d" by option count 2..5, all in select_h.gut;
// window/text = the selecter's question, select_a.. = options, read options in green)
void Game::openChoice(const std::string& question) {
    UIScreen& s = uiPush("choice");
    s.L.load("select_h.gut");
    int n = std::clamp((int)choiceList.size(), 2, 5);
    char want[16]; snprintf(want, sizeof want, "select_%02d", n);
    for (auto& w : s.L.widgets) w->visible = w->name == want;
    auto w = s.L.widget(want);
    if (!w) return;
    if (Node* win = w->find("window")) if (Node* t = win->find("text")) { t->rt = question; t->wrap = true; }
    const Rgba readCol{100 / 255.f, 200 / 255.f, 100 / 255.f, 1};     // PC: read option text #64C864
    for (int i = 0; i < n; i++) {
        std::string bn = std::string("select_") + char('a' + i);
        Node* b = w->find(bn);
        if (!b) continue;
        if (i >= (int)choiceList.size()) { b->visible = false; continue; }
        std::string txt = resolve(choiceList[i].second);
        bool rd = cfg.tintRead && isRead(choiceList[i].first);
        std::function<void(Node&)> fill = [&](Node& q) {
            if (q.type == "TextNode") { q.rt = txt; if (rd) q.textColor = readCol; }
            for (auto& k : q.kids) fill(*k);
        };
        fill(*b);
        s.nav.push_back(b);
    }
    playAll(*w, "in_start");
    s.sel = 0; focusSel(s);
}

void Game::returnToTitle() {
    ui.clear();
    g_audio.stopAll();
    stack.clear(); msgq.clear(); wait = WNone; ffTarget = -1;
    g_textbox.clear(); backlog.clear(); logCur.clear();
    autoMode = skipMode = false;
    // a flashback returns to the Gallery over the title menu, so the title must be built in its pressed (menu)
    // state: built unpressed, the "press" prompt would show after leaving the Gallery and ignore taps
    mode = MTitle; titlePressed = replayFrom != 0; titleSettings = false;
    attract = 0; attractIdx = 0; titleIdle = 0; pageHist.clear();   // PC resets the movie index (+0x60) and idle time with the title
    buildTitle();
    if (int r = replayFrom) {   // a flashback ends where it was started (PC: Ending List / Gallery Flowchart)
        replayFrom = 0; openGallery();
        if (r == 1) openEndings(); else openFlowchart();
    }
}

// ------------------------------------------------------------------ save / load
static std::string slotPath(const std::string& dir, int i, const char* ext) {
    char b[32];
    if (i == 1000 /* kAutoSlot */ || i == 1001) snprintf(b, sizeof b, "%s.%s", i == 1000 ? "autoslot" : "quickslot", ext);
    else snprintf(b, sizeof b, "slot%03d.%s", i + 1, ext);
    return dir + b;
}
static std::string field(const std::string& s, const std::string& key) {
    size_t a = s.find("\n#" + key + "=");
    if (a == std::string::npos) { if (startsWith(s, "#" + key + "=")) a = 0; else return ""; } else a++;
    a += key.size() + 2;
    size_t e = s.find('\n', a);
    return s.substr(a, e == std::string::npos ? e : e - a);
}

static int kanjiNum(const std::string& s) {   // 一..十六 -> 1..16
    static const char* d[] = {"一", "二", "三", "四", "五", "六", "七", "八", "九"};
    int v = 0; size_t i = 0;
    while (i < s.size()) {
        if (s.compare(i, 3, "十") == 0) { v = (v == 0 ? 1 : v) * 10; i += 3; continue; }
        bool hit = false;
        for (int k = 0; k < 9; k++) if (s.compare(i, 3, d[k]) == 0) { v = (v / 10) * 10 + (v % 10) + k + 1; i += 3; hit = true; break; }
        if (!hit) break;
    }
    return v;
}

std::string Game::sceneTitle(int* route) const {
    // "セイバールート三日目" -> Fate, Day 3 ; prologue -> Prologue
    const std::string& n = fc.name;
    int r = 3; std::string day;
    if (startsWith(n, "セイバー")) r = 0; else if (startsWith(n, "凛")) r = 1; else if (startsWith(n, "桜")) r = 2;
    size_t p = n.find("ルート");
    if (p != std::string::npos) {
        int d = kanjiNum(n.substr(p + strlen("ルート")));
        char lbl[64]; snprintf(lbl, sizeof lbl, "string_flowchart_route_string_type_day%02d", d);
        day = uiStr(lbl, "Day " + std::to_string(d));
    } else day = uiStr("string_route_str_prologue", "Prologue");
    if (route) *route = r;
    auto it = fc.nodes.find(node);
    std::string scene;
    if (it != fc.nodes.end() && !it->second.title.empty()) {
        std::string t = it->second.title;
        if (startsWith(t, "$$$")) t = t.substr(3, t.size() - 6);
        if (const std::string* x = g_text.get(t)) scene = *x;
    }
    return scene.empty() ? day : scene;          // PC: the flowchart text alone ("Day 16: Before dawn / ...", "Conclusion / ...")
}

void Game::captureThumb() {
    std::vector<uint8_t> px;
    if (!g_gfx.readFrame(px)) return;
    thumb.assign(TW * TH * 4, 0);
    const int f = Gfx::W / TW;   // 6x6 box filter
    for (int y = 0; y < TH; y++) for (int x = 0; x < TW; x++) {
        unsigned acc[4] = {0, 0, 0, 0};
        for (int j = 0; j < f; j++) { const uint8_t* p = &px[((size_t)(y * f + j) * Gfx::W + x * f) * 4]; for (int i = 0; i < f; i++, p += 4) for (int c = 0; c < 4; c++) acc[c] += p[c]; }
        for (int c = 0; c < 4; c++) thumb[((size_t)y * TW + x) * 4 + c] = (uint8_t)(acc[c] / (f * f));
        thumb[((size_t)y * TW + x) * 4 + 3] = 255;
    }
}

Game::SlotInfo& Game::slotInfo(int i) {
    auto it = slotCache.find(i);
    if (it != slotCache.end()) return it->second;
    SlotInfo& si = slotCache[i];
    Bytes b;
    if (!readHostFile(slotPath(saveDir, i, "sav"), b)) return si;
    std::string s(b.begin(), b.end());
    si.used = true;
    si.title = field(s, "title"); si.comment = field(s, "comment"); si.time = field(s, "time");
    std::string r = field(s, "route"); si.route = r.empty() ? 3 : atoi(r.c_str());
    Bytes t;
    if (readHostFile(slotPath(saveDir, i, "thm"), t) && t.size() == (size_t)TW * TH * 4) si.thumb = g_gfx.fromPixels(t.data(), TW, TH);
    return si;
}

static std::string excerpt(std::string s, size_t maxChars) {
    for (auto& c : s) if (c == '\n' || c == '\t') c = ' ';
    s = trim(s);
    size_t i = 0, n = 0;
    while (i < s.size() && n < maxChars) { utf8Next(s, i); n++; }
    return i < s.size() ? s.substr(0, i) + "..." : s;
}

bool Game::saveSlot(int i) {
    if (fc.name.empty() || node < 0) return false;
    int route = 3;
    std::string title = sceneTitle(&route);
    std::string comment = excerpt(!logCur.empty() ? logCur : !backlog.empty() ? backlog.back().text : "", 60);
    char tb[64]; time_t now = time(nullptr); strftime(tb, sizeof tb, "%Y/%m/%d %H:%M:%S", localtime(&now));
    std::string s = "#fcf=" + fc.name + "\n#node=" + std::to_string(node) + "\n#clicks=" + std::to_string(clicks) +
                    "\n#route=" + std::to_string(route) + "\n#title=" + title + "\n#comment=" + comment + "\n#time=" + tb + "\n";
    for (auto& kv : nodeFlags) s += kv.first + "=" + std::to_string(kv.second) + "\n";
    bool ok = writeHostFile(slotPath(saveDir, i, "sav"), s);
    if (ok && !thumb.empty()) writeHostFile(slotPath(saveDir, i, "thm"), std::string(thumb.begin(), thumb.end()));
    slotCache.erase(i);
    LOGI("save: slot %d %s node %d clicks %d", i + 1, fc.name.c_str(), node, clicks);
    return ok;
}

bool Game::loadSlot(int i) { return loadFile(slotPath(saveDir, i, "sav")); }

bool Game::loadFile(const std::string& path) {
    Bytes b;
    if (!readHostFile(path, b)) return false;
    std::string s(b.begin(), b.end());
    std::string stem = field(s, "fcf");
    if (stem.empty()) return false;
    int n = atoi(field(s, "node").c_str());
    int clk = atoi(field(s, "clicks").c_str());
    flags.clear();
    for (auto& l : split(s, "\n")) { size_t e = l.find('='); if (e != std::string::npos && !l.empty() && l[0] != '#') flags[l.substr(0, e)] = atoi(l.c_str() + e + 1); }
    resetScene();
    pageHist.clear();
    ffTarget = clk > 0 ? clk : -1;   // set first: resuming inside a read scene must not ask "Skip this scene?"
    startFlow(stem, n);
    LOGI("load: %s node %d, replaying %d clicks", stem.c_str(), n, clk);
    return true;
}

void Game::resetScene(bool keepBgm) {  // before starting a scene from outside the script (load, flowchart jump, rewind)
    ui.clear();
    if (keepBgm) g_audio.stopAllButBgm(); else g_audio.stopAll();
    ffBgmSet = false; ffBgm.clear();
    stack.clear(); msgq.clear(); wait = WNone; moves.clear();
    g_textbox.clear(); g_textbox.setStyle(TextStyle::Main); interlude = false; noSkip = lockReveal = clickSkipOff = false; cpsOverride = 0; demoL = demoP = 0;
    backlog.clear(); logCur.clear(); logVoice.clear(); lastVoice.clear();
    cond = CNone; contrast = darken = smudge = 0; cinesco = cinescoKeep = false; flickDur = 0;
    autoMode = skipMode = false; staff = StaffRoll(); movie.close(); talkBg = talkPrev = nullptr;
    setBg("black", true); fgs.clear(); overlayOn = false;
}

// ------------------------------------------------------------------ flowchart
// flowc_gen_h.gut holds one generated chart per day (flw_sb01d = Saber route day 1); node buttons are
// named by .fcf node id. Read scenes show their thumbnail (%02dday_%droute_%02d) and can be jumped to.
static std::string kanjiDay(int d) {
    static const char* k[] = {"", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
    if (d < 10) return k[d];
    return std::string(d >= 20 ? k[d / 10] : "") + "十" + k[d % 10];
}
bool Game::chartReached(const std::string& chart) const {
    auto it = gflags.lower_bound("_r:" + chart + ":");
    return it != gflags.end() && startsWith(it->first, "_r:" + chart + ":");
}
// layout node "DDday_Rroute_NN": R 0 Fate, 1 UBW, 2 HF, 3 prologue, 4 last episode; DD = chart day - 1; NN = fcf node id
std::string Game::flowChart(int route, int day) {
    if (route == 3) return "prologue";
    static const char* r[] = {"セイバールート", "凛ルート", "桜ルート"};
    if (route < 0 || route > 2) return "";
    return std::string(r[route]) + kanjiDay(day + 1) + "日目";
}
bool Game::flowReached(int route, int day) const {
    if (route == 4) return gflags.count("clear_sb") && gflags.count("clear_rn") && gflags.count("clear_sk");
    std::string c = flowChart(route, day);
    if (c.empty()) return false;
    if (c == fc.name || chartReached(c)) return true;
    if (!g_vfs.exists("root/data/kag/" + c + ".fcf"))             // ending nodes after the last day
        return gflags.count(route == 0 ? "clear_sb" : route == 1 ? "clear_rn" : "clear_sk") > 0;
    return false;
}
static bool parseFlowNode(const std::string& n, int& day, int& route, int& id) {
    return sscanf(n.c_str(), "%2dday_%1droute_%d", &day, &route, &id) == 3 && n.find("day_") == 2;
}

void Game::openFlowchart() {
    UIScreen& s = uiPush("flow");
    starBackground(s);
    if (!s.L.load("flowchart_h.gut")) return;
    if (SDL_getenv("FSNR_DUMP")) for (auto& w : s.L.widgets) dumpTree(*w, 0, atoi(SDL_getenv("FSNR_DUMP")));
    auto root = s.L.widget("menu_root");
    Node* slv = root ? root->find("slv_flowchart") : nullptr;
    // key hint bar: each hint holds one variant per input (pad, key, pad_l, pad_r, k_pad); keep only the keyboard
    // one, and drop the bar on touch screens like the other menus do
    keyHints(s);
    Node* data = slv ? slv->find("flw_data") : nullptr;
    if (!data) { LOGE("ui: flowchart layout missing"); return; }
    if (auto ib = s.L.widget("menu_info")) ib->visible = false;
    if (auto fw = s.L.widget("focus_win")) fw->visible = false;          // exe-driven cursor (was the stray box)
    if (Node* sd = slv->find("scroll_dummy")) sd->visible = false;
    if (Node* vb = slv->find("vscrollbar")) vb->visible = false;
    s.view = slv; slv->clip = true;
    s.contents = data; s.contentW = data->w; s.contentH = data->h;
    // day columns and the band labels the exe places per frame
    s.dayX.clear(); s.dayLabels.clear(); s.routeLabels.clear();
    for (int d = 0; d < 16; d++) {
        char nm[32]; snprintf(nm, sizeof nm, "day_line%d", d);
        Node* l = data->find(nm); s.dayX.push_back(l ? l->x : (s.dayX.empty() ? 0 : s.dayX.back()));
        snprintf(nm, sizeof nm, "day%02d", d);
        Node* dl = slv->find(nm);
        if (dl) if (Node* t = dl->find("txt_day")) {
            char key[64]; snprintf(key, sizeof key, "string_flowchart_route_string_type_day%02d", d + 1);
            t->rt = uiStr(key, (lang == "us" ? "Day " : "") + std::to_string(d + 1) + (lang == "us" ? "" : "日目"));
        }
        s.dayLabels.push_back(dl);
    }
    for (const char* r : {"route_ubw", "route_fsn", "route_hf", "route_prologue"}) s.routeLabels.push_back(slv->find(r));
    auto dayAt = [&](float x) { int d = 0; for (int i = 0; i < (int)s.dayX.size(); i++) if (x >= s.dayX[i]) d = i; return d; };
    auto bandAt = [](float y) { return y < 930 ? 1 : y < 1750 ? 0 : 2; };   // route_line?1 / ?2 separators
    // nodes: read scenes jump, unread ones show the lock, days not reached yet are hidden
    std::map<std::string, Flowchart> charts;
    s.nav.clear();
    Node* here = nullptr; float lastX = -1; Node* last = nullptr;
    for (auto& k : data->kids) {
        int day, route, id;
        if (startsWith(k->name, "day_line") || startsWith(k->name, "route_line")) continue;
        if (!parseFlowNode(k->name, day, route, id)) {        // connector lines: hide with the day they belong to
            if (Node* im = k->find("image")) {                    // 06_line has no texture: the exe assigns flow_lineh/v
                bool hz = k->w >= k->h;
                im->image = hz ? "flow_lineh" : "flow_linev";
                im->kPos.clear(); im->x = hz ? 0 : -1; im->y = hz ? -1 : 0;
                im->w = hz ? k->w : 3; im->h = hz ? 3 : k->h;
            }
            int d = dayAt(k->x), r = bandAt(k->y);
            if (k->y < 700 && d <= 1) r = 3;
            k->visible = flowReached(r, d) || (r == 1 && flowReached(3, d));
            continue;
        }
        bool reached = flowReached(route, day);
        k->visible = reached;
        std::string chart = flowChart(route, day);
        bool read = reached && !chart.empty() && (gflags.count("_r:" + chart + ":" + std::to_string(id)) || (chart == fc.name && id == node));
        bool scene = false;
        if (!chart.empty() && g_vfs.exists("root/data/kag/" + chart + ".fcf")) {
            Flowchart& f = charts[chart]; if (f.nodes.empty()) f.load(chart);
            auto it = f.nodes.find(id); scene = it != f.nodes.end() && (it->second.type == FlowNode::Scene || it->second.type == FlowNode::Selecter);   // choice nodes jump back to the choice
        }
        if (SDL_getenv("FSNR_FLOWDBG")) LOGI("flownode %s chart=%s id=%d scene=%d", k->name.c_str(), chart.c_str(), id, (int)scene);
        k->action = scene && read ? "flow:" + chart + "|" + std::to_string(id) : "";
        if (Node* cl = k->find("img_close")) cl->visible = !read;
        if (Node* th = k->find("img_thumb")) {
            if (read && g_vfs.asset(k->name)) th->image = "asset:" + k->name;   // patch.dat scene thumbnail
            else th->visible = read;                                          // locked nodes: only the lock art
        }
        k->disabled = k->action.empty();
        if (!k->disabled) { s.nav.push_back(k.get()); if (k->x > lastX) { lastX = k->x; last = k.get(); } }
        if (chart == fc.name && id == node) here = k.get();
    }
    std::sort(s.nav.begin(), s.nav.end(), [](Node* a, Node* b) { return a->x != b->x ? a->x < b->x : a->y < b->y; });
    if (s.nav.empty() && !here) { if (auto b = s.L.widget("menu_back")) if (Node* n = b->find("no_flw")) n->visible = true; }
    Node* c = here ? here : last;
    float maxX = std::max(0.f, s.contentW - slv->w), maxY = std::max(0.f, s.contentH - slv->h);
    if (c) {
        s.scrollX = s.scrollXTarget = std::clamp(c->x + c->w * c->sx / 2 - slv->w / 2, 0.f, maxX);
        s.scroll = s.scrollTarget = std::clamp(c->y + c->h * c->sy / 2 - slv->h / 2, 0.f, maxY);
    }
    s.sel = -1;
    for (int i = 0; i < (int)s.nav.size(); i++) if (s.nav[i] == c) s.sel = i;
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) (void)n;
}

void Game::flowHover(UIScreen& s) {       // per frame: sticky day / route labels, scene info for the node under the cursor
    if (!s.view || !s.contents) return;
    s.contents->x = -s.scrollX;
    for (size_t d = 0; d < s.dayLabels.size(); d++) if (Node* l = s.dayLabels[d]) {
        float x = s.dayX[d] - s.scrollX + 12;
        float next = d + 1 < s.dayX.size() ? s.dayX[d + 1] - s.scrollX : 1e9f;
        x = std::min(std::max(x, 12.f), next - 212);                  // stick to the left edge inside its column
        l->kPos.clear(); l->x = x; l->y = 4;
        bool any = false; for (int r = 0; r < 4 && !any; r++) any = flowReached(r, (int)d);
        l->visible = any && x < s.view->w && next > 0;
    }
    static const float bandY[4] = {110, 930, 1750, 110}, bandEnd[4] = {930, 1750, 2570, 930};
    static const int bandRoute[4] = {1, 0, 2, 3};
    for (int i = 0; i < 4; i++) if (Node* l = s.routeLabels[i]) {
        l->kPos.clear(); l->x = 0;
        l->y = std::clamp(bandY[i] - s.scroll + 8, 48.f, bandEnd[i] - s.scroll - 56);   // below the day row   // stays inside its band
        bool on = false; for (int d = 0; d < 17 && !on; d++) on = flowReached(bandRoute[i], d);
        if (i == 3) on = on && s.scrollX < s.dayX[std::min<size_t>(2, s.dayX.size() - 1)];   // prologue only over days 1-2
        if (i == 0) on = on && s.scrollX + s.view->w > s.dayX[std::min<size_t>(2, s.dayX.size() - 1)];
        l->visible = on && l->y > -40 && l->y < s.view->h;
    }
    Node* h = nullptr;
    for (auto* n : s.nav) if (n->hover) { h = n; break; }
    std::string sub;
    if (h && startsWith(h->action, "flow:")) {
        static std::map<std::string, Flowchart> cache;
        auto p = split(h->action.substr(5), "|");
        Flowchart& f = cache[p[0]];
        if (f.nodes.empty()) f.load(p[0]);
        auto it = f.nodes.find(atoi(p.size() > 1 ? p[1].c_str() : "0"));
        if (it != f.nodes.end()) {
            std::string t = it->second.title;
            if (startsWith(t, "$$$")) t = t.substr(3, t.size() - 6);
            if (const std::string* x = g_text.get(t)) sub = *x;
        }
    }
    if (auto ib = s.L.widget("menu_info")) {
        ib->visible = !sub.empty();
        if (Node* t = ib->find("txt_title")) t->rt = sub;
        if (Node* th = ib->find("img_thumb")) if (h) if (Node* src = h->find("img_thumb")) th->image = src->image;
    }
}

bool Game::flowEvent(UIScreen& s, const SDL_Event& e) {
    float maxS = s.view ? std::max(0.f, s.contentH - s.view->h) : 0, maxX = s.view ? std::max(0.f, s.contentW - s.view->w) : 0;
    bool flow = s.kind == "flow";
    switch (e.type) {
    case SDL_MOUSEWHEEL:
        if (flow) s.scrollXTarget = std::clamp(s.scrollXTarget - (e.wheel.y + e.wheel.x) * 160.f, 0.f, maxX);
        else s.scrollTarget = std::clamp(s.scrollTarget - e.wheel.y * 120.f, 0.f, maxS);
        return true;
    case SDL_KEYDOWN:
        if (!flow) return false;
        if (e.key.keysym.sym == SDLK_PAGEUP) { s.scrollXTarget = std::clamp(s.scrollXTarget - 900.f, 0.f, maxX); return true; }
        if (e.key.keysym.sym == SDLK_PAGEDOWN) { s.scrollXTarget = std::clamp(s.scrollXTarget + 900.f, 0.f, maxX); return true; }
        if (e.key.keysym.sym == SDLK_LEFT || e.key.keysym.sym == SDLK_RIGHT || e.key.keysym.sym == SDLK_UP || e.key.keysym.sym == SDLK_DOWN) {
            if (s.nav.empty()) return true;
            Node* cur = s.sel >= 0 && s.sel < (int)s.nav.size() ? s.nav[s.sel] : s.nav[0];
            int dx = e.key.keysym.sym == SDLK_RIGHT ? 1 : e.key.keysym.sym == SDLK_LEFT ? -1 : 0;
            int dy = e.key.keysym.sym == SDLK_DOWN ? 1 : e.key.keysym.sym == SDLK_UP ? -1 : 0;
            int best = -1; float bd = 1e18f;
            for (int i = 0; i < (int)s.nav.size(); i++) {          // nearest node in that direction
                float ex = s.nav[i]->x - cur->x, ey = s.nav[i]->y - cur->y;
                if (dx && ex * dx <= 1) continue;
                if (dy && ey * dy <= 1) continue;
                float d = dx ? std::fabs(ex) + 3 * std::fabs(ey) : std::fabs(ey) + 3 * std::fabs(ex);
                if (d < bd) { bd = d; best = i; }
            }
            if (best >= 0) {
                s.sel = best; s.L.focus(s.nav[best]);
                Node* n = s.nav[best];
                s.scrollXTarget = std::clamp(n->x + 76 - s.view->w / 2, 0.f, maxX);
                s.scrollTarget = std::clamp(n->y + 42 - s.view->h / 2, 0.f, maxS);
            }
            return true;
        }
        return false;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button == SDL_BUTTON_LEFT) { s.dragX = (float)e.button.x; s.dragY = (float)e.button.y; s.dragScroll = s.scroll; s.dragScrollX = s.scrollX; s.dragged = false; }
        return false;
    case SDL_MOUSEMOTION:
        if (s.dragY >= 0 && (e.motion.state & SDL_BUTTON_LMASK)) {
            float dy = ((float)e.motion.y - s.dragY) / 1.5f, dx = flow ? ((float)e.motion.x - s.dragX) / 1.5f : 0;
            if (std::hypot(dx, dy) > 12) s.dragged = true;
            if (s.dragged) {
                s.scroll = s.scrollTarget = std::clamp(s.dragScroll - dy, 0.f, maxS);
                if (flow) s.scrollX = s.scrollXTarget = std::clamp(s.dragScrollX - dx, 0.f, maxX);
                return true;
            }
        }
        return false;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT) {
            bool dr = s.dragged; s.dragY = -1; s.dragX = -1; s.dragged = false;
            if (dr) { s.L.mouseUp(-1e6f, -1e6f); return true; }   // a drag never clicks a node
        }
        return false;
    default: return false;
    }
}

void Game::openKeyguide() {
    UIScreen& s = uiPush("keyguide");
    starBackground(s);
    if (!s.L.load("keyguide_h.gut")) { LOGE("ui: keyguide layout missing"); return; }
    for (auto& w : s.L.widgets) playAll(*w, "in_start");
    // the PC table lives in slv_st; slv_nx holds the console guide images, menu_signal the pad hints
    if (auto r = s.L.widget("menu_root")) {
        hideIn(r.get(), "slv_nx");
        if (Node* ci = r->find("comp_img")) for (auto& k : ci->kids) if (k->image == "guide_09") k->visible = false;
        if (touchUI()) if (Node* st = r->find("slv_st")) st->visible = false;   // touch: gesture list instead
        if (Node* st = r->find("slv_st")) {
            s.view = st; st->clip = true;
            if (Node* c = st->find("contents")) {
                s.contents = c;
                float h = 0;
                std::function<void(Node&, float)> ext = [&](Node& n, float oy) { h = std::max(h, oy + n.y + n.h); for (auto& k : n.kids) ext(*k, oy + n.y); };
                for (auto& k : c->kids) ext(*k, 0);
                s.contentH = std::max(h, c->h);
            }
            if (Node* vb = st->find("vscrollbar")) s.bar = vb;
        }
    }
    if (auto m = s.L.widget("menu_signal")) m->visible = false;
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
}

// generic layout screen used by the extras pages (gallery hub, CG, music, movie, servant status)
UIScreen& Game::openExtraScreen(const std::string& kind, const std::string& file) {
    UIScreen& s = uiPush(kind);
    starBackground(s);
    if (!file.empty() && !s.L.load(file)) LOGE("ui: %s missing", file.c_str());
    for (auto& w : s.L.widgets) playAll(*w, "in_start");
    if (auto m = s.L.widget("menu_signal")) m->visible = false;
    for (const char* v : {"menu_picture", "menu_movie"}) if (auto m = s.L.widget(v)) m->visible = false;   // full-screen viewers (black)
    if (const char* h = SDL_getenv("FSNR_HIDE")) for (auto& nm : split(h, ",")) for (auto& w : s.L.widgets) { if (w->name == nm) w->visible = false; else if (Node* q = w->find(nm)) q->visible = false; }
    if (int d = SDL_getenv("FSNR_DUMP") ? atoi(SDL_getenv("FSNR_DUMP")) : 0) for (auto& w : s.L.widgets) dumpTree(*w, 0, d);
    return s;
}

void Game::openSlots(bool save) {
    UIScreen& s = uiPush(save ? "save" : "load");
    starBackground(s);
    s.L.load(save ? "savegame_h.gut" : "loadgame_h.gut");
    hide(s.L, "menu_signal");
    auto root = s.L.widget("menu_root");
    Node* lst = root ? root->find(save ? "lst_save" : "lst_load") : nullptr;
    Node* tmpl = lst ? lst->find("lit_save") : nullptr;
    if (!tmpl && lst) tmpl = lst->find("lit_load");
    if (!tmpl) { LOGE("ui: slot template missing"); return; }
    lst->visible = false;
    s.listNode = lst; float la; listGeometry(s, la);
    s.itemH = tmpl->h; s.listH = 532;
    // PC Load: autosave / quicksave entries come first (only once written); Save lists the numbered slots
    if (!save) for (int sp : {kAutoSlot, kQuickSlot}) if (slotInfo(sp).used) s.ids.push_back(sp);
    for (int i = 0; i < SLOTS; i++) s.ids.push_back(i);
    for (size_t i = 0; i < s.ids.size(); i++) {
        gut::NodeP it = gut::clone(*tmpl, nullptr);
        it->hover = true; gut::Layout::setHover(*it, false);
        s.items.push_back(it);
    }
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
    // start at the most recently written slot
    int newest = 0; std::string best;
    for (int i = 0; i < (int)s.ids.size(); i++) { SlotInfo& si = slotInfo(s.ids[i]); if (si.used && si.time > best) { best = si.time; newest = i; } }
    s.hoverItem = newest;
    listScrollTo(s, newest);
    s.scroll = s.scrollTarget;
    gut::Layout::setHover(*s.items[newest], true);
    if (auto w = s.L.widget("menu_title")) playAll(*w, "in_start");
}

void Game::listScrollTo(UIScreen& s, int i) {
    float total = s.itemH * (s.items.empty() ? (float)s.rows.size() : (float)s.items.size());
    float maxS = std::max(0.f, total - s.listH);
    float top = i * s.itemH, bot = top + s.itemH;
    if (top < s.scrollTarget) s.scrollTarget = top;
    if (bot > s.scrollTarget + s.listH) s.scrollTarget = bot - s.listH;
    s.scrollTarget = std::clamp(s.scrollTarget, 0.f, maxS);
}

// ------------------------------------------------------------------ backlog
void Game::logFlush() {
    std::string t = trim(logCur);
    if (!t.empty()) {
        backlog.push_back({t, logVoice});
        while (backlog.size() > 1000) { backlog.pop_front(); if (pageLog) pageLog--; }
    }
    logCur.clear(); logVoice.clear();
}

void Game::openBacklog() {
    logFlush();
    if (backlog.empty()) return;
    UIScreen& s = uiPush("log");
    s.L.load("history_h.gut");
    hide(s.L, "menu_signal");
    auto root = s.L.widget("menu_history");
    Node* lst = root ? root->find("lst_history") : nullptr;
    Node* tmpl = lst ? lst->find("lit_log") : nullptr;
    if (!tmpl) { LOGE("ui: backlog template missing"); return; }
    lst->visible = false;
    s.listNode = lst; float la; listGeometry(s, la);
    s.itemH = 46; s.listH = lst->h;
    Node* txt = tmpl->find("txt_log");
    int px = (int)std::lround((txt ? txt->fontSize : 24) * 1.5f);
    int maxW = (int)((txt ? txt->w : 968) * 1.5f) - 10;
    for (auto& e : backlog) {
        auto lines = g_textbox.wrap(e.text, px, maxW);
        for (size_t k = 0; k < lines.size(); k++) s.rows.push_back({lines[k], k == 0 ? e.voice : ""});
        s.rows.push_back({"", ""});   // gap between entries
    }
    for (int k = 0; k < 2; k++) {     // [0] normal row, [1] row under the cursor
        gut::NodeP it = gut::clone(*tmpl, nullptr);
        it->hover = true; gut::Layout::setHover(*it, false);
        if (k) gut::Layout::setHover(*it, true);
        s.items.push_back(it);
    }
    s.scrollTarget = std::max(0.f, s.rows.size() * s.itemH - s.listH);
    s.scroll = s.scrollTarget;
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
}

// ------------------------------------------------------------------ list drawing
void Game::slotDraw(UIScreen& s) {
    float la; listGeometry(s, la);
    float a = s.fade * la;
    if (a <= 0.002f) return;
    float sx, sy0, sy1; gut::Layout::toScreen(0, s.listY, sx, sy0); gut::Layout::toScreen(0, s.listY + s.listH, sx, sy1);
    SDL_Rect clip{0, (int)sy0, Gfx::W, (int)(sy1 - sy0)};
    g_gfx.clip(&clip);
    if (s.kind == "log") {
        int first = std::max(0, (int)(s.scroll / s.itemH));
        for (int i = first; i < (int)s.rows.size(); i++) {
            float y = s.listY + i * s.itemH - s.scroll;
            if (y > s.listY + s.listH) break;
            auto& r = s.rows[i];
            if (r.first.empty()) continue;
            Node& it = *s.items[i == s.hoverItem ? 1 : 0];
            if (Node* v = it.find("voice")) v->visible = !r.second.empty();
            s.L.texts["txt_log"] = r.first;
            s.L.drawAt(it, s.listX, y, a);
        }
        s.L.texts.erase("txt_log");
    } else {
        for (int i = 0; i < (int)s.items.size(); i++) {
            float y = s.listY + i * s.itemH - s.scroll;
            if (y + s.itemH < s.listY || y > s.listY + s.listH) continue;
            int id = i < (int)s.ids.size() ? s.ids[i] : i;
            SlotInfo& si = slotInfo(id);
            Node& it = *s.items[i];
            // PC 0x14024d12f: auto/quick rows show icon_mode (chip 1 auto, 0 quick) and the *_a backgrounds
            bool sp = id >= kAutoSlot;
            for (const char* nm : {"bg", "bg_sel", "bg_focus", "bg_sel2"}) if (Node* n = it.find(nm)) n->visible = !sp;
            for (const char* nm : {"bg_a", "bg_sel_a", "bg_focus_a", "bg_sel2_a"}) if (Node* n = it.find(nm)) n->visible = sp;
            if (Node* n = it.find("no_data")) n->visible = !si.used;
            if (Node* n = it.find("data")) n->visible = si.used;
            if (Node* n = it.find("icon_route")) { n->chip = si.route; n->visible = si.used; }
            if (Node* n = it.find("icon_mode")) { n->visible = sp; n->chip = id == kAutoSlot ? 1 : 0; }
            char no[16]; snprintf(no, sizeof no, "No.%03d", id + 1);
            if (sp) no[0] = 0;
            s.L.texts["txt_no"] = no;
            s.L.texts["txt_new"] = "N e w";
            s.L.texts["txt_title"] = si.title; s.L.texts["txt_comment"] = si.comment; s.L.texts["txt_time"] = si.time;
            s.L.drawAt(it, s.listX, y, a);
            if (si.used && si.thumb) {
                Node* th = it.find("thumbnail");
                float tx = s.listX + (th ? th->x : 30), ty = y + (th ? th->y : 16), X, Y;
                gut::Layout::toScreen(tx, ty, X, Y);
                g_gfx.draw(*si.thumb, X, Y, (th ? th->w : 200) * 1.5f, (th ? th->h : 112) * 1.5f, a);
            }
        }
        for (const char* k : {"txt_no", "txt_new", "txt_title", "txt_comment", "txt_time"}) s.L.texts.erase(k);
    }
    g_gfx.clip(nullptr);
}

// ------------------------------------------------------------------ actions / navigation
void Game::uiAction(UIScreen& s, const std::string& act) {
    if (s.closing) return;
    LOGI("ui: %s -> %s", s.kind.c_str(), act.c_str());
    if (s.kind == "choice") {
        if (s.after) return;                             // exit animation running
        if (startsWith(act, "select_") && act.size() > 7 && isdigit((unsigned char)act[7])) {
            int i = atoi(act.c_str() + 7);
            // PC: the picked bar flashes (button down), the panel plays out_start (frames 18-54), then the story goes on
            if (i < (int)s.nav.size()) s.nav[i]->play("down_start");
            for (auto& w : s.L.widgets) if (w->visible && w->hasLabel("out_start")) w->play("out_start");
            s.holdT = 36 / 60.f;
            s.after = [this, i] { choose(i); };
        }
        return;
    }
    if (s.kind == "dialog") {
        auto yes = s.onYes, no = s.onNo;
        uiPop();
        if (act == "select_0") { if (yes) yes(); }
        else if (no) no();
        return;
    }
    if (s.kind == "flow") {
        if (startsWith(act, "flow:")) {
            auto p = split(act.substr(5), "|");
            std::string chart = p[0]; int id = p.size() > 1 ? atoi(p[1].c_str()) : -1;
            if (mode == MTitle) {   // Gallery Flowchart (PC): replay just that scene as a flashback, then come back here
                uiDialog("string_scene_replay_confirm", [this, chart, id] {
                    if (!fc.load(chart)) return;
                    std::string f = fc.sceneFile(id);
                    if (f.empty()) return;
                    flags.clear();
                    if (auto it = nodeSnap.find(chart + ":" + std::to_string(id)); it != nodeSnap.end())
                        for (auto& e : split(it->second, "\x1e")) { auto kv = split(e, "\x1f"); if (kv.size() == 2) flags[kv[0]] = atoi(kv[1].c_str()); }
                    for (auto& u : ui) u->closing = true;
                    g_audio.stopBgm(500); g_textbox.clear(); setBg("black", true);
                    node = -1; replayFrom = 2; mode = MPlay;
                    LOGI("flowchart: flashback %s node %d", chart.c_str(), id);
                    callScript(f.substr(strlen("root/data/kag/")), "", false);
                }, true);
                return;
            }
            uiDialog("string_scene_jump_confirm", [this, chart, id] {
                resetScene(); mode = MPlay;
                if (auto it = nodeSnap.find(chart + ":" + std::to_string(id)); it != nodeSnap.end()) {
                    flags.clear();
                    for (auto& e : split(it->second, "\x1e")) { auto kv = split(e, "\x1f"); if (kv.size() == 2) flags[kv[0]] = atoi(kv[1].c_str()); }
                }
                LOGI("flowchart: jump to %s node %d", chart.c_str(), id);
                startFlow(chart, id);
            }, true);
            return;
        }
        if (act == "to_back" || act == "btn_back") { uiPop(); return; }
        return;
    }
    if (s.kind == "config") {
        if (act == "sel_detail") { cfgPage(s, 1); return; }
        if (act == "sel_detail_back") { cfgPage(s, 0); return; }
        if (act == "sel_rst_txtspd") { Settings d; cfg.txtMs = d.txtMs; cfg.readMs = d.readMs; cfg.autoLine = d.autoLine; cfg.autoPage = d.autoPage;
            cfg.win = d.win; cfg.skipAll = d.skipAll; cfg.skipRead = d.skipRead; cfg.tintRead = d.tintRead; cfg.shadow = d.shadow;
            cfg.fadeIn = d.fadeIn; cfg.fadeOut = d.fadeOut; cfgSet("win", (float)d.win); cfgRefresh(s); return; }
        if (act == "sel_ret_sound") { Settings d; cfg.master = d.master; cfg.bgm = d.bgm; cfg.voice = d.voice; cfg.se = d.se; cfg.sys = d.sys;
            cfg.bgmDuck = d.bgmDuck; cfg.voiceCut = d.voiceCut; cfg.voiceAuto = d.voiceAuto; cfg.voiceWait = d.voiceWait;
            cfgSet("master", (float)d.master); cfgRefresh(s); return; }
        if (act == "sel_ret_save") { cfgSet("autosave", 1); cfgRefresh(s); return; }
        if (startsWith(act, "cvmute:")) {
            int i = atoi(act.c_str() + 7); std::string k = std::string("cvm:") + kCvRow[i];
            if (gflags.count(k)) gflags.erase(k); else gflags[k] = 1;
            saveGlobal(); cfgRefresh(s); return;
        }
        if (startsWith(act, "cvtest:")) {
            int i = atoi(act.c_str() + 7);
            if (kCvSample[i][0]) g_audio.playVoice(kCvSample[i]);
            return;
        }
    }
    if (isExtra(s) && extraAction(s, act)) return;
    if (act == "sel_servant") { openServant(); return; }
    if (act == "sel_weapon") { openWeapon(); return; }
    if (act == "to_back" || act == "sel_configback" || act == "btn_back") { uiPop(); return; }
    if (act == "sel_savegame") { openSlots(true); return; }
    if (act == "sel_loadgame") { openSlots(false); return; }
    if (act == "sel_config") { openConfig(); return; }
    if (act == "sel_flowchart") { openFlowchart(); return; }
    if (act == "sel_keyguide" || act == "btn_keyguide") { openKeyguide(); return; }
    if (act == "end_game") { uiDialog(replayFrom ? "string_scene_replay_end_confirm" : "string_back_title_warn", [this] { returnToTitle(); }); return; }
    if (startsWith(act, "slot:")) {
        int i = atoi(act.c_str() + 5);
        if (i >= 0 && i < (int)s.ids.size()) i = s.ids[i];
        if (s.kind == "save") {
            if (slotInfo(i).used) uiDialog("string_save_overwrit_warn", [this, i] { saveSlot(i); });
            else saveSlot(i);
        } else if (s.kind == "load" && slotInfo(i).used) {
            uiDialog("string_load_data_warn", [this, i] { loadSlot(i); });
        }
        return;
    }
    if (startsWith(act, "voice:")) { g_audio.playVoice(act.substr(6)); return; }
}

void Game::uiNav(UIScreen& s, int dir) {
    bool list = s.kind == "save" || s.kind == "load" || s.kind == "log";
    if (list) {
        int n = s.kind == "log" ? (int)s.rows.size() : (int)s.items.size();
        if (n == 0) return;
        int i = s.hoverItem < 0 ? 0 : s.hoverItem + dir;
        if (s.kind == "log") {   // only rows with a voice are selectable; otherwise just scroll
            s.scrollTarget = std::clamp(s.scrollTarget + dir * s.itemH, 0.f, std::max(0.f, n * s.itemH - s.listH));
            return;
        }
        i = std::clamp(i, 0, n - 1);
        if (s.hoverItem >= 0 && s.hoverItem < n) gut::Layout::setHover(*s.items[s.hoverItem], false);
        s.hoverItem = i;
        gut::Layout::setHover(*s.items[i], true);
        listScrollTo(s, i);
        return;
    }
    if (s.nav.empty()) return;
    s.sel = s.sel < 0 ? 0 : (s.sel + dir + (int)s.nav.size()) % (int)s.nav.size();
    focusSel(s);
}

static int listIndex(const UIScreen& s, float sx, float sy) {
    float dx, dy; gut::Layout::toDesign(sx, sy, dx, dy);
    if (dy < s.listY || dy >= s.listY + s.listH || dx < s.listX || dx > s.listX + 900) return -1;
    int i = (int)((dy - s.listY + s.scroll) / s.itemH);
    int n = s.kind == "log" ? (int)s.rows.size() : (int)s.items.size();
    return i >= 0 && i < n ? i : -1;
}

bool Game::uiEvent(const SDL_Event& e) {
    if (ui.empty()) return false;
    UIScreen* top = nullptr;
    for (auto it = ui.rbegin(); it != ui.rend(); ++it) if (!(*it)->closing) { top = it->get(); break; }
    if (!top) return true;
    UIScreen& s = *top;
    // choices take no input while their panel slides in (in_start..in_stop, 17 frames) plus a short margin:
    // a tap meant to stop skip / advance text must not land on an option that just appeared under the finger
    if (s.kind == "choice" && s.age < 0.45f && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP || e.type == SDL_KEYDOWN || e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP)) return true;
    // once an option is picked the panel only plays out: no other option may press, flash or click
    if (s.kind == "choice" && s.after) return true;
    if (s.kind == "config") return cfgEvent(s, e);
    if ((s.kind == "flow" || s.kind == "keyguide") && flowEvent(s, e)) return true;
    if (isExtra(s) && extraEvent(s, e)) return true;
    bool list = s.kind == "save" || s.kind == "load" || s.kind == "log";
    auto activate = [&] {
        if (list && s.hoverItem >= 0 && s.kind != "log") { uiAction(s, "slot:" + std::to_string(s.hoverItem)); return; }
        if (s.sel >= 0 && s.sel < (int)s.nav.size()) { Node* n = s.nav[s.sel]; uiAction(s, n->action.empty() ? n->tag : n->action); }
    };
    auto back = [&] {
        if (s.kind == "dialog") uiAction(s, "select_1");
        else if (s.kind == "choice") openSysMenu();       // a choice is not cancelled; back opens the menu
        else if (s.kind == "music") extraAction(s, "to_back");   // same as btn_back: stop the track, title BGM back
        else uiPop();
    };
    switch (e.type) {
    case SDL_KEYDOWN:
        if (e.key.repeat && e.key.keysym.sym != SDLK_UP && e.key.keysym.sym != SDLK_DOWN) break;
        switch (e.key.keysym.sym) {
        case SDLK_ESCAPE: case SDLK_AC_BACK: case SDLK_x: case SDLK_BACKSPACE: back(); break;
        case SDLK_UP: case SDLK_LEFT: uiNav(s, -1); break;
        case SDLK_DOWN: case SDLK_RIGHT: uiNav(s, 1); break;
        case SDLK_RETURN: case SDLK_SPACE: case SDLK_KP_ENTER: case SDLK_z: activate(); break;
        default: break;
        }
        return true;
    case SDL_MOUSEWHEEL: {
        if (!list) return true;
        int n = s.kind == "log" ? (int)s.rows.size() : (int)s.items.size();
        float maxS = std::max(0.f, n * s.itemH - s.listH);
        if (s.kind == "log" && e.wheel.y < 0 && s.scrollTarget >= maxS - 1) { uiPop(); return true; }   // PC: wheel down past the end closes
        s.scrollTarget = std::clamp(s.scrollTarget - e.wheel.y * s.itemH * (s.kind == "log" ? 3 : 1), 0.f, maxS);
        return true; }
    case SDL_MOUSEMOTION: {
        float mx = (float)e.motion.x, my = (float)e.motion.y;
        if (list && s.dragY >= 0) {
            float d = (my - s.dragY) / 1.5f;
            if (std::fabs(d) > 12) s.dragged = true;
            if (s.dragged) {
                int n = s.kind == "log" ? (int)s.rows.size() : (int)s.items.size();
                s.scroll = s.scrollTarget = std::clamp(s.dragScroll - d, 0.f, std::max(0.f, n * s.itemH - s.listH));
            }
        }
        s.L.mouseMove(mx, my);
        if (list) {
            int i = listIndex(s, mx, my);
            if (s.kind == "log") s.hoverItem = (i >= 0 && !s.rows[i].second.empty()) ? i : -1;
            else if (i >= 0 && i != s.hoverItem) {
                if (s.hoverItem >= 0) gut::Layout::setHover(*s.items[s.hoverItem], false);
                s.hoverItem = i; gut::Layout::setHover(*s.items[i], true);
            }
        }
        return true; }
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button == SDL_BUTTON_RIGHT) { back(); return true; }
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        s.L.mouseMove((float)e.button.x, (float)e.button.y);
        if (s.L.mouseDown((float)e.button.x, (float)e.button.y)) return true;
        if (list) {
            s.pressItem = listIndex(s, (float)e.button.x, (float)e.button.y);
            s.dragY = (float)e.button.y; s.dragScroll = s.scroll; s.dragged = false;
        }
        return true;
    case SDL_MOUSEBUTTONUP: {
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        if (s.L.mouseUp((float)e.button.x, (float)e.button.y)) return true;
        if (list && !s.dragged && s.pressItem >= 0 && s.pressItem == listIndex(s, (float)e.button.x, (float)e.button.y)) {
            int i = s.pressItem;
            if (s.kind == "log") { if (!s.rows[i].second.empty()) uiAction(s, "voice:" + s.rows[i].second); }
            else {
                if (s.hoverItem >= 0 && s.hoverItem != i) gut::Layout::setHover(*s.items[s.hoverItem], false);
                s.hoverItem = i; gut::Layout::setHover(*s.items[i], true);
                uiAction(s, "slot:" + std::to_string(i));
            }
        }
        s.dragY = -1; s.pressItem = -1;
        return true; }
    default: break;
    }
    return true;
}

// ------------------------------------------------------------------ per frame
void Game::uiUpdate(float dt) {
    for (auto& sp : ui) {
        UIScreen& s = *sp;
        s.L.update(dt);
        if (s.hasBg) s.bg.update(dt);
        if (isExtra(s)) extraUpdate(s, dt);
        if (SDL_getenv("FSNR_DUMP_LATE")) { static int fr = 0; if (++fr == 80) for (auto& w : s.L.widgets) dumpTree(*w, 0, atoi(SDL_getenv("FSNR_DUMP_LATE"))); }
        if (s.kind != "log") for (auto& it : s.items) s.L.tick(*it, dt);
        else for (auto& it : s.items) s.L.tick(*it, dt);
        s.scroll += (s.scrollTarget - s.scroll) * std::min(1.f, dt * 14);
        s.scrollX += (s.scrollXTarget - s.scrollX) * std::min(1.f, dt * 14);
        if (std::fabs(s.scrollXTarget - s.scrollX) < 0.5f) s.scrollX = s.scrollXTarget;
        if (std::fabs(s.scrollTarget - s.scroll) < 0.5f) s.scroll = s.scrollTarget;
        s.fade = std::clamp(s.fade + (s.closing ? -dt : dt) * 6, 0.f, 1.f);
        s.age += dt;
        if (s.after && (s.holdT -= dt) <= 0) { auto f = std::move(s.after); s.after = nullptr; f(); break; }   // f may change ui
        if (s.kind == "flow") flowHover(s);
        if (s.contents) {
            s.contents->y = -s.scroll;
            if (s.bar && s.view) if (Node* kb = s.bar->find("button")) {
                float maxS = std::max(1.f, s.contentH - s.view->h);
                kb->kPos.clear(); kb->y = (s.view->h - kb->h) * std::clamp(s.scroll / maxS, 0.f, 1.f);
            }
        }
    }
    for (auto it = ui.begin(); it != ui.end();) {
        if ((*it)->closing && (*it)->fade <= 0) it = ui.erase(it); else ++it;
    }
}

void Game::uiDraw() {
    // full-screen pages cover what is below them; dialogs are drawn over the page underneath
    size_t start = 0;
    for (size_t i = 0; i < ui.size(); i++) if (ui[i]->kind != "dialog") start = i;
    if (start > 0 && ui[start]->under) start--;
    if (start > 0 && ui[start]->fade < 1) start--;
    for (size_t i = start; i < ui.size(); i++) {
        UIScreen& s = *ui[i];
        if (s.hasBg && !s.under) { g_gfx.fillRectF(0, 0, Gfx::W, Gfx::H, Rgba{0, 0, 0, s.fade}); s.bg.draw(s.fade); }
        if (s.under) continue;                       // drawn below the Gallery menu (next block)
        if (i + 1 < ui.size() && ui[i + 1]->under) {  // gallery page: page panel first, the Gallery header/side menu over it
            UIScreen& p = *ui[i + 1];
            p.L.draw(p.fade);
            if (p.kind == "achievements") achDraw(p);
            s.L.draw(s.fade);
            if (!p.items.empty()) slotDraw(p);
            continue;
        }
        if (s.kind == "cg") {   // CG viewer: black backdrop, picture framed like a story background (2040x1200 centred)
            g_gfx.fillRectF(0, 0, Gfx::W, Gfx::H, Rgba{0, 0, 0, s.fade});
            if (s.cgTex) {
                float w = (float)s.cgTex->w, h = (float)s.cgTex->h;
                if (w < Gfx::W) { float k = (float)Gfx::W / w; w *= k; h *= k; }
                g_gfx.draw(*s.cgTex, (Gfx::W - w) / 2, (Gfx::H - h) / 2, w, h, s.fade);
            }
            continue;
        }
        s.L.draw(s.fade);
        if (s.kind == "achievements") achDraw(s);
        if (!s.items.empty()) slotDraw(s);
        if (s.kind == "keyguide" && touchUI()) keyguideTouchDraw(s);
    }
}

bool Game::touchUI() const {
#if defined(__ANDROID__) || defined(__vita__)
    return true;
#else
    return SDL_getenv("FSNR_TOUCHUI") != nullptr;
#endif
}

// Touch + controller guide (replaces the PC keyboard / mouse table on touch devices)
void Game::keyguideTouchDraw(UIScreen& s) {
#ifdef __vita__
    const bool vita = true, android = false;
#elif defined(__ANDROID__)
    const bool vita = false, android = true;
#else
    const bool vita = SDL_getenv("FSNR_VITAUI") != nullptr, android = !vita;
#endif
    struct Row { const char *act, *touch, *pad, *vpad; };
    static const Row rows[] = {
        {"Advance text / Confirm", "Tap", "A", "Cross"},
        {"Fast forward (read text)", "Hold", "Hold RT", "Hold R"},
        {"Previous page / Rewind", "Tap / hold the left edge", "LT  (hold: rewind)", "L  (hold: rewind)"},
        {"Open the menu", "Two-finger tap", "X", "Square"},
        {"Backlog", "Swipe down", "Y", "Triangle"},
        {"Hide text window", "Swipe up  (tap: show)", "B", "Circle"},
        {"Auto mode on / off", "Swipe left", "RB", "Tap R"},
        {"Skip mode on / off", "Swipe right", "-", "-"},
        {"Stop auto / skip", "Tap", "LB  (auto)", "Tap R  (auto)"},
        {"Flowchart", "-", "D-pad up", "D-pad up"},
        {"Quick save / Quick load", "-", "Start / Back", "Start / Select"},
        {"Cancel / Back", "Back\xC2\xAB", "B", "Circle"},
        {"Menus", "Tap", "D-pad + A, left stick: cursor", "D-pad + Cross, left stick: cursor"},
    };
    const float x0 = 440, x1 = 900, x2 = 1340, y0 = 130, rowH = 58;   // 28 px text: 14 px on the Vita panel
    SDL_Color hc{120, 200, 255, 255}, tc{255, 255, 255, 255};
    auto put = [&](const std::string& t, int sz, SDL_Color c, float x, float y) {
        if (TexPtr tx = g_textbox.label(t, sz, c)) g_gfx.draw(*tx, x, y, (float)tx->w, (float)tx->h, s.fade);
    };
    put("Controls", 34, tc, x0, y0 - 10);
    put("Touch screen", 26, hc, x1, y0 - 2);
    put(vita ? "PS Vita buttons" : "Controller", 26, hc, x2, y0 - 2);
    g_gfx.fillRectF(x0, y0 + 46, 1400, 2, Rgba{0.6f, 0.75f, 1, 0.5f * s.fade});
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        float y = y0 + 70 + i * rowH;
        if (i % 2 == 0) g_gfx.fillRectF(x0 - 10, y - 8, 1420, rowH - 4, Rgba{0.3f, 0.5f, 0.9f, 0.12f * s.fade});
        std::string t = rows[i].touch;
        if (android && i == 3) t += "  /  Back button";
        if (android && i == 11) t = "Back button  /  Back\xC2\xAB";
        put(rows[i].act, 28, tc, x0, y);
        put(t, 28, hc, x1, y);
        put(vita ? rows[i].vpad : rows[i].pad, 28, hc, x2, y);
    }
}

// ------------------------------------------------------------------ config (PC: config2_h)
// Basic page (basic_nx: the console/mobile variant without display mode / resolution rows) plus the
// "Advanced Settings" tabs: Text, Sound, Save Data.  Rows are toggle-button sets or sliders bound to Settings.
static const int kTxtPreset[3] = {8, 20, 45};                         // Fast / Normal / Slow (ms per character)
static const int kMix[3][3] = {{50, 100, 70}, {70, 100, 80}, {100, 70, 80}};   // Voices / Normal / BGM: bgm voice se
float Game::cvGain(const std::string& voice) const {
    int r = cvRowOf(voice);
    if (gflags.count(std::string("cvm:") + kCvRow[r])) return 0;
    auto it = gflags.find(std::string("cv:") + kCvRow[r]);
    return it == gflags.end() ? 1.f : (it->second - 1) / 100.f;   // stored +1 so 0 % survives
}
static bool onOffKey(const std::string& k) {
    for (const char* x : {"autosave", "skipRead", "tintRead", "shadow", "fadeIn", "fadeOut", "bgmDuck", "voiceCut", "voiceAuto", "voiceWait"})
        if (k == x) return true;
    return false;
}

void Game::applyConfig() {
    cps = cfg.txtMs > 0 ? 1000.f / cfg.txtMs : 100000.f;
    winAlpha = cfg.win / 100.f;
    float m = cfg.master / 100.f;
    g_audio.bgmVol = m * cfg.bgm / 100.f; g_audio.voiceVol = m * cfg.voice / 100.f;
    g_audio.seVol = m * cfg.se / 100.f;   g_audio.sysVol = m * cfg.sys / 100.f;
    g_audio.applyVolumes();
    g_gfx.stretch = SDL_getenv("FSNR_FIT") ? !strcmp(SDL_getenv("FSNR_FIT"), "stretch") : cfg.fit == 0;
}

float Game::cfgGet(const std::string& k) const {
    if (k == "txtspd") { for (int i = 0; i < 3; i++) if (cfg.txtMs == kTxtPreset[i] && cfg.readMs == kTxtPreset[i]) return (float)i; return 3; }
    if (k == "mix") { for (int i = 0; i < 3; i++) if (cfg.bgm == kMix[i][0] && cfg.voice == kMix[i][1] && cfg.se == kMix[i][2]) return (float)i; return 3; }
    if (k == "lang") return lang == "jp" ? 0.f : lang == "us" ? 1.f : 2.f;
    if (k == "autoLine") return cfg.autoLine;
    if (startsWith(k, "cv:")) { auto it = gflags.find(k); return it == gflags.end() ? 100.f : (float)(it->second - 1); }
    if (k == "autoPage") return cfg.autoPage;
#define G(f) if (k == #f) return (float)cfg.f;
    G(txtMs) G(readMs) G(win) G(skipAll) G(skipRead) G(tintRead) G(shadow) G(fadeIn) G(fadeOut)
    G(master) G(bgm) G(voice) G(se) G(sys) G(bgmDuck) G(voiceCut) G(voiceAuto) G(voiceWait) G(autosave) G(fit)
#undef G
    return 0;
}

void Game::cfgSet(const std::string& k, float v) {
    int iv = (int)std::lround(v);
    if (k == "txtspd") { if (iv >= 0 && iv < 3) cfg.txtMs = cfg.readMs = kTxtPreset[iv]; }
    else if (k == "mix") { if (iv >= 0 && iv < 3) { cfg.bgm = kMix[iv][0]; cfg.voice = kMix[iv][1]; cfg.se = kMix[iv][2]; } }
    else if (k == "lang") { std::string l = iv == 0 ? "jp" : iv == 1 ? "us" : "ck"; if (l != lang) { setLang(l); gut::g_lang = l; } }
    else if (startsWith(k, "cv:")) gflags[k] = std::clamp(iv, 0, 100) + 1;
    else if (k == "autoLine") cfg.autoLine = v;
    else if (k == "autoPage") cfg.autoPage = v;
#define S(f) else if (k == #f) cfg.f = iv;
    S(txtMs) S(readMs) S(win) S(skipAll) S(skipRead) S(tintRead) S(shadow) S(fadeIn) S(fadeOut)
    S(master) S(bgm) S(voice) S(se) S(sys) S(bgmDuck) S(voiceCut) S(voiceAuto) S(voiceWait) S(autosave) S(fit)
#undef S
    applyConfig();
    saveGlobal();
}

static void setTextIn(Node* root, const std::string& key, const std::string& txt) {
    if (!root) return;
    std::function<void(Node&)> w = [&](Node& n) { if (n.type == "TextNode" && (n.tag == key || n.name == key)) n.rt = txt; for (auto& c : n.kids) w(*c); };
    w(*root);
}
static void hideAll(Node* root, std::initializer_list<const char*> names) {
    if (!root) return;
    std::function<void(Node&)> w = [&](Node& n) { for (const char* x : names) if (n.name == x || n.tag == x) n.visible = false; for (auto& c : n.kids) w(*c); };
    w(*root);
}

void Game::openConfig() {
    UIScreen& s = uiPush("config");
    s.L.load("config2_h.gut");
    if (!s.L.widgets.empty()) s.L.widgets[0]->visible = false;     // component template holder
    // labels / buttons belong to the page they are built on
    auto str = [this](const char* l) { return uiStr(l, l); };
    Node* basic = nullptr; Node* detail = nullptr;
    if (auto w = s.L.widget("menu_basic")) { hideIn(w.get(), "basic_st"); basic = w->find("basic_nx"); }
    if (auto w = s.L.widget("menu_detail")) detail = w.get();
    s.L.texts["text"] = "";   // never show layout dummy text
    auto choice = [&](Node* root, const char* set, const char* key, std::vector<const char*> labels, int page) {
        Node* n = root ? root->find(set) : nullptr;
        if (!n) { LOGI("config: no %s", set); return; }
        CfgCtl c; c.key = key; c.page = page;
        for (auto& k : n->kids) if (gut::Layout::isButton(*k)) c.btns.push_back(k.get());
        for (size_t i = 0; i < c.btns.size(); i++) {
            if (i >= labels.size()) { c.btns[i]->visible = false; continue; }
            c.btns[i]->toggle = true;
            setTextIn(c.btns[i], "text", str(labels[i]));
        }
        if (c.btns.size() > labels.size()) c.btns.resize(labels.size());
        s.ctls.push_back(c);
    };
    auto slider = [&](Node* root, const char* gpName, const char* key, float lo, float hi, float step, const char* unit, int page) {
        Node* gp = root ? root->find(gpName) : nullptr;
        if (!gp) { LOGI("config: no %s", gpName); return; }
        CfgCtl c; c.key = key; c.page = page; c.lo = lo; c.hi = hi; c.step = step;
        Node *mn = nullptr, *pl = nullptr, *all = nullptr;
        std::function<void(Node&)> w = [&](Node& n) {
            if (n.type.find("SliderBar") != std::string::npos || n.xsi.find("SliderBar") != std::string::npos) { c.gauge = n.find("gauge"); c.knob = n.find("rd_brt_vol"); }
            else if (gut::Layout::isButton(n)) {
                if (endsWith(n.action, "_min")) mn = &n; else if (endsWith(n.action, "_plus")) pl = &n; else if (endsWith(n.action, "_all")) all = &n;
                return;
            } else if (n.type == "TextNode" && startsWith(n.name, "txt_") && n.name != "txt_unit") c.value = &n;
            for (auto& k : n.kids) w(*k);
        };
        w(*gp);
        if (!c.gauge || !c.knob) { LOGI("config: slider %s incomplete", gpName); return; }
        c.knob->toggle = true; c.knob->kPos.clear();
        c.btns = {mn, pl, all};
        if (all) setTextIn(all, "text", str("m_cnft_prnt_all"));
        setTextIn(gp, "txt_unit", unit ? str(unit) : "");
        s.ctls.push_back(c);
    };
    auto button = [&](Node* b, const char* act, int page) {
        if (!b) return;
        CfgCtl c; c.key = std::string("@") + act; c.page = page; c.btns = {b};
        s.ctls.push_back(c);
    };

    // ---- basic page
    if (basic) {
        setTextIn(basic, "text_textspd", str("m_cnf_txtspd"));
        setTextIn(basic, "text_sound", str("m_cnf_sound"));
        setTextIn(basic, "text_autosave", str("m_cnf_atsave"));
        setTextIn(basic, "text_language", str("m_cnf_language"));
        // port: the gamepad-layout row holds the screen fit choice (Fill = no black bars / Fit = 16:9)
        setTextIn(basic, "text_gamepad", "Screen");
        if (Node* gp = basic->find("btnset_gamepad")) if (Node* sv = basic->find("btnset_save")) if (gp->parent) {
            gut::NodeP n = gut::clone(*sv, gp->parent);
            n->name = "btnset_fit"; n->kPos.clear(); n->x = sv->x; n->y = gp->y + (sv->h < gp->h ? (gp->h - sv->h) / 2 : 0) + 4;
            gp->parent->kids.push_back(n); s.added.push_back(n);
            gp->visible = false;
            choice(basic, "btnset_fit", "fit", {"Fill", "Fit"}, 0);
        }
        choice(basic, "btnset_txtspd", "txtspd", {"m_cnf_txtspd_f", "m_cnf_txtspd_n", "m_cnf_txtspd_s", "m_cnf_txtspd_c"}, 0);
        choice(basic, "btnset_sound", "mix", {"m_cnf_sound_v", "m_cnf_sound_n", "m_cnf_sound_b", "m_cnf_sound_c"}, 0);
        choice(basic, "btnset_save", "autosave", {"m_cnf_atsave_t", "m_cnf_atsave_f"}, 0);
        choice(basic, "btnset_language", "lang", {"m_cnf_lang_j", "m_cnf_lang_e", "m_cnf_lang_c"}, 0);
        if (Node* d = basic->find("btn_detail")) {
            setTextIn(d, "text", str("m_cnf_detail")); setTextIn(d, "text_sel", str("m_cnf_detail"));
            button(d, "sel_detail", 0);
        }
    }
    if (auto w = s.L.widget("com_back")) if (Node* b = w->find("btn_back")) button(b, "sel_configback", 0);
    // ---- detail pages
    if (detail) {
        Node* p1 = detail->find("page1"); Node* p2 = detail->find("page2"); Node* p3 = detail->find("page3");
        hideAll(detail, {"scrollview2", "preview_text1", "preview_text2",
                         "text_savetiming", "gp_svtiming", "text_daysave", "btnset_daysave"});
        if (p1) {
            const char* L1[][2] = {{"text_textspd", "m_cnft_spd"}, {"text_leterspd", "m_cnft_unrd_pch"}, {"text_leterspd2", "m_cnft_read_pch"},
                                   {"text_autotext", "m_cnft_rowint"}, {"text_autopage", "m_cnft_pageint"}, {"text_wincolor", "m_cnft_bg"},
                                   {"text_skipcfg", "m_cnft_skipcfg"}, {"text_skip", "m_cnf_skip_ar"}, {"text_textcol", "m_cnft_textcol"},
                                   {"text_shadow", "m_cnft_shdw"}, {"text_txtanim1", "m_cnft_unrd_efc"}, {"text_txtanim2", "m_cnft_read_efc"}};
            for (auto& l : L1) setTextIn(p1, l[0], str(l[1]));
            choice(p1, "btnset_txtspd", "txtspd", {"m_cnft_spd_f", "m_cnft_spd_n", "m_cnft_spd_s", "m_cnft_spd_c"}, 1);
            slider(p1, "gp_leterspd", "txtMs", 0, 100, 1, "m_cnft_unit_ms", 1);
            slider(p1, "gp_letsp2", "readMs", 0, 100, 1, "m_cnft_unit_ms", 1);
            slider(p1, "gp_autotext", "autoLine", 0, 10, 0.1f, "m_cnft_unit_s", 1);
            slider(p1, "gp_autopage", "autoPage", 0, 10, 0.1f, "m_cnft_unit_s", 1);
            slider(p1, "gp_wincol", "win", 0, 100, 1, "m_cnft_bg_per", 1);
            choice(p1, "btnset_autoskip", "skipAll", {"m_cnft_read", "m_cnft_all"}, 1);
            choice(p1, "btnset_skip", "skipRead", {"m_cnft_atskip_t", "m_cnft_atskip_f"}, 1);
            choice(p1, "btnset_textcol", "tintRead", {"m_cnft_tcol_t", "m_cnft_tcol_f"}, 1);
            choice(p1, "btnset_shadow", "shadow", {"m_cnft_shdw_t", "m_cnft_shdw_f"}, 1);
            choice(p1, "btnset_txtanima", "fadeIn", {"m_cnft_fadein", "m_cnft_fadein_n"}, 1);
            choice(p1, "btnset_txtanimb", "fadeOut", {"m_cnft_fadeout", "m_cnft_fadout_n"}, 1);
            if (Node* r = p1->find("btn_rst_txtspd")) { setTextIn(r, "text", str("m_cnft_reset")); button(r, "sel_rst_txtspd", 1); }
        }
        if (p2) {
            const char* L2[][2] = {{"text_master", "m_cnfs_master"}, {"text_sound", "m_cnfs_balance"}, {"text_bgm", "m_cnfs_bgm"},
                                   {"text_voice", "m_cnfs_voice"}, {"text_se", "m_cnfs_se"}, {"text_system", "m_cnfs_system"},
                                   {"text_voicegain", "m_cnfs_bgmdec"}, {"text_voiceskip", "m_cnfs_voicecut"},
                                   {"text_voiceauto", "m_cnfs_voice_at"}, {"text_voiceplay", "m_cnfs_voice_wt"}};
            for (auto& l : L2) setTextIn(p2, l[0], str(l[1]));
            slider(p2, "gp_master", "master", 0, 100, 1, nullptr, 2);
            choice(p2, "btnset_sound", "mix", {"m_cnfs_bal_v", "m_cnfs_bal_n", "m_cnfs_bal_b", "m_cnfs_bal_c"}, 2);
            slider(p2, "gp_bgm", "bgm", 0, 100, 1, nullptr, 2);
            slider(p2, "gp_voicevol", "voice", 0, 100, 1, nullptr, 2);
            slider(p2, "gp_se", "se", 0, 100, 1, nullptr, 2);
            slider(p2, "gp_system", "sys", 0, 100, 1, nullptr, 2);
            choice(p2, "btnset_vcgain", "bgmDuck", {"m_cnfs_bdec_t", "m_cnfs_bdec_f"}, 2);
            choice(p2, "btnset_vcskip", "voiceCut", {"m_cnfs_vcut_t", "m_cnfs_vcut_f"}, 2);
            choice(p2, "btnset_vcauto", "voiceAuto", {"m_cnfs_bdec_t", "m_cnfs_bdec_f"}, 2);
            choice(p2, "btnset_vcplay", "voiceWait", {"m_cnfs_bdec_t", "m_cnfs_bdec_f"}, 2);
            if (Node* r = p2->find("btn_rst_sound")) { setTextIn(r, "text", str("m_cnfs_reset")); button(r, "sel_ret_sound", 2); }
            setTextIn(p2, "text_voicemute", str("m_cnfs_vcnf"));
            if (Node* gv = p2->find("gp_voice")) for (int i = 0; i < 27; i++) {
                char nm[16]; snprintf(nm, sizeof nm, "cv_line_%02d", i + 1);
                Node* line = gv->find(nm); if (!line) continue;
                if (Node* ic = line->find("cv_icon_00")) ic->visible = false;      // selectable icon variant (console); plain icon stays
                for (const char* h : {"no_cv", "no_name"}) if (Node* q = line->find(h)) q->visible = false;
                std::string key = std::string("cv:") + kCvRow[i];
                // the slider rows share node names, so rename per line before the generic binders see them
                // nested component refs are not expanded: borrow the master slider's track + knob
                if (Node* sl = line->find("slr_cv_voice")) if (sl->kids.empty()) if (Node* ms = p2->find("slr_master"))
                    for (auto& k : ms->kids) { gut::NodeP c = gut::clone(*k, sl); c->parent = sl; sl->kids.push_back(c); }
                char im[24];
                snprintf(im, sizeof im, "07_cv_%02da", i + 1);
                if (Node* q = line->find("cv_chara")) { q->image = im; q->kColor.clear(); q->kChip.clear(); q->mul = {1, 1, 1, 1}; q->blend = 0; }
                snprintf(im, sizeof im, "07_cv_%02db", i + 1);
                if (Node* q = line->find("cv_name")) { q->image = im; q->kColor.clear(); q->kChip.clear(); q->mul = {1, 1, 1, 1}; q->blend = 0; }
                if (Node* g2 = line->find("gp_voice")) { g2->name = "gp_cv_" + std::to_string(i); slider(line, g2->name.c_str(), key.c_str(), 0, 100, 1, nullptr, 2); }
                if (!s.ctls.empty() && s.ctls.back().key == key) s.ctls.back().key = key;
                if (Node* m = line->find("btn_cv_mute")) { m->toggle = true; setTextIn(m, "text", str("m_cnfs_vc_mute")); m->action = "cvmute:" + std::to_string(i); button(m, ("cvmute:" + std::to_string(i)).c_str(), 2); }
                if (Node* t = line->find("btn_cv_test")) { setTextIn(t, "text", str("m_cnfs_vc_test")); t->action = "cvtest:" + std::to_string(i); if (kCvSample[i][0]) button(t, ("cvtest:" + std::to_string(i)).c_str(), 2); else t->visible = false; }
            }
        }
        if (p3) {
            setTextIn(p3, "text_autosave", str("m_cnfsa_auto"));
            choice(p3, "btnset_save", "autosave", {"m_cnfsa_auto_t", "m_cnfsa_auto_f"}, 3);
            if (Node* r = p3->find("btn_rst_save")) { setTextIn(r, "text", str("m_cnfs_reset")); button(r, "sel_ret_save", 3); }
        }
        if (Node* b = detail->find("btn_detail_back")) for (int pg = 1; pg <= 3; pg++) button(b, "sel_detail_back", pg);
        for (int t = 1; t <= 3; t++) if (Node* tb = detail->find("toggle" + std::to_string(t))) tb->toggle = true;
    }
    s.L.onClick = [this, &s](Node& n) {
        for (int i = 0; i < (int)s.ctls.size(); i++) {
            CfgCtl& c = s.ctls[i];
            if (c.page != s.page) continue;
            for (int j = 0; j < (int)c.btns.size(); j++) {
                if (c.btns[j] != &n) continue;
                s.sel = i;
                if (c.key[0] == '@') { uiAction(s, c.key.substr(1)); return; }
                if (c.knob) {   // slider - / + / "all"
                    float v = j == 2 ? c.lo : cfgGet(c.key) + (j == 0 ? -c.step : c.step);
                    cfgSet(c.key, std::clamp(v, c.lo, c.hi));
                } else if ((c.key == "txtspd" && j == 3) || (c.key == "mix" && j == 3)) {
                    cfgPage(s, c.key == "txtspd" ? 1 : 2);   // "Custom" opens the matching advanced page
                    return;
                } else cfgSet(c.key, onOffKey(c.key) ? (j == 0 ? 1.f : 0.f) : (float)j);
                cfgRefresh(s);
                return;
            }
        }
        if (startsWith(n.tag, "toggle")) { cfgPage(s, atoi(n.tag.c_str() + 6)); return; }
        uiAction(s, n.action.empty() ? n.tag : n.action);
    };
    cfgPage(s, 0);
}

void Game::cfgPage(UIScreen& s, int page) {
    s.page = page; s.dragCtl = -1; s.dragY = -1;
    if (auto w = s.L.widget("menu_basic")) w->visible = page == 0;
    if (auto w = s.L.widget("com_back")) w->visible = page == 0;
    s.view = s.contents = s.bar = nullptr; s.scroll = s.scrollTarget = 0; s.contentH = 0;
    if (auto w = s.L.widget("menu_detail")) {
        w->visible = page > 0;
        if (page > 0) {
            if (w->hasLabel("in_start")) w->play("in_start");
            for (int t = 1; t <= 3; t++) {
                if (Node* pg = w->find("page" + std::to_string(t))) pg->visible = t == page;
                if (Node* tb = w->find("toggle" + std::to_string(t))) gut::Layout::setToggle(*tb, t == page);
            }
            if (Node* pg = w->find("page" + std::to_string(page))) {
                std::function<Node*(Node&)> fv = [&](Node& n) -> Node* {
                    if (n.visible && (n.type.find("Scrollview") != std::string::npos || n.xsi.find("Scrollview") != std::string::npos)) return &n;
                    for (auto& k : n.kids) if (Node* r = fv(*k)) return r;
                    return nullptr;
                };
                s.view = fv(*pg);
                if (s.view) {
                    s.view->clip = true;
                    for (auto& k : s.view->kids) {
                        if (k->name == "contents") s.contents = k.get();
                        if (k->type.find("Scrollbar") != std::string::npos || k->xsi.find("Scrollbar") != std::string::npos) s.bar = k.get();
                    }
                    if (s.contents) {
                        s.contents->kPos.clear();
                        for (auto& k : s.contents->kids)
                            if (k->visible && !startsWith(k->name, "textset")) s.contentH = std::max(s.contentH, k->y + std::max(k->h, 50.f));
                        s.contentH += 20;
                    }
                    if (s.bar) {   // track fills the view height; knob sized by the visible fraction
                        s.bar->h = s.view->h;
                        if (Node* bk = s.bar->find("back")) { bk->w = 8; bk->h = s.view->h; }
                        if (Node* kb = s.bar->find("button")) {
                            float frac = s.contentH > 0 ? std::min(1.f, s.view->h / s.contentH) : 1.f;
                            kb->h = std::max(40.f, s.view->h * frac);
                            for (auto& c : kb->kids) if (c->type != "CollisionNode") { c->w = 18; c->h = kb->h; }
                        }
                        s.bar->visible = s.contentH > s.view->h + 1;
                    }
                }
            }
        }
    }
    // keyboard focus: first row of the page
    s.sel = -1;
    for (int i = 0; i < (int)s.ctls.size(); i++) if (s.ctls[i].page == page && s.ctls[i].key[0] != '@') { s.sel = i; break; }
    cfgRefresh(s);
}

void Game::cfgRefresh(UIScreen& s) {
    for (auto& c : s.ctls) {
        if (startsWith(c.key, "@cvmute:") && !c.btns.empty() && c.btns[0]) gut::Layout::setToggle(*c.btns[0], gflags.count(std::string("cvm:") + kCvRow[atoi(c.key.c_str() + 8)]) == 0);   // layout shows "on" styling for an unpressed toggle
        if (c.key[0] == '@') continue;
        if (c.knob && c.gauge) {
            float v = cfgGet(c.key), t = (v - c.lo) / std::max(0.0001f, c.hi - c.lo);
            c.knob->x = c.gauge->x - 6 + std::clamp(t, 0.f, 1.f) * c.gauge->w;
            if (c.value) {
                char b[32];
                if (c.step < 1) snprintf(b, sizeof b, "%.1f", v); else snprintf(b, sizeof b, "%d", (int)std::lround(v));
                c.value->rt = b;
            }
        } else if (!c.btns.empty()) {
            int idx = onOffKey(c.key) ? (cfgGet(c.key) != 0 ? 0 : 1) : (int)cfgGet(c.key);
            for (int j = 0; j < (int)c.btns.size(); j++) if (c.btns[j] && (c.btns[j]->on != (j == idx) || c.btns[j]->clock == 0)) gut::Layout::setToggle(*c.btns[j], j == idx);
        }
    }
    // keyboard focus cursor
    Node* f = nullptr;
    if (s.sel >= 0 && s.sel < (int)s.ctls.size()) {
        CfgCtl& c = s.ctls[s.sel];
        if (c.knob) f = c.knob;
        else if (c.key[0] == '@') f = c.btns[0];
        else { int idx = onOffKey(c.key) ? (cfgGet(c.key) != 0 ? 0 : 1) : (int)cfgGet(c.key); if (idx >= 0 && idx < (int)c.btns.size()) f = c.btns[idx]; }
    }
    s.L.focus(f);
}

void Game::cfgSlide(UIScreen& s, int i, float sx) {
    CfgCtl& c = s.ctls[i];
    float gx, gy, ga; absState(c.gauge, gx, gy, ga);
    float dx, dy; gut::Layout::toDesign(sx, 0, dx, dy);
    float t = std::clamp((dx - gx) / c.gauge->w, 0.f, 1.f);
    float v = c.lo + t * (c.hi - c.lo);
    v = std::round(v / c.step) * c.step;
    if (std::fabs(v - cfgGet(c.key)) > c.step * 0.5f) { cfgSet(c.key, v); cfgRefresh(s); }
}

bool Game::cfgEvent(UIScreen& s, const SDL_Event& e) {
    float maxS = s.view ? std::max(0.f, s.contentH - s.view->h) : 0;
    auto visibleRow = [&](int i) { return i >= 0 && i < (int)s.ctls.size() && s.ctls[i].page == s.page; };
    auto rowNode = [&](const CfgCtl& c) -> Node* { return c.knob ? c.gauge : (c.btns.empty() ? nullptr : c.btns[0]); };
    auto reveal = [&](int i) {   // keep the focused row inside the scroll view
        if (!s.view || !s.contents || !visibleRow(i)) return;
        Node* n = rowNode(s.ctls[i]); if (!n) return;
        float x, y, a, vx, vy, va; absState(n, x, y, a); absState(s.view, vx, vy, va);
        if (y < vy + 10) s.scrollTarget = std::max(0.f, s.scrollTarget - (vy + 10 - y));
        else if (y + 50 > vy + s.view->h) s.scrollTarget = std::min(maxS, s.scrollTarget + (y + 50 - vy - s.view->h));
    };
    switch (e.type) {
    case SDL_KEYDOWN: {
        SDL_Keycode k = e.key.keysym.sym;
        if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_x || k == SDLK_BACKSPACE) { if (s.page > 0) cfgPage(s, 0); else uiPop(); return true; }
        if (k == SDLK_UP || k == SDLK_DOWN) {
            int d = k == SDLK_UP ? -1 : 1, n = (int)s.ctls.size();
            for (int step = 1; step <= n; step++) { int i = ((s.sel < 0 ? 0 : s.sel) + d * step % n + n * 2) % n; if (visibleRow(i)) { s.sel = i; break; } }
            reveal(s.sel); cfgRefresh(s);
            return true;
        }
        if ((k == SDLK_LEFT || k == SDLK_RIGHT) && visibleRow(s.sel)) {
            CfgCtl& c = s.ctls[s.sel]; int d = k == SDLK_LEFT ? -1 : 1;
            if (c.knob) cfgSet(c.key, std::clamp(cfgGet(c.key) + d * c.step, c.lo, c.hi));
            else if (c.key[0] != '@' && !c.btns.empty()) {
                int idx = onOffKey(c.key) ? (cfgGet(c.key) != 0 ? 0 : 1) : (int)cfgGet(c.key);
                idx = std::clamp(idx + d, 0, (int)c.btns.size() - 1);
                if (!((c.key == "txtspd" || c.key == "mix") && idx == 3)) cfgSet(c.key, onOffKey(c.key) ? (idx == 0 ? 1.f : 0.f) : (float)idx);
            }
            cfgRefresh(s);
            return true;
        }
        if (k == SDLK_TAB && s.page > 0) { cfgPage(s, s.page % 3 + 1); return true; }
        if ((k == SDLK_PAGEDOWN || k == SDLK_PAGEUP) && s.page > 0) { cfgPage(s, (s.page - 1 + (k == SDLK_PAGEDOWN ? 1 : 2)) % 3 + 1); return true; }   // pad LB / RB
        if ((k == SDLK_RETURN || k == SDLK_z || k == SDLK_SPACE || k == SDLK_KP_ENTER) && visibleRow(s.sel)) {
            CfgCtl& c = s.ctls[s.sel];
            if (c.key[0] == '@') uiAction(s, c.key.substr(1));
            else if (c.key == "txtspd" || c.key == "mix") { if ((int)cfgGet(c.key) == 3) cfgPage(s, c.key == "txtspd" ? 1 : 2); }
            return true;
        }
        return true; }
    case SDL_MOUSEWHEEL:
        if (s.view) s.scrollTarget = std::clamp(s.scrollTarget - e.wheel.y * 60.f, 0.f, maxS);
        return true;
    case SDL_MOUSEBUTTONDOWN: {
        if (e.button.button == SDL_BUTTON_RIGHT) { if (s.page > 0) cfgPage(s, 0); else uiPop(); return true; }
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        float dx, dy; gut::Layout::toDesign((float)e.button.x, (float)e.button.y, dx, dy);
        bool inView = true;
        if (s.view) { float vx, vy, va; absState(s.view, vx, vy, va); inView = dx >= vx && dx < vx + s.view->w && dy >= vy && dy < vy + s.view->h; }
        // sliders: grab anywhere along the track (knob included)
        for (int i = 0; i < (int)s.ctls.size() && inView; i++) {
            CfgCtl& c = s.ctls[i];
            if (!visibleRow(i) || !c.gauge) continue;
            float gx, gy, ga; absState(c.gauge, gx, gy, ga);
            if (dx >= gx - 14 && dx <= gx + c.gauge->w + 14 && dy >= gy - 22 && dy <= gy + c.gauge->h + 22) {
                s.dragCtl = i; s.sel = i; cfgSlide(s, i, (float)e.button.x);
                if (c.knob->hasLabel("down_start")) c.knob->play("down_start");
                return true;
            }
        }
        s.L.mouseMove((float)e.button.x, (float)e.button.y);
        if (s.L.mouseDown((float)e.button.x, (float)e.button.y)) return true;
        if (s.view && inView) { s.dragY = (float)e.button.y; s.dragScroll = s.scroll; s.dragged = false; }
        return true; }
    case SDL_MOUSEMOTION:
        if (s.dragCtl >= 0) { cfgSlide(s, s.dragCtl, (float)e.motion.x); return true; }
        if (s.dragY >= 0) {
            float d = ((float)e.motion.y - s.dragY) / 1.5f;
            if (std::fabs(d) > 10) s.dragged = true;
            if (s.dragged) s.scroll = s.scrollTarget = std::clamp(s.dragScroll - d, 0.f, maxS);
            return true;
        }
        s.L.mouseMove((float)e.motion.x, (float)e.motion.y);
        return true;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        if (s.dragCtl >= 0) { s.dragCtl = -1; cfgRefresh(s); return true; }
        if (s.dragged) { s.dragY = -1; s.dragged = false; s.L.mouseUp(-1e6f, -1e6f); return true; }
        s.dragY = -1;
        s.L.mouseUp((float)e.button.x, (float)e.button.y);
        return true;
    default: break;
    }
    return true;
}
