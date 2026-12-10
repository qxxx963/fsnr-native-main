#include <cstring>
#include "gfx.h"
#include "vfs.h"
#include <SDL_image.h>
#include <algorithm>
#include <cmath>
#if defined(__APPLE__) && TARGET_OS_IPHONE
#include <SDL_syswm.h>
#include <sstream>
#include <iomanip>
#endif
Gfx g_gfx;

Tex::~Tex() {
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (id) glDeleteTextures(1, &id);
}

// ------------------------------------------------------------------ shaders
static const char* VS =
    "attribute vec2 aPos; attribute vec2 aUv; varying vec2 vUv;\n"
    "void main(){ vUv = aUv; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
// all fragment shaders output premultiplied colour
static const char* FS_TEX =
    "precision mediump float; varying vec2 vUv; uniform sampler2D t0; uniform vec4 uColor; uniform float uAmt;\n"
    "void main(){ vec4 c = texture2D(t0, vUv); c.rgb *= mix(c.a, 1.0, uAmt); gl_FragColor = c * uColor; }\n";
static const char* FS_FILL =
    "precision mediump float; uniform vec4 uColor;\n"
    "void main(){ gl_FragColor = uColor; }\n";
static const char* FS_MAT =
    "precision mediump float; varying vec2 vUv; uniform sampler2D t0; uniform mat4 uM; uniform vec4 uOff; uniform float uAmt; uniform vec4 uColor;\n"
    "void main(){ vec4 c = texture2D(t0, vUv); vec3 s = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);\n"
    "  vec3 f = clamp((uM * vec4(s, 1.0)).rgb + uOff.rgb, 0.0, 1.0); vec3 o = mix(s, f, uAmt);\n"
    "  gl_FragColor = vec4(o * c.a, c.a) * uColor.a; }\n";
static const char* FS_RULE =
    "precision mediump float; varying vec2 vUv; uniform sampler2D t0; uniform sampler2D t1; uniform float uThr; uniform float uVague; uniform float uFlip1; uniform vec4 uColor;\n"
    "void main(){ vec2 mu = vec2(vUv.x, mix(vUv.y, 1.0 - vUv.y, uFlip1)); float m = texture2D(t1, mu).r;\n"
    "  float a = clamp((uThr - m) / uVague, 0.0, 1.0); gl_FragColor = texture2D(t0, vUv) * (1.0 - a) * uColor.a; }\n";
static const char* FS_BLUR =
    "precision mediump float; varying vec2 vUv; uniform sampler2D t0; uniform vec2 uDir; uniform vec4 uColor;\n"
    "void main(){ vec4 s = texture2D(t0, vUv) * 0.2270270270;\n"
    "  s += (texture2D(t0, vUv + uDir * 1.3846153846) + texture2D(t0, vUv - uDir * 1.3846153846)) * 0.3162162162;\n"
    "  s += (texture2D(t0, vUv + uDir * 3.2307692308) + texture2D(t0, vUv - uDir * 3.2307692308)) * 0.0702702703;\n"
    "  gl_FragColor = s * uColor.a; }\n";

// haze.fsh from the PC build (GLES2: constant loop bounds, s/t measured top-down in image space)
// @noise: the PC's noise.fsh / noisedodge.fsh (per-pixel random colour on an originalSize grid,
// new seeds every frame).  uMode 0 = alpha blend at opacity, 1 = colour dodge dst / (1 - n * opacity).
static const char* FS_NOISE =
    "precision highp float; varying vec2 vUv; uniform sampler2D t0; uniform vec4 uColor; uniform float uAmt;\n"
    "uniform vec3 uSeed; uniform vec2 uSize; uniform float uMode, uMono;\n"
    "float rnd(vec2 c, float s) { return fract(sin(dot(c + s, vec2(12.9898, 78.233))) * 43758.5453 + s); }\n"
    "void main() {\n"
    "  vec2 o = floor(gl_FragCoord.xy / uColor.xy * uSize) / uSize;\n"
    "  vec3 n = vec3(rnd(o, uSeed.x), rnd(o, uSeed.y), rnd(o, uSeed.z));\n"
    "  if (uMono > 0.5) n = vec3(dot(n, vec3(0.298912, 0.586611, 0.114478)));\n"
    "  vec4 d = texture2D(t0, vUv);\n"
    "  vec3 r = uMode > 0.5 ? d.rgb / max(vec3(1.0) - n * uAmt, vec3(0.0001)) : mix(d.rgb, n, uAmt);\n"
    "  gl_FragColor = vec4(min(r, vec3(1.0)), 1.0);\n"
    "}\n";

static const char* FS_HAZE =
    "precision highp float; varying vec2 vUv; uniform sampler2D t0; uniform vec4 uColor; uniform float uAmt;\n"
    "uniform float uTheta, uCycle, uPer, uWC, uLC; uniform vec3 uBand, uPow; uniform vec2 uScale, uV;\n"
    "uniform vec3 uW[3]; uniform vec3 uL[3];\n"
    "void main(){\n"
    "  float t = (vUv.y - uV.x) / (uV.y - uV.x);\n"
    "  float power;\n"
    "  if (uBand.x < 0.0 && uBand.z < 0.0) power = 1.0;\n"
    "  else if (uBand.y < 0.0 || uBand.y == uBand.x || uBand.y == uBand.z) {\n"
    "    if (t < uBand.x) power = uPow.x; else if (t < uBand.z) power = uPow.x + (uPow.z - uPow.x) * ((t - uBand.x) / (uBand.z - uBand.x)); else power = uPow.z;\n"
    "  } else {\n"
    "    if (t < uBand.x) power = uPow.x;\n"
    "    else if (t < uBand.y) power = uPow.x + (uPow.y - uPow.x) * ((t - uBand.x) / (uBand.y - uBand.x));\n"
    "    else if (t < uBand.z) power = uPow.y + (uPow.z - uPow.y) * ((t - uBand.y) / (uBand.z - uBand.y));\n"
    "    else power = uPow.z;\n"
    "  }\n"
    "  power *= uPer;\n"
    "  float rad = uTheta + t * uCycle, ss = 0.0, tt = 0.0;\n"
    "  for (int i = 0; i < 3; i++) { if (float(i) < uWC) ss += cos(rad * uW[i].x + uW[i].y) * uW[i].z * uScale.x; }\n"
    "  for (int i = 0; i < 3; i++) { if (float(i) < uLC) tt += sin(rad * uL[i].x + uL[i].y) * uL[i].z * uScale.y; }\n"
    "  vec2 lo = min(vec2(0.0, uV.x), vec2(1.0, uV.y)), hi = max(vec2(0.0, uV.x), vec2(1.0, uV.y));\n"
    "  vec2 uv = clamp(vec2(vUv.x + ss * power, vUv.y + tt * power * (uV.y - uV.x)), lo, hi);\n"
    "  vec4 c = texture2D(t0, uv); c.rgb *= mix(c.a, 1.0, uAmt); gl_FragColor = c * uColor; }\n";

// NV12 (BT.601 limited range) -> RGB; t0 = luma (LUMINANCE), t1 = chroma (LUMINANCE_ALPHA: u in .r, v in .a)
static const char* FS_YUV =
    "precision mediump float; varying vec2 vUv; uniform sampler2D t0; uniform sampler2D t1; uniform vec4 uColor;\n"
    "void main(){ float y = (texture2D(t0, vUv).r - 0.0625) * 1.164; vec2 c = texture2D(t1, vUv).ra - 0.5;\n"
    "  gl_FragColor = vec4(y + 1.596 * c.y, y - 0.391 * c.x - 0.813 * c.y, y + 2.018 * c.x, 1.0) * uColor.a; }\n";

static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr); glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, nullptr, log); LOGE("shader: %s", log); }
    return s;
}

bool Gfx::makeProg(Prog& p, const char* fs) {
    p.p = glCreateProgram();
    glAttachShader(p.p, compile(GL_VERTEX_SHADER, VS));
    glAttachShader(p.p, compile(GL_FRAGMENT_SHADER, fs));
    glBindAttribLocation(p.p, 0, "aPos"); glBindAttribLocation(p.p, 1, "aUv");
    glLinkProgram(p.p);
    GLint ok = 0; glGetProgramiv(p.p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[1024]; glGetProgramInfoLog(p.p, sizeof log, nullptr, log); LOGE("link: %s", log); return false; }
    p.aPos = 0; p.aUv = 1;
    p.uColor = glGetUniformLocation(p.p, "uColor"); p.uT0 = glGetUniformLocation(p.p, "t0"); p.uT1 = glGetUniformLocation(p.p, "t1");
    p.uM = glGetUniformLocation(p.p, "uM"); p.uOff = glGetUniformLocation(p.p, "uOff"); p.uAmt = glGetUniformLocation(p.p, "uAmt");
    p.uThr = glGetUniformLocation(p.p, "uThr"); p.uVague = glGetUniformLocation(p.p, "uVague"); p.uFlip1 = glGetUniformLocation(p.p, "uFlip1");
    p.uDir = glGetUniformLocation(p.p, "uDir");
    glUseProgram(p.p);
    if (p.uT0 >= 0) glUniform1i(p.uT0, 0);
    if (p.uT1 >= 0) glUniform1i(p.uT1, 1);
    return true;
}

// ------------------------------------------------------------------ init
bool Gfx::init() {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // The drawable is owned by SDL's UIKit view. Use a single-sample RGBA8
    // framebuffer so its color renderbuffer is directly presentable.
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
#endif
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8); SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8); SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
#ifdef __ANDROID__
    flags |= SDL_WINDOW_FULLSCREEN;
#endif
    int ww = 1280, wh = 720;
#ifdef __vita__
    ww = 960; wh = 544;                   // SDL maps a 1280-wide window to the 1280x725 PS TV / Sharpscale mode, which a Vita panel rejects
#endif
    if (const char* s = SDL_getenv("FSNR_WINDOW")) sscanf(s, "%dx%d", &ww, &wh);
#ifdef __vita__
    flags = 0;                            // the SDL window only delivers input; vitaGL owns the display
#endif
    win = SDL_CreateWindow("fsnr-native", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh, flags);
    if (!win) { LOGE("window: %s", SDL_GetError()); return false; }
#ifdef __vita__
    bool vitaGlInit();
    if (!vitaGlInit()) return false;
    drawableW = 960; drawableH = 544;
#else
    ctx = SDL_GL_CreateContext(win);
    if (!ctx) { LOGE("GL context: %s", SDL_GetError()); return false; }
    SDL_GL_SetSwapInterval(1);
#endif
#ifdef __ANDROID__
    stretch = true;
#endif
    if (const char* f = SDL_getenv("FSNR_FIT")) stretch = !strcmp(f, "stretch");
    LOGI("GL: %s / %s", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
    if (!makeProg(pTex, FS_TEX) || !makeProg(pFill, FS_FILL) || !makeProg(pMat, FS_MAT) || !makeProg(pRule, FS_RULE) || !makeProg(pBlur, FS_BLUR) || !makeProg(pHaze, FS_HAZE) || !makeProg(pNoise, FS_NOISE) || !makeProg(pYuv, FS_YUV)) return false;
#ifdef __vita__
    rtScale = 0.5f;                       // 960x540 targets: the panel is 960x544, full-HD targets would only cost fill rate and VRAM
#endif
    if (const char* r = SDL_getenv("FSNR_RTSCALE")) rtScale = (float)atof(r);
    uint32_t px = 0xffffffff;
    glGenTextures(1, &white); glBindTexture(GL_TEXTURE_2D, white);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    frame = makeTarget(W, H);
    IMG_Init(IMG_INIT_WEBP | IMG_INIT_PNG);
    return frame != nullptr;
}

void Gfx::shutdown() {
    cache.clear(); frame.reset(); blurTmp.reset();
    if (ctx) SDL_GL_DeleteContext(ctx);
    if (win) SDL_DestroyWindow(win);
    ctx = nullptr; win = nullptr;
    IMG_Quit();
}

// ------------------------------------------------------------------ textures
static void texParams() {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

TexPtr Gfx::fromPixels(const void* rgba, int w, int h) {
    auto t = std::make_shared<Tex>();
    glGenTextures(1, &t->id); glBindTexture(GL_TEXTURE_2D, t->id);
    texParams();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    t->w = t->pw = w; t->h = t->ph = h;
    return t;
}

static SDL_Surface* decode(const Bytes& b);
TexPtr Gfx::fromMemory(const void* data, size_t len) {
    Bytes b((const uint8_t*)data, (const uint8_t*)data + len);
    SDL_Surface* s = decode(b);
    return s ? fromSurface(s) : nullptr;
}
TexPtr Gfx::fromSurface(SDL_Surface* s, float scale) {
    if (!s) return nullptr;
    SDL_Surface* c = s->format->format == SDL_PIXELFORMAT_ABGR8888 ? s : SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
    if (c != s) SDL_FreeSurface(s);
    if (!c) return nullptr;
    TexPtr t;
    if (c->pitch == c->w * 4) t = fromPixels(c->pixels, c->w, c->h);
    else {
        std::vector<uint8_t> buf((size_t)c->w * c->h * 4);
        for (int y = 0; y < c->h; y++) memcpy(&buf[(size_t)y * c->w * 4], (uint8_t*)c->pixels + (size_t)y * c->pitch, (size_t)c->w * 4);
        t = fromPixels(buf.data(), c->w, c->h);
    }
    SDL_FreeSurface(c);
    if (t) t->scale = scale;
    return t;
}

static SDL_Surface* decode(const Bytes& b) {
    SDL_RWops* rw = SDL_RWFromConstMem(b.data(), (int)b.size());
    SDL_Surface* s = IMG_Load_RW(rw, 1);
    if (!s) { LOGE("image decode: %s", IMG_GetError()); return s; }
    if (SDL_getenv("FSNR_IMGDBG")) LOGI("img %dx%d %s pal=%d bpp=%d", s->w, s->h, SDL_GetPixelFormatName(s->format->format), s->format->palette ? s->format->palette->ncolors : 0, s->format->BitsPerPixel);
    // indexed PNGs with per-entry alpha (tRNS): SDL's converter ignores palette alpha -> expand by hand
    if (s->format->palette && s->format->BitsPerPixel == 8) {
        SDL_Surface* o = SDL_CreateRGBSurfaceWithFormat(0, s->w, s->h, 32, SDL_PIXELFORMAT_ABGR8888);
        if (o) {
            const SDL_Color* pal = s->format->palette->colors;
            int n = s->format->palette->ncolors;
            Uint32 key = 0; bool hasKey = SDL_GetColorKey(s, &key) == 0;
            SDL_LockSurface(s);
            for (int y = 0; y < s->h; y++) {
                const Uint8* src = (const Uint8*)s->pixels + y * s->pitch;
                Uint8* dst = (Uint8*)o->pixels + y * o->pitch;
                for (int x = 0; x < s->w; x++, dst += 4) {
                    Uint8 i = src[x];
                    SDL_Color c = i < n ? pal[i] : SDL_Color{0, 0, 0, 0};
                    if (hasKey && i == key) c.a = 0;
                    dst[0] = c.r; dst[1] = c.g; dst[2] = c.b; dst[3] = c.a;
                }
            }
            SDL_UnlockSurface(s);
            SDL_FreeSurface(s);
            s = o;
        }
    }
    return s;
}

TexPtr Gfx::image(const std::string& name) {
    auto it = cache.find(name);
    if (it != cache.end()) return it->second;
    static const char* exts[] = {"webp", "png", nullptr};
    const Asset* a = g_vfs.asset(name, exts);
    TexPtr t;
    if (a) { Bytes b; if (g_vfs.readAsset(*a, b)) t = fromSurface(decode(b), a->scale); }
    if (t && a && a->ow) { t->w = a->ow; t->h = a->oh; }   // pre-downscaled (Vita pak): keep the design size
    if (!t) LOGE("image not found: %s", name.c_str());
    cache[name] = t; order.push_back(name);
    return t;
}

TexPtr Gfx::vfsImage(const std::string& path) {
    auto it = cache.find(path);
    if (it != cache.end()) return it->second;
    Bytes b; TexPtr t;
    if (g_vfs.read(path, b)) t = fromSurface(decode(b));
    int ow, oh; if (t && g_vfs.origSize(path, ow, oh)) { t->w = ow; t->h = oh; }
    if (!t) LOGE("gui image not found: %s", path.c_str());
    cache[path] = t; order.push_back(path);
    return t;
}

void Gfx::trimCache(size_t keep) {
    if (order.size() <= keep) return;
    std::vector<std::string> kept;
    size_t drop = order.size() - keep;
    for (auto& n : order) {
        auto it = cache.find(n);
        if (drop && it != cache.end() && (!it->second || it->second.use_count() == 1)) { cache.erase(it); drop--; }
        else kept.push_back(n);
    }
    order.swap(kept);
}

TexPtr Gfx::makeTarget(int w, int h) {
    auto t = std::make_shared<Tex>();
    t->pw = std::max(1, (int)std::lround(w * rtScale)); t->ph = std::max(1, (int)std::lround(h * rtScale));
    glGenTextures(1, &t->id); glBindTexture(GL_TEXTURE_2D, t->id);
    texParams();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t->pw, t->ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
#if defined(__APPLE__) && TARGET_OS_IPHONE
    GLint previousFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFbo);
#endif
    glGenFramebuffers(1, &t->fbo); glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->id, 0);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (!complete) LOGE("FBO incomplete %dx%d", w, h);
    t->w = w; t->h = h; t->flipV = true;
#if defined(__APPLE__) && TARGET_OS_IPHONE
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFbo));
    if (!complete) return nullptr;
#else
    glBindFramebuffer(GL_FRAMEBUFFER, curTarget ? curTarget->fbo : 0);
#endif
    return t;
}

// ------------------------------------------------------------------ targets
void Gfx::setTarget(const TexPtr& t) {
    const Tex* tt = t ? t.get() : frame.get();
    curTarget = tt;
    glBindFramebuffer(GL_FRAMEBUFFER, tt->fbo);
    glViewport(0, 0, tt->pw, tt->ph);
    tw = tt->w; th = tt->h;
}

void Gfx::clip(const SDL_Rect* r) {
    if (!r) { glDisable(GL_SCISSOR_TEST); return; }
    glEnable(GL_SCISSOR_TEST);
    float k = curTarget ? (float)curTarget->pw / curTarget->w : 1.f;   // logical -> target pixels
    int x0 = (int)std::floor(r->x * k), x1 = (int)std::ceil((r->x + r->w) * k);
    int y0 = (int)std::floor((th - r->y - r->h) * k), y1 = (int)std::ceil((th - r->y) * k);
    glScissor(x0, y0, x1 - x0, y1 - y0);
}

void Gfx::beginFrame() {
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // UIKit dialogs / app lifecycle can disturb the current GL context.
    if (SDL_GL_GetCurrentContext() != ctx && SDL_GL_MakeCurrent(win, ctx) != 0)
        LOGE("iOS GL context: %s", SDL_GetError());
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
#endif
    setTarget(nullptr); clear(0, 0, 0, 1);
}

void Gfx::clear(float r, float g, float b, float a) {
    glClearColor(r, g, b, a); glClear(GL_COLOR_BUFFER_BIT);
}

void Gfx::letterbox(int& x, int& y, int& w, int& h) const {
    int dw = drawableW, dh = drawableH;
    if (stretch) { x = y = 0; w = dw; h = dh; return; }
    if ((float)dw / dh > (float)W / H) { h = dh; w = dh * W / H; } else { w = dw; h = dw * H / W; }
    x = (dw - w) / 2; y = (dh - h) / 2;
}

#if defined(__APPLE__) && TARGET_OS_IPHONE
// Query SDL for the *current* drawable IDs rather than assuming framebuffer 0.
// UIKit can recreate the drawable on resize / orientation or foregrounding.
static bool iosDrawable(SDL_Window* win, GLuint& fbo, GLuint& color) {
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(win, &info) || info.subsystem != SDL_SYSWM_UIKIT)
        return false;
    fbo = info.info.uikit.framebuffer;
    color = info.info.uikit.colorbuffer;
    return fbo != 0 && color != 0;
}
static std::string glErrors() {
    std::ostringstream out;
    bool any = false;
    for (int i=0; i<8; ++i) {
        GLenum e = glGetError();
        if (e == GL_NO_ERROR) break;
        if (any) out << ',';
        out << "0x" << std::hex << e;
        any = true;
    }
    return any ? out.str() : "无";
}
// Sample only when explicitly requested, before the drawable is presented.
// Multiple pixels help distinguish an all-black render from failed display.
static std::string frameSamples(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return "无有效尺寸";
    std::ostringstream out;
    const int points[][2] = {{1,1},{3,1},{2,2},{1,3},{3,3}};
    for (const auto& p : points) {
        unsigned char rgba[4] = {};
        glReadPixels(x+w*p[0]/4, y+h*p[1]/4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        out << '(' << int(rgba[0]) << ',' << int(rgba[1]) << ',' << int(rgba[2]) << ',' << int(rgba[3]) << ") ";
    }
    out << "读取错误=" << glErrors();
    return out.str();
}
#endif

void Gfx::present(bool diagnose) {
#ifndef __vita__
    SDL_GL_GetDrawableSize(win, &drawableW, &drawableH);
#endif
#if defined(__APPLE__) && TARGET_OS_IPHONE
    if (SDL_GL_GetCurrentContext() != ctx && SDL_GL_MakeCurrent(win, ctx) != 0) {
        displayReport_ = std::string("iOS 图形：无法恢复 GL 上下文：") + SDL_GetError();
        return;
    }
    GLuint screenFbo = 0, screenColor = 0;
    if (!iosDrawable(win, screenFbo, screenColor) || drawableW <= 0 || drawableH <= 0) {
        displayReport_ = "iOS 图形：SDL 未提供有效的 UIKit 屏幕缓冲或尺寸。";
        return;
    }
    std::ostringstream detail;
    if (diagnose) {
        detail << "iOS 图形诊断 v0.12：屏幕=" << drawableW << 'x' << drawableH
               << "；屏幕 FBO=" << screenFbo << "；颜色缓冲=" << screenColor
               << "；离屏 FBO=" << frame->fbo << "；绘制错误=" << glErrors();
        glBindFramebuffer(GL_FRAMEBUFFER, frame->fbo);
        GLenum offStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        detail << "；离屏状态=0x" << std::hex << offStatus << std::dec;
        if (offStatus == GL_FRAMEBUFFER_COMPLETE)
            detail << "；离屏采样=" << frameSamples(0,0,frame->pw,frame->ph);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, screenFbo);
    glBindRenderbuffer(GL_RENDERBUFFER, screenColor);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        detail << "；屏幕 FBO 不完整：0x" << std::hex << status << "；错误=" << glErrors();
        displayReport_ = detail.str();
        return;
    }
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
#else
    (void)diagnose;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
#endif
    if (drawableW <= 0 || drawableH <= 0) return;
    glViewport(0, 0, drawableW, drawableH);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    int x, y, w, h; letterbox(x, y, w, h);
    glViewport(x, y, w, h);
    tw = W; th = H; curTarget = nullptr;
    drawEx(*frame, nullptr, SDL_FRect{0, 0, (float)W, (float)H}, Rgba{}, Blend::None);
#if defined(__APPLE__) && TARGET_OS_IPHONE
    if (diagnose) {
        detail << "；屏幕状态=0x" << std::hex << status << std::dec
               << "；合成错误=" << glErrors()
               << "；屏幕采样=" << frameSamples(x,y,w,h);
    }
    // SDL2 requires both of these bound at SwapWindow time on iOS.
    glBindFramebuffer(GL_FRAMEBUFFER, screenFbo);
    glBindRenderbuffer(GL_RENDERBUFFER, screenColor);
#endif
#ifdef __vita__
    vglSwapBuffers(GL_FALSE);
#else
    SDL_GL_SwapWindow(win);
#endif
#if defined(__APPLE__) && TARGET_OS_IPHONE
    if (diagnose) {
        detail << "；交换后 GL 错误=" << glErrors();
        displayReport_ = detail.str();
    }
#endif
}

void Gfx::windowToLogicalF(float wx, float wy, float& lx, float& ly) const {
    int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
    if (stretch) { lx = wx * W / ww; ly = wy * H / wh; return; }
    float s = std::min((float)ww / W, (float)wh / H);
    float ox = (ww - W * s) / 2, oy = (wh - H * s) / 2;
    lx = (wx - ox) / s; ly = (wy - oy) / s;
}
void Gfx::windowToLogical(int wx, int wy, int& lx, int& ly) const {
    float fx, fy; windowToLogicalF((float)wx, (float)wy, fx, fy); lx = (int)std::floor(fx); ly = (int)std::floor(fy);
}

bool Gfx::readFrame(std::vector<uint8_t>& rgba) {
    glBindFramebuffer(GL_FRAMEBUFFER, frame->fbo);
    const int pw = frame->pw, ph = frame->ph;
    std::vector<uint8_t> tmp((size_t)pw * ph * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, tmp.data());
    rgba.resize((size_t)W * H * 4);
    if (pw == W && ph == H)
        for (int y = 0; y < H; y++) memcpy(&rgba[(size_t)y * W * 4], &tmp[(size_t)(H - 1 - y) * W * 4], (size_t)W * 4);
    else
        for (int y = 0; y < H; y++) {
            const uint32_t* src = (const uint32_t*)&tmp[(size_t)(ph - 1 - std::min(ph - 1, y * ph / H)) * pw * 4];
            uint32_t* dst = (uint32_t*)&rgba[(size_t)y * W * 4];
            for (int x = 0; x < W; x++) dst[x] = src[std::min(pw - 1, x * pw / W)];
        }
    glBindFramebuffer(GL_FRAMEBUFFER, curTarget ? curTarget->fbo : 0);
    return true;
}

// ------------------------------------------------------------------ primitives
void Gfx::setBlend(Blend b) {
    if (b == Blend::None) { glDisable(GL_BLEND); return; }
    glEnable(GL_BLEND);
    glBlendEquation(b == Blend::Subtract ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD);
    switch (b) {
    case Blend::Alpha: glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
    case Blend::Add: case Blend::Subtract: glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE); break;
    case Blend::Multiply: glBlendFuncSeparate(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE); break;
    case Blend::Screen: glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_COLOR, GL_ZERO, GL_ONE); break;
    default: break;
    }
}

void Gfx::quad(const Prog& p, const SDL_FRect& d, float u0, float v0, float u1, float v1, float rot, float cx, float cy) {
    float xs[4] = {d.x, d.x + d.w, d.x, d.x + d.w}, ys[4] = {d.y, d.y, d.y + d.h, d.y + d.h};
    if (rot != 0) {
        float c = std::cos(rot), s = std::sin(rot);
        for (int i = 0; i < 4; i++) { float x = xs[i] - cx, y = ys[i] - cy; xs[i] = cx + x * c - y * s; ys[i] = cy + x * s + y * c; }
    }
    float xy[8] = {xs[0], ys[0], xs[1], ys[1], xs[2], ys[2], xs[3], ys[3]};
    quadXY(xy, u0, v0, u1, v1);
}

void Gfx::quadXY(const float xy[8], float u0, float v0, float u1, float v1) {
    // logical space is top-down; GL NDC is bottom-up (render targets are sampled flipped, see Tex::flipV)
    float pos[8], uv[8] = {u0, v0, u1, v0, u0, v1, u1, v1};
    for (int i = 0; i < 4; i++) { pos[2 * i] = xy[2 * i] / tw * 2 - 1; pos[2 * i + 1] = 1 - xy[2 * i + 1] / th * 2; }
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // Client-side arrays must not be interpreted as offsets into a bound VBO.
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
#endif
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void texCoords(const Tex& t, const SDL_FRect* src, bool fx, bool fy, float& u0, float& v0, float& u1, float& v1) {
    if (src) { u0 = src->x / t.w; u1 = (src->x + src->w) / t.w; v0 = src->y / t.h; v1 = (src->y + src->h) / t.h; }
    else { u0 = 0; u1 = 1; v0 = 0; v1 = 1; }
    if (t.flipV) { v0 = 1 - v0; v1 = 1 - v1; }
    if (fx) std::swap(u0, u1);
    if (fy) std::swap(v0, v1);
}

void Gfx::fillRect(float x, float y, float w, float h, SDL_Color c) {
    fillRectF(x, y, w, h, Rgba{c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f});
}

void Gfx::fillRectF(float x, float y, float w, float h, Rgba c, Blend b) {
    if (c.a <= 0 && b == Blend::Alpha) return;
    setBlend(b);
    glUseProgram(pFill.p);
    glUniform4f(pFill.uColor, c.r * c.a, c.g * c.a, c.b * c.a, c.a);
    quad(pFill, SDL_FRect{x, y, w, h}, 0, 0, 1, 1);
}

void Gfx::draw(const Tex& t, float x, float y, float w, float h, float alpha, bool fx, bool fy) {
    if (alpha <= 0) return;
    drawEx(t, nullptr, SDL_FRect{x, y, w, h}, Rgba{1, 1, 1, std::min(alpha, 1.f)}, Blend::Alpha, fx, fy);
}

void Gfx::drawEx(const Tex& t, const SDL_FRect* src, const SDL_FRect& dst, Rgba c, Blend b, bool fx, bool fy, float rot, float cx, float cy) {
    if (!t.id || (c.a <= 0 && b != Blend::None)) return;
    setBlend(b);
    glUseProgram(pTex.p);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t.id);
    glUniform4f(pTex.uColor, c.r * c.a, c.g * c.a, c.b * c.a, c.a);
    glUniform1f(pTex.uAmt, t.fbo ? 1.f : 0.f);         // render targets already hold premultiplied colour
    float u0, v0, u1, v1; texCoords(t, src, fx, fy, u0, v0, u1, v1);
    quad(pTex, dst, u0, v0, u1, v1, rot, cx, cy);
}

void Gfx::drawQuad(const Tex& t, const SDL_FRect* src, const float xy[8], Rgba c, Blend b) {
    if (!t.id || c.a <= 0) return;
    setBlend(b);
    glUseProgram(pTex.p);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t.id);
    glUniform4f(pTex.uColor, c.r * c.a, c.g * c.a, c.b * c.a, c.a);
    glUniform1f(pTex.uAmt, t.fbo ? 1.f : 0.f);
    float u0, v0, u1, v1; texCoords(t, src, false, false, u0, v0, u1, v1);
    quadXY(xy, u0, v0, u1, v1);
}

void Gfx::drawMatrix(const Tex& t, const SDL_FRect& dst, const float m[16], const float off[4], float amount, float alpha, bool fx, bool fy) {
    setBlend(Blend::Alpha);
    glUseProgram(pMat.p);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t.id);
    // m is given row-major (rows = output r,g,b,a); GLSL expects column-major
    float cm[16]; for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) cm[c * 4 + r] = m[r * 4 + c];
    glUniformMatrix4fv(pMat.uM, 1, GL_FALSE, cm);
    glUniform4f(pMat.uOff, off[0], off[1], off[2], off[3]);
    glUniform1f(pMat.uAmt, amount);
    glUniform4f(pMat.uColor, 1, 1, 1, alpha);
    float u0, v0, u1, v1; texCoords(t, nullptr, fx, fy, u0, v0, u1, v1);
    quad(pMat, dst, u0, v0, u1, v1);
}

void Gfx::drawHaze(const Tex& t, const SDL_FRect& dst, const HazeParams& h, float alpha, bool fx, bool fy) {
    if (!t.id || alpha <= 0) return;
    setBlend(Blend::Alpha);
    GLuint p = pHaze.p;
    glUseProgram(p);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t.id);
    auto U = [p](const char* n) { return glGetUniformLocation(p, n); };
    glUniform4f(pHaze.uColor, alpha, alpha, alpha, alpha);
    glUniform1f(pHaze.uAmt, t.fbo ? 1.f : 0.f);
    float u0, v0, u1, v1; texCoords(t, nullptr, fx, false, u0, v0, u1, v1);
    if (fy) std::swap(v0, v1);
    glUniform2f(U("uV"), v0, v1);            // v at the image top / bottom
    glUniform1f(U("uTheta"), h.theta); glUniform1f(U("uCycle"), h.cycle); glUniform1f(U("uPer"), h.per);
    glUniform3f(U("uBand"), h.upper, h.center, h.lower); glUniform3f(U("uPow"), h.upperPow, h.centerPow, h.lowerPow);
    glUniform2f(U("uScale"), h.scaleW * (fx ? -1.f : 1.f), h.scaleH);
    glUniform1f(U("uWC"), (float)h.waveCount); glUniform1f(U("uLC"), (float)h.lwaveCount);
    glUniform3fv(U("uW"), 3, &h.waves[0][0]); glUniform3fv(U("uL"), 3, &h.lwaves[0][0]);
    quad(pHaze, dst, u0, v0, u1, v1);
}

void Gfx::drawRule(const Tex& from, const Tex& mask, const SDL_FRect& dst, float thr, float vague, float alpha) {
    setBlend(Blend::Alpha);
    glUseProgram(pRule.p);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, mask.id);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, from.id);
    glUniform1f(pRule.uThr, thr); glUniform1f(pRule.uVague, std::max(vague, 1e-3f));
    glUniform1f(pRule.uFlip1, from.flipV != mask.flipV ? 1.f : 0.f);
    glUniform4f(pRule.uColor, 1, 1, 1, alpha);
    float u0, v0, u1, v1; texCoords(from, nullptr, false, false, u0, v0, u1, v1);
    quad(pRule, dst, u0, v0, u1, v1);
}

void Gfx::drawBlur(const Tex& t, const SDL_FRect& dst, float radius, float alpha) {
    if (!blurTmp || blurTmp->w != t.w || blurTmp->h != t.h) {
        const Tex* keep = curTarget; blurTmp = makeTarget(t.w, t.h); curTarget = keep;
    }
    const Tex* prev = curTarget; int ptw = tw, pth = th;
    // horizontal pass into blurTmp
    glBindFramebuffer(GL_FRAMEBUFFER, blurTmp->fbo); glViewport(0, 0, blurTmp->pw, blurTmp->ph);
    curTarget = blurTmp.get(); tw = t.w; th = t.h;
    clear(0, 0, 0, 0);
    setBlend(Blend::None);
    glUseProgram(pBlur.p);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t.id);
    glUniform2f(pBlur.uDir, radius / 3.23f / t.w, 0);
    glUniform4f(pBlur.uColor, 1, 1, 1, 1);
    float u0, v0, u1, v1; texCoords(t, nullptr, false, false, u0, v0, u1, v1);
    quad(pBlur, SDL_FRect{0, 0, (float)t.w, (float)t.h}, u0, v0, u1, v1);
    // vertical pass into the previous target
    curTarget = prev; tw = ptw; th = pth;
    glBindFramebuffer(GL_FRAMEBUFFER, prev ? prev->fbo : frame->fbo);
    { const Tex* pt = prev ? prev : frame.get(); glViewport(0, 0, pt->pw, pt->ph); }
    if (!prev) curTarget = frame.get();
    setBlend(Blend::Alpha);
    glBindTexture(GL_TEXTURE_2D, blurTmp->id);
    glUniform2f(pBlur.uDir, 0, radius / 3.23f / t.h);
    glUniform4f(pBlur.uColor, 1, 1, 1, alpha);
    texCoords(*blurTmp, nullptr, false, false, u0, v0, u1, v1);
    quad(pBlur, dst, u0, v0, u1, v1);
}

void Gfx::drawNoise(const Tex& t, const SDL_FRect& dst, float opacity, bool dodge, bool mono, float gridW, float gridH) {
    if (!t.id) return;
    setBlend(Blend::None);
    GLuint p = pNoise.p;
    glUseProgram(p);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t.id);
    auto U = [p](const char* n) { return glGetUniformLocation(p, n); };
    { const Tex* ct = curTarget ? curTarget : frame.get();      // gl_FragCoord is in real target pixels
      glUniform4f(pNoise.uColor, (float)ct->pw, (float)ct->ph, 0, 0); }
    glUniform1f(pNoise.uAmt, opacity);
    glUniform3f(U("uSeed"), (float)(rand() % 10000) / 10000.f, (float)(rand() % 10000) / 10000.f, (float)(rand() % 10000) / 10000.f);
    glUniform2f(U("uSize"), gridW, gridH);
    glUniform1f(U("uMode"), dodge ? 1.f : 0.f); glUniform1f(U("uMono"), mono ? 1.f : 0.f);
    float u0, v0, u1, v1; texCoords(t, nullptr, false, false, u0, v0, u1, v1);
    quad(pNoise, dst, u0, v0, u1, v1);
}

void Gfx::drawNV12(const uint8_t* y, const uint8_t* uv, int stride, int rows, int w, int h, const SDL_FRect& dst) {
    if (!yuvTex[0]) glGenTextures(2, yuvTex);
    const bool init = yuvW != stride || yuvH != rows;
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, yuvTex[1]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (init) { texParams(); glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, stride / 2, rows / 2, 0, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, uv); }
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, stride / 2, rows / 2, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, uv);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, yuvTex[0]);
    if (init) { texParams(); glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, stride, rows, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, y); }
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, stride, rows, GL_LUMINANCE, GL_UNSIGNED_BYTE, y);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    yuvW = stride; yuvH = rows;
    setBlend(Blend::None);
    glUseProgram(pYuv.p);
    glUniform4f(pYuv.uColor, 1, 1, 1, 1);
    quad(pYuv, dst, 0, 0, (float)w / stride, (float)h / rows);
}
