// Game controller support. Buttons follow the PC key guide (gui/textures/guide/guide_01_us.png):
//   A advance/confirm   B cancel / hide text window   X menu   Y backlog
//   D-pad down advance, up timeline (also R3)   RB auto mode toggle   LB stop auto
//   RT next page / hold fast forward   START quick save   BACK quick load   LB/RB change page in menus
// Port extras: D-pad navigates menus; left stick moves a cursor (A clicks) for mouse-only screens;
// right stick up/down acts as the mouse wheel. LT = previous page, hold = fast rewind (Game::prevPage).
// PS Vita handheld (no L2/R2/L3/R3): in play L = LT (previous page, hold = rewind), R tap = auto mode,
// R hold = fast forward; in menus L/R still change pages.
#include "game.h"
#include <cmath>
#include <algorithm>
#include <functional>

namespace {
constexpr int kDead = 8000;
SDL_Event keyEv(SDL_Keycode k, bool repeat) {
    SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.state = SDL_PRESSED; e.key.repeat = repeat;
    e.key.keysym.sym = k; e.key.timestamp = SDL_GetTicks();
    return e;
}
SDL_Event mouseEv(Uint32 type, float x, float y, bool held) {
    SDL_Event e{};
    e.type = type;
    if (type == SDL_MOUSEMOTION) { e.motion.x = (int)x; e.motion.y = (int)y; e.motion.state = held ? SDL_BUTTON_LMASK : 0; }
    else { e.button.x = (int)x; e.button.y = (int)y; e.button.button = SDL_BUTTON_LEFT; e.button.clicks = 1;
           e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED; }
    return e;
}
}

void Game::padKey(SDL_Keycode k, bool repeat) {
    SDL_Event e = keyEv(k, repeat); event(e);
    SDL_Event u = e; u.type = SDL_KEYUP; u.key.state = SDL_RELEASED; event(u);
}

void Game::titleNav(int dx, int dy) {
    // focus the nearest visible title-menu button in that direction
    struct B { gut::Node* n; float x, y; };
    std::vector<B> btns;
    std::function<void(gut::Node&, float, float)> f = [&](gut::Node& q, float ox, float oy) {
        if (!q.visible) return;
        float x = ox + q.x, y = oy + q.y;
        if (startsWith(q.tag, "btn_") && !q.action.empty() && !q.disabled) { btns.push_back({&q, x + q.w / 2, y + q.h / 2}); return; }
        for (auto& k : q.kids) f(*k, x, y);
    };
    for (auto& w : titleUI.widgets) if (w->visible && w->name.rfind("menu_", 0) == 0) f(*w, 0, 0);
    if (btns.empty()) return;
    const B* cur = nullptr;
    for (auto& b : btns) if (b.n->hover) cur = &b;
    gut::Node* best = nullptr;
    if (!cur) best = btns[0].n;
    else {
        float bd = 1e18f;
        for (auto& b : btns) {
            float ex = b.x - cur->x, ey = b.y - cur->y;
            if (b.n == cur->n || (dx && ex * dx <= 1) || (dy && ey * dy <= 1)) continue;
            float d = dx ? std::fabs(ex) + 3 * std::fabs(ey) : std::fabs(ey) + 3 * std::fabs(ex);
            if (d < bd) { bd = d; best = b.n; }
        }
        if (!best) {   // wrap around to the far end of the row / column
            float far = 0;
            for (auto& b : btns) {
                float ex = b.x - cur->x, ey = b.y - cur->y;
                if (b.n == cur->n || (dx && std::fabs(ey) > 20) || (dy && std::fabs(ex) > 20)) continue;
                float d = dx ? -ex * dx : -ey * dy;
                if (d > far) { far = d; best = b.n; }
            }
        }
    }
    if (best && (!cur || best != cur->n)) {
        titleUI.focus(best); titleUI.lastHover = best;
        if (gut::Layout::sfx && !titleUI.seHover.empty()) gut::Layout::sfx(titleUI.seHover);
    }
}

void Game::padButton(int b) {
    bool play = (mode == MPlay || mode == MChoice) && ui.empty() && !movie.active() && bootT < 0;
    bool title = mode == MTitle && titleUIok && !titleSettings && ui.empty();
    switch (b) {
    case SDL_CONTROLLER_BUTTON_A:
        if (padCursor && !play) { padClickHeld = true; SDL_Event e = mouseEv(SDL_MOUSEBUTTONDOWN, padX, padY, true); event(e); }
        else padKey(SDLK_RETURN);
        break;
    case SDL_CONTROLLER_BUTTON_B: padKey(play && mode == MPlay ? SDLK_BACKSPACE : SDLK_ESCAPE); break;
    case SDL_CONTROLLER_BUTTON_X: padKey(play ? SDLK_x : SDLK_ESCAPE); break;
    case SDL_CONTROLLER_BUTTON_Y: if (play) padKey(SDLK_r); break;
    case SDL_CONTROLLER_BUTTON_START: if (play) padKey(SDLK_F6); else if (title) padKey(SDLK_RETURN); break;
    case SDL_CONTROLLER_BUTTON_BACK: if (play) padKey(SDLK_F7); break;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: if (play && !replayFrom) padKey(SDLK_f); break;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
#ifdef __vita__
        if (play) { padRDown = 0; padRFF = false; break; }   // decided on release / after 0.3 s (padUpdate)
#endif
        padKey(play ? SDLK_a : SDLK_PAGEDOWN); break;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
#ifdef __vita__
        if (play) { padLT = true; rewindHeld = true; rewindT = 0; prevPage(); break; }
#endif
        padKey(play ? SDLK_0 : SDLK_PAGEUP); break;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: {
        padCursor = false;
        int dx = b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? 1 : b == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 0;
        int dy = b == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? 1 : b == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 0;
        if (play) { if (dy > 0) padKey(SDLK_DOWN); else if (dy < 0 && !replayFrom) padKey(SDLK_f); break; }
        if (title && titlePressed) { titleNav(dx, dy); break; }
        padKey(dx > 0 ? SDLK_RIGHT : dx < 0 ? SDLK_LEFT : dy > 0 ? SDLK_DOWN : SDLK_UP, padRepBtn == b && padRepT < 0);
        break; }
    default: break;
    }
}

void Game::padEvent(const SDL_Event& e) {
    switch (e.type) {
    case SDL_CONTROLLERDEVICEADDED:
        if (SDL_IsGameController(e.cdevice.which) && SDL_GameControllerOpen(e.cdevice.which)) LOGI("pad: %s", SDL_GameControllerNameForIndex(e.cdevice.which));
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        padIdle = 0;
        if (e.cbutton.button >= SDL_CONTROLLER_BUTTON_DPAD_UP && e.cbutton.button <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT) { padRepBtn = e.cbutton.button; padRepT = 0.4f; }
        padButton(e.cbutton.button);
        break;
    case SDL_CONTROLLERBUTTONUP:
        if (e.cbutton.button == padRepBtn) padRepBtn = -1;
#ifdef __vita__
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER && padRDown >= 0) {
            bool ff = padRFF; padRDown = -1; padRFF = false;
            if (ff) ctrlHeld = false; else if (mode == MPlay && ui.empty()) padKey(SDLK_a);
        }
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER && padLT) { padLT = false; rewindHeld = false; }
#endif
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A && padClickHeld) {
            padClickHeld = false; SDL_Event u = mouseEv(SDL_MOUSEBUTTONUP, padX, padY, false); event(u);
        }
        break;
    case SDL_CONTROLLERAXISMOTION:
        if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {   // LT = Shift: previous page, hold = fast rewind
            bool on = e.caxis.value > 12000;
            if (on != padLT) { padLT = on; rewindHeld = on; rewindT = 0; if (on) prevPage(); }
        }
        if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
            bool on = e.caxis.value > 12000;
            if (on != padRT) {
                padRT = on; ctrlHeld = on;             // RT = Ctrl: fast forward while held
                if (on && mode == MPlay && ui.empty() && winHidden) winHidden = false;
            }
        }
        break;
    default: break;
    }
}

void Game::padUpdate(float dt) {
#ifdef __vita__
    if (padRDown >= 0 && !padRFF && (padRDown += dt) > 0.3f) {
        padRFF = true; ctrlHeld = true;
        if (mode == MPlay && ui.empty() && winHidden) winHidden = false;
    }
#endif
    // d-pad auto repeat (menus)
    if (padRepBtn >= 0) {
        padRepT -= dt;
        if (padRepT <= 0) { padRepT = 0.09f; bool p = mode == MPlay && ui.empty(); if (!p) { float keep = padRepT; padRepT = -1; padButton(padRepBtn); padRepT = keep; } }
    }
    SDL_GameController* gc = nullptr;
    for (int i = 0; i < SDL_NumJoysticks() && !gc; i++) if (SDL_IsGameController(i)) gc = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
    if (!gc) return;
    // left stick: cursor
    float ax = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
    float mag = std::sqrt(ax * ax + ay * ay);
    if (mag > kDead) {
        float m = std::min(1.f, (mag - kDead) / (32767.f - kDead));
        float sp = 300 + 1500 * m * m;                    // logical px / s
        padX = std::clamp(padX + ax / mag * sp * dt, 0.f, (float)Gfx::W - 1);
        padY = std::clamp(padY + ay / mag * sp * dt, 0.f, (float)Gfx::H - 1);
        padCursor = true; padIdle = 0;
        SDL_Event e = mouseEv(SDL_MOUSEMOTION, padX, padY, padClickHeld); event(e);
    } else if (padCursor && (padIdle += dt) > 6 && !padClickHeld) padCursor = false;
    // right stick vertical: mouse wheel
    float ry = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY);
    padWheelT -= dt;
    if (std::fabs(ry) > 16000 && padWheelT <= 0) {
        padWheelT = std::fabs(ry) > 28000 ? 0.08f : 0.18f;
        SDL_Event e{}; e.type = SDL_MOUSEWHEEL; e.wheel.y = ry < 0 ? 1 : -1; e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
        event(e);
    } else if (std::fabs(ry) <= 16000) padWheelT = 0;
}

void Game::padDraw() {
    if (!padCursor || movie.active() || bootT >= 0) return;
    // simple ring cursor
    const float r = 14, t = 4;
    g_gfx.fillRectF(padX - r - 2, padY - t / 2 - 2, 2 * r + 4, t + 4, Rgba{0, 0, 0, 0.6f});
    g_gfx.fillRectF(padX - t / 2 - 2, padY - r - 2, t + 4, 2 * r + 4, Rgba{0, 0, 0, 0.6f});
    g_gfx.fillRectF(padX - r, padY - t / 2, 2 * r, t, Rgba{1, 1, 1, 0.95f});
    g_gfx.fillRectF(padX - t / 2, padY - r, t, 2 * r, Rgba{1, 1, 1, 0.95f});
}
