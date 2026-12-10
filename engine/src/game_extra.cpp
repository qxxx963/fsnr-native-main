// Gallery / extras, driven by the PC release's layouts and data tables:
//   gallery_h (hub) -> picture_h (CG), movie_h, music2_h, servant2_h, weapon2_h, endinglist_h, library2_h
// plus the story-side unlocks: @encountServant / @knowMasterName / @knowTrueName / @useSkill / @useSpecial /
// @useWeapon / @canSeeStatusMenu (servant + weapon databases, "New Servant data added." toast like the PC),
// and CG / BGM / movie tracking for the gallery. Gallery unlocks live in the global save (gflags); servant / weapon data is per playthrough (flags), as on PC.
#include "game.h"
#include "vfs.h"
#include "text.h"
#include "audio.h"
#include "epk.h"
#include "cg_table.h"
#include <algorithm>
#include <cmath>

using gut::Node;

// ------------------------------------------------------------------ data tables (DAT epk: header row of name=type)
namespace {
using Row = std::map<std::string, std::string>;
std::vector<Row> loadDat(const std::string& name, const std::string& lang) {
    std::vector<Row> out;
    Bytes d;
    std::string p = "root/data/locale/" + lang + "/epk/" + name + ".epk";
    if (lang == "jp" || !g_vfs.read(p, d)) { p = "root/data/epk/" + name + ".epk"; if (!g_vfs.read(p, d)) return out; }
    if (!epkDecrypt(name, d)) return out;
    std::string s(d.begin(), d.end());
    std::vector<std::string> hdr;
    size_t pos = 0; int line = 0;
    while (pos < s.size()) {
        size_t e = s.find('\n', pos); if (e == std::string::npos) e = s.size();
        std::string l = s.substr(pos, e - pos); pos = e + 1;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (line++ == 0 || l.empty()) continue;            // "DAT"
        auto f = split(l, "::");
        if (hdr.empty()) { for (auto& h : f) if (!h.empty()) hdr.push_back(h.substr(0, h.find('='))); continue; }
        Row r;
        for (size_t i = 0; i < hdr.size() && i < f.size(); i++) r[hdr[i]] = f[i];
        out.push_back(std::move(r));
    }
    return out;
}
struct Db {
    std::vector<Row> servant, servantJp, weapon, weaponJp, library, bgm, se, master;
    std::string lang;
    void load(const std::string& l) {
        if (lang == l) return;
        lang = l;
        servant = loadDat("servant_data", l); servantJp = loadDat("servant_data", "jp");
        weapon = loadDat("weapon_data", l); weaponJp = loadDat("weapon_data", "jp");
        library = loadDat("library_data", l); bgm = loadDat("bgm_data", l); se = loadDat("se_data", "jp"); master = loadDat("master_data", l);
        if (master.empty()) master = loadDat("master_data", "jp");
        std::sort(bgm.begin(), bgm.end(), [](const Row& a, const Row& b) { return atoi(a.at("sort").c_str()) < atoi(b.at("sort").c_str()); });
        std::sort(se.begin(), se.end(), [](const Row& a, const Row& b) { return atoi(a.count("sort") ? a.at("sort").c_str() : "0") < atoi(b.count("sort") ? b.at("sort").c_str() : "0"); });
        LOGI("extras: %zu servants, %zu weapons, %zu library, %zu bgm", servant.size(), weapon.size(), library.size(), bgm.size());
    }
} g_db;
std::string get(const Row& r, const char* k) { auto it = r.find(k); return it == r.end() ? "" : it->second; }

// script servant names -> servant_data labels
std::string svLabel(std::string n) {
    if (n == "ダークセイバー" || n == "黒セイバー") return "セイバーオルタ";
    return n;
}
int svIndex(const std::string& label) {
    for (size_t i = 0; i < g_db.servantJp.size(); i++) if (get(g_db.servantJp[i], "label") == label) return (int)i;
    return -1;
}
std::string normWeapon(std::string s) {   // "カラドボルグ2" == "カラドボルグⅡ"; script aliases
    if (s == "大剣(無銘)") return "無銘・斧剣";
    if (s == "ライダーダガー") return "無銘・短剣";
    size_t p;
    while ((p = s.find("Ⅱ")) != std::string::npos) s.replace(p, strlen("Ⅱ"), "2");
    return s;
}
std::string normJp(std::string s) {   // script vs table spellings: （）/(), ・, a script typo, renamed Phantasms
    static const std::pair<const char*, const char*> rep[] = {{"（", "("}, {"）", ")"}, {"・", ""}, {"宋和", "宗和"},
        {"ダークカリバー", "エクスカリバー"}, {"十二の試練(裏)", "?????"}};
    for (auto& r : rep) { size_t p; while ((p = s.find(r.first)) != std::string::npos) s.replace(p, strlen(r.first), r.second); }
    return s;
}
int rankLevel(const std::string& r) {
    if (r.empty() || r[0] == '?') return 0;
    if (startsWith(r, "EX")) return 5;
    switch (r[0]) { case 'A': return 5; case 'B': return 4; case 'C': return 3; case 'D': return 2; case 'E': return 1; }
    return 0;
}
void setChip(Node* n, int chip) {
    if (!n) return;
    std::function<void(Node&)> f = [&](Node& q) { if (q.type == "ImageNode") { q.chip = chip; q.kChip.clear(); } for (auto& k : q.kids) f(*k); };
    f(*n);
}
void dim(Node* n, bool d) {
    std::function<void(Node&)> f = [&](Node& q) { q.mul = d ? Rgba{0.35f, 0.35f, 0.35f, 1} : Rgba{1, 1, 1, 1}; for (auto& k : q.kids) f(*k); };
    if (n) f(*n);
}
void setText(Node* root, const char* name, const std::string& t) { if (root) if (Node* n = root->find(name)) n->rt = t.empty() ? " " : t; }
std::string tabsToNl(std::string s) { return s; }   // gut draws '\t' as a line break already
}

// ------------------------------------------------------------------ unlock tags
static bool flagNew(Flags& f, const std::string& k) { if (f.count(k)) return false; f[k] = 1; return true; }

bool Game::extraCmd(const std::string& n0, const Cmd& c) {
    std::string n = toLower(n0);
    static const std::set<std::string> tags = {"encountservant", "knowmastername", "knowtruename", "useskill", "usespecial", "useweapon", "canseestatusmenu"};
    if (!tags.count(n)) return false;
    std::string sv = svLabel(c.get("name"));
    bool news = false, newWeapon = false;
    if (n == "canseestatusmenu") {
        news |= flagNew(flags, "sv:menu");
        if (!sv.empty()) { news |= flagNew(flags, "sv:e:" + sv); flags["sv:last"] = std::max(0, svIndex(sv)); }
    }
    else if (n == "encountservant") news = flagNew(flags, "sv:e:" + sv);
    else if (n == "knowmastername") news = flagNew(flags, "sv:m:" + sv) | flagNew(flags, "sv:e:" + sv);
    else if (n == "knowtruename") news = flagNew(flags, "sv:t:" + sv) | flagNew(flags, "sv:e:" + sv);
    else if (n == "useskill") news = flagNew(flags, "sv:s:" + sv + ":" + c.get("skill"));
    else if (n == "usespecial") news = flagNew(flags, "sv:p:" + sv + ":" + c.get("special"));
    else if (n == "useweapon") newWeapon = flagNew(flags, "wp:" + normWeapon(c.get("name")));
    if ((news || newWeapon) && !skipping()) toast(newWeapon ? "string_msg_newweapon" : "string_msg_newservant");
    if (newWeapon) achCheckWeapons();
    if (news || newWeapon) saveGlobal();
    return true;
}

void Game::noteCg(const std::string& file) {
    if (file.empty()) return;
    std::string k = "cg:" + toLower(file);
    if (gflags.count(k)) return;
    for (auto& e : kCgTable) if (toLower(e.name) == k.substr(3)) { gflags[k] = 1; return; }
}
void Game::noteBgm(const std::string& name) { if (!name.empty()) gflags["bgm:" + toLower(name)] = 1; }

// ------------------------------------------------------------------ achievements
// script id -> Steam name (root/data/hiscore.conf + Steam schema 2396980)
static const std::map<std::string, const char*> kAch = {
    {"achievement_0001", "Saber Ending"}, {"achievement_0002", "Rin Good Ending"}, {"achievement_0003", "Rin True Ending"},
    {"achievement_0004", "Sakura Normal Ending"}, {"achievement_0005", "Sakura True Ending"}, {"achievement_0006", "Prologue"},
    {"achievement_0007", "Saber Summoned"}, {"achievement_0008", "Magic Circuit Transplant"}, {"achievement_0009", "Project Saber's Sword"},
    {"achievement_0010", "Project Archer's Twin Swords"}, {"achievement_0011", "Rin Contracts Saber"}, {"achievement_0012", "Shirou vs. Archer"},
    {"achievement_0013", "Magic Crest Transplant"}, {"achievement_0014", "Infinite Sword Creation"}, {"achievement_0015", "Unwrap the Holy Shroud"},
    {"achievement_0016", "Jeweled Sword Projection"}, {"achievement_0017", "Rho Aias"}, {"achievement_0018", "Showdown with Kotomine"},
    {"achievement_0019", "Last Episode"}, {"achievement_0020", "Scenario Complete"}, {"achievement_0021", "Tiger Dojo"},
    {"achievement_0022", "Weapon Menu"}, {"achievement_0023", "Status Menu"}, {"achievement_0024", "Acquire All Weapon Data"},
    {"achievement_0025", "Modification Surgery"}, {"achievement_0026", "Mini Theater 1"}, {"achievement_0027", "Mini Theater 2"},
    {"achievement_0028", "Mini Theater 3"}, {"achievement_0029", "Tiger Dojo Special"}, {"achievement_0030", "All Complete"}};

void Game::achUnlock(const std::string& id) {
    auto it = kAch.find(id);
    if (it == kAch.end() || gflags.count("ach:" + id)) return;
    gflags["ach:" + id] = 1;
    LOGI("achievement unlocked: %s (%s)", id.c_str(), it->second);
    toast(std::string("Achievement unlocked: ") + it->second);
    int n = 0; for (auto& a : kAch) n += gflags.count("ach:" + a.first) ? 1 : 0;
    if (n == (int)kAch.size() - 1) achUnlock("achievement_0030");
    saveGlobal();
}
// "Read through all scenarios": every scene node of every flowchart has been read
void Game::achCheckScenarios() {
    if (gflags.count("ach:achievement_0020")) return;
    for (auto& p : g_vfs.search(".fcf")) {
        size_t s = p.rfind('/'), d = p.rfind('.');
        if (s == std::string::npos || d == std::string::npos || p.compare(d, 4, ".fcf")) continue;
        Flowchart f; if (!f.load(p.substr(s + 1, d - s - 1))) continue;
        for (auto& n : f.nodes) if (n.second.type == FlowNode::Scene && !gflags.count("_r:" + f.name + ":" + std::to_string(n.first))) return;
    }
    achUnlock("achievement_0020");
}
void Game::achCheckWeapons() {   // all 17 weapon-list entries known (same matching as the weapon screen)
    for (int i = 0; i < 17 && i < (int)g_db.weaponJp.size(); i++) {
        std::string jp = normWeapon(get(g_db.weaponJp[i], "label")), jn = normWeapon(get(g_db.weaponJp[i], "name"));
        bool seen = false;
        for (auto it = flags.lower_bound("wp:"); it != flags.end() && startsWith(it->first, "wp:"); ++it)
            if (!it->first.substr(3).empty() && (jp.find(it->first.substr(3)) != std::string::npos || jn.find(it->first.substr(3)) != std::string::npos)) seen = true;
        if (!seen) return;
    }
    achUnlock("achievement_0024");
}

void Game::endingSeen(const std::string& script) {
    // ending list order: Fate True, UBW Good (Sunny Day), UBW True (Brilliant Years), HF Normal, HF True
    static const std::pair<const char*, int> m[] = {{"セイバーエピローグ", 1}, {"凛エピローグ2", 3}, {"凛エピローグ", 2}, {"桜エピローグ2", 4}, {"桜エピローグ", 5}};
    for (auto& e : m) if (startsWith(script, e.first)) {
        gflags["end:" + std::to_string(e.second)] = 1;
        char id[32]; snprintf(id, sizeof id, "achievement_%04d", e.second); achUnlock(id);   // ids 1..5 = same order
        achCheckScenarios(); return;
    }
}

// ------------------------------------------------------------------ toast (sysmessage_h, bottom-right system message)
void Game::toast(const std::string& label) {
    if (!toastOk) toastOk = toastL.load("sysmessage_h.gut");
    if (!toastOk) return;
    toastL.texts["txt_sys"] = uiStr(label, label);
    for (auto& w : toastL.widgets) { w->visible = true; std::function<void(Node&)> f = [&](Node& q) { if (q.hasLabel("in_start")) q.play("in_start"); for (auto& k : q.kids) f(*k); }; f(*w); }
    toastT = 0;
}
void Game::toastUpdate(float dt) {
    if (toastT < 0 || !toastOk) return;
    float was = toastT; toastT += dt;
    toastL.update(dt);
    if (was < 2.5f && toastT >= 2.5f)
        for (auto& w : toastL.widgets) { std::function<void(Node&)> f = [&](Node& q) { if (q.hasLabel("out_start")) q.play("out_start"); for (auto& k : q.kids) f(*k); }; f(*w); }
    if (toastT > 3.2f) toastT = -1;
}
void Game::toastDraw() { if (toastT >= 0 && toastOk) toastL.draw(1); }

// ------------------------------------------------------------------ scroll areas shared by the extras screens
static void addScroller(UIScreen& s, Node* view, Node* contents, float h) {
    if (!view || !contents) return;
    view->clip = true; contents->kPos.clear(); contents->y = 0;
    for (auto& q : s.scs) if (q.view == view) { q.contents = contents; q.h = h; q.scroll = q.target = 0; return; }
    UIScreen::Scroller q; q.view = view; q.contents = contents; q.h = h;
    s.scs.push_back(q);
    if (Node* vb = view->find("vscrollbar")) vb->visible = h > view->h + 1;
}
static void absPos(const Node* n, float& x, float& y) {
    x = y = 0;
    for (; n; n = n->parent) { gut::State st = gut::evaluate(*n); x += st.x; y += st.y; }
}
static int scrollerAt(UIScreen& s, float sx, float sy) {
    float dx = sx / 1.5f, dy = sy / 1.5f + 120;
    for (int i = (int)s.scs.size() - 1; i >= 0; i--) {
        auto& q = s.scs[i];
        if (!q.view) continue;
        bool vis = true; for (const Node* p = q.view; p; p = p->parent) if (!p->visible) { vis = false; break; }
        if (!vis) continue;
        float x, y; absPos(q.view, x, y);
        if (dx >= x && dx < x + q.view->w && dy >= y && dy < y + q.view->h) return i;
    }
    return -1;
}

bool Game::isExtra(const UIScreen& s) const {
    static const std::set<std::string> k = {"gallery", "servant", "weapon", "library", "music", "picture", "movies", "endings", "cg", "achievements"};
    return k.count(s.kind) > 0;
}

void Game::extraUpdate(UIScreen& s, float dt) {
    if (s.kind == "music") musicUpdate(s, dt);
    for (auto& q : s.scs) {
        float maxS = std::max(0.f, q.h - (q.view ? q.view->h : 0));
        q.target = std::clamp(q.target, 0.f, maxS);
        q.scroll += (q.target - q.scroll) * std::min(1.f, dt * 14);
        if (std::fabs(q.target - q.scroll) < 0.5f) q.scroll = q.target;
        if (q.contents) q.contents->y = -q.scroll;
        if (q.view) if (Node* vb = q.view->find("vscrollbar")) if (Node* b = vb->find("but_bar") ? vb->find("but_bar") : vb->find("button")) {
            b->kPos.clear(); b->y = maxS > 0 ? (vb->h - b->h) * q.scroll / maxS : 0;
        }
    }
}

bool Game::extraEvent(UIScreen& s, const SDL_Event& e) {
    if (s.kind == "music" && musicEvent(s, e)) return true;
    if (s.kind == "achievements") return achEvent(s, e);
    if (s.kind == "cg") {   // full-screen CG: tap / click / key = next, right click / back = close
        auto step = [&](int d) {
            UIScreen* from = ui.size() >= 2 ? ui[ui.size() - 2].get() : nullptr;
            if (!from || from->ids.empty()) { uiPop(); return; }
            int n = (int)from->ids.size(), i = s.pick;
            for (int k = 0; k < n; k++) { i = (i + d + n) % n; if (gflags.count("cg:" + toLower(kCgTable[from->ids[i]].name))) break; }
            s.pick = i; s.cgTex = g_gfx.image(toLower(kCgTable[from->ids[i]].name));
        };
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) { float x = (float)e.button.x; if (x < Gfx::W * 0.2f) step(-1); else if (x > Gfx::W * 0.8f) step(1); else uiPop(); return true; }
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT) { uiPop(); return true; }
        if (e.type == SDL_KEYDOWN) {
            auto k = e.key.keysym.sym;
            if (k == SDLK_RIGHT || k == SDLK_DOWN) step(1); else if (k == SDLK_LEFT || k == SDLK_UP) step(-1); else uiPop();
            return true;
        }
        if (e.type == SDL_MOUSEWHEEL) { step(e.wheel.y < 0 ? 1 : -1); return true; }
        return true;
    }
    switch (e.type) {
    case SDL_MOUSEWHEEL: {
        int mx, my; SDL_GetMouseState(&mx, &my);
        int i = scrollerAt(s, (float)mx, (float)my);
        if (i < 0 && !s.scs.empty()) i = 0;
        if (i >= 0) s.scs[i].target -= e.wheel.y * 90.f;
        return true; }
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button != SDL_BUTTON_LEFT) return false;
        s.scDrag = scrollerAt(s, (float)e.button.x, (float)e.button.y);
        s.scY0 = (float)e.button.y; s.scMoved = false;
        if (s.scDrag >= 0) s.scS0 = s.scs[s.scDrag].scroll;
        return false;                                     // buttons still see the press
    case SDL_MOUSEMOTION:
        if (s.scDrag >= 0 && (e.motion.state & SDL_BUTTON_LMASK)) {
            float d = (e.motion.y - s.scY0) / 1.5f;
            if (std::fabs(d) > 10) s.scMoved = true;
            if (s.scMoved) { auto& q = s.scs[s.scDrag]; q.scroll = q.target = s.scS0 - d; s.L.mouseMove(-9999, -9999); return true; }
        }
        return false;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button != SDL_BUTTON_LEFT) return false;
        if (s.scMoved) { s.scDrag = -1; s.scMoved = false; s.L.mouseUp(-9999, -9999); return true; }   // a drag is not a click
        s.scDrag = -1;
        return false;
    case SDL_KEYDOWN: {
        auto k = e.key.keysym.sym;
        if (s.kind == "picture" && pictureKey(s, k)) return true;
        if ((s.kind == "weapon" || s.kind == "library" || s.kind == "music") && listKey(s, k)) return true;
        if ((k == SDLK_PAGEDOWN || k == SDLK_PAGEUP) && !s.scs.empty()) { s.scs.back().target += k == SDLK_PAGEDOWN ? 300.f : -300.f; return true; }
        if (s.kind == "servant" && (k == SDLK_q || k == SDLK_e || k == SDLK_TAB)) { s.tab = (s.tab + (k == SDLK_q ? 3 : 1)) % 4; servantShow(s); return true; }
        return false; }
    default: return false;
    }
}

// ------------------------------------------------------------------ hub
void Game::openGallery() {
    g_db.load(lang);
    UIScreen& s = openExtraScreen("gallery", "gallery_h.gut");
    if (auto r = s.L.widget("menu_root")) if (Node* m = r->find("menu_main"))
        for (auto& b : m->kids) if (gut::Layout::isButton(*b)) {
            // PC 0x14022f86b: btn_library only once the Last Episode was seen (sys+0xe9)
            if (b->name == "btn_library" && !gflags.count("saw_lastepisode")) { b->visible = false; continue; }
            s.nav.push_back(b.get());
        }
    // port addition: "Achievements" entry under the last one (a clone of Ending List with text for its art)
    if (auto r = s.L.widget("menu_root")) if (Node* m = r->find("menu_main")) if (Node* src = m->find("btn_ending")) {
        float y = 0; for (auto& b : m->kids) if (gut::Layout::isButton(*b) && b->visible) y = std::max(y, b->y);
        gut::NodeP n = gut::clone(*src, m);
        n->name = "btn_achievements"; n->action = "sel_achievements"; n->kPos.clear(); n->y = y + 54;
        std::function<void(Node&, int)> f = [&](Node& q, int depth) {
            if (startsWith(q.image, "menu_")) {
                bool lit = q.image.back() != '1';
                q.type = "TextNode"; q.image.clear(); q.rt = "Achievements"; q.fontSize = 28; q.align = 0; q.font = "@menu";
                q.textColor = lit ? Rgba{0.45f, 0.85f, 1.f, 1} : Rgba{0.92f, 0.92f, 0.95f, 1};
                q.x += 22; q.w = 280;
            }
            for (auto& k : q.kids) f(*k, depth + 1);
        };
        f(*n, 0);
        m->kids.push_back(n); s.added.push_back(n);
        s.nav.push_back(n.get());
    }
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
    s.sel = 0; if (!s.nav.empty()) s.L.focus(s.nav[0]);
}

// ------------------------------------------------------------------ achievements page (port addition; Steam names / icons)
#include "ach_info.inc"
#if __has_include("ach_icons.inc")
#include "ach_icons.inc"
#endif
static const int kAchN = (int)(sizeof kAchInfo / sizeof kAchInfo[0]);
static const float kAchX = 450, kAchTop = 250, kAchBot = 1010, kAchColW = 690, kAchGap = 30, kAchRowH = 124;
static std::string achId(const char* steamName) {   // Steam display name -> script id (kAch)
    for (auto& a : kAch) if (!strcmp(a.second, steamName)) return a.first;
    return "";
}
void Game::openAchievements() {
    UIScreen& s = openExtraScreen("achievements", "");
    s.achY = s.achTarget = 0;
}
static float achMaxScroll() { int rows = (kAchN + 1) / 2; return std::max(0.f, rows * kAchRowH - (kAchBot - kAchTop)); }
void Game::achDraw(UIScreen& s) {
    static std::vector<TexPtr> icons; static TexPtr gray;
#ifdef ACH_ICONS
    if (icons.empty()) { for (int i = 0; i < kAchN; i++) icons.push_back(g_gfx.fromMemory(kAchIconPtr[i], kAchIconLen[i])); gray = g_gfx.fromMemory(kAchGray, sizeof kAchGray); }
#else
    if (icons.empty()) icons.resize(kAchN);   // no icon data in this build: plain tiles
#endif
    float a = s.fade;
    s.achY += (s.achTarget - s.achY) * 0.25f; if (std::fabs(s.achTarget - s.achY) < 0.5f) s.achY = s.achTarget;
    int got = 0; for (int i = 0; i < kAchN; i++) got += gflags.count("ach:" + achId(kAchInfo[i].name)) ? 1 : 0;
    // header, in the style of the gallery pages
    if (TexPtr t = g_textbox.labelIn("BemboBookMTPro-Bold.otf", "A C H I E V E M E N T S", 27, {235, 235, 240, 255})) g_gfx.draw(*t, kAchX, 172, (float)t->w, (float)t->h, a);
    char cnt[32]; snprintf(cnt, sizeof cnt, "%d / %d", got, kAchN);
    if (TexPtr t = g_textbox.labelIn("@menu", cnt, 32, {120, 215, 255, 255})) g_gfx.draw(*t, kAchX + 2 * kAchColW + kAchGap - t->w, 165, (float)t->w, (float)t->h, a);
    g_gfx.fillRectF(kAchX, 215, 2 * kAchColW + kAchGap, 2, Rgba{0.8f, 0.9f, 1, 0.5f * a});
    SDL_Rect clip{(int)kAchX - 10, (int)kAchTop, (int)(2 * kAchColW + kAchGap + 20), (int)(kAchBot - kAchTop)};
    g_gfx.clip(&clip);
    for (int i = 0; i < kAchN; i++) {
        float x = kAchX + (i % 2) * (kAchColW + kAchGap), y = kAchTop + (i / 2) * kAchRowH - s.achY;
        if (y + kAchRowH < kAchTop || y > kAchBot) continue;
        const AchInfo& in = kAchInfo[i];
        bool on = gflags.count("ach:" + achId(in.name)) > 0, hid = !on && in.hidden;
        g_gfx.fillRectF(x, y + 6, kAchColW, kAchRowH - 12, Rgba{0.02f, 0.05f, 0.15f, (on ? 0.55f : 0.35f) * a});
        if (TexPtr ic = on ? icons[i] : gray) g_gfx.draw(*ic, x + 12, y + 16, 92, 92, a * (on ? 1 : 0.8f));
        else g_gfx.fillRectF(x + 12, y + 16, 92, 92, on ? Rgba{0.35f, 0.6f, 0.9f, 0.8f * a} : Rgba{0.3f, 0.32f, 0.4f, 0.5f * a});
        SDL_Color nc = on ? SDL_Color{240, 240, 245, 255} : SDL_Color{150, 155, 170, 255};
        SDL_Color dc = on ? SDL_Color{170, 200, 230, 255} : SDL_Color{110, 115, 130, 255};
        std::string nm = hid ? "Hidden achievement" : in.name, ds = hid ? "Details are revealed once unlocked." : in.desc;
        if (TexPtr t = g_textbox.labelIn("@menu", nm, 34, nc)) g_gfx.draw(*t, x + 124, y + 22, (float)t->w, (float)t->h, a);
        float ly = y + 66;
        for (auto& l : g_textbox.wrap(ds, 24, (int)kAchColW - 140)) {
            if (ly > y + kAchRowH - 20) break;
            if (TexPtr t = g_textbox.labelIn("@menu", l, 25, dc)) g_gfx.draw(*t, x + 124, ly, (float)t->w, (float)t->h, a);
            ly += 30;
        }
    }
    g_gfx.clip(nullptr);
    float mx = achMaxScroll();
    if (mx > 0) {   // scrollbar
        float h = kAchBot - kAchTop, bh = h * h / (h + mx);
        g_gfx.fillRectF(kAchX + 2 * kAchColW + kAchGap + 14, kAchTop, 3, h, Rgba{1, 1, 1, 0.15f * a});
        g_gfx.fillRectF(kAchX + 2 * kAchColW + kAchGap + 12, kAchTop + (h - bh) * s.achY / mx, 7, bh, Rgba{0.75f, 0.9f, 1, 0.8f * a});
    }
}
bool Game::achEvent(UIScreen& s, const SDL_Event& e) {
    float mx = achMaxScroll();
    auto to = [&](float v) { s.achTarget = std::clamp(v, 0.f, mx); };
    switch (e.type) {
    case SDL_MOUSEWHEEL: to(s.achTarget - e.wheel.y * kAchRowH); return true;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button != SDL_BUTTON_LEFT) return false;
        s.achDown = true; s.achMoved = false; s.achDownY = s.achLastY = (float)e.button.y; return true;
    case SDL_MOUSEMOTION:
        if (!s.achDown) return false;
        if (std::fabs(e.motion.y - s.achDownY) > 12) s.achMoved = true;
        if (s.achMoved) { to(s.achTarget - (e.motion.y - s.achLastY)); s.achY = s.achTarget; }
        s.achLastY = (float)e.motion.y; return true;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button != SDL_BUTTON_LEFT || !s.achDown) return false;
        s.achDown = false;
        if (!s.achMoved && e.button.x < kAchX - 40) { uiPop(); return true; }   // the side menu / Back area: leave the page
        return true;
    case SDL_KEYDOWN:
        switch (e.key.keysym.sym) {
        case SDLK_UP: to(s.achTarget - kAchRowH); return true;
        case SDLK_DOWN: to(s.achTarget + kAchRowH); return true;
        case SDLK_PAGEUP: to(s.achTarget - (kAchBot - kAchTop)); return true;
        case SDLK_PAGEDOWN: to(s.achTarget + (kAchBot - kAchTop)); return true;
        default: return false;
        }
    default: return false;
    }
}

bool Game::extraAction(UIScreen& s, const std::string& act) {
    if (act == "to_back" || act == "btn_back") {
        if (s.kind == "music") { g_audio.stopBgm(300); g_audio.stopSe("", 0); seT = -1; if (mode == MTitle) titleBgm(); }
        uiPop(); return true;
    }
    if (s.kind == "gallery") {
        if (startsWith(act, "sel_")) {   // the side menu keeps the chosen entry lit while its page is open (PC)
            std::function<Node*(Node&)> f = [&](Node& q) -> Node* { if (q.action == act) return &q; for (auto& k : q.kids) if (Node* r = f(*k)) return r; return nullptr; };
            for (auto& w : s.L.widgets) if (Node* b = f(*w)) { s.L.focus(b); for (size_t i = 0; i < s.nav.size(); i++) if (s.nav[i] == b) s.sel = (int)i; break; }
        }
        if (act == "sel_picture") openPicture();
        else if (act == "sel_movie") openMovies();
        else if (act == "sel_music") openMusic();
        else if (act == "sel_flowchart") openFlowchart();
        else if (act == "sel_servant") openServant();
        else if (act == "sel_weapon") openWeapon();
        else if (act == "sel_ending") openEndings();
        else if (act == "sel_library") openLibrary();
        else if (act == "sel_achievements") openAchievements();
        if (ui.back().get() != &s) ui.back()->under = true;   // PC: Gallery header + side menu stay
        return true;
    }
    if (s.kind == "servant") {
        if (startsWith(act, "sv:")) { s.pick = atoi(act.c_str() + 3); servantShow(s); }
        else if (startsWith(act, "button") && act.size() == 7) { s.tab = act[6] - '1'; servantShow(s); }
        return true;
    }
    if (s.kind == "weapon") { if (startsWith(act, "it:")) { s.pick = atoi(act.c_str() + 3); weaponShow(s); } return true; }
    if (s.kind == "library") { if (startsWith(act, "it:")) { s.pick = atoi(act.c_str() + 3); libraryShow(s); } return true; }
    if (s.kind == "picture") {
        if (startsWith(act, "toggle") && act.size() == 7) { s.tab = act[6] - '1'; pictureShow(s); }
        else if (startsWith(act, "it:")) openCg(s, atoi(act.c_str() + 3));
        return true;
    }
    if (s.kind == "music") { musicAction(s, act); return true; }
    if (s.kind == "movies") {
        if (startsWith(act, "sel_movie") && act.size() == 10) {
            int i = act[9] - '1';
            std::string stem = "op0" + std::to_string(i + 1);
            if (!gflags.count("mv:" + stem)) return true;
#if defined(__ANDROID__) || defined(__vita__)
            const char* q = "";
#else
            const char* q = "h";
#endif
            g_audio.stopBgm(200);
            playMovie("root/data/opv/" + stem + q, true, [this] { if (mode == MTitle) titleBgm(); });
        }
        return true;
    }
    if (s.kind == "endings" && (startsWith(act, "sel_ending") || startsWith(act, "stamp:"))) {
        // PC 0x140231352 / 0x1402317a0: a seen ending replays its epilogue (scenario_epilogue, cards 1-5 -> 0,1,2,4,3),
        // an earned stamp replays its Tiger Dojo lesson (scenario_tiger[4 + i]); anything else = error sound
        std::string sc;
        if (startsWith(act, "stamp:")) {
            int i = atoi(act.c_str() + 6); auto& ts = tigerScenarios();
            if (gflags.count("tigerstamp" + std::to_string(i + 1)) && 4 + i < (int)ts.size()) sc = ts[4 + i];
        } else {
            int e = atoi(act.c_str() + 10); static const int map[6] = {-1, 0, 1, 2, 4, 3};
            auto& ep = kagList("scenario_epilogue");
            if (e >= 1 && e <= 5 && gflags.count("end:" + std::to_string(e)) && map[e] < (int)ep.size()) sc = ep[map[e]];
        }
        if (sc.empty()) { g_audio.playSys("se09_error"); return true; }
        for (auto& u : ui) u->closing = true;   // uiPop only marks; close every screen
        g_audio.stopBgm(500); flags.clear(); g_textbox.clear(); setBg("black", true);
        node = -1; replayFrom = 1; mode = MPlay; callScript(sc, "", false);
        return true;
    }
    if (s.kind == "endings" && (act == "sel_gaoo" || startsWith(act, "sel_niku"))) {
        // PC sets request 1000 (gao) / 1001-1003 (paws); these play the scenario_tiger specials:
        // gao -> Tiger Dojo Special, paw k -> mini theatre k
        auto& ts = tigerScenarios();
        size_t idx = act == "sel_gaoo" ? 3 : (size_t)(act.back() - '1');
        if (idx < ts.size()) {
            std::string sc = ts[idx];
            for (auto& u : ui) u->closing = true;   // uiPop only marks; close every screen
            g_audio.stopBgm(500); flags.clear(); g_textbox.clear(); setBg("black", true);
            node = -1; replayFrom = 1; mode = MPlay; callScript(sc, "", false);
        }
        return true;
    }
    return s.kind == "endings";
}

// ------------------------------------------------------------------ servant database (servant2_h)
void Game::openServant() {
    g_db.load(lang);
    UIScreen& s = openExtraScreen("servant", "servant2_h.gut");
    auto root = s.L.widget("menu_root");
    if (!root) return;
    if (Node* sv = root->find("servant"))
        for (auto& k : sv->kids) if (startsWith(k->name, "servant_info") && k->name != "servant_info01") k->visible = false;
    if (Node* card = root->find("servant_info01")) if (Node* bs = card->find("buttonset"))
        for (int i = 1; i <= 4; i++) if (Node* b = bs->find("button" + std::to_string(i))) { b->action = "button" + std::to_string(i); s.nav.push_back(b); }
    Node* grp = root->find("grp_btn");
    float y = 0;
    for (int k = 1; k <= 11; k++) {
        char nm[16]; snprintf(nm, sizeof nm, "btn_%02d", k);
        Node* b = grp ? grp->find(nm) : nullptr;
        if (!b) continue;
        int i = k - 1;
        bool known = i < (int)g_db.servantJp.size() && flags.count("sv:e:" + get(g_db.servantJp[i], "label"));
        if (!known) { b->visible = false; continue; }
        setChip(b, i);
        b->action = "sv:" + std::to_string(i);
        b->kPos.clear(); b->y = y; y += 35;
        s.nav.push_back(b);
        if (s.pick < 0) s.pick = i;
    }
    auto it = flags.find("sv:last");
    if (it != flags.end() && flags.count("sv:e:" + get(g_db.servantJp[std::min<size_t>(it->second, g_db.servantJp.size() - 1)], "label"))) s.pick = it->second;
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
    if (s.pick < 0) {   // nothing met yet
        if (Node* card = root->find("servant")) card->visible = false;
        return;
    }
    if (const char* t = getenv("FSNR_SVTAB")) s.tab = atoi(t);
    servantShow(s);
}

void Game::servantShow(UIScreen& s) {
    auto root = s.L.widget("menu_root");
    Node* card = root ? root->find("servant_info01") : nullptr;
    if (!card || s.pick < 0 || s.pick >= (int)g_db.servant.size()) return;
    const Row& r = g_db.servant[s.pick];
    const Row& j = g_db.servantJp[s.pick];
    std::string lab = get(j, "label");
    bool master = flags.count("sv:m:" + lab), truen = flags.count("sv:t:" + lab);
    static const int tarot[] = {0, 1, 2, 3, 4, 5, 6, 0, 5, 1};
    char b[64];
    snprintf(b, sizeof b, "40_tarot_%02da", tarot[std::min(s.pick, 9)]); if (Node* n = card->find("tarot")) n->image = b;
    snprintf(b, sizeof b, "40_tarot_%02dab", tarot[std::min(s.pick, 9)]); if (Node* n = card->find("tarot_b")) n->image = b;
    // the list: selected entry keeps its highlighted look
    if (Node* grp = root->find("grp_btn"))
        for (auto& k : grp->kids) if (gut::Layout::isButton(*k)) gut::Layout::setToggle(*k, k->action == "sv:" + std::to_string(s.pick));
    Node* tp = card->find("tab_page");
    for (int i = 1; i <= 4; i++) {
        if (Node* p = tp ? tp->find("page" + std::to_string(i)) : nullptr) p->visible = i - 1 == s.tab;
        if (Node* bs = card->find("buttonset")) if (Node* bt = bs->find("button" + std::to_string(i))) { bt->toggle = true; gut::Layout::setToggle(*bt, i - 1 == s.tab); }
    }
    s.scs.clear();
    for (auto& a : s.added) if (a->parent) { auto& v = a->parent->kids; v.erase(std::remove(v.begin(), v.end(), a), v.end()); }
    s.added.clear();
    // ---- page 1: class, profile, parameters, portrait
    if (Node* p = tp->find("page1")) {
        if (Node* c = p->find("class")) setText(c, "txt_name", get(r, "class_name"));
        if (Node* in = p->find("info")) {
            std::string m = "???";
            if (master) { int mi = atoi(get(r, "master").c_str()) - 1;
                if (auto o = flags.find("sv:mo:" + lab); o != flags.end()) mi = o->second - 1;
                if (mi >= 0 && mi < (int)g_db.master.size()) m = get(g_db.master[mi], "name"); }
            setText(in, "txt_1", m);
            setText(in, "txt_2", truen ? get(r, "name") : "???");
            setText(in, "txt_3", get(r, "sex"));
            std::string h = get(r, "height"), w = get(r, "weight");
            setText(in, "txt_4", (h.empty() || h == "0") ? "???" : h + "cm / " + w + "kg");
            setText(in, "txt_5", get(r, "attr"));
        }
        if (Node* st = p->find("status")) {
            const char* keys[] = {"power", "magic", "durability", "luck", "agile", "noble_phantasm"};
            for (int g = 1; g <= 6; g++) {
                Node* gs = st->find("gaugeset" + std::to_string(g));
                if (!gs) continue;
                std::string v = get(r, keys[g - 1]);
                setText(gs, "txt_rank", v);
                int lv = rankLevel(v);
                for (int k = 1; k <= 5; k++) if (Node* ga = gs->find("gauge" + std::to_string(k))) {
                    ga->visible = true;
                    for (const char* fn : {"front", "anim"}) if (Node* f = ga->find(fn)) f->visible = k <= lv;
                }
            }
        }
        snprintf(b, sizeof b, "40_chara_%02da", s.pick); if (Node* n = p->find("chara_pic_a")) n->image = b;
        snprintf(b, sizeof b, "40_chara_%02dab", s.pick); if (Node* n = p->find("chara_pic_b")) n->image = b;
    }
    // ---- page 2: legend (true name needed)
    if (Node* p = tp->find("page2")) if (Node* v = p->find("slv_detail")) if (Node* tf = v->find("text_field")) if (Node* t = tf->find("text")) {
        t->wrap = true; t->rt = truen ? get(r, "detail") : "???";
        addScroller(s, v, tf, t->y + gut::textHeight(*t, t->rt) + 30);
    }
    // ---- pages 3 / 4: skills and Noble Phantasms the story has shown, cloned from origin_skill / origin_hougu
    auto build = [&](const char* pageName, const char* slvName, const char* originName, bool np) {
        Node* p = tp->find(pageName); if (!p) return;
        Node* v = p->find(slvName); Node* o = p->find(originName); Node* c = v ? v->find("contents") : nullptr;
        if (!v || !o || !c) return;
        o->visible = false;
        float y = 10; bool first = true;
        auto add = [&](const std::string& name, const std::string& ruby, const std::string& status, const std::string& text, const std::string& img) {
            gut::NodeP n = gut::clone(*o, c);
            n->visible = true; n->kPos.clear(); n->x = 0; n->y = y;
            if (Node* ot = n->find("origin_title")) ot->visible = false;   // the page already has its header
            Node* info = n->find("origin_info");
            if (info) { info->kPos.clear(); if (!first) info->y -= 40; }
            if (np) {
                if (Node* in = n->find("info")) { setText(in, "txt_name", name); setText(in, "txt_ruby", ruby); setText(in, "txt_status", status); }
                if (Node* im = n->find("chara_pic_np")) im->image = img;
            } else {
                if (Node* g = n->find("grp_img")) if (Node* im = g->find("chara_pic_b")) im->image = img;
                setText(info, "txt_name", name);
            }
            Node* t = info ? info->find("text") : nullptr;
            float th = 0;
            if (t) { t->wrap = true; t->rt = text; th = t->y + gut::textHeight(*t, text); }
            c->kids.push_back(n); s.added.push_back(n);
            y += (info ? info->y : 0) + std::max(th, 140.f) + 50;
            first = false;
        };
        if (!np) {
            for (int k = 1; k <= 2; k++) {
                std::string nm = get(r, ("class_skill_name_" + std::to_string(k)).c_str());
                if (!nm.empty()) add(nm, "", "", get(r, ("class_skill_" + std::to_string(k)).c_str()), get(r, ("class_skill_filename_" + std::to_string(k)).c_str()));
            }
            for (int k = 1; k <= 5; k++) {
                std::string kk = std::to_string(k);
                std::string nm = get(r, ("skill_name_" + kk).c_str()), jp = get(j, ("skill_name_" + kk).c_str());
                if (nm.empty()) continue;
                bool seen = false;
                for (auto it = flags.lower_bound("sv:s:" + lab + ":"); it != flags.end() && startsWith(it->first, "sv:s:" + lab + ":"); ++it)
                    if (startsWith(normJp(jp), normJp(it->first.substr(6 + lab.size())))) seen = true;
                if (seen) {   // a learned skill shows its own picture (skill_unlock_filename) where the plain one is the chara placeholder
                    std::string img = get(r, ("skill_unlock_filename_" + kk).c_str());
                    add(nm, "", "", get(r, ("skill_" + kk).c_str()), img.empty() ? get(r, ("skill_filename_" + kk).c_str()) : img);
                }
            }
        } else {
            for (int k = 1; k <= 3; k++) {
                std::string kk = std::to_string(k);
                std::string nm = get(r, ("np_name_" + kk).c_str());
                if (nm.empty()) continue;
                std::string jn = get(j, ("np_name_" + kk).c_str()), js = get(j, ("np_sub_" + kk).c_str());
                bool seen = false;
                for (auto it = flags.lower_bound("sv:p:" + lab + ":"); it != flags.end() && startsWith(it->first, "sv:p:" + lab + ":"); ++it) {
                    std::string sp = it->first.substr(6 + lab.size());
                    sp = normJp(sp);
                    if (!sp.empty() && (normJp(jn).find(sp) != std::string::npos || normJp(js).find(sp) != std::string::npos)) seen = true;
                }
                if (!seen) continue;
                std::string st = uiStr("m_serv_npst_1", "Rank") + ": " + get(r, ("np_rank_" + kk).c_str()) + "   " +
                                 uiStr("m_serv_npst_2", "Type") + ": " + get(r, ("np_type_" + kk).c_str());
                std::string rg = get(r, ("np_range_" + kk).c_str()), cap = get(r, ("np_capture_" + kk).c_str()), def = get(r, ("np_def_target_" + kk).c_str());
                if (!rg.empty()) st += "   " + uiStr("m_serv_npst_3", "Range") + ": " + rg;
                if (!cap.empty()) st += "   " + uiStr("m_serv_npst_4", "Max Targets") + ": " + cap;
                if (!def.empty()) st += "   " + uiStr("m_serv_npst_5", "Protects") + ": " + def;
                add(nm, get(r, ("np_sub_" + kk).c_str()), st, get(r, ("np_explanation_" + kk).c_str()), get(r, ("np_filename_" + kk).c_str()));
            }
        }
        if (first) {   // nothing learned yet
            gut::NodeP n = gut::clone(*o, c); n->visible = true; n->kPos.clear(); n->x = 0; n->y = y;
            if (Node* g = n->find("grp_img")) g->visible = false;
            if (Node* g = n->find("chara_pic_b")) g->visible = false;
            if (Node* in = n->find("info")) in->visible = false;
            if (Node* im = n->find("chara_pic_np")) im->visible = false;
            if (Node* t = n->find("origin_info")) { setText(t, "txt_name", "???"); setText(t, "text", " "); }
            c->kids.push_back(n); s.added.push_back(n); y += 200;
        }
        addScroller(s, v, c, y);
    };
    build("page3", "slv_skill", "origin_skill", false);
    build("page4", "slv_hougu", "origin_hougu", true);
}

// ------------------------------------------------------------------ weapons (weapon2_h)
static void buildList(UIScreen& s, Node* lst, const char* tmplName, int count, float pitch,
                      const std::function<bool(Node&, int)>& fill) {
    if (!lst) return;
    Node* tmpl = lst->find(tmplName);
    Node* sv = lst->find("scrollview");
    if (!tmpl || !sv) return;
    Node* c = sv->find("contents");
    if (!c) { auto n = std::make_shared<Node>(); n->type = "ComponentNode"; n->name = "contents"; n->parent = sv; n->w = sv->w; n->h = sv->h; sv->kids.insert(sv->kids.begin(), n); c = n.get(); }
    tmpl->visible = false;
    float y = 0;
    for (int i = 0; i < count; i++) {
        gut::NodeP n = gut::clone(*tmpl, c);
        n->visible = true; n->kPos.clear(); n->x = 0; n->y = y;
        n->xsi = "ButtonComponentNode"; n->action = "it:" + std::to_string(i); n->toggle = true;
        if (Node* sel = n->find("select")) sel->visible = false;
        if (Node* f = n->find("focus")) if (f != n.get()) f->visible = false;   // hover overlay shows only under the cursor
        if (!fill(*n, i)) continue;
        c->kids.push_back(n); s.added.push_back(n);
        y += pitch;
    }
    addScroller(s, sv, c, y + 10);
}

void Game::openWeapon() {
    g_db.load(lang);
    UIScreen& s = openExtraScreen("weapon", "weapon2_h.gut");
    auto root = s.L.widget("menu_root");
    if (!root) return;
    if (Node* info = root->find("info")) for (auto& k : info->kids) if (startsWith(k->name, "weapon_info")) k->visible = false;
    buildList(s, root->find("lst_weapon"), "lit_weapon", (int)g_db.weapon.size(), 34, [&](Node& n, int i) {
        std::string jp = normWeapon(get(g_db.weaponJp[i], "label")), jn = normWeapon(get(g_db.weaponJp[i], "name"));
        bool seen = false;
        for (auto it = flags.lower_bound("wp:"); it != flags.end() && startsWith(it->first, "wp:"); ++it)
            if (!it->first.substr(3).empty() && (jp.find(it->first.substr(3)) != std::string::npos || jn.find(it->first.substr(3)) != std::string::npos)) seen = true;
        if (getenv("FSNR_WPDBG")) LOGI("wp %d %s seen=%d", i, jp.c_str(), (int)seen);
        if (!seen || i >= 17) return false;
        setChip(&n, i);
        s.ids.push_back(i);
        if (s.pick < 0) s.pick = i;
        return true;
    });
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
    if (s.pick < 0) { if (Node* in = root->find("info")) in->visible = false; return; }
    weaponShow(s);
}

void Game::weaponShow(UIScreen& s) {
    auto root = s.L.widget("menu_root");
    Node* o = root ? root->find("origin") : nullptr;
    if (!o || s.pick < 0) return;
    const Row& r = g_db.weapon[s.pick];
    for (auto& a : s.added) gut::Layout::setToggle(*a, a->action == "it:" + std::to_string(s.pick));
    if (Node* im = o->find("img_weapon")) im->image = get(r, "thumbnail") + "a";
    if (Node* nm = o->find("name")) { setText(nm, "text", get(r, "name")); setText(nm, "text_furigana", get(r, "rubi_name")); }
    if (Node* u = o->find("user")) setText(u, "text", get(r, "owner"));
    Node* v = o->find("slv_weapon"); Node* c = v ? v->find("contents") : nullptr;
    if (Node* tf = o->find("text_field")) if (Node* t = tf->find("text")) {
        std::string txt = get(r, "page_1"); std::string p2 = get(r, "page_2");
        if (!p2.empty()) txt += "\t\t" + p2;
        t->wrap = true; t->rt = txt;
        if (c) {
            float h = tf->y + t->y + gut::textHeight(*t, txt) + 40;
            for (auto& q : s.scs) if (q.view == v) { q.h = h; q.target = 0; goto done; }
            addScroller(s, v, c, h);
        done:;
        }
    }
}

// ------------------------------------------------------------------ library (library2_h)
void Game::openLibrary() {
    g_db.load(lang);
    UIScreen& s = openExtraScreen("library", "library2_h.gut");
    auto root = s.L.widget("menu_root");
    if (!root) return;
    bool open = gflags.count("clear_sb") || gflags.count("clear_rn") || gflags.count("clear_sk");
    buildList(s, root->find("lst_library"), "lit_library", open ? (int)g_db.library.size() : 0, 0, [&](Node& n, int i) {
        // the label atlases (libtxt01/02) do not follow data order: draw the titles as text instead
        std::function<void(Node&)> f = [&](Node& q) { if (q.type == "ImageNode") q.visible = false; for (auto& k : q.kids) f(*k); };
        f(n);
        auto t = std::make_shared<Node>();
        t->type = "TextNode"; t->name = "lib_text"; t->parent = &n; t->x = 14; t->w = 200; t->fontSize = 17; t->wrap = true;
        t->rt = get(g_db.library[i], "title");
        t->h = gut::textHeight(*t, t->rt);
        n.kids.push_back(t);
        s.ids.push_back(i);
        return true;
    });
    float y = 0;
    for (auto& a : s.added) {
        Node* t = a->find("lib_text");
        float h = t ? t->h : 22;
        a->y = y; y += h + 8;
        if (Node* col = a->find("col_library")) { col->kPos.clear(); col->h = h; col->y = 0; }
        a->h = h;
    }
    if (!s.scs.empty()) s.scs[0].h = y + 10;
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
    if (s.ids.empty()) { if (Node* in = root->find("info")) { setText(in, "txt_title", "???"); } return; }
    s.pick = 0;
    libraryShow(s);
}

void Game::libraryShow(UIScreen& s) {
    auto root = s.L.widget("menu_root");
    Node* in = root ? root->find("info") : nullptr;
    if (!in || s.pick < 0 || s.pick >= (int)g_db.library.size()) return;
    const Row& r = g_db.library[s.pick];
    for (auto& a : s.added) if (Node* t = a->find("lib_text")) t->textColor = a->action == "it:" + std::to_string(s.pick) ? Rgba{0.45f, 0.8f, 1, 1} : Rgba{1, 1, 1, 1};
    std::string title = get(r, "title");
    std::replace(title.begin(), title.end(), '\t', ' ');
    setText(in, "txt_title", title);
    Node* v = in->find("slv_info"); Node* c = v ? v->find("contents") : nullptr;
    if (Node* t = c ? c->find("text") : nullptr) {
        t->wrap = true; t->rt = get(r, "detail");
        if (v && t->x + t->w > v->w - 30) t->w = v->w - 30 - t->x;   // keep clear of the scrollbar / panel edge
        float h = t->y + gut::textHeight(*t, t->rt) + 40;
        bool found = false;
        for (auto& q : s.scs) if (q.view == v) { q.h = h; q.scroll = q.target = 0; found = true; }
        if (!found) addScroller(s, v, c, h);
    }
}

// ------------------------------------------------------------------ music (music2_h)
// PC (Gallery > Music): BGM list, SE list, BGM player (seek, time, prev/play-pause/next, repeat off/all/one),
// SE player (seek, time, play/stop), MUSIC / SE volume. The playing BGM row is lit; the others are plain.
// s.pick = BGM index, s.tab = SE index, s.page = repeat mode (0 off, 1 all, 2 one), s.dragCtl = slider held
static Node* musicPlayer(UIScreen& s) { auto r = s.L.widget("menu_root"); return r ? r->find("music_player") : nullptr; }
static bool bgmOpen(const Flags& f, int i) { return f.count("bgm:" + toLower(get(g_db.bgm[i], "finename"))) > 0; }
static bool seOpen(const Flags& f, int i) { return f.count("se:" + toLower(get(g_db.se[i], "finename"))) > 0; }
static std::string mmss(double t) { int v = (int)std::max(0.0, t); char b[16]; snprintf(b, sizeof b, "%02d:%02d", v / 60, v % 60); return b; }

void Game::openMusic() {
    g_db.load(lang);
    UIScreen& s = openExtraScreen("music", "music2_h.gut");
    auto root = s.L.widget("menu_root");
    if (!root) return;
    g_audio.stopBgm(300);
    s.pick = -1; s.tab = -1; s.page = 0; s.dragCtl = -1; s.ids.clear();
    if (Node* bg2 = root->find("bg2")) bg2->visible = true;
    buildList(s, root->find("lst_bgm"), "lit_bgm", (int)g_db.bgm.size(), 44, [&](Node& n, int i) {
        setChip(&n, std::max(0, atoi(get(g_db.bgm[i], "sort").c_str()) - 1));
        if (Node* q = n.find("s_select")) q->visible = false;
        if (!bgmOpen(gflags, i)) { dim(&n, true); n.disabled = true; }
        return true;
    });
    size_t nb = s.added.size();
    buildList(s, root->find("lst_se"), "lit_se", (int)g_db.se.size(), 34, [&](Node& n, int i) {
        n.action = "se:" + std::to_string(i);
        setChip(&n, std::max(0, atoi(get(g_db.se[i], "sort").c_str()) - 1));
        if (Node* q = n.find("s_select")) q->visible = false;
        if (!seOpen(gflags, i)) { dim(&n, true); n.disabled = true; }
        return true;
    });
    s.ids.push_back((int)nb);                       // first SE row in s.added
    if (Node* mp = musicPlayer(s)) {
        setText(mp, "txt_music_title", uiStr("m_musc_bgm", "Music"));
        setText(mp, "txt_se_title", uiStr("m_musc_se", "SE"));
        if (Node* v = mp->find("bgm_vol")) setText(v, "txt_title", uiStr("m_musc_bgmvol", "MUSIC VOLUME"));
        if (Node* v = mp->find("se_vol")) setText(v, "txt_title", uiStr("m_musc_sevol", "SE VOLUME"));
    }
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
    musicRefresh(s);
}

void Game::musicRefresh(UIScreen& s) {
    Node* mp = musicPlayer(s);
    if (!mp) return;
    size_t nb = s.ids.empty() ? s.added.size() : (size_t)s.ids[0];
    for (size_t k = 0; k < s.added.size(); k++) {
        bool on = k < nb ? (int)k == s.pick : (int)(k - nb) == s.tab && seT >= 0;
        if (Node* q = s.added[k]->find("s_select")) q->visible = on;
    }
    bool playing = s.pick >= 0 && g_audio.bgmPlaying();
    auto knob = [](Node* sld, const char* knobName, float t) {
        if (!sld) return;
        Node* g = sld->find("gauge"); Node* kb = sld->find(knobName);
        if (g && kb) { kb->kPos.clear(); kb->x = g->x - 1 + std::clamp(t, 0.f, 1.f) * (g->w - 12); }
    };
    if (Node* b = mp->find("bgm")) {
        double len = s.pick >= 0 ? g_audio.bgmLen() : 0, pos = s.pick >= 0 ? g_audio.bgmPos() : 0;
        if (s.dragCtl != 0) knob(b->find("sld_seek_bgm"), "rd_brt_bgmseek", len > 0 ? (float)(pos / len) : 0.f);
        if (Node* t = b->find("time")) setText(t, "text_time", mmss(pos));
        if (Node* bp = b->find("btn_play")) {
            for (const char* n : {"img_play", "img_play_on", "img_play_efct"}) if (Node* q = bp->find(n)) q->visible = !playing;
            for (const char* n : {"img_pause", "img_pause_on", "img_pause_efct"}) if (Node* q = bp->find(n)) { q->visible = playing; if (!strcmp(n, "img_pause")) { q->kAlpha.clear(); q->alpha = 1; } }
            if (Node* q = bp->find("img_play")) if (!playing) { q->kAlpha.clear(); q->alpha = 1; }
        }
        if (Node* br = b->find("btn_repeat")) {   // off: grey repeat-all, all: lit repeat-all, one: lit repeat-one
            auto show = [&](const char* n, bool v) { if (Node* q = br->find(n)) { q->visible = v; q->kAlpha.clear(); q->alpha = v ? 1.f : 0.f; } };
            show("img_repeat", s.page == 0); show("img_repeat_on", s.page == 1); show("img_repone_on", s.page == 2);
            show("img_repeat_efct", false); show("img_repone", false); show("img_repone_efct", false);
        }
    }
    if (Node* e = mp->find("se")) {
        double len = s.tab >= 0 ? seLen : 0, pos = seT >= 0 ? seT : 0;
        if (s.dragCtl != 1) knob(e->find("sld_seek_se"), "rd_brt_vol", len > 0 ? (float)(pos / len) : 0.f);
        if (Node* t = e->find("time")) setText(t, "text_time", mmss(pos));
        if (Node* bp = e->find("btn_play_se")) {
            bool sp = seT >= 0;
            for (const char* n : {"img_play", "img_play_on", "img_play_efct"}) if (Node* q = bp->find(n)) q->visible = !sp;
            for (const char* n : {"img_stop", "img_stop_on", "img_stop_efct"}) if (Node* q = bp->find(n)) q->visible = sp;
            if (Node* q = bp->find(sp ? "img_stop" : "img_play")) { q->kAlpha.clear(); q->alpha = 1; }
        }
        setText(e, "txt_se_title", s.tab >= 0 ? get(g_db.se[s.tab], "title") : uiStr("m_musc_se", "SE"));
    }
    for (int v = 0; v < 2; v++) if (Node* g = mp->find(v ? "se_vol" : "bgm_vol")) {
        int val = v ? cfg.se : cfg.bgm;
        if (Node* sl = g->find(v ? "sld_se_vol" : "sld_bgm_vol")) if (Node* ga = sl->find("gauge")) if (Node* kb = sl->find(v ? "rd_brt_sevol" : "rd_brt_bgmvol")) {
            kb->kPos.clear(); kb->x = ga->x - 6 + std::clamp(val / 100.f, 0.f, 1.f) * ga->w;
        }
        setText(g, v ? "txt_se" : "txt_bgm", std::to_string(val));
    }
}

void Game::musicAction(UIScreen& s, const std::string& act) {
    Node* mp = musicPlayer(s);
    auto playIdx = [&](int i) {
        if (i < 0 || i >= (int)g_db.bgm.size()) return;
        s.pick = i;
        g_audio.stopBgm(0);
        g_audio.playBgm(get(g_db.bgm[i], "finename"), 200, s.page == 2);
        if (mp) setText(mp, "txt_music_title", get(g_db.bgm[i], "title"));
    };
    auto stepTo = [&](int d) {
        int n = (int)g_db.bgm.size(), i = s.pick < 0 ? (d > 0 ? -1 : 0) : s.pick;
        for (int k = 0; k < n; k++) { i = (i + d + n) % n; if (bgmOpen(gflags, i)) { playIdx(i); return; } }
    };
    if (startsWith(act, "it:")) { int i = atoi(act.c_str() + 3); if (i >= 0 && i < (int)g_db.bgm.size() && bgmOpen(gflags, i)) playIdx(i); }
    else if (startsWith(act, "se:")) {
        int i = atoi(act.c_str() + 3);
        if (i >= 0 && i < (int)g_db.se.size() && seOpen(gflags, i)) {
            g_audio.stopSe("", 0); s.tab = i;
            std::string f = get(g_db.se[i], "finename");
            seLen = g_audio.seLen(f); g_audio.playSe(f, false, 0); seT = 0;
        }
    }
    else if (act == "sel_play") {
        if (s.pick < 0) stepTo(1);
        else if (g_audio.bgmPlaying()) g_audio.pauseBgm();
        else if (g_audio.bgmPaused()) g_audio.resumeBgm();
        else playIdx(s.pick);
    }
    else if (act == "sel_playnext") stepTo(1);
    else if (act == "sel_playback") stepTo(-1);
    else if (act == "sel_repeat") {
        s.page = (s.page + 1) % 3;
        if (s.pick >= 0 && g_audio.bgmPlaying()) {   // keep the track going: only its loop setting changes
            double pos = g_audio.bgmPos(); std::string cur = g_audio.currentBgm;
            g_audio.stopBgm(0); g_audio.playBgm(cur, 0, s.page == 2); g_audio.seekBgm(pos);
        }
    }
    else if (act == "sel_play_se") {
        if (seT >= 0) { g_audio.stopSe("", 0); seT = -1; }
        else if (s.tab >= 0) musicAction(s, "se:" + std::to_string(s.tab));
    }
    else if (act == "sel_bgm_min" || act == "sel_bgm_plus" || act == "sel_se_min" || act == "sel_se_plus") {
        bool se = act[4] == 's'; int d = endsWith(act, "plus") ? 10 : -10;
        cfgSet(se ? "se" : "bgm", std::clamp((se ? cfg.se : cfg.bgm) + d, 0, 100)); applyConfig(); saveGlobal();
    }
    musicRefresh(s);
}

// drag on the seek bars / volume bars; per-frame: time, knobs, track end (repeat mode)
bool Game::musicEvent(UIScreen& s, const SDL_Event& e) {
    Node* mp = musicPlayer(s);
    if (!mp) return false;
    struct Bar { const char* parent; const char* sld; };
    static const Bar bars[4] = {{"bgm", "sld_seek_bgm"}, {"se", "sld_seek_se"}, {"bgm_vol", "sld_bgm_vol"}, {"se_vol", "sld_se_vol"}};
    auto gaugeOf = [&](int i) -> Node* { Node* p = mp->find(bars[i].parent); Node* sl = p ? p->find(bars[i].sld) : nullptr; return sl ? sl->find("gauge") : nullptr; };
    auto apply = [&](int i, float sx) {
        Node* g = gaugeOf(i); if (!g) return;
        float gx, gy; absPos(g, gx, gy);
        float dx, dy; gut::Layout::toDesign(sx, 0, dx, dy);
        float t = std::clamp((dx - gx) / g->w, 0.f, 1.f);
        if (i == 0) { if (s.pick >= 0 && g_audio.bgmLen() > 0) g_audio.seekBgm(t * g_audio.bgmLen()); }
        else if (i == 1) { /* SE chunks cannot seek: the PC bar only shows progress */ }
        else { cfgSet(i == 2 ? "bgm" : "se", std::round(t * 100)); applyConfig(); }
        musicRefresh(s);
    };
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
        float dx, dy; gut::Layout::toDesign((float)e.button.x, (float)e.button.y, dx, dy);
        for (int i = 0; i < 4; i++) {
            if (i == 1) continue;
            Node* g = gaugeOf(i); if (!g) continue;
            float gx, gy; absPos(g, gx, gy);
            if (dx >= gx - 12 && dx <= gx + g->w + 12 && dy >= gy - 16 && dy <= gy + g->h + 16) { s.dragCtl = i; apply(i, (float)e.button.x); return true; }
        }
    }
    if (e.type == SDL_MOUSEMOTION && s.dragCtl >= 0) { apply(s.dragCtl, (float)e.motion.x); return true; }
    if (e.type == SDL_MOUSEBUTTONUP && s.dragCtl >= 0) { if (s.dragCtl >= 2) saveGlobal(); s.dragCtl = -1; return true; }
    return false;
}

void Game::musicUpdate(UIScreen& s, float dt) {
    if (seT >= 0) { seT += dt; if (seT >= seLen) seT = -1; }
    if (s.pick >= 0 && !g_audio.currentBgm.empty() && !g_audio.bgmPlaying() && !g_audio.bgmPaused()) {
        // track ended (repeat one loops inside the mixer): off = stop at the end of the list, all = wrap around
        int n = (int)g_db.bgm.size(), i = s.pick, next = -1;
        for (int k = 1; k <= n; k++) { int j = i + k; if (j >= n) { if (s.page != 1) break; j -= n; } if (bgmOpen(gflags, j)) { next = j; break; } }
        if (next >= 0) musicAction(s, "it:" + std::to_string(next)); else { g_audio.stopBgm(0); }
    }
    musicRefresh(s);
}

// ------------------------------------------------------------------ CG (picture_h) + viewer
void Game::openPicture() {
    UIScreen& s = openExtraScreen("picture", "picture_h.gut");
    if (auto sb = s.L.widget("menu_sabun")) sb->visible = false;   // CG variant picker: only over a picked CG, never over the grid
    auto root = s.L.widget("menu_root");
    if (!root) return;
    if (Node* tab = root->find("tab")) {
        for (auto& k : tab->kids) if (startsWith(k->name, "page") && k->name != "page1") k->visible = false;
        if (Node* bs = tab->find("buttonset"))
            for (int i = 1; i <= 6; i++) if (Node* t = bs->find("toggle" + std::to_string(i))) { t->action = "toggle" + std::to_string(i); t->toggle = true; setChip(t, i - 1); }
    }
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
    s.tab = 0;
    pictureShow(s);
}

void Game::pictureShow(UIScreen& s) {
    auto root = s.L.widget("menu_root");
    Node* tab = root ? root->find("tab") : nullptr;
    if (!tab) return;
    if (Node* bs = tab->find("buttonset"))
        for (int i = 1; i <= 6; i++) if (Node* t = bs->find("toggle" + std::to_string(i))) gut::Layout::setToggle(*t, i - 1 == s.tab);
    for (auto& a : s.added) if (a->parent) { auto& v = a->parent->kids; v.erase(std::remove(v.begin(), v.end(), a), v.end()); }
    s.added.clear(); s.ids.clear(); s.scs.clear(); s.hoverItem = -1;
    Node* p = tab->find("page1"); Node* lst = p ? p->find("lst_thumbnail") : nullptr;
    Node* tmpl = lst ? lst->find("lit_thumbnail") : nullptr;
    Node* sv = lst ? lst->find("scrollview") : nullptr; Node* c = sv ? sv->find("contents") : nullptr;
    if (!tmpl || !c) return;
    tmpl->visible = false;
    const int cols = 6; const float px = 162, py = 96;
    int k = 0;
    for (int i = 0; i < (int)(sizeof kCgTable / sizeof kCgTable[0]); i++) {
        if (kCgTable[i].tab != s.tab) continue;
        gut::NodeP n = gut::clone(*tmpl, c);
        n->visible = true; n->kPos.clear(); n->x = (k % cols) * px; n->y = (k / cols) * py;
        n->xsi = "ButtonComponentNode"; n->action = "it:" + std::to_string(k);
        if (Node* sel = n->find("select")) sel->visible = false;
        bool open = gflags.count("cg:" + toLower(kCgTable[i].name)) > 0;
        if (open) if (Node* th = n->find("img_thumbnail")) { th->image = "asset:thumb_" + toLower(kCgTable[i].name); th->kColor.clear(); th->kAlpha.clear(); th->mul = {1, 1, 1, 1}; th->alpha = 1; th->blend = 0; }
        else n->disabled = true;
        c->kids.push_back(n); s.added.push_back(n); s.ids.push_back(i);
        k++;
    }
    addScroller(s, sv, c, ((k + cols - 1) / cols) * py + 10);
    s.L.focus(nullptr);
}

// keyboard / pad on the CG grid: arrows move a highlight (6 per row), Enter opens, PageUp/Down (LB/RB) change route tab
bool Game::pictureKey(UIScreen& s, SDL_Keycode k) {
    const int cols = 6, n = (int)s.added.size();
    auto mark = [&](int i, bool on) { if (i >= 0 && i < n) if (Node* q = s.added[i]->find("select")) q->visible = on; };
    if (k == SDLK_PAGEUP || k == SDLK_PAGEDOWN) {
        s.tab = (s.tab + (k == SDLK_PAGEDOWN ? 1 : 5)) % 6;
        pictureShow(s);
        if (gut::Layout::sfx && !s.L.seHover.empty()) gut::Layout::sfx(s.L.seHover);
        return true;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_z) {
        if (s.hoverItem < 0 || s.hoverItem >= n) return false;      // nothing highlighted: Back button etc.
        if (gflags.count("cg:" + toLower(kCgTable[s.ids[s.hoverItem]].name))) { if (gut::Layout::sfx && !s.L.seClick.empty()) gut::Layout::sfx(s.L.seClick); openCg(s, s.hoverItem); }
        return true;
    }
    int d = k == SDLK_LEFT ? -1 : k == SDLK_RIGHT ? 1 : k == SDLK_UP ? -cols : k == SDLK_DOWN ? cols : 0;
    if (!d || n == 0) return false;
    int i = s.hoverItem < 0 ? 0 : s.hoverItem + d;
    if (s.hoverItem >= 0 && (i < 0 || i >= n)) {                    // past the ends: clamp within the column / row
        if (d == cols || d == -cols) i = s.hoverItem; else i = std::clamp(i, 0, n - 1);
    }
    mark(s.hoverItem, false); s.hoverItem = i; mark(i, true);
    if (gut::Layout::sfx && !s.L.seHover.empty()) gut::Layout::sfx(s.L.seHover);
    if (!s.scs.empty()) {   // keep the highlighted row inside the 500 px view
        auto& q = s.scs.back(); const float py = 96, vh = 500;
        float y = (i / cols) * py;
        if (y < q.target) q.target = y;
        if (y + py > q.target + vh) q.target = y + py - vh;
        q.target = std::clamp(q.target, 0.f, std::max(0.f, q.h - vh));
    }
    return true;
}

// D-pad over a buildList list: up/down walk the enabled rows (weapon/library show the row at once, as a click
// would; music plays on A). Rows are s.added clones whose action is it:/se:.
bool Game::listKey(UIScreen& s, SDL_Keycode k) {
    std::vector<Node*> rows;
    for (auto& a : s.added) if (a->visible && !a->disabled && (startsWith(a->action, "it:") || startsWith(a->action, "se:"))) rows.push_back(a.get());
    int n = (int)rows.size();
    if (n == 0) return false;
    bool enter = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_z;
    if (enter) {
        if (s.hoverItem < 0 || s.hoverItem >= n) return false;
        if (gut::Layout::sfx && !s.L.seClick.empty()) gut::Layout::sfx(s.L.seClick);
        extraAction(s, rows[s.hoverItem]->action);
        return true;
    }
    int d = k == SDLK_UP ? -1 : k == SDLK_DOWN ? 1 : 0;
    if (!d) return false;
    if (s.hoverItem >= 0 && s.hoverItem < n) gut::Layout::setHover(*rows[s.hoverItem], false);
    s.hoverItem = s.hoverItem < 0 ? 0 : std::clamp(s.hoverItem + d, 0, n - 1);
    Node* r = rows[s.hoverItem];
    s.L.focus(nullptr);                 // drop the Back button's focus, then light the row
    gut::Layout::setHover(*r, true);
    if (gut::Layout::sfx && !s.L.seHover.empty()) gut::Layout::sfx(s.L.seHover);
    if (s.kind != "music") extraAction(s, r->action);
    for (auto& q : s.scs) if (q.contents == r->parent && q.view) {   // keep the row inside its view
        float vh = q.view->h, rh = r->h > 0 ? r->h : 34;
        if (r->y < q.target) q.target = r->y;
        if (r->y + rh > q.target + vh) q.target = r->y + rh - vh;
        q.target = std::clamp(q.target, 0.f, std::max(0.f, q.h - vh));
    }
    return true;
}

void Game::openCg(UIScreen& from, int i) {
    if (i < 0 || i >= (int)from.ids.size()) return;
    const char* name = kCgTable[from.ids[i]].name;
    if (!gflags.count("cg:" + toLower(name))) return;
    UIScreen& s = uiPush("cg");
    s.pick = i;
    s.cgTex = g_gfx.image(toLower(name));
}

// ------------------------------------------------------------------ movies (movie_h) / ending list
void Game::openMovies() {
    UIScreen& s = openExtraScreen("movies", "movie_h.gut");
    auto root = s.L.widget("menu_root");
    if (!root) return;
    for (int i = 1; i <= 3; i++) {
        Node* b = root->find("btn_movie" + std::to_string(i));
        if (!b) continue;
        std::string stem = "op0" + std::to_string(i);
        if (!gflags.count("mv:" + stem)) { b->disabled = true; continue; }
        TexPtr t = Movie::frameAt("root/data/opv/" + stem, 20.f);
        if (t) {
            std::string lab = "#movie_" + stem;
            gut::Image im; im.tex = t; im.scale = (float)t->w / 316.f;
            s.L.addImage(lab, im);
            if (Node* th = b->find("img_movie")) { th->image = lab; th->type = "ImageNode"; }
        }
        s.nav.push_back(b);
    }
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
}


void Game::openEndings() {
    {   // stamps for Tiger Dojo lessons read before stamps were tracked: scenario_tiger[i>=4] is "<chart>-NN.ks" = read node NN
        auto& ts = tigerScenarios(); bool added = false;
        for (size_t i = 4; i < ts.size(); i++) {
            std::string k = "tigerstamp" + std::to_string(i - 3);
            if (gflags.count(k)) continue;
            size_t dash = ts[i].rfind('-'), dot = ts[i].rfind(".ks");
            if (dash == std::string::npos || dot == std::string::npos || dot < dash) continue;
            int nodeId = atoi(ts[i].substr(dash + 1, dot - dash - 1).c_str());
            if (gflags.count("_r:" + ts[i].substr(0, dash) + ":" + std::to_string(nodeId))) { gflags[k] = 1; added = true; }
        }
        if (added) saveGlobal();
    }
    UIScreen& s = openExtraScreen("endings", "endinglist_h.gut");
    auto root = s.L.widget("menu_root");
    if (!root) return;
    for (int i = 1; i <= 5; i++) if (Node* b = root->find("btn_ending" + std::to_string(i))) {
        bool seen = gflags.count("end:" + std::to_string(i)) > 0;
        for (const char* n : {"img_thumb", "img_thumbon"}) if (Node* q = b->find(n)) q->visible = seen;
        if (Node* q = b->find("img_dis")) { q->visible = !seen; if (!seen) { q->kAlpha.clear(); q->alpha = 1; } }   // PC: locked = dark "???" card
        if (Node* f = b->find("focus")) {   // the hover overlay must not show a locked ending's art
            if (Node* q = f->find("img_thumb_dis")) q->visible = !seen;
            if (Node* q = f->find("img_thumb_ena")) q->visible = seen;
        }
    }
    // Tiger stamps: one per Tiger Dojo lesson seen (the dojo sets tigerstamp<N>)
    if (Node* st = root->find("stamp")) {
        Node* lb = st->find("lst_bg"); Node* ls = st->find("lst_stamp");
        auto fillGrid = [&](Node* lst, const char* tm, std::function<bool(int)> on) {
            if (!lst) return;
            Node* t = lst->find(tm); Node* sv = lst->find("scrollview"); Node* c = sv ? sv->find("contents") : nullptr;
            if (!t || !c) return;
            t->visible = false;
            for (int i = 0; i < 40; i++) {
                if (!on(i)) continue;
                gut::NodeP n = gut::clone(*t, c);
                n->visible = true; n->kPos.clear(); n->x = (i % 10) * 52; n->y = (i / 10) * 44;
                c->kids.push_back(n); s.added.push_back(n);
            }
        };
        fillGrid(lb, "lit_bg", [](int) { return true; });
        fillGrid(ls, "lit_stamp", [](int) { return true; });   // PC: every slot is numbered 01..40; the stamp art only when earned
        if (Node* sv = ls ? ls->find("scrollview") : nullptr) if (Node* c = sv->find("contents")) {
            int i = 0;
            for (auto& k : c->kids) {
                if (k->name != "lit_stamp") continue;
                bool on = gflags.count("tigerstamp" + std::to_string(i + 1)) > 0;
                if (Node* im = k->find("img_stamp")) im->visible = on;
                if (Node* f = k->find("focus")) {                     // hover overlay only under the cursor; dim one for empty slots
                    f->visible = false;
                    if (Node* q = f->find("img_on_dis")) q->visible = !on;
                    if (Node* q = f->find("img_on")) q->visible = on;
                }
                k->xsi = "ButtonComponentNode"; k->action = "stamp:" + std::to_string(i);   // PC 0x1402317a0: tap = replay that lesson
                char nb[8]; snprintf(nb, sizeof nb, "%02d", i + 1);
                if (Node* t = k->find("txt_stamp")) t->rt = nb;
                i++;
            }
        }
    }
    // lion + paw buttons (PC 0x140230c80): lion art = 30_tiger_0{min(stamps/10,4)}a; paw k opens at 10k stamps
    int stamps = 0; for (int i = 1; i <= 40; i++) stamps += gflags.count("tigerstamp" + std::to_string(i)) ? 1 : 0;
    if (Node* tg = root->find("tiger")) {
        if (Node* im = tg->find("img_tiger")) { char nm[32]; snprintf(nm, sizeof nm, "30_tiger_%02da", std::min(stamps / 10, 4)); im->image = nm; }
        // PC 0x140230fd4: btn_gaoo only with all 40 stamps; paw k (and its number txt_nikuk) only at 10k stamps
        if (Node* g = tg->find("btn_gaoo")) { g->visible = stamps >= 40; if (g->visible) s.nav.push_back(g); }
        for (int k = 1; k <= 3; k++) {
            bool open = stamps >= 10 * k;
            if (Node* b = tg->find("btn_niku" + std::to_string(k))) {
                b->disabled = !open; b->visible = open;
                if (Node* t = b->find("txt_niku")) t->visible = false;
                if (open) s.nav.push_back(b);
            }
            if (Node* t = tg->find("txt_niku" + std::to_string(k))) { t->visible = open; t->rt = std::to_string(k); }
        }
    }
    if (auto b = s.L.widget("com_back")) if (Node* n = b->find("btn_back")) s.nav.push_back(n);
}
