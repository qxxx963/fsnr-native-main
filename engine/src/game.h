#pragma once
#include "gfx.h"
#include "kag.h"
#include "flow.h"
#include "gut.h"
#include "movie.h"
#include <memory>
#include <deque>
#include <set>
#include <functional>
#include <cstring>
#include <array>

struct Spr {
    TexPtr t; std::string name; float x = 0, y = 0, w = 0, h = 0; int z = 0; float alpha = 1; bool fx = false, fy = false;
    float rot = 0;   // degrees, clockwise, about the sprite centre (@move base= affine)
    SDL_Color fill{0, 0, 0, 0}; bool isFill = false;
    bool placed = false;   // explicit left/top (keeps its spot on chgfg)
    std::string pos;   // a numbered KAG layer holding a character: its position tag (left/right/...), kept across imageex
};

// One screen of the original GUI stack (system menu, save/load, backlog, config, dialogs)
// one row of the config screen bound to a setting
struct CfgCtl {
    std::string key;                    // setting id (see Game::cfgGet / cfgSet)
    std::vector<gut::Node*> btns;       // choice row: toggle buttons, value = index
    gut::Node* knob = nullptr;          // slider: knob button (rd_brt_vol), track = gauge
    gut::Node* gauge = nullptr;
    gut::Node* value = nullptr;         // slider value text
    float lo = 0, hi = 100, step = 1;
    int page = 0;                       // 0 basic, 1 text, 2 sound, 3 save data
};

// user settings (PC config2_h); persisted in global.sav
struct Settings {
    int txtMs = 20, readMs = 20;        // ms per character, 0 = whole page at once
    float autoLine = 1.5f, autoPage = 2.0f;   // autoplay delays (s)
    int win = 65;                       // text window opacity %
    int skipAll = 0;                    // 0 read text only, 1 all
    int skipRead = 1, tintRead = 1, shadow = 1, fadeIn = 1, fadeOut = 1;   // 1 = ON (button 0)
    int master = 100, bgm = 70, voice = 100, se = 80, sys = 80;
    int bgmDuck = 0, voiceCut = 1, voiceAuto = 1, voiceWait = 1;
    int autosave = 1;
#ifdef __ANDROID__
    int fit = 0;                        // screen: 0 fill (stretch, no black bars), 1 fit (16:9 with bars)
#else
    int fit = 1;
#endif
};

struct UIScreen {
    std::string kind;                    // menu save load log config dialog keyguide
    gut::Layout L, bg; bool hasBg = false;
    float achY = 0, achTarget = 0, achDownY = 0, achLastY = 0; bool achDown = false, achMoved = false;   // achievements page scroll
    bool under = false;                  // gallery page: drawn over the Gallery screen (PC keeps its header + side menu)
    float fade = 0; bool closing = false;
    std::vector<gut::Node*> nav; int sel = -1;        // keyboard navigation order
    // scrolling lists (save/load slots, backlog rows)
    gut::Node* listNode = nullptr;      // animated list container (position / alpha source)
    std::vector<gut::NodeP> items; float itemH = 0, listX = 0, listY = 0, listH = 0, scroll = 0, scrollTarget = 0;
    std::vector<std::pair<std::string, std::string>> rows;   // backlog: (line, voice on first line of an entry)
    int hoverItem = -1, pressItem = -1; float dragY = -1, dragScroll = 0; bool dragged = false;
    std::function<void()> onYes, onNo;
    float holdT = 0; std::function<void()> after;
    float age = 0;                                      // seconds since the screen opened
    // config
    std::vector<CfgCtl> ctls; int page = 0, dragCtl = -1;
    gut::Node *view = nullptr, *contents = nullptr, *bar = nullptr; float contentH = 0;
    // flowchart (flowchart_h.gut flw_data: one 51002x2460 timeline, days left->right, routes in bands)
    float scrollX = 0, scrollXTarget = 0, contentW = 0, dragX = -1, dragScrollX = 0;
    std::vector<float> dayX;                                 // day_lineN x
    std::vector<gut::Node*> dayLabels, routeLabels;          // day_text/dayNN, route/route_{ubw,fsn,hf,prologue}
    // extras screens (game_extra.cpp): independent scroll areas, a picked entry, a page / tab
    struct Scroller { gut::Node* view = nullptr; gut::Node* contents = nullptr; float h = 0, scroll = 0, target = 0; };
    std::vector<Scroller> scs; int scDrag = -1; float scY0 = 0, scS0 = 0; bool scMoved = false; bool pressed = false;
    int tab = 0, pick = -1; std::vector<int> ids;            // ids: data rows behind list entries / visible CGs
    std::vector<gut::NodeP> added;                           // clones owned by this screen
    TexPtr cgTex;                                            // cg viewer image
};

const std::vector<std::string>& tigerScenarios();
const std::vector<std::string>& kagList(const std::string& key);   // KAGConfig.json arrays (game.cpp)
std::string resolve(const std::string& s);           // $$$label$$$ -> localized text (game.cpp)   // KAGConfig scenario_tiger (game.cpp)
class Game {
public:
    bool init(const std::string& dataDir, const std::string& savesDir);
    void event(const SDL_Event& e);
    void update(float dt);
    void render();
    bool quit = false;
    void testHook(int frame);
    void padEvent(const SDL_Event& e);   // game controller (game_pad.cpp): PC key guide mapping + stick cursor
    void padUpdate(float dt);
    void padDraw();
    static void saveShot(const char* path);   // FSNR_TEST / FSNR_SHOTS (headless testing)

private:
    enum Mode { MTitle, MPlay, MChoice, MMenu, MEnd } mode = MTitle;
    enum Wait { WNone, WReveal, WClick, WPage, WTime, WTrans, WMove, WCard, WUi, WMovie, WStaff } wait = WNone;

    // ---- flow ----
    Flowchart fc; int node = -1; Flags flags, gflags;
    void startFlow(const std::string& stem, int nodeId = -1);
    void enterNode(int id);
    void finishNode();
    void choose(int idx);
    void openChoice(const std::string& question);

    // ---- script ----
    struct Frame { std::shared_ptr<Script> sc; size_t pc = 0; };
    std::vector<Frame> stack;
    std::deque<Cmd> msgq;
    bool callScript(const std::string& storage, const std::string& target, bool replace);
    void run();
    void exec(const Cmd& c);
    void execMsg(const Cmd& c);
    void textCmd(const Cmd& c);
    std::set<std::string> unknown;
    bool lrNewline = false;

    // ---- scene ----
    Spr bg; float bgMag = 1, bgMag0 = 1, bgFx = 960, bgFy = 540, dashT = 0, dashDur = 0;
    std::map<int, Spr> fgs;             // by index
    Spr overlay; bool overlayOn = false;
    struct Move {
        int z = 0;
        float x0 = 0, y0 = 0, a0 = 1;
        float x1 = 0, y1 = 0, a1 = 1;
        float elapsed = 0, duration = 0, accel = 0;
        // @move base=: affine keyframes {x, y, deg, zoom, alpha} about anchor (cx, cy) of a bw x bh image
        std::vector<std::array<float, 5>> kf; float cx = 0, cy = 0, bw = 0, bh = 0;
    };
    std::vector<Move> moves;
    float clockT = 0, waitBase = 0;       // @resetwait / wait mode=until
    Movie movie; bool movieSkip = false, movieArmed = false; std::function<void()> movieDone;
    // boot (root/system/bootlogo.conf): attention screen fades in 1.5 s, can't be skipped before 5 s, leaves at 7 s,
    // fades out 1.5 s, 1 s of black; then the TYPE-MOON logo movie (root/logomv_h), then the title
    float bootT = -1, bootOut = -1; TexPtr bootTex;
    void bootUpdate(float dt); void bootDraw(); void bootDone();
    void playMovie(const std::string& stem, bool canSkip, std::function<void()> done = nullptr);
    void endMovie();
    struct StaffRoll {                    // @staffroll*: credits scrolled up `height` px over `dur` s (1280x720 units)
        struct Line { float x, y; int size; std::string text; TexPtr t; };
        struct Img { float x, y, lx, ly, op, apos, dpos, atime, dtime, len; TexPtr t; };
        std::vector<Line> lines; std::vector<Img> imgs;
        float cursor = 0, height = 0, dur = 0, t = 0; bool on = false, running = false;
        float scroll() const { return dur > 0 ? height * std::min(1.f, t / dur) : 0; }
    } staff;
    bool staffCmd(const std::string& n, const Cmd& c);
    void staffDraw();
    TexPtr talkBg, talkPrev; float talkT = 1;   // Tiger Dojo speaker frame (@talkTaiga ...), crossfaded
    bool tigerCmd(const std::string& n, const Cmd& c);
    void applyMove(const Move& m, float p);
    TexPtr frameA, frameB;              // composed scene / snapshot
    bool frozen = false; float transT = 0, transDur = 0;
    // rule (mask) transitions
    std::unordered_map<std::string, TexPtr> rules;
    TexPtr rule; float ruleVague = 64;
    void setRule(const Cmd& c);
    void drawRuleTransition(float ox, float oy);
    float winAlpha = 0.65f;      // PC default window opacity (measured: 35% transparency)
    bool textOn = true; float textAlpha = 1; TexPtr textBg, textBgInter;
    // Prologue/date interludes use narration over the scene rather than the
    // normal dialogue window.  Treating these commands as no-ops leaves the
    // script waiting on text which is deliberately hidden by @textoff.
    bool interlude = false;
    float shakeT = 0, shakeH = 0, shakeV = 0;
    // ---- screen filters (PC "conditions"): colour cond + contrast + darken, smudge blur, cinesco bars, flicker
    enum Cond { CNone, CMono, CSepia, CNega, CRed, CBlue, CGreen } cond = CNone;
    float contrast = 0, darken = 0, smudge = 0; bool smudgeBack = false;
    bool cinesco = false, cinescoKeep = false;
    float flickT = 0, flickDur = 0; int flickCount = 0;
    TexPtr filterTmp, filterTmp2;
    // @haze (heat shimmer, PC KAGLayer haze): target = "base" (background), "all" (whole scene) or a sprite/background name
    struct Haze {
        bool on = false; std::string target; HazeParams p;
        float periodMs = 4096, inMs = 800, outMs = 0; bool out = false; double ms = 0;
    } haze;
    TexPtr hazeTmp;
    // @noise (PC KAGLayer noise layer): random grain over the scene, alpha-blended or colour-dodged.
    // A noise layer only survives the next transition when retained (@noise_back); page=back noise
    // appears with the next transition.
    struct Noise { bool on = false, dodge = false, mono = false; float op = 0.5f;
                   bool back = false, backDodge = false, backMono = false; float backOp = 0.5f;
                   bool retain = false; float onceT = -1; } noise;
    TexPtr noiseTmp;
    bool noiseCmd(const std::string& n, const Cmd& c);
    void inject(const std::string& tags);   // run KAG tags next (PC tags that expand into other tags)
    bool pastTime(const std::string& n);
    // @splinemove(combo)(T): the base image zooms/pans along a Catmull-Rom path of (x, y, zoom) points
    // (1280x720 screen coords, zoom about that point); opacity < 255 blends each frame over the previous
    // one (motion trail).  The combo forms also wait for the move (wsplinemove).
    struct Spline { std::vector<std::array<float, 3>> pts; float t = 0, dur = 0, accel = 0, trail = 1; bool on = false; } spline;
    TexPtr trailAcc, heartTmp; bool trailFresh = true; float trailA = 1;
    bool splineCmd(const std::string& n, const Cmd& c);
    // @hearttone(combo): heartbeat pulse - a zoomed (+5%) copy of the scene, half-tinted to `color`,
    // pulses in over each beat while the heartbeat SE plays (PC KAGLayer hearttone)
    struct Heart { bool on = false, played = false; int count = 0; float t = 0, dur = 1.2f; float r = 1, g = 0, b = 0; } heart;
    bool heartCmd(const std::string& n, const Cmd& c);
    // @flushcombo / @simpleflush: white layer pulsing 0 -> opacity -> 0 every `time` ms, repeatcount times
    struct Flash { bool on = false, inOnly = false; float t = 0, dur = 0.1f, op = 224 / 255.f; int count = 1; } flash;
    bool miscFxCmd(const std::string& n, const Cmd& c);
    // whole-screen transforms of the composed scene (PC layer effect classes, approximated):
    // fold (squeeze to a line), broaden (next image grows from a line), slideopen/slideclose (the screen
    // splits into two panels), prick (short zoom pulse), defocus (double image + blur, open/hold/heal)
    struct Warp { enum Kind { None, Fold, Broaden, SlideOpen, SlideClose, Prick, Defocus, Wave, TvOff, FallDown } kind = None;
                  float t = 0, dur = 0, accel = 0; bool lr = true, ud = false; int type = 0;
                  std::string next; float size = 0, disp = 0, blur = 0, ot = 0, ct = 0, ht = 0, oacc = 0, hacc = 0; } warp;
    TexPtr warpTmp, nextTex;
    struct Petals {   // @petalinit .. @petaluninit: drifting cherry petals over the scene (Sakura epilogue)
        bool on = false; float op = 0, from = 0, to = 0, t = 0, dur = 0, accel = 0;
        struct P { float x = 0, y = 0, y0 = 0, vx = 0, ax = 0, sp = 0, ph = 0; int kind = 0, frame = 0; }; std::vector<P> ps; TexPtr tex;
    } petals;
    void petalsUpdate(float dt); void petalsDraw();
    std::string lquakeName; float lqH = 0, lqV = 0;
    float warpEase(float p, float accel) const;
    void warpDraw(TexPtr& src);
    void warpEnd();
    void heartUpdate(float dt);
    float heartPulse() const;
    bool waitingFx() const { return !moves.empty() || spline.on || heart.on || flash.on || warp.kind != Warp::None || shakeT > 0; }
    void splineUpdate(float dt);
    bool splineAt(float& fx, float& fy, float& m) const;
    void noiseTransition();                 // called when a transition reveals the back page
    void composeScene(TexPtr target);
    void composeFx(TexPtr target);
    // @date_title / interlude cards: the PC's MenuStory widgets in gui story2_h.gut (game_fx.cpp)
    gut::Layout storyUI; int storyUIok = 0;   // 0 not loaded, 1 ok, -1 failed
    gut::NodeP card; float cardT = 0, cardEnd = 0;
    bool dateTitle(const Cmd& c);
    void cardUpdate(float dt);
    // auto / fast-forward badge (story2_h "control": set1 Fast Forward, set3-5 Auto Mode x1/x1.3/x2, set6 Stop)
    gut::NodeP ctlW; int ctlWant = 0; float ctlStopT = -1; bool ctlOut = false;
    int autoSpeed = 1;                     // 1 x1, 2 x1.3, 3 x2 (PC keys 1/2/3; A / pad RB cycles x1 -> x1.3 -> x2 -> stop)
    void ctlUpdate(float dt);
    void ctlShow(int set);
    void autoCycle();
    void cardDraw();
    void cardFinish();
    bool hazeCmd(const std::string& n, const Cmd& c);
    bool hazeHits(const Spr& s, bool isBase) const;
    void hazeUpdate(float dt);
    // KAGColorConfig: character sprites are tinted to the background's location/time ("o...-(夜)")
    bool tintOn = false; float tintM[16], tintOff[4];
    void updateTint(const std::string& bgName);
    bool filterActive() const { return cond != CNone || contrast > 0 || darken > 0; }
    void filterMatrix(float m[16], float off[4]) const;
    bool effectCmd(const std::string& n, const Cmd& c);
    float waitT = 0; bool waitSkippable = true;
    void compose(TexPtr target);
    void snapshot();
    void visual(const Cmd& c, const std::function<void()>& apply, int defTime = 0);
    void setBg(const std::string& name, bool clearChars);
    Spr makeSprite(const std::string& name, const std::string& pos, int z);
    // script left/top (800x600 units) -> screen px, as the exe (FUN_140064c00): x*2+160, y*1.8;
    // 2040-wide pictures x*2.4-60, 1200-tall pictures y*1.8-60 (live globals 0x140bc8614/8618/c70fe0)
    static float scrX(float l, const Spr& s) { return s.t && s.t->w == 2040 ? l * 2.4f - 60 : l * 2.f + 160; }
    static float scrY(float t, const Spr& s) { return s.t && s.t->h == 1200 ? t * 1.8f - 60 : t * 1.8f; }
    // characters live in fgs on numbered KAG layers, tagged with their position (see setChar)
    void setChar(const std::string& pos, Spr s, int layer = -1);
    void clearChars(const std::string& pos = "");
    Spr makeFill(const std::string& name);
    float posX(const std::string& pos);

    // ---- ui / settings ----
    bool autoMode = false, skipMode = false, ctrlHeld = false; float autoT = 0;
    float cps = 60; std::string lang = "us";
    std::vector<std::pair<int, std::string>> choiceList; int hover = -1;
    std::vector<std::string> menuItems; int menuSel = 0;
    void buildTitle(); void buildMenu();
    // original title screen (gui/layers_cm/title_h.gut)
    gut::Layout titleUI; bool titleUIok = false, titleSettings = false, titlePressed = false, titleMenuUp = false;
    // title attract movie (PC FUN_140254b00 states 8-10): 0 idle, 1 menu_movie fading in, 2 movie, 3 fading back
    int attract = 0, attractIdx = 0; float titleIdle = 0;
    void attractUpdate(float dt);
    std::string titleW = "title_normal";    // title_normal / title_clear / title_complete (MenuTitle.cpp)
    void titleBgm();
    void showTitleMenu();
    // PC progress (exe): prologueflag (sys+0xe8, set on leaving prologue.fcf), gameclear bits (GameDataSystem
    // "gameclear", from the g-flags), lastepflag (sys+0xe9, Last Episode staff roll)
    bool prologueSeen() const;
    unsigned gameClear() const;
    bool allClear() const { return (gameClear() & 31) == 31; }
    void prologueEnd();
    void newGame();
    void titleAction(const std::string& tag);
    void menuActivate(int i);
    void advance();
    bool skipping() const { return ffTarget >= 0 || (!noSkip && (skipMode || ctrlHeld || (touchFF && (cfg.skipAll || isRead(node))))); }
    bool noSkip = false;          // @noskipmode mode=1: this stretch plays at its own pace
    bool lockReveal = false;      // @locktextshowing: the current text cannot be click-completed
    bool clickSkipOff = false;    // @clickskip enabled=false: timed waits ignore clicks
    float demoL = 0, demoP = 0;   // @demomode: text plays itself (line / page waits, s); 0 = off
    float cpsOverride = 0;        // @delay speed=N (ms per character); 0 = user setting
    // touch: tap advance, hold = fast-forward read text, two-finger tap = menu, swipe down = backlog,
    // swipe up = hide window, swipe left = auto, swipe right = skip
    bool winHidden = false, touchFF = false;
    int fingers = 0, maxFingers = 0; float tx0 = 0, ty0 = 0, tdx = 0, tdy = 0, tHeld = 0; bool tMoved = false, tEdge = false;   // tEdge: touch began on the left edge (rewind zone)
    void touchEvent(const SDL_Event& e);
    bool padCursor = false, padClickHeld = false; float padX = 960, padY = 540, padIdle = 0, padWheelT = 0, padRepT = 0;
    int padRepBtn = -1; bool padRT = false;
    float padRDown = -1; bool padRFF = false;   // Vita R: tap = auto mode, hold = fast forward
    // Previous Page / Fast Rewind (PC ToPrevPageFirstInputOrSayRequest; Shift / < / LT, hold = fast rewind):
    // every page's first click wait is remembered; a rewind replays that scene up to it like a save load
    struct PageMark { std::string fcf; int node = 0, clicks = 0; std::shared_ptr<const Flags> flags; };
    std::vector<PageMark> pageHist; std::shared_ptr<const Flags> sceneFlags; bool pageFresh = false;
    bool rewindHeld = false, padLT = false; float rewindT = 0;
    bool pictureKey(UIScreen& s, SDL_Keycode k);
    bool listKey(UIScreen& s, SDL_Keycode k);
    void notePage(); void prevPage(); void rewindUpdate(float dt);
    void padKey(SDL_Keycode k, bool repeat = false);
    void padButton(int b);
    void titleNav(int dx, int dy);
    void playKey(SDL_Keycode k);
    void quickSave(); void quickLoad();
    void drawMenu(const std::vector<std::string>& items, int sel, float y0);
    std::vector<SDL_Rect> itemRects;
    int hit(int x, int y) const;

    // ---- original GUI screens (game_ui.cpp) ----
    std::vector<std::unique_ptr<UIScreen>> ui;
    UIScreen& uiPush(const std::string& kind);
    void uiPop();
    void uiUpdate(float dt);
    void uiDraw();
    bool uiEvent(const SDL_Event& e);
    void uiAction(UIScreen& s, const std::string& act);
    void uiNav(UIScreen& s, int dir);
    void openSysMenu();
    void openSlots(bool save);
    void openBacklog();
    void openConfig();
    void openFlowchart();
    void openKeyguide();
    UIScreen& openExtraScreen(const std::string& kind, const std::string& file);
    // ---- extras / gallery (game_extra.cpp) ----
    bool extraCmd(const std::string& n, const Cmd& c);      // unlock tags (servant info, weapons, CG / BGM tracking)
    void noteCg(const std::string& file);
    void noteBgm(const std::string& name);
    void toast(const std::string& label);
    void toastUpdate(float dt); void toastDraw();
    gut::Layout toastL; bool toastOk = false; float toastT = -1;
    float cvGain(const std::string& voice) const;
    void openGallery(); void openServant(); void openWeapon(); void openLibrary(); void openMusic();
    void openPicture(); void openMovies(); void openEndings(); void openCg(UIScreen& from, int i);
    void servantShow(UIScreen& s); void weaponShow(UIScreen& s); void libraryShow(UIScreen& s); void pictureShow(UIScreen& s);
    bool extraAction(UIScreen& s, const std::string& act);
    bool extraEvent(UIScreen& s, const SDL_Event& e);
    void extraUpdate(UIScreen& s, float dt);
    void openAchievements(); void achDraw(UIScreen& s); bool achEvent(UIScreen& s, const SDL_Event& e);
    void musicRefresh(UIScreen& s); void musicAction(UIScreen& s, const std::string& act);
    bool musicEvent(UIScreen& s, const SDL_Event& e); void musicUpdate(UIScreen& s, float dt);
    float seT = -1; double seLen = 0;                  // music gallery: SE preview clock / length
    bool isExtra(const UIScreen& s) const;
    void endingSeen(const std::string& script);
    bool interludeCard(const Cmd& c);
    // end of a story path / jump to title.ks: the PC returns straight to the title screen (no END card)
    bool reachedEnd = false;
    void endToTitle() { reachedEnd = true; returnToTitle(); }
    std::map<std::string, std::string> nodeSnap;   // flags when each flowchart node was first entered; flowchart jumps restore them
    bool msgRead = false; std::vector<std::string> pendingMsgs;   // "_m:<message label>" in gflags
    bool lineRead() const { return msgRead || (node >= 0 && isRead(node)); }
    // achievements (PC: Steam, ids via root/data/hiscore.conf); kept in gflags "ach:achievement_00NN"
    void achUnlock(const std::string& id);
    void achCheckScenarios();
    void achCheckWeapons();
    bool touchUI() const;
    void keyHints(UIScreen& s);
    void keyguideTouchDraw(UIScreen& s);
    void flowHover(UIScreen& s);
    bool flowReached(int route, int day) const;
    static std::string flowChart(int route, int day);
    bool flowEvent(UIScreen& s, const SDL_Event& e);
    bool chartReached(const std::string& chart) const;
    void resetScene(bool keepBgm = false);   // keepBgm: rewind (the music is reconciled when the replay lands)
    void ffBgmApply();
    Settings cfg;
    void applyConfig();
    float cfgGet(const std::string& key) const;
    void cfgSet(const std::string& key, float v);
    void cfgPage(UIScreen& s, int page);
    void cfgRefresh(UIScreen& s);
    void cfgSlide(UIScreen& s, int i, float sx);
    bool cfgEvent(UIScreen& s, const SDL_Event& e);
    bool isRead(int nodeId) const;
    void uiDialog(const std::string& textLabel, std::function<void()> yes, bool yesNo = true);
    void slotDraw(UIScreen& s);
    void listScrollTo(UIScreen& s, int item);
    void returnToTitle();
    std::string uiStr(const std::string& label, const std::string& def) const;

    // ---- saves: slot = flow position + click count inside the scene; loading replays the scene silently ----
    std::string saveDir;
    Flags nodeFlags;                  // flags as they were when the current scene started
    int clicks = 0;                   // click waits passed in the current scene
    bool ffBgmSet = false, ffBgmLoop = true; std::string ffBgm;   // BGM state reached while fast-forwarding
    int ffTarget = -1;                // >= 0 while fast-forwarding a loaded save
    std::string lastVoice;
    std::vector<uint8_t> thumb; static constexpr int TW = 320, TH = 180;
    bool wantThumb = false;
    void captureThumb();
    struct SlotInfo { bool used = false; std::string title, comment, time; int route = 3; TexPtr thumb; };
    std::map<int, SlotInfo> slotCache;
    SlotInfo& slotInfo(int i);
    bool saveSlot(int i);
    bool loadSlot(int i);
    bool loadFile(const std::string& path);
    std::string sceneTitle(int* route = nullptr) const;
    static constexpr int SLOTS = 100;
    static constexpr int kAutoSlot = 1000, kQuickSlot = 1001;   // PC: listed first in Load with the icon_mode tag
    bool pendingAuto = false;
    int replayFrom = 0;   // flashback (PC "scene replay"): 1 started from the Ending List, 2 from the Gallery Flowchart
    // ---- backlog ----
    struct LogEntry { std::string text, voice; };
    std::deque<LogEntry> backlog; std::string logCur, logVoice; size_t pageLog = 0;   // backlog index where the current message page began
    void logFlush();
    void autosave();
    bool loadSave();
    public: void saveGlobal(); private:
    void loadGlobal();
    bool hasSave(bool* nonPrologue = nullptr, std::string* newest = nullptr) const;
    void setLang(const std::string& l);
};
