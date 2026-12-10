#include "movie.h"
#include "audio.h"
#include "vfs.h"
#ifdef __vita__
#include "movie_vita.inc"
#else
#include <theora/theoradec.h>
#include <ogg/ogg.h>
#include <algorithm>
#include <cstring>

struct MovieImpl {
    Bytes data; size_t pos = 0;
    ogg_sync_state oy{}; ogg_stream_state to{}; bool streamInit = false;
    th_info ti{}; th_comment tc{}; th_setup_info* ts = nullptr; th_dec_ctx* td = nullptr;
    double t = 0, frameDur = 1 / 24.0; int64_t frames = 0;   // frames decoded so far
    bool eos = false, hasAudio = false, pending = false;
    std::vector<uint8_t> rgba; TexPtr tex;

    bool feed() {                                   // push the next 64 KiB into the ogg sync layer
        if (pos >= data.size()) return false;
        size_t n = std::min<size_t>(65536, data.size() - pos);
        char* buf = ogg_sync_buffer(&oy, (long)n);
        memcpy(buf, data.data() + pos, n); pos += n;
        ogg_sync_wrote(&oy, (long)n);
        return true;
    }
    bool nextPage(ogg_page& pg) {
        while (ogg_sync_pageout(&oy, &pg) != 1) if (!feed()) return false;
        return true;
    }
    bool nextPacket(ogg_packet& op) {               // next packet of the theora stream
        while (ogg_stream_packetout(&to, &op) != 1) {
            ogg_page pg; if (!nextPage(pg)) return false;
            if (ogg_page_serialno(&pg) == to.serialno) ogg_stream_pagein(&to, &pg);
        }
        return true;
    }
    bool headers() {
        th_info_init(&ti); th_comment_init(&tc);
        ogg_page pg; ogg_packet op;
        for (;;) {                                  // theora BOS among the BOS pages, then headers until video
            if (!streamInit) {
                if (!nextPage(pg) || !ogg_page_bos(&pg)) return false;
                ogg_stream_state s; ogg_stream_init(&s, ogg_page_serialno(&pg)); ogg_stream_pagein(&s, &pg);
                if (ogg_stream_packetpeek(&s, &op) == 1 && th_decode_headerin(&ti, &tc, &ts, &op) > 0) {
                    to = s; streamInit = true; ogg_stream_packetout(&to, &op);
                } else ogg_stream_clear(&s);
                continue;
            }
            if (!nextPacket(op)) return false;
            int r = th_decode_headerin(&ti, &tc, &ts, &op);
            if (r < 0) return false;
            if (r == 0) {                           // first video packet: headers complete
                if (!(td = th_decode_alloc(&ti, ts))) return false;
                ogg_int64_t gp; if (th_decode_packetin(td, &op, &gp) == 0) pending = true;
                frames = 1; break;
            }
        }
        if (!td) return false;
        if (ti.fps_numerator) frameDur = (double)ti.fps_denominator / ti.fps_numerator;
        rgba.resize((size_t)ti.pic_width * ti.pic_height * 4);
        return true;
    }
    void convert(th_ycbcr_buffer yuv) {             // BT.601 limited range -> RGBA
        const int W = ti.pic_width, H = ti.pic_height, ox = ti.pic_x, oy_ = ti.pic_y;
        const int xs = !(ti.pixel_fmt & 1), ys = !(ti.pixel_fmt & 2);   // 420: both, 422: x, 444: none
        for (int y = 0; y < H; y++) {
            const uint8_t* Y = yuv[0].data + (y + oy_) * yuv[0].stride + ox;
            const uint8_t* U = yuv[1].data + ((y + oy_) >> ys) * yuv[1].stride;
            const uint8_t* V = yuv[2].data + ((y + oy_) >> ys) * yuv[2].stride;
            uint8_t* o = &rgba[(size_t)y * W * 4];
            for (int x = 0; x < W; x++, o += 4) {
                int c = (Y[x] - 16) * 298, d = U[(x + ox) >> xs] - 128, e = V[(x + ox) >> xs] - 128;
                int r = (c + 409 * e + 128) >> 8, g = (c - 100 * d - 208 * e + 128) >> 8, b = (c + 516 * d + 128) >> 8;
                o[0] = (uint8_t)std::clamp(r, 0, 255); o[1] = (uint8_t)std::clamp(g, 0, 255);
                o[2] = (uint8_t)std::clamp(b, 0, 255); o[3] = 255;
            }
        }
    }
    void upload() {
        if (!tex) { tex = g_gfx.fromPixels(rgba.data(), ti.pic_width, ti.pic_height); return; }
        glBindTexture(GL_TEXTURE_2D, tex->id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ti.pic_width, ti.pic_height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    }
    ~MovieImpl() {
        if (td) th_decode_free(td);
        if (ts) th_setup_free(ts);
        th_info_clear(&ti); th_comment_clear(&tc);
        if (streamInit) ogg_stream_clear(&to);
        ogg_sync_clear(&oy);
    }
};

Movie::~Movie() { close(); }

bool Movie::open(const std::string& stem) {
    close();
    auto* m = new MovieImpl;
    ogg_sync_init(&m->oy);
    bool rd = g_vfs.read(stem + ".ogv", m->data);
    if (!rd || !m->headers()) {
        LOGE("movie read=%d size=%zu", rd, m->data.size());
        LOGE("movie %s: cannot open", stem.c_str()); delete m; return false;
    }
    LOGI("movie %s: %dx%d @ %.3f fps", stem.c_str(), m->ti.pic_width, m->ti.pic_height, 1 / m->frameDur);
    m->hasAudio = g_audio.playFile(stem + ".fcd");
    impl = m;
    return true;
}

bool Movie::update(float dt) {
    if (!impl) return false;
    MovieImpl& m = *impl;
    m.t += dt;
    bool fresh = m.pending; m.pending = false;
    while (!m.eos && m.frames * m.frameDur <= m.t) {   // decode up to the current time, show the latest
        ogg_packet op;
        if (!m.nextPacket(op)) { m.eos = true; break; }
        ogg_int64_t gp = 0;
        if (th_decode_packetin(m.td, &op, &gp) == 0) fresh = true;   // TH_DUPFRAME (1) keeps the last picture
        m.frames++;
    }
    if (fresh) { th_ycbcr_buffer yuv; th_decode_ycbcr_out(m.td, yuv); m.convert(yuv); m.upload(); }
    return !m.eos;
}

void Movie::draw() {
    if (!impl || !impl->tex) return;
    const float W = (float)Gfx::W, H = (float)Gfx::H, tw = (float)impl->ti.pic_width, th = (float)impl->ti.pic_height;
    const float s = std::min(W / tw, H / th), w = tw * s, h = th * s;
    g_gfx.fillRectF(0, 0, W, H, Rgba{0, 0, 0, 1});
    g_gfx.draw(*impl->tex, (W - w) / 2, (H - h) / 2, w, h);
}

void Movie::close() {
    if (!impl) return;
    if (impl->hasAudio) g_audio.stopBgm(0);
    delete impl; impl = nullptr;
}

TexPtr Movie::frameAt(const std::string& stem, float t) {
    if (!g_vfs.exists(stem + ".ogv")) return g_gfx.vfsImage(stem + ".thumb.png");   // vita.pak: pre-rendered (tools/mkvita.py)
    MovieImpl m;
    ogg_sync_init(&m.oy);
    if (!g_vfs.read(stem + ".ogv", m.data) || !m.headers()) return nullptr;
    bool have = m.pending;
    while (m.frames * m.frameDur <= t) {
        ogg_packet op;
        if (!m.nextPacket(op)) break;
        ogg_int64_t gp = 0;
        if (th_decode_packetin(m.td, &op, &gp) == 0) have = true;
        m.frames++;
    }
    if (!have) return nullptr;
    th_ycbcr_buffer yuv; th_decode_ycbcr_out(m.td, yuv); m.convert(yuv); m.upload();
    return m.tex;
}
#endif   // !__vita__
