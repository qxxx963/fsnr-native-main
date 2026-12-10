// Scene cards and effects ported from the PC release.
//
// @date_title (KAGParserTagDateTitle.cpp + menu/story/MenuStory.cpp in the PC exe):
//   the tag opens the story menu, which shows one of the date_win_n* widgets of gui story2_h.gut
//   ("0131" -> date_win_n2, "0201" -> date_win_n, "0210" -> date_win_n4, otherwise date_win_n3).
//   Digit chips flip from the previous day to the new one (img_b* = previous, img_a* = new),
//   the title shows the route name (day_title chip) and the chapter subtitle (day_subtitleNN chip),
//   day_sub shows the localised date line.  When the card is done the PC inserts
//   "@blackout time=0" and continues the scenario.
#include "game.h"
#include "audio.h"
#include "text.h"
#include <algorithm>
#include <cmath>
#include <functional>

using gut::Node;

static void forEach(Node& n, const std::function<void(Node&)>& f) {
    f(n);
    for (auto& k : n.kids) forEach(*k, f);
}
// MenuStory helper: set the chip of every descendant called `name`
static void setChip(Node* root, const char* name, int chip) {
    if (!root) return;
    forEach(*root, [&](Node& x) { if (x.name == name || x.tag == name) { x.chip = chip; x.kChip.clear(); } });
}
static void setVis(Node* root, const char* name, bool v) {
    if (!root) return;
    forEach(*root, [&](Node& x) { if (x.name == name || x.tag == name) x.visible = v; });
}
static Node* findIn(Node* root, const char* name) { return root ? root->find(name) : nullptr; }

// last keyed frame of the visible part of a card (labels end at 599, the animation ends well before)
static float lastKey(const Node& n) {
    if (!n.visible) return 0;
    float m = 0;
    for (auto* tr : {&n.kPos, &n.kScale, &n.kRot, &n.kAlpha, &n.kColor, &n.kChip})
        for (auto& k : *tr) if (k.frame < 590) m = std::max(m, (float)k.frame);
    for (auto& k : n.kids) m = std::max(m, lastKey(*k));
    return m;
}

bool Game::dateTitle(const Cmd& c) {
    // the card always plays (also in skip mode); only the silent replay of a loaded save passes it
    if (ffTarget >= 0) {
        Cmd b; b.name = "blackout"; b.a["time"] = "0"; exec(b);
        return true;
    }
    if (storyUIok == 0) storyUIok = storyUI.load("story2_h.gut") ? 1 : -1;
    if (storyUIok < 0) return false;

    std::string date = "0" + c.get("date");      // the tag gives "131" / "204" -> "0131" / "0204"
    std::string rn = c.get("route");
    int route = rn == "セイバー" ? 0 : rn == "凛" ? 1 : rn == "桜" ? 2 : -1;
    int v = atoi(date.c_str()), month = v / 100, day = v % 100;
    int prevDay = day - 1, prevMonth = month, dayIdx = day;
    const char* wname = "date_win_n3";
    if (date == "0131") { wname = "date_win_n2"; dayIdx = 0; prevDay = 31; }
    else if (date == "0201") { wname = "date_win_n"; prevDay = 31; prevMonth = 1; }
    else if (date == "0210") wname = "date_win_n4";

    for (auto& w : storyUI.widgets) w->visible = false;
    card = storyUI.widget(wname);
    if (!card) return false;
    Node* W = card.get();

    // route title + chapter subtitle
    if (Node* t = findIn(W, "title")) {
        int main = 0, sub = dayIdx;
        const char* subTex = nullptr;
        if (route == 0) { main = dayIdx > 2; if (month == 2 && day >= 12 && day <= 15) sub = dayIdx - 1; subTex = "day_subtitle00"; }
        else if (route == 1) { main = 2; sub = dayIdx - 3; subTex = "day_subtitle01"; }
        else if (route == 2) { main = 3; sub = dayIdx - 3; subTex = "day_subtitle02"; }
        if (subTex) setVis(t, "title_sub", true), forEach(*t, [&](Node& x) { if (x.name == "title_sub") x.image = subTex; });
        setChip(t, "title_main", main);
        if (sub >= 0) setChip(t, "title_sub", sub);
        t->visible = route >= 0;
    }
    // date digits: *_a = new value, *_b = previous value (flip animation)
    int m1 = month % 10, pm1 = prevMonth % 10, d10 = day / 10, d1 = day % 10, pd10 = prevDay / 10, pd1 = prevDay % 10;
    forEach(*W, [&](Node& x) {
        if (x.tag != "day_main" && x.name != "day_main" && x.name != "day_mainbk") return;
        if (Node* n = x.find("num_month")) {
            for (auto nm : {"img_a", "imgb_a", "img_month_a", "img_monthb_a"}) setChip(n, nm, m1);
            for (auto nm : {"img_b", "imgb_b", "img_month_b", "img_monthb_b"}) setChip(n, nm, pm1);
        }
        if (Node* n = x.find("num_day1")) {
            for (auto nm : {"img_a", "imgb_a", "img_day1_a", "img_day1b_a"}) setChip(n, nm, d10);
            for (auto nm : {"img_b", "imgb_b", "img_day1_b", "img_day1b_b"}) setChip(n, nm, pd10);
            for (auto nm : {"img_a", "imgb_a"}) setVis(n, nm, d10 > 0);
            for (auto nm : {"img_b", "imgb_b"}) setVis(n, nm, pd10 > 0);
        }
        if (Node* n = x.find("num_day2")) {
            for (auto nm : {"img_a", "imgb_a", "img_day2_a", "img_day2b_a"}) setChip(n, nm, d1);
            for (auto nm : {"img_b", "imgb_b", "img_day2_b", "img_day2b_b"}) setChip(n, nm, pd1);
        }
    });
    // localised date line ("Feb. 4") - the Japanese build reads the kanji date only
    if (Node* s = findIn(W, "day_sub")) { setChip(s, "img_day_sub", dayIdx); s->visible = lang != "jp"; }

    W->visible = true;
    forEach(*W, [](Node& x) { if (x.hasLabel("start")) x.play("start"); else if (x.hasLabel("play")) x.play("play"); });
    cardT = 0;
    // the card holds 1 s after its visible animation has finished (at least `wait` ms in total)
    cardEnd = lastKey(*W) / 30.f + 1.f;
    if (c.has("wait")) cardEnd = std::max(cardEnd, c.geti("wait") / 1000.f);
    textOn = false;
    wait = WCard;
    LOGI("date_title %s route=%d -> %s (%.1fs)", date.c_str(), route, wname, cardEnd);
    return true;
}

// @interlude_in_ route= scene=: interlude title card (story2_h interlude_*). Widget choice per PC 0x140262e80:
// default interlude_n; 10-5, 12-3 and 11-2 (not Sakura) -> interlude_r; 16-2 on Rin -> interlude_w;
// "*-out" scenes -> interlude_o / interlude_ro.
bool Game::interludeCard(const Cmd& c) {
    if (ffTarget >= 0) return false;
    if (storyUIok == 0) storyUIok = storyUI.load("story2_h.gut") ? 1 : -1;
    if (storyUIok < 0) return false;
    std::string rn = c.get("route"), sc = c.get("scene");
    int route = rn == "セイバー" ? 0 : rn == "凛" ? 1 : rn == "桜" ? 2 : 0;
    const char* wname = "interlude_n";
    if (sc == "10-5" || sc == "12-3" || (sc == "11-2" && route != 2)) wname = "interlude_r";
    else if (sc == "16-2" && route == 1) wname = "interlude_w";
    else if (sc.find("out") != std::string::npos) wname = route == 2 ? "interlude_ro" : "interlude_o";
    for (auto& w : storyUI.widgets) w->visible = false;
    card = storyUI.widget(wname);
    if (!card) return false;
    Node* W = card.get();
    auto parts = split(sc, "-");
    int a = parts.size() > 0 ? atoi(parts[0].c_str()) : 0, b = parts.size() > 1 ? atoi(parts[1].c_str()) : 0;
    if (Node* t = findIn(W, "title")) setChip(t, "title_main", route);
    if (Node* nm = findIn(W, "num")) {
        if (Node* x = nm->find("num_1")) { x->visible = a >= 10; for (auto k : {"img_b", "imgb_b"}) setChip(x, k, a / 10); }
        if (Node* x = nm->find("num_2")) for (auto k : {"img_b", "imgb_b"}) setChip(x, k, a % 10);
        if (Node* x = nm->find("num_3")) for (auto k : {"img_b", "imgb_b"}) setChip(x, k, b % 10);
    }
    W->visible = true;
    forEach(*W, [](Node& x) { if (x.hasLabel("start")) x.play("start"); else if (x.hasLabel("play")) x.play("play"); });
    cardT = 0; cardEnd = lastKey(*W) / 30.f + 1.f;
    textOn = false; wait = WCard;
    LOGI("interlude card %s scene=%s route=%d (%.1fs)", wname, sc.c_str(), route, cardEnd);
    return true;
}

void Game::cardUpdate(float dt) {
    if (!card) return;
    storyUI.tick(*card, dt);
    cardT += dt;
    if (wait == WCard && cardT >= cardEnd) cardFinish();
}

void Game::cardFinish() {
    if (!card) return;
    card->visible = false; card.reset();
    // PC: the parser inserts "@blackout time=0" behind the card before resuming the scenario
    Cmd b; b.name = "blackout"; b.a["time"] = "0"; exec(b);
    if (wait == WCard) wait = WNone;
}

void Game::ctlShow(int set) {
    if (!ctlW) {
        if (storyUIok == 0) storyUIok = storyUI.load("story2_h.gut") ? 1 : -1;
        if (storyUIok < 0 || !(ctlW = storyUI.widget("control"))) return;
        ctlW->visible = false;
    }
    std::function<void(gut::Node&)> f = [&](gut::Node& n) {
        if (n.name.size() == 4 && startsWith(n.name, "set")) n.visible = n.name[3] - '0' == set;
        for (auto& k : n.kids) f(*k);
    };
    f(*ctlW);
    if (!ctlW->visible || ctlOut) { ctlW->visible = true; ctlOut = false; ctlW->play("in_start"); }
}

void Game::ctlUpdate(float dt) {
    int want = ffTarget < 0 && skipping() ? 1 : autoMode ? 2 + autoSpeed : 0;
    if (want != ctlWant) {
        if (want) { ctlStopT = -1; ctlShow(want); }
        else if (ctlWant >= 3) { ctlShow(6); ctlStopT = 1.0f; }       // PC: "Stop" stays a moment, then fades
        else if (ctlW && ctlW->visible) { ctlOut = true; ctlW->play("out_start"); }
        ctlWant = want;
    }
    if (ctlStopT >= 0 && (ctlStopT -= dt) < 0 && ctlW) { ctlOut = true; ctlW->play("out_start"); }
    if (!ctlW || !ctlW->visible) return;
    storyUI.tick(*ctlW, dt);
    if (ctlOut && !ctlW->playing) { ctlW->visible = false; ctlOut = false; }
}

void Game::autoCycle() {   // PC: Auto Mode (toggle loop)
    if (!autoMode) { autoMode = true; autoSpeed = 1; }
    else if (autoSpeed < 3) autoSpeed++;
    else autoMode = false;
}

void Game::cardDraw() {
    if (card) storyUI.drawAt(*card, 0, 0);
}

// ------------------------------------------------------------------ @noise
// noise/noiseT [page=back] [opacity=0..255 (128)] [monocro=1] [type=ltDodge]; noise_back / noise_noback
// (retain flag across the next transition); stopnoise(T) / noise_off; noise_onceT time= (one burst).
bool Game::noiseCmd(const std::string& n, const Cmd& c) {
    if (n == "noise" || n == "noiseT" || n == "noise_onceT") {
        if (n != "noise") textOn = false;
        float op = std::clamp(c.getf("opacity", 128), 0.f, 255.f) / 255.f;
        bool dodge = c.get("type") == "ltDodge", mono = c.geti("monocro") == 1;
        if (c.get("page") == "back") { noise.back = true; noise.backOp = op; noise.backDodge = dodge; noise.backMono = mono; }
        else { noise.on = true; noise.op = op; noise.dodge = dodge; noise.mono = mono; }
        noise.onceT = n == "noise_onceT" ? (skipping() ? 0.f : c.getf("time", 300) / 1000.f) : -1.f;
        return true;
    }
    if (n == "noise_back") { noise.retain = true; return true; }
    if (n == "noise_noback") { noise.retain = false; return true; }
    if (n == "stopnoise" || n == "stopnoiseT" || n == "noise_off") {
        if (n == "stopnoiseT") textOn = false;
        noise.on = noise.back = noise.retain = false; noise.onceT = -1;
        return true;
    }
    return false;
}

void Game::noiseTransition() {
    bool keep = noise.on && noise.retain;
    if (noise.back) { noise.on = true; noise.op = noise.backOp; noise.dodge = noise.backDodge; noise.mono = noise.backMono; }
    else if (!keep) noise.on = false;
    noise.back = false; noise.retain = false;
}

void Game::inject(const std::string& tags) {
    auto sc = std::make_shared<Script>();
    sc->name = "<inject>";
    parseInline(tags, sc->cmds, 0);
    Frame f; f.sc = sc; stack.push_back(f);
}

// ------------------------------------------------------------------ @pasttime (flashback cut)
// PC FUN_14012fcc0: "blackout method=crossfade time=A", "wait time=B canskip=0 elapreset=true",
// "bg file=<current background> time=A rule=RULE_SHUTTER_FROM_B|T vague=128".
// pasttime(T): A=800 B=1000 from the bottom; pasttime_long: A=1200 B=1700 from the top.
bool Game::pastTime(const std::string& n) {
    if (n != "pasttime" && n != "pasttimeT" && n != "pasttime_long") return false;
    bool lng = n == "pasttime_long";
    if (n == "pasttimeT") textOn = false;
    std::string a = lng ? "1200" : "800", b = lng ? "1700" : "1000";
    std::string t = "[blackout method=crossfade time=" + a + "][wait time=" + b + " canskip=false]";
    if (!bg.name.empty() && !bg.isFill)
        t += "[bg storage=" + bg.name + " time=" + a + " rule=" + (lng ? "シャッター上から" : "シャッター下から") + " vague=128]";
    inject(t);
    return true;
}

// ------------------------------------------------------------------ @splinemove
bool Game::splineCmd(const std::string& n, const Cmd& c) {
    if (n == "wsplinemove") { if (spline.on && !skipping()) wait = WMove; return true; }
    if (n == "stopsplinemove") { if (spline.on) { spline.t = spline.dur; splineUpdate(0); } return true; }
    if (n != "splinemove" && n != "splinemovecombo" && n != "splinemovecomboT") return false;
    if (n == "splinemovecomboT") textOn = false;
    std::string f = c.get("storage");
    if (!f.empty() && f != bg.name) setBg(f, false);
    spline = Spline();
    std::string p = c.get("path");
    for (size_t i = p.find('('); i != std::string::npos; i = p.find('(', i + 1)) {
        std::array<float, 3> v{640, 360, 1};
        sscanf(p.c_str() + i, "(%f,%f,%f)", &v[0], &v[1], &v[2]);
        spline.pts.push_back(v);
    }
    if (spline.pts.empty()) return true;
    spline.dur = skipping() ? 0 : c.getf("time", 1000) / 1000.f;
    spline.accel = c.getf("accel", 0);
    spline.trail = std::clamp(c.getf("opacity", 255), 1.f, 255.f) / 255.f;
    spline.on = true; trailFresh = true; dashDur = 0;
    splineUpdate(0);
    if (n != "splinemove" && spline.on && !skipping()) wait = WMove;
    return true;
}

bool Game::splineAt(float& fx, float& fy, float& m) const {
    if (!spline.on || spline.pts.empty()) return false;
    auto& P = spline.pts;
    float p = spline.dur > 0 ? std::min(1.f, spline.t / spline.dur) : 1.f;
    if (spline.accel > 0) p = std::pow(p, spline.accel);
    else if (spline.accel < 0) p = 1 - std::pow(1 - p, -spline.accel);
    std::array<float, 3> r = P.back();
    if (P.size() > 1 && p < 1) {
        float s = p * (P.size() - 1); int i = (int)s; float u = s - i;
        auto at = [&](int k) { return P[std::clamp(k, 0, (int)P.size() - 1)]; };
        auto a = at(i - 1), b = at(i), c = at(i + 1), d = at(i + 2);
        for (int k = 0; k < 3; k++)        // Catmull-Rom
            r[k] = 0.5f * (2 * b[k] + (-a[k] + c[k]) * u + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * u * u + (-a[k] + 3 * b[k] - 3 * c[k] + d[k]) * u * u * u);
    } else if (P.size() == 1) r = P[0];
    fx = r[0] * 1.5f; fy = r[1] * 1.5f; m = std::max(1.f, r[2]);
    return true;
}

void Game::splineUpdate(float dt) {
    if (!spline.on) return;
    // the PC renders at 30 fps: per-frame trail opacity a -> 1-(1-a)^(dt*30)
    trailA = 1 - std::pow(1 - spline.trail, std::max(dt, 1 / 120.f) * 30);
    spline.t += dt;
    if (spline.t >= spline.dur) {          // end: the base layer keeps the last point
        float fx, fy, m; spline.t = spline.dur; splineAt(fx, fy, m);
        bgFx = fx; bgFy = fy; bgMag = bgMag0 = m;
        spline.on = false;
        if (wait == WMove && moves.empty()) wait = WNone;
    }
}

// ------------------------------------------------------------------ @hearttone
// hearttone [count=1] [time=1200 (min 500)] [color=0xRRGGBB (red)]; whearttone waits; *combo = both.
bool Game::heartCmd(const std::string& n, const Cmd& c) {
    if (n == "whearttone") { if (heart.on && !skipping()) wait = WMove; return true; }
    if (n == "stophearttone") { heart.on = false; return true; }
    if (n != "hearttone" && n != "hearttonecombo" && n != "hearttonecomboT") return false;
    if (n == "hearttonecomboT") textOn = false;
    if (skipping()) { heart.on = false; return true; }
    heart = Heart();
    heart.count = std::max(1, c.geti("count", 1));
    int ms = std::max(500, c.geti("time", 1200));
    heart.dur = ms / 1000.f;
    if (c.has("color")) {
        unsigned v = (unsigned)strtoul(c.get("color").c_str(), nullptr, 0);
        heart.r = (v >> 16 & 255) / 255.f; heart.g = (v >> 8 & 255) / 255.f; heart.b = (v & 255) / 255.f;
    }
    heart.on = true;
    if (n != "hearttone") wait = WMove;
    return true;
}

float Game::heartPulse() const {
    if (!heart.on) return 0;
    float f = heart.t / heart.dur * 2;
    if (f > 1) f = 2 - f;
    return std::clamp(f * f * f, 0.f, 1.f);
}

void Game::heartUpdate(float dt) {
    if (!heart.on) return;
    heart.t += dt;
    if (!heart.played && heart.t / heart.dur > 0.4f) {
        int ms = (int)std::lround(heart.dur * 1000);
        g_audio.playSe(ms < 1000 ? "se029" : ms < 1500 ? "se028" : "se030", false, 0, 1.f);
        heart.played = true;
    }
    if (heart.t >= heart.dur) {
        heart.t = 0; heart.played = false;
        if (--heart.count <= 0) { heart.on = false; if (wait == WMove && !waitingFx()) wait = WNone; }
    }
}

// ------------------------------------------------------------------ smaller PC tags
bool Game::miscFxCmd(const std::string& n, const Cmd& c) {
    if (n == "flushcombo" || n == "flushcomboT" || n == "simpleflush") {
        if (n == "flushcomboT") textOn = false;
        if (skipping()) return true;
        flash = Flash();
        flash.dur = std::max(1, c.geti("time", 100)) / 1000.f;
        flash.count = std::max(1, c.geti("repeatcount", 1));
        flash.op = std::clamp(c.getf("opacity", 224), 0.f, 255.f) / 255.f;
        flash.inOnly = c.get("inonly") == "true" || c.get("inonly") == "1";
        flash.on = true;
        wait = WMove;                               // the PC tag blocks until the flashes are done
        return true;
    }
    // turnaround (FUN_14012ee00): blackout time=700 rule=shutter-from-bottom, wait 700, fadein the same
    // background back with the same rule
    if (n == "turnaround") {
        std::string r = " rule=シャッター下から vague=128";
        std::string t = "[blackout time=700" + r + "][wait time=700 canskip=false]";
        if (!bg.name.empty() && !bg.isFill) t += "[fadein storage=" + bg.name + " time=700" + r + "]";
        inject(t);
        return true;
    }
    // *_fast background switches (FUN_14012ae40 / FUN_14012de00): blackout with a rule, a pause, then the
    // new background with a rule.  i2o/i2i: curtain from the left (800 / 900 ms); a2a: shutter from the
    // bottom, 1.3 s of black, then shutter from the left.
    if (n == "i2o_fast" || n == "i2o_fastT" || n == "i2i_fast" || n == "i2i_fastT" || n == "a2a_fast" || n == "a2a_fastT") {
        if (n.back() == 'T') textOn = false;
        std::string f = c.get("file", c.get("storage"));
        bool a = n[0] == 'a';
        std::string r1 = a ? "シャッター下から" : "カーテン左から", r2 = a ? "シャッター左から" : "カーテン左から";
        std::string t = "[blackout time=800 rule=" + r1 + " vague=128][wait time=" + (a ? "1300" : "300") + " canskip=false]";
        if (!f.empty()) t += "[fadein storage=" + f + " time=" + (a ? "800" : "900") + " rule=" + r2 + " vague=128]";
        inject(t);
        return true;
    }
    if (n == "wshock" || n == "wquake") { if (shakeT > 0 && !skipping()) wait = WMove; return true; }
    // lquake: one layer keeps trembling until stoplquake (hmax/vmax in 1280x720 px)
    if (n == "lquake") { lquakeName = c.get("storage"); lqH = c.getf("hmax", 4) * 1.5f; lqV = c.getf("vmax", 4) * 1.5f; return true; }
    if (n == "stoplquake") { lquakeName.clear(); return true; }
    if (n == "smudge2" || n == "smudge2T") { Cmd b = c; b.name = n == "smudge2" ? "smudge" : "smudgeT"; exec(b); return true; }
    if (n == "image4demo") { Cmd b = c; b.name = "image"; exec(b); return true; }
    if (n == "petalinit") { petals = Petals(); petals.on = true; petals.op = petals.to = c.getf("opacity", 255) / 255.f; return true; }
    if (n == "petal_changeopacity") { petals.from = petals.op; petals.to = c.getf("endopacity", 255) / 255.f; petals.t = 0; petals.dur = c.getf("time", 1000) / 1000.f; petals.accel = c.getf("accel", 0); return true; }
    if (n == "petalnoexchange") return true;   // PC: stop recycling petals; ours fade with the scene anyway
    if (n == "petaluninit") { petals = Petals(); return true; }
    // ---- rare one-offs ----
    if (n == "faddein" || n == "i2o_curtain") { Cmd b = c; b.name = "fadein"; if (!b.a.count("time")) b.a["time"] = "1000"; exec(b); return true; }
    if (n == "sys_crossfadein") { Cmd b = c; b.name = "transex"; exec(b); return true; }
    if (n == "fold") { Cmd b = c; b.name = "foldcombo"; exec(b); return true; }
    if (n == "p") { Cmd b = c; b.name = "pg"; exec(b); return true; }
    // PC registers these to a stub that only returns true (exe 0x1400576c0): no visible effect
    if (n == "dispscroll" || n == "initscroll" || n == "enablescroll") return true;
    if (n == "stoptrans") { if (wait == WTrans) transT = transDur; return true; }
    if (n == "displayedoff" || n == "cl_fadein") { overlayOn = false; return true; }
    if (n == "unknownmaster" || startsWith(n, "changeMaster") || startsWith(n, "changemaster") || n == "changeArcherMasterCaster") {
        // master_data rows: 2 Rin, 3 Sakura, 5 Caster; 99 = unknown ("???")
        static const std::map<std::string, std::pair<const char*, int>> mc = {
            {"changeMasterCaster", {"セイバー", 5}}, {"changeArcherMasterCaster", {"アーチャー", 5}},
            {"changemasterrin", {"セイバー", 2}}, {"changeMasterSakura", {"ライダー", 3}}};
        // PC keeps this in the playthrough context (currentmaster), not in system data: it travels with the save
        if (n == "unknownmaster") flags["sv:mo:" + c.get("name", "アーチャー")] = 99;
        else if (auto it = mc.find(n); it != mc.end()) flags[std::string("sv:mo:") + it->second.first] = it->second.second;
        return true; }
    if (n == "demomode") { cpsOverride = 1000.f / std::max(1, c.geti("speed", 30)); demoL = c.getf("lwait", 950) / 1000.f; demoP = c.getf("pwait", 3000) / 1000.f; return true; }
    if (n == "demomode_off") { cpsOverride = 0; demoL = demoP = 0; return true; }
    if (n == "layopt") {   // numbered layer N lives at z 2000+10N; only opacity is visible (index order already matches)
        if (c.has("opacity")) if (auto it = fgs.find(2000 + c.geti("layer") * 10); it != fgs.end()) it->second.alpha = c.getf("opacity") / 255.f;
        return true; }
    if (n == "find" || n == "initabsolute" || n == "setfatemode" || n == "setwipemode" || n == "laycount"
        || n == "fzlv2cond" || n == "dispscroll" || n == "hidecursorsetting" 
        || n == "setignorecinescoautofitmode" || n == "lockgui" || n == "setnocaemraresetmode" || n == "setframe"
        || n == "endif" || n == "tigerspecial" || n == "fillcolor") return true;   // PC bookkeeping / layer housekeeping, nothing to show
    if (n == "smudge3") { Cmd b = c; b.name = "smudge"; exec(b); return true; }
    if (n == "fadein4demo") { Cmd b = c; b.name = "fadein"; b.a.erase("imcond"); exec(b); return true; }
    if (n == "quad" || n == "texturemag") return true;   // PC renderer switches with no visible result here
    if (n == "wfalldown") { if (warp.kind == Warp::FallDown && !skipping()) wait = WMove; return true; }
    if (n == "wave" || n == "waveT" || n == "tvoffcomboT" || n == "falldown") {
        Warp w; bool combo = false;
        if (startsWith(n, "wave")) {               // horizontal ripple, swells and settles (wavetype 0..2 = strength)
            if (n == "waveT") textOn = false;
            w.kind = Warp::Wave; w.dur = c.getf("time", 1000) / 1000.f; w.size = (float)c.geti("wavetype", 0);
            w.accel = c.getf("maxh", 50); w.disp = c.getf("maxomega", 0.2f);
            combo = n == "waveT";
        } else if (n == "tvoffcomboT") {           // CRT switch-off: squeeze to a line, then to a dot, leaving black
            textOn = false; w.kind = Warp::TvOff; w.dur = c.getf("time", 300) / 1000.f; w.next = "black"; combo = true;
        } else {                                   // the scene drops off the bottom, uncovering bgcolor
            w.kind = Warp::FallDown; w.dur = c.getf("time", 2000) / 1000.f; w.accel = 2;
            std::string bc = toLower(c.get("bgcolor", "0xff000000"));
            w.next = endsWith(bc, "ffffff") ? "white" : "black"; combo = false;
        }
        if (skipping() || w.dur <= 0) { warp = w; warpEnd(); return true; }
        nextTex.reset();
        if (!w.next.empty()) nextTex = makeFill(w.next).t;
        warp = w;
        if (combo) wait = WMove;
        return true;
    }
    bool combo = n.find("combo") != std::string::npos;
    if (n == "foldcombo" || n == "foldcomboT" || n == "broadencombo" || n == "broadencomboT" || n == "slideopencombo" || n == "slideopencomboT"
        || n == "slideclosecombo" || n == "slideclosecomboT" || n == "prick" || n == "prickT" || n == "defocus" || n == "defocusT") {
        if (n.back() == 'T') textOn = false;
        Warp w;
        w.accel = c.getf("accel", 0);
        std::string mode = c.get("mode", "lr");
        w.lr = mode.find("lr") != std::string::npos; w.ud = mode.find("ud") != std::string::npos;
        if (startsWith(n, "fold")) { w.kind = Warp::Fold; w.dur = c.getf("time", 500) / 1000.f; }
        else if (startsWith(n, "broaden")) { w.kind = Warp::Broaden; w.dur = c.getf("time", 500) / 1000.f; w.next = c.get("storage"); }
        else if (startsWith(n, "slide")) {
            w.kind = startsWith(n, "slideopen") ? Warp::SlideOpen : Warp::SlideClose;
            w.dur = c.getf("time", 1000) / 1000.f; w.next = c.get("nextimage", c.get("storage")); w.type = c.geti("type");
        }
        else if (startsWith(n, "prick")) { w.kind = Warp::Prick; w.dur = c.getf("time", 300) / 1000.f; w.size = c.getf("maxsize", 20); combo = true; }
        else {
            w.kind = Warp::Defocus; w.disp = c.getf("displacement", 40) * 1.5f; w.blur = c.getf("blur", 2);
            w.ot = c.getf("otime", 500) / 1000.f; w.ct = c.getf("ctime", 0) / 1000.f; w.ht = c.getf("htime", 500) / 1000.f;
            w.oacc = c.getf("oaccel", 0); w.hacc = c.getf("haccel", 0); w.dur = w.ot + w.ct + w.ht; combo = true;
        }
        if (skipping() || w.dur <= 0) { warp = w; warpEnd(); return true; }
        nextTex.reset();
        if (!w.next.empty()) { Spr sp = w.next == "white" || w.next == "black" ? makeFill(w.next) : makeSprite(w.next, "center", 0); nextTex = sp.t; }
        warp = w;
        if (combo) wait = WMove;
        return true;
    }
    // preload hints / PC-only switches with no visible result
    if (n == "touchimages" || n == "trailon" || n == "textwindowoff" || n == "setblendmode" || n == "conddodgemode") return true;
    return false;
}

// ------------------------------------------------------------------ screen warps
float Game::warpEase(float p, float accel) const {
    p = std::clamp(p, 0.f, 1.f);
    if (accel > 0) return std::pow(p, accel);
    if (accel < 0) return 1 - std::pow(1 - p, -accel);
    return p;
}

void Game::warpEnd() {
    Warp w = warp; warp = Warp();
    // the folded screen ends black (PC: image4demo page=fore layer=base storage=black); the others leave
    // the next image as the background
    if (w.kind == Warp::Fold) setBg("black", true);
    else if ((w.kind == Warp::TvOff || w.kind == Warp::FallDown) && !w.next.empty()) { setBg(w.next, true); clearChars(); }
    else if ((w.kind == Warp::Broaden || w.kind == Warp::SlideOpen || w.kind == Warp::SlideClose) && !w.next.empty()) setBg(w.next, true);
    nextTex.reset();
    if (wait == WMove && !waitingFx()) wait = WNone;
}

void Game::warpDraw(TexPtr& src) {
    if (!warpTmp) warpTmp = g_gfx.makeTarget();
    const float W = (float)Gfx::W, H = (float)Gfx::H;
    float p = warp.dur > 0 ? std::min(1.f, warp.t / warp.dur) : 1.f;
    g_gfx.setTarget(warpTmp);
    g_gfx.clear(0, 0, 0, 1);
    auto drawNext = [&](float x, float y, float w, float h) {
        if (warp.next == "white") g_gfx.fillRectF(x, y, w, h, Rgba{1, 1, 1, 1});
        else if (nextTex) g_gfx.draw(*nextTex, x, y, w, h, 1.f);
    };
    switch (warp.kind) {
    case Warp::Fold: {                      // squeeze toward the centre line(s)
        float k = 1 - warpEase(p, warp.accel);
        float w = warp.lr ? W * k : W, h = warp.ud ? H * k : H;
        g_gfx.draw(*src, (W - w) / 2, (H - h) / 2, w, h, 1.f);
        break; }
    case Warp::Broaden: {                   // the next image opens out of the centre line(s)
        float k = warpEase(p, warp.accel);
        float w = warp.lr ? W * k : W, h = warp.ud ? H * k : H;
        drawNext((W - w) / 2, (H - h) / 2, w, h);
        break; }
    case Warp::SlideOpen: case Warp::SlideClose: {   // two panels part (type 0: left/right, 1: up/down)
        float k = warpEase(p, warp.accel);
        if (warp.kind == Warp::SlideClose) k = 1 - k;
        bool vert = warp.type == 1;
        if (warp.kind == Warp::SlideOpen) drawNext(0, 0, W, H); else g_gfx.draw(*src, 0, 0, W, H, 1.f);
        const Tex& panel = warp.kind == Warp::SlideOpen ? *src : (nextTex ? *nextTex : *src);
        bool white = warp.kind == Warp::SlideClose && warp.next == "white";
        float pw = panel.w / (vert ? 1.f : 2.f) / panel.scale, ph = panel.h / (vert ? 2.f : 1.f) / panel.scale;
        for (int i = 0; i < 2; i++) {
            float dx = vert ? 0 : (i ? 1 : -1) * k * W / 2, dy = vert ? (i ? 1 : -1) * k * H / 2 : 0;
            SDL_FRect d{vert ? 0 : i * W / 2 + dx, vert ? i * H / 2 + dy : 0, vert ? W : W / 2, vert ? H / 2 : H};
            if (white) { g_gfx.fillRectF(d.x, d.y, d.w, d.h, Rgba{1, 1, 1, 1}); continue; }
            SDL_FRect sr{vert ? 0 : i * pw, vert ? i * ph : 0, pw, ph};
            g_gfx.drawEx(panel, &sr, d, Rgba{1, 1, 1, 1});
        }
        break; }
    case Warp::Prick: {                     // quick zoom pulse of `maxsize` px
        float f = p < 0.5f ? p * 2 : (1 - p) * 2;
        float e = warp.size * 1.5f * f;
        g_gfx.draw(*src, -e, -e * H / W, W + 2 * e, H + 2 * e * H / W, 1.f);
        break; }
    case Warp::Defocus: {                   // open -> hold -> heal
        float t = warp.t, a;
        if (t < warp.ot) a = warpEase(t / std::max(0.001f, warp.ot), warp.oacc);
        else if (t < warp.ot + warp.ct) a = 1;
        else a = 1 - warpEase((t - warp.ot - warp.ct) / std::max(0.001f, warp.ht), warp.hacc);
        TexPtr s2 = src;
        if (warp.blur > 0 && a > 0) {
            if (!filterTmp2) filterTmp2 = g_gfx.makeTarget();
            g_gfx.setTarget(filterTmp2); g_gfx.clear(0, 0, 0, 1);
            g_gfx.drawBlur(*src, {0, 0, W, H}, warp.blur * 3 * a, 1);
            s2 = filterTmp2;
            g_gfx.setTarget(warpTmp);
        }
        float d = warp.disp * a;
        g_gfx.draw(*s2, -d, 0, W, H, 1.f);
        g_gfx.draw(*s2, d, 0, W, H, 0.5f);
        break; }
    case Warp::Wave: {
        // PC (exe 0x1401c18ad + simple wave shader): row y (720p px) shifts by sin((y - 360) * omega) * maxh * sin(pi p);
        // omega = maxomega (wavetype 0), maxomega * (1 - p) (1), maxomega * p (2); uncovered pixels are black
        float k = W / 1280.f, amp = warp.accel * std::sin(3.14159f * p) * k;
        int type = (int)warp.size;
        float om = warp.disp * (type == 1 ? 1 - p : type == 2 ? p : 1.f);
        g_gfx.fillRectF(0, 0, W, H, Rgba{0, 0, 0, 1});
        const float strip = 2 * k;
        for (float y = 0; y < H; y += strip) {
            float dx = amp * std::sin((y / k - 360.f) * om);
            SDL_FRect sr{0, y, W, strip}, d{-dx, y, W, strip};
            g_gfx.drawEx(*src, &sr, d, Rgba{1, 1, 1, 1});
        }
        break; }
    case Warp::TvOff: {
        g_gfx.fillRectF(0, 0, W, H, Rgba{0, 0, 0, 1});
        float h = p < 0.6f ? std::max(3.f, H * (1 - p / 0.6f)) : 3.f;
        float w = p < 0.6f ? W : std::max(3.f, W * (1 - (p - 0.6f) / 0.4f));
        g_gfx.draw(*src, (W - w) / 2, (H - h) / 2, w, h, 1.f);
        if (p >= 0.6f) g_gfx.fillRectF((W - w) / 2, (H - h) / 2, w, h, Rgba{1, 1, 1, 0.8f});   // the bright trace
        break; }
    case Warp::FallDown: {
        float y = H * warpEase(p, warp.accel);
        if (nextTex) g_gfx.draw(*nextTex, 0, 0, W, H, 1.f); else g_gfx.fillRectF(0, 0, W, H, Rgba{0, 0, 0, 1});
        g_gfx.draw(*src, 0, y, W, H, 1.f);
        break; }
    default: g_gfx.draw(*src, 0, 0, W, H, 1.f);
    }
    src = warpTmp;
}

// ------------------------------------------------------------------ Tiger Dojo
// @talkTaiga & co. (PC FUN_14017d3b0 with KAGConfig textBg index) swap the speaker frame of the
// Tiger text window; it sits at tiger_window left/top (40, 642). The swap blocks until done
// (fade length not recovered: 200 ms).
// @approachTigerSchool (FUN_14017a860) = [textoff][fadein file=<tiger_gate> time=800 method=crossfade][pg][_approach]
// (no gate in skip mode); _approach (FUN_14017b380) asks stirng_dojo_warn: No skips to the scene's
// @return, Yes plays the route title (unless noinit=true), tag lists and timings from the exe.
bool Game::tigerCmd(const std::string& n, const Cmd& c) {
    static const std::pair<const char*, int> talk[] = {{"talkTaiga", 9}, {"talkIria", 8}, {"talkRizz", 13}, {"talkMakiji", 11},
                                                       {"talkRin", 10}, {"talkYukika", 12}, {"talkUnknown", 14}};
    static const char* bgs[] = {"tw_ノーマル(通常)", "tw_インタールード", "tw_ノーマル(薄い)", "tw_ノーマル(濃い)", "tw_Hシーン(通常)",
                                "tw_Hシーン(薄い)", "tw_たいがー(通常)", "tw_たいがー(模様)", "tw_イリヤ", "tw_タイガ", "tw_リン",
                                "tw_カエデ", "tw_ユキカ", "tw_リズ", "tw_？？？"};
    for (auto& t : talk) if (n == t.first) {
        std::string f = bgs[t.second];
        if (t.second >= 8 && lang != "jp") f += "_" + lang;
        TexPtr nt = g_gfx.image(f);
        if (nt != talkBg) {
            talkPrev = talkBg; talkBg = nt; talkT = 0;
            if (!skipping()) { waitT = 0.2f; waitSkippable = true; wait = WTime; } else talkT = 1;
        }
        return true;
    }
    if (n == "tiger_end") { talkBg = talkPrev = nullptr; return false; }
    if (n == "tiger_start") { fgs.clear(); moves.clear(); return true; }   // title stamp layer ends with the title
    if (n == "approachTigerSchool") {
        std::string a = " route=" + c.get("route") + " noinit=" + c.get("noinit");
        inject(skipping() ? "[textoff][_approach skip=true" + a + "]"
                          : "[textoff][fadein file=タイガー注意書き time=800 method=crossfade][pg][_approach" + a + "]");
        return true;
    }
    if (n == "_approach") {
        std::string scene;
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) if (it->sc && it->sc->name != "<inject>") { scene = it->sc->name; break; }
        bool init = c.get("noinit") != "true";
        auto title = [this, scene, init] {
            if (!init) return;
            if (startsWith(scene, "凛"))
                inject("[fadein file=襖 time=800 method=crossfade][waitT canskip=false time=1650][se file=se438 nowait=true]"
                       "[slideopencomboT nextimage=tigertitle_rinn_a type=0 count=1 time=450 accel=2][waitT canskip=false time=2300]"
                       "[se file=se325 nowait=true][quakeT time=1200 vmax=40 hmax=10]"
                       "[fadein file=tigertitle_rinn_b time=200 vague=64 rule=RULE_RING_IN2OUT][wait canskip=false time=3550][stopquake]");
            else if (startsWith(scene, "桜"))
                inject("[seloop file=se445 time=2000][fadein file=tigertitle_sakura_a time=1000 method=crossfade]"
                       "[superpose storage=tigertitle_sakura_c opacity=255][cinescoT][waitT canskip=false time=2050]"
                       "[waitT canskip=true time=5050][fadein file=tigertitle_sakura_b time=1000 method=crossfade][superpose_off]"
                       "[cinesco_offT][sestop time=5000 nowait=true][wait canskip=false time=7100][stopquake]");
            else
                inject("[fadein file=i剣道場(セ虎) time=800][se file=se437 nowait=true]"
                       "[move base=タイガー判子 layer=0 px=610 py=305 cx=159 cy=160 mag=2.0 deg=0 opacity=128 "
                       "affine=(610,305,0,0.85,255,159,160)(,,,0.95,,,) time=400 accel=-2][wm canskip=false]"
                       "[wait canskip=false time=2300][stopquake]");
        };
        if (c.get("skip") == "true") { title(); return true; }
        uiDialog("stirng_dojo_warn", [this, title] { wait = WNone; title(); }, true);
        if (ui.empty()) return true;
        wait = WUi;                                      // the script holds until the player answers
        ui.back()->onNo = [this] {      // No: leave the dojo scene (its trailing @return)
            wait = WNone;
            while (!stack.empty() && stack.back().sc && stack.back().sc->name == "<inject>") stack.pop_back();
            if (!stack.empty()) stack.pop_back();
        };
        return true;
    }
    return false;
}

// ======================================================================== staff roll
// Remaster credits (FUN in fsn2 exe has no KAG macro): staffrolltext lines are stacked with relative
// y steps from y=600; staffrollstart scrolls the block up by `height` over `time` ms. Images move
// from (x,y) to (lx,ly) across `len` px of scroll from `apos` and fade in/out at apos/dpos.
bool Game::staffCmd(const std::string& n, const Cmd& c) {
    if (n == "staffrollinit") { staff = StaffRoll(); staff.on = true; return true; }
    if (n == "staffrolltext") {
        staff.cursor += c.getf("y", 0);
        staff.lines.push_back({c.getf("x", 0), staff.cursor, c.geti("size", 21), c.get("text"), nullptr});
        return true;
    }
    if (n == "staffrollappearimage") {
        StaffRoll::Img im{c.getf("x"), c.getf("y"), c.getf("lx"), c.getf("ly"), c.getf("lopac", 255) / 255.f,
                          c.getf("apos"), c.getf("dpos", 1e9f), c.getf("atime", 0), c.getf("dtime", 0), c.getf("len", 1), nullptr};
        im.t = g_gfx.image(c.get("storage"));
        staff.on = true; staff.imgs.push_back(im);
        return true;
    }
    if (n == "staffrollstart") {
        staff.height = c.getf("height", staff.cursor); staff.dur = c.getf("time", 60000) / 1000.f;
        staff.t = 0; staff.running = staff.on = true;
        return true;
    }
    if (n == "wstaffroll") { if (staff.running) wait = WStaff; return true; }
    if (n == "erasestaffroll" || n == "staffrolluninit") { staff = StaffRoll(); return true; }
    if (n == "showstaffrole") {   // ending reached (extras); the route decides the title screen variant
        gflags["staffrole" + c.get("id")] = 1;
        const std::string r = stack.empty() ? fc.name : stack.back().sc->name;   // the epilogue script, not the chart
        endingSeen(r);
        if (startsWith(r, "ラストエピソード")) gflags["saw_lastepisode"] = 1;   // PC 0x1401bdceb: lastepflag
        if (startsWith(r, "セイバーエピローグ")) gflags["clear_sb"] = 1; else if (startsWith(r, "凛エピローグ")) gflags["clear_rn"] = 1; else if (startsWith(r, "桜エピローグ")) gflags["clear_sk"] = 1;
        saveGlobal(); return true;
    }   // ending reached (extras)
    if (n == "staffrollsetting") return true;
    return false;
}

void Game::staffDraw() {
    if (!staff.on) return;
    const float k = Gfx::W / 1280.f, sc = staff.scroll(), pxPerS = staff.dur > 0 ? staff.height / staff.dur : 1;
    for (auto& im : staff.imgs) {
        if (!im.t) continue;
        float a = 1;
        if (sc < im.apos) continue;
        if (im.atime > 0) a = std::min(a, (sc - im.apos) / (pxPerS * im.atime / 1000.f));
        if (sc > im.dpos) a = im.dtime > 0 ? std::min(a, 1 - (sc - im.dpos) / (pxPerS * im.dtime / 1000.f)) : 0;
        if (a <= 0) continue;
        float p = std::clamp((sc - im.apos) / std::max(1.f, im.len), 0.f, 1.f);
        float x = im.x + (im.lx - im.x) * p, y = im.y + (im.ly - im.y) * p;
        g_gfx.draw(*im.t, x * k, y * k, im.t->w * im.t->scale, im.t->h * im.t->scale, a * im.op);
    }
    for (auto& l : staff.lines) {
        float y = (l.y - sc) * k;
        if (y < -100 || y > Gfx::H + 10) continue;
        if (!l.t) l.t = g_textbox.label(l.text, (int)(l.size * k), {255, 255, 255, 255});
        if (l.t) g_gfx.draw(*l.t, l.x * k, y, (float)l.t->w, (float)l.t->h);
    }
}

// ------------------------------------------------------------------ petals
void Game::petalsUpdate(float dt) {
    // Mirrors the PC's KagPetal (fsn2 exe 0x14017ecc0 / 0x14017e040): 17 petals in 1280x720 layer space,
    // x 10..790 (sic: the original 800x600 range), fall (2.1..2.3)*20 px/s, sideways drift is a clamped random
    // walk (v += a, a += (r-0.5)*0.3; |v| <= 1.5, |a| <= 0.2), 5-frame tumble at 0.15 s, recycled past y 610.
    if (!petals.on) return;
    if (petals.dur > 0) { petals.t += dt; petals.op = petals.from + (petals.to - petals.from) * warpEase(petals.t / petals.dur, petals.accel); if (petals.t >= petals.dur) { petals.op = petals.to; petals.dur = 0; } }
    auto rnd = [] { return (float)(rand() % 32768) / 32767.f; };
    if (petals.ps.empty())
        for (int i = 0; i < 17; i++) {
            Petals::P p{};
            p.x = rnd() * 780 + 10; p.y0 = p.y = rnd() * 580 + 10 - 600;
            p.sp = 2.1f + rnd() * 0.2f; p.kind = std::min(4, (int)(rnd() * 5)); p.ph = rnd() * 0.15f; p.frame = (int)(rnd() * 5);
            petals.ps.push_back(p);
        }
    float steps = dt * 60;   // the PC nudges the drift once per frame
    for (auto& p : petals.ps) {
        p.ph += dt; while (p.ph > 0.15f) { p.ph -= 0.15f; p.frame = (p.frame + 1) % 5; }
        p.x += p.vx * dt * 20; p.y += p.sp * dt * 20;
        p.vx = std::clamp(p.vx + p.ax * steps, -1.5f, 1.5f);
        p.ax = std::clamp(p.ax + (rnd() - 0.5f) * 0.3f * steps, -0.2f, 0.2f);
        if (p.y > 610) { p.x = rnd() * 780 + 10; p.y = p.y0; }
    }
}
void Game::petalsDraw() {
    if (!petals.on || petals.op <= 0.01f) return;
    if (!petals.tex) {   // soft pink oval, 32x20
        const int w = 32, h = 20; std::vector<uint8_t> px(w * h * 4);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            float dx = (x + 0.5f - w / 2.f) / (w / 2.f), dy = (y + 0.5f - h / 2.f) / (h / 2.f), r = dx * dx + dy * dy;
            uint8_t* o = &px[(y * w + x) * 4];
            o[0] = 250; o[1] = (uint8_t)(150 + 50 * (1 - r)); o[2] = (uint8_t)(180 + 30 * (1 - r)); o[3] = (uint8_t)(r >= 1 ? 0 : 255 * std::min(1.f, (1 - r) * 2.5f));
        }
        petals.tex = g_gfx.fromPixels(px.data(), w, h);
    }
    const float k = Gfx::W / 1280.f;
    for (auto& p : petals.ps) {
        // the PC's art (chip_桜大a-d, chip_桜小: 5 tumble frames each) is not in the shipped data; the frames
        // are approximated by turning the drawn petal through 5 phases
        static const float squash[5] = {1.f, 0.7f, 0.35f, 0.7f, 1.f}, turn[5] = {0, 30, 70, 110, 150};
        float sz = (p.kind == 4 ? 26.f : 44.f) * k;   // four large kinds, one small
        SDL_FRect d{p.x * k, p.y * k, sz, sz * 0.62f * squash[p.frame]};
        g_gfx.drawEx(*petals.tex, nullptr, d, Rgba{1, 1, 1, petals.op}, Blend::Alpha, false, false, turn[p.frame] + p.kind * 40);
    }
}
