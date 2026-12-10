#pragma once
#include "util.h"
#include <memory>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#ifdef __vita__
#include <vitaGL.h>                         // GLES2 subset on top of GXM (GLSL translated at runtime by libshacccg)
#elif defined(__APPLE__) && TARGET_OS_IPHONE
#include <OpenGLES/ES2/gl.h>
#else
#include <GLES2/gl2.h>
#endif

// OpenGL ES 2.0 renderer.  Everything is drawn in logical 1920x1080 coordinates into an off-screen
// frame which is letterboxed onto the window at present().
struct Tex {
    GLuint id = 0, fbo = 0; int w = 0, h = 0; float scale = 1.0f;
    int pw = 0, ph = 0;                       // real GL size; w/h stay the logical (design) size, which can be
                                              // larger: Vita data is pre-downscaled and render targets are reduced
    bool flipV = false;                       // render targets are stored bottom-up
    ~Tex();
};
using TexPtr = std::shared_ptr<Tex>;

struct Rgba { float r = 1, g = 1, b = 1, a = 1; };

// @haze: the PC's haze.fsh line-wave distortion (see Game::Haze for how the tag parameters map onto these)
struct HazeParams {
    float theta = 0, cycle = 0, per = 0;          // phase (rad), radians per texture height, strength 0..1
    float upper = -1, center = -1, lower = -1;    // power band in 0..1 of the image height (-1 = whole image)
    float upperPow = 1, centerPow = 1, lowerPow = 1;
    float scaleW = 0, scaleH = 0;                 // wave amplitude units -> texture uv
    int waveCount = 0, lwaveCount = 0;
    float waves[3][3] = {}, lwaves[3][3] = {};    // (frequency, phase, amplitude)
};

enum class Blend { Alpha, None, Add, Multiply, Screen, Subtract };

class Gfx {
public:
    static constexpr int W = 1920, H = 1080;
    SDL_Window* win = nullptr;
    SDL_GLContext ctx = nullptr;
    bool init();
    void shutdown();

    TexPtr image(const std::string& assetName);          // inner-pack asset (webp/png), cached
    TexPtr vfsImage(const std::string& path);            // plain vfs file (gui textures), cached
    TexPtr fromSurface(SDL_Surface* s, float scale = 1); // takes ownership of s
    TexPtr fromPixels(const void* rgba, int w, int h);
    TexPtr fromMemory(const void* data, size_t len);     // encoded png/webp in memory
    TexPtr makeTarget(int w = W, int h = H);
    float rtScale = 1.f;                                  // render-target resolution / logical (0.5 on the Vita)
    // two-plane NV12 frame (hardware video decoder): y = stride*rows luma, uv = interleaved half-size chroma;
    // the visible picture is the top-left w x h
    void drawNV12(const uint8_t* y, const uint8_t* uv, int stride, int rows, int w, int h, const SDL_FRect& dst);
    void trimCache(size_t keep = 48);

    // ---- drawing ----
    void beginFrame();                                    // binds the logical frame
    void present(bool diagnose = false);                  // letterbox + swap
    const std::string& displayReport() const { return displayReport_; }
    void setTarget(const TexPtr& t);                      // nullptr = logical frame
    void clear(float r, float g, float b, float a);
    void fillRect(float x, float y, float w, float h, SDL_Color c);
    void fillRectF(float x, float y, float w, float h, Rgba c, Blend b = Blend::Alpha);
    void draw(const Tex& t, float x, float y, float w, float h, float alpha = 1.f, bool fx = false, bool fy = false);
    // src in texture pixels (nullptr = whole texture)
    void drawEx(const Tex& t, const SDL_FRect* src, const SDL_FRect& dst, Rgba tint, Blend b = Blend::Alpha,
                bool fx = false, bool fy = false, float rot = 0, float cx = 0, float cy = 0);
    // arbitrary quad: xy = 4 corners (tl, tr, bl, br) in target pixels
    void drawQuad(const Tex& t, const SDL_FRect* src, const float xy[8], Rgba tint, Blend b = Blend::Alpha);
    // colour matrix filter: out = M(4x4 rows rgb a) * c + off, mixed with the source by `amount`
    void drawMatrix(const Tex& t, const SDL_FRect& dst, const float m[16], const float off[4], float amount, float alpha, bool fx = false, bool fy = false);
    // rule transition: draws `from` where the mask has not yet been crossed by `thr` (0..1+vague)
    void drawRule(const Tex& from, const Tex& mask, const SDL_FRect& dst, float thr, float vague, float alpha);
    // separable gaussian-ish blur of a full-frame texture into the current target
    void drawBlur(const Tex& t, const SDL_FRect& dst, float radius, float alpha);
    // @noise over a composed frame (opacity 0..1, dodge = noisedodge.fsh, grid = noise pixel resolution)
    void drawNoise(const Tex& t, const SDL_FRect& dst, float opacity, bool dodge, bool mono, float gridW, float gridH);
    void drawHaze(const Tex& t, const SDL_FRect& dst, const HazeParams& h, float alpha = 1, bool fx = false, bool fy = false);

    void clip(const SDL_Rect* r);                         // scissor in logical coords (nullptr = off)
    bool readFrame(std::vector<uint8_t>& rgba);           // logical frame, top-down RGBA
    void windowToLogical(int wx, int wy, int& lx, int& ly) const;
    void windowToLogicalF(float wx, float wy, float& lx, float& ly) const;
    int drawableW = 0, drawableH = 0;
    bool stretch = false;            // fill the whole screen (no side bars); default on Android

private:
    std::unordered_map<std::string, TexPtr> cache;
    std::vector<std::string> order;
    TexPtr frame, blurTmp;
    std::string displayReport_;
    const Tex* curTarget = nullptr;
    int tw = W, th = H;                                   // current target size
    struct Prog { GLuint p = 0; GLint aPos = -1, aUv = -1, uColor = -1, uT0 = -1, uT1 = -1, uM = -1, uOff = -1, uAmt = -1, uThr = -1, uVague = -1, uFlip1 = -1, uDir = -1; };
    Prog pTex, pFill, pMat, pRule, pBlur, pHaze, pNoise, pYuv;
    GLuint yuvTex[2] = {0, 0}; int yuvW = 0, yuvH = 0;
    GLuint white = 0;
    bool makeProg(Prog& p, const char* fs);
    void quad(const Prog& p, const SDL_FRect& dst, float u0, float v0, float u1, float v1, float rot = 0, float cx = 0, float cy = 0);
    void quadXY(const float xy[8], float u0, float v0, float u1, float v1);
    void setBlend(Blend b);
    void letterbox(int& x, int& y, int& w, int& h) const;
};
extern Gfx g_gfx;
