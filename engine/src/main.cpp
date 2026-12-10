#include <algorithm>
#include "epk.h"
#include <unistd.h>
#include <sys/stat.h>
#include <vector>
// Fate/stay night REMASTERED - native reimplementation (no Steam / no original executable needed at runtime)
#include "game.h"
#include "keys.h"
#include "vfs.h"
#include "audio.h"
#include <SDL_main.h>
#include <SDL_ttf.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include <cstdlib>
extern "C" char* fsnr_ios_documents_path(void);
extern "C" void fsnr_ios_begin_import(const char* destinationPath);
extern "C" int fsnr_ios_import_status(void);
extern "C" char* fsnr_ios_import_error(void);
extern "C" void fsnr_ios_pump_runloop(void);
#endif
#endif

static std::string findDataDir(int argc, char** argv) {
    if (argc > 1) return argv[1];
    if (const char* e = SDL_getenv("FSNR_DATA")) return e;
#ifdef __vita__
    return "ux0:data/fsnr";                // flat: *.dat/*.bin + fsnr.keys (copied over USB / FTP)
#endif
#if defined(__APPLE__) && TARGET_OS_IPHONE
    {
        // The app bundle and data sandbox need not share a parent on iOS.
        char* nativePath = fsnr_ios_documents_path();
        std::string docs = nativePath ? nativePath : "";
        std::free(nativePath);
        if (docs.empty()) return "";
        if (docs.back() != '/') docs += '/';
        std::string gameDir = docs + "fsnr";
        mkdir(gameDir.c_str(), 0755);
        auto hasData = [](const std::string& d) {
            return access((d + "/fsnr.keys").c_str(), R_OK) == 0 &&
                (access((d + "/boot.dat").c_str(), R_OK) == 0 ||
                 access((d + "/vita.pak").c_str(), R_OK) == 0);
        };
        if (hasData(gameDir)) return gameDir;
        // Files.app opens Documents directly; also accept a flat import.
        if (hasData(docs)) return docs;
        return gameDir;
    }
#endif
#ifdef __ANDROID__
    // public folders survive an uninstall and can be filled straight from a browser / Drive download
    // (needs "All files access"; MainActivity asks for it). Flat layout: every .dat/.bin + fsnr.keys together.
    std::vector<std::string> cand;
    if (const char* ext = SDL_AndroidGetExternalStoragePath()) cand.push_back(ext);   // /sdcard/Android/data/<pkg>/files
    for (const char* d : {"/storage/emulated/0/Download/fsnr", "/storage/emulated/0/Download", "/storage/emulated/0/Documents/fsnr", "/storage/emulated/0/fsnr"}) cand.push_back(d);
    auto has = [](const std::string& d) { return access((d + "/boot.dat").c_str(), R_OK) == 0 && access((d + "/fsnr.keys").c_str(), R_OK) == 0; };
    for (int tries = 0; tries < 600; tries++) {        // up to 5 min: the user may be granting the permission right now
        for (auto& d : cand) if (has(d)) return d;
        SDL_PumpEvents(); SDL_Delay(500);
    }
    return cand.empty() ? "." : cand[0];
#endif
    char* b = SDL_GetBasePath(); std::string r = b ? b : "."; SDL_free(b);
    return r;
}

#ifdef __ANDROID__
// The first launch sends the user to Settings for "All files access"; the data shows up as soon as it is
// granted, while we are still in the background with no native surface -> GL init would fail. Track it.
static volatile bool g_inBackground = false;
static int SDLCALL lifecycleWatch(void*, SDL_Event* e) {
    if (e->type == SDL_APP_WILLENTERBACKGROUND || e->type == SDL_APP_DIDENTERBACKGROUND) g_inBackground = true;
    else if (e->type == SDL_APP_DIDENTERFOREGROUND) g_inBackground = false;
    return 1;
}
#endif

#ifdef __vita__
void vitaPlatformInit();
void vitaLogMemory(const char* when);
#endif

static void fatal(const std::string& msg) {
    LOGE("%s", msg.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "fsnr-native", msg.c_str(), nullptr);
}

int main(int argc, char** argv) {
#ifdef __vita__
    vitaPlatformInit();
    if (!SDL_getenv("FSNR_LOGFILE")) SDL_setenv("FSNR_LOGFILE", "ux0:data/fsnr/fsnr.log", 1);   // no logcat on the Vita
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { fatal(SDL_GetError()); return 1; }
#ifdef __ANDROID__
    SDL_AddEventWatch(lifecycleWatch, nullptr);
#endif
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {           // no sound device: keep running silently
        LOGE("audio: %s - using dummy driver", SDL_GetError());
        SDL_SetHint(SDL_HINT_AUDIODRIVER, "dummy");
        SDL_InitSubSystem(SDL_INIT_AUDIO);
    }
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) LOGE("gamecontroller: %s", SDL_GetError());
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    std::string data = findDataDir(argc, argv);
#if defined(__APPLE__) && TARGET_OS_IPHONE
    if (data.empty()) { fatal("Cannot locate the iOS Documents directory."); return 1; }
#endif
    while (!data.empty() && (data.back() == '/' || data.back() == '\\')) data.pop_back();
    LOGI("data dir: %s", data.c_str());
    {   // debugging on a device: <data>/fsnr-debug.env holds KEY=VALUE test settings (e.g. FSNR_SAVES to keep real saves untouched)
        if (FILE* f = fopen((data + "/fsnr-debug.env").c_str(), "rb")) {
            char line[1024];
            while (fgets(line, sizeof line, f)) {
                std::string l = trim(line); size_t e = l.find('=');
                if (l.empty() || l[0] == '#' || e == std::string::npos) continue;
                SDL_setenv(l.substr(0, e).c_str(), l.substr(e + 1).c_str(), 1);
                LOGI("debug env: %s", l.c_str());
            }
            fclose(f);
        }
        if (const char* lf = SDL_getenv("FSNR_LOGFILE")) if (FILE* o = fopen(lf, "w")) {   // device logcat may be silenced
            SDL_LogSetOutputFunction([](void* u, int, SDL_LogPriority p, const char* m) { fprintf((FILE*)u, "%d %s\n", (int)p, m); fflush((FILE*)u); }, o);
            LOGI("log file: %s", lf);
        }
    }

#ifdef __vita__
    vitaLogMemory("start");
#endif
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // The native iOS picker needs SDL's UIWindow/root view controller to exist.
    // Initialize graphics before asking the user to import game data.
    bool gfxOk = false;
    const int kTries = 40;
    for (int tries = 0; tries < kTries && !gfxOk; tries++) {
        gfxOk = g_gfx.init();
        if (!gfxOk) {
            LOGE("graphics init failed (try %d), retrying", tries + 1);
            g_gfx.shutdown();
            SDL_PumpEvents();
            SDL_Delay(500);
        }
    }
    if (!gfxOk) { fatal("graphics init failed"); return 1; }

    std::string keyPath = data + "/fsnr.keys";
    const bool hasPayload =
        access((data + "/boot.dat").c_str(), R_OK) == 0 ||
        access((data + "/vita.pak").c_str(), R_OK) == 0;

    if (!g_keys.load(keyPath) || !hasPayload) {
        fsnr_ios_begin_import(data.c_str());
        int importStatus = 0;
        while ((importStatus = fsnr_ios_import_status()) == 0) {
            SDL_PumpEvents();
            fsnr_ios_pump_runloop();
            SDL_Delay(16);
        }
        if (importStatus == -1) {
            LOGI("game data import cancelled by user");
            return 0;
        }
        if (importStatus != 1) {
            char* detail = fsnr_ios_import_error();
            std::string message = "Game data import failed.";
            if (detail && detail[0]) message += "\n" + std::string(detail);
            std::free(detail);
            fatal(message);
            return 1;
        }
    }

    if (!g_keys.load(keyPath)) {
        fatal("The imported fsnr.keys is invalid. Generate it with tools/genkeys.py and import the folder again.");
        return 1;
    }
#else
    std::string keyPath = data + "/fsnr.keys";
    if (!g_keys.load(keyPath)) {
        fatal("Missing/invalid " + keyPath + "\nGenerate it on your PC with:\n  python3 tools/genkeys.py <Fate stay night install dir>\nand copy it next to the game data.");
        return 1;
    }
#endif

#if !defined(__APPLE__) || !TARGET_OS_IPHONE
    bool gfxOk = false;
#ifdef __vita__
    const int kTries = 1;                                  // no surface to wait for; vitaGL can only be initialised once
#else
    const int kTries = 40;                                 // ~20 s of retries: surface may not exist yet
#endif
    for (int tries = 0; tries < kTries && !gfxOk; tries++) {
#ifdef __ANDROID__
        for (int w = 0; g_inBackground && w < 1200; w++) { SDL_PumpEvents(); SDL_Delay(500); }   // wait to be back in front
#endif
        gfxOk = g_gfx.init();
        if (!gfxOk) { LOGE("graphics init failed (try %d), retrying", tries + 1); g_gfx.shutdown(); SDL_PumpEvents(); SDL_Delay(500); }
    }
#ifdef __vita__
    if (gfxOk) vitaLogMemory("gfx ok");
#endif
    if (!gfxOk) { fatal("graphics init failed"); return 1; }
#endif
    if (!g_vfs.mount(data)) {
        fatal("Game data not found in " + data + "\nCopy boot.dat, smashboot.dat, pldep.dat and the obb/ folder from your Fate/stay night REMASTERED installation.");
        return 1;
    }
    if (const char* q = SDL_getenv("FSNR_GREP")) {   // debug: archive files whose bytes contain q
        std::string needle = q;
        for (auto& f : g_vfs.list("", "")) {
            static const char* ext = SDL_getenv("FSNR_GREP_EXT");
            if (ext && !endsWith(f, ext)) continue;
            if (endsWith(f, ".png") || endsWith(f, ".ogv") || endsWith(f, ".fcd") || endsWith(f, ".avif")) continue;
            Bytes b; if (!g_vfs.read(f, b)) continue;
            if (endsWith(f, ".epk")) epkDecrypt(basenameNoExt(f), b);
            if (std::search(b.begin(), b.end(), needle.begin(), needle.end()) != b.end()) printf("%s\n", f.c_str());
        }
        return 0;
    }
    if (const char* q = SDL_getenv("FSNR_FIND")) { for (auto& p : g_vfs.search(q)) printf("%s\n", p.c_str()); return 0; }
    if (const char* q = SDL_getenv("FSNR_ASSET")) {   // debug: dump an inner-pack asset (image) to stdout
        const Asset* a = g_vfs.asset(q); Bytes b; if (!a || !g_vfs.readAsset(*a, b)) return 2;
        fwrite(b.data(), 1, b.size(), stdout); fflush(stdout); _exit(0);
    }
    if (const char* c = SDL_getenv("FSNR_CAT")) {   // debug: dump a VFS file to stdout and exit
        std::string q = c;
        if (!q.empty() && q.back() == '*') { for (auto& f : g_vfs.list(q.substr(0, q.size() - 1), "")) puts(f.c_str()); fflush(stdout); _exit(0); }
        Bytes b; if (!g_vfs.read(c, b)) return 2;
        if (endsWith(q, ".epk")) epkDecrypt(basenameNoExt(q), b);   // decrypted table
        fwrite(b.data(), 1, b.size(), stdout); fflush(stdout); _exit(0);
    }
    g_audio.init();
    char* pref = SDL_GetPrefPath("fsnr", "fsnr-port");
    std::string saves = pref ? pref : "./"; SDL_free(pref);
#ifdef __ANDROID__
    if (const char* ext = SDL_AndroidGetExternalStoragePath(); ext && data != ext) {   // public data dir: saves next to it (kept on uninstall)
        std::string sd = data + "/fsnr-saves";
        mkdir(sd.c_str(), 0775);
        if (access(sd.c_str(), W_OK) == 0) {
            saves = sd + "/";
        }
    }
#endif
#ifdef __vita__
    { std::string sd = data + "/saves"; mkdir(sd.c_str(), 0777); saves = sd + "/"; }
#endif
    if (const char* sd = SDL_getenv("FSNR_SAVES")) { saves = sd; if (!saves.empty() && saves.back() != '/') saves += '/'; }   // tests: isolated saves

    Game game;
    if (!game.init(data, saves)) { fatal("init failed"); return 1; }
    Uint64 last = SDL_GetPerformanceCounter();
    int frame = 0; const char* maxf = SDL_getenv("FSNR_FRAMES");
    while (!game.quit) {
        if (maxf && frame >= atoi(maxf)) break;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            // mouse coordinates -> logical 1920x1080 space
            if (e.type == SDL_MOUSEMOTION) g_gfx.windowToLogical(e.motion.x, e.motion.y, e.motion.x, e.motion.y);
            else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) g_gfx.windowToLogical(e.button.x, e.button.y, e.button.x, e.button.y);
            if (e.type >= SDL_CONTROLLERAXISMOTION && e.type <= SDL_CONTROLLERDEVICEREMAPPED) { game.padEvent(e); continue; }
            game.event(e);
        }
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)(now - last) / (float)SDL_GetPerformanceFrequency(); last = now;
        if (dt > 0.1f) dt = 0.1f;
        static bool fixedDt = SDL_getenv("FSNR_FRAMES") != nullptr; if (fixedDt) dt = 1.f / 60;   // deterministic tests
        static float speed = SDL_getenv("FSNR_SPEED") ? (float)atof(SDL_getenv("FSNR_SPEED")) : 1.f;
        dt *= speed;
#ifdef __vita__
        { static float memT = 0; if ((memT += dt) > 60) { memT = 0; vitaLogMemory("tick"); } }
#endif
        game.padUpdate(dt);
        game.update(dt);
        game.render();
        game.padDraw();
        game.testHook(++frame);
        g_gfx.present();
    }
    game.saveGlobal();   // read lines / unlocks since the last save
    g_audio.shutdown();
    g_gfx.shutdown();
    TTF_Quit();
    SDL_Quit();
    return 0;
}
