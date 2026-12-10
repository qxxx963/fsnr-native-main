#include <algorithm>
#include "audio.h"
#include "vfs.h"
#include "epk.h"
#include <cstring>
#include <cmath>
#include <new>
Audio g_audio;
static const int VOICE_CH = 0, XF_CH = 1, SE_FIRST = 2, NCH = 17;

// Headroom: SDL_mixer sums all channels into 16-bit samples and hard-clips the sum. The BGM is mastered close to
// 0 dBFS (some tracks overshoot it), so music + a voice + SE regularly went past full scale and crackled for a
// moment. Every channel is mixed 6 dB lower; the post-mix stage restores the level and a peak limiter turns the
// rare peaks down smoothly instead of clipping them.
static const float kHeadroom = 0.5f;
static int mixVol(float v) { return std::clamp((int)std::lround(v * kHeadroom * MIX_MAX_VOLUME), 0, MIX_MAX_VOLUME); }
static int g_outCh = 2;
static float g_limEnv = 1.f;
static void limiter(void*, Uint8* stream, int len) {
    int16_t* p = (int16_t*)stream; const int n = len / 2, ch = g_outCh;
    const float makeup = 1.f / kHeadroom, ceil = 32000.f;
    static const float rel = 1.f / (0.08f * 48000.f);      // gain recovers over ~80 ms
    float env = g_limEnv;
    for (int i = 0; i + ch <= n; i += ch) {
        float peak = 0;
        for (int c = 0; c < ch; c++) peak = std::max(peak, std::fabs((float)p[i + c]) * makeup);
        float target = peak > ceil ? ceil / peak : 1.f;
        if (target < env) env = target; else env += (target - env) * rel;
        float g = makeup * env;
        for (int c = 0; c < ch; c++) p[i + c] = (int16_t)std::clamp((int)std::lround(p[i + c] * g), -32768, 32767);
    }
    g_limEnv = env;
}

static bool loadFcdImpl(const std::string& nameIn, Bytes& out);
bool loadFcd(const std::string& nameIn, Bytes& out) {
    try { return loadFcdImpl(nameIn, out); }
    catch (const std::bad_alloc&) {         // a missing sound beats an abort when the heap is full
        Bytes().swap(out);
        LOGE("sound %s: out of memory", nameIn.c_str());
        return false;
    }
}

static bool loadFcdImpl(const std::string& nameIn, Bytes& out) {
    // scripts sometimes name the PC source file ("se006.wav"); the packs key sounds by stem
    std::string name = nameIn;
    for (const char* e : {".wav", ".ogg", ".WAV", ".OGG"}) if (name.size() > 4 && name.compare(name.size() - 4, 4, e) == 0) { name.resize(name.size() - 4); break; }
    static const char* exts[] = {"fcd", "ogg", nullptr};
    const Asset* a = g_vfs.asset(name, exts);
    if (!a) {   // system sounds live as plain files in the resident pack
        Bytes b; if (g_vfs.read("root/data/fuzz/release/root/resident/sound/" + name + ".fcd", b)) return decodeFcd(b, out);
        LOGE("sound not found: %s", name.c_str()); return false;
    }
    Bytes b; if (!g_vfs.readAsset(*a, b)) return false;
    return decodeFcd(b, out);
}

bool decodeFcd(Bytes& b, Bytes& out) {
    size_t off = 0;
    if (b.size() > 12 && !memcmp(b.data(), "FCD", 3)) {
        off = (size_t)b[8] << 24 | b[9] << 16 | b[10] << 8 | b[11];
        int nb = b[6] << 8 | b[7];
        if (off >= b.size() || 12 + 16 * (size_t)nb > off) return false;
        for (int i = 0; i < nb; i++) {
            const uint8_t* blk = b.data() + 12 + 16 * i;
            uint32_t type = (uint32_t)blk[0] << 24 | blk[1] << 16 | blk[2] << 8 | blk[3];
            if (type == 2) fcdDecrypt(blk + 4, b.data() + off, b.size() - off);
        }
    }
    // in place: the payload is moved to the front of b and handed over, no second copy of the file
    if (off) b.erase(b.begin(), b.begin() + off);
    out.swap(b); Bytes().swap(b);
    return true;
}

bool Audio::playFile(const std::string& path) {
    Bytes b; if (!g_vfs.read(path, b) || !decodeFcd(b, b2)) return false;
    if (!ok) return false;
    Mix_HaltMusic(); currentBgm.clear();
    if (music) { Mix_FreeMusic(music); music = nullptr; }   // it streams from musicData
    musicData.swap(b2); b2.clear();
    music = Mix_LoadMUS_RW(SDL_RWFromConstMem(musicData.data(), (int)musicData.size()), 1);
    if (!music) { LOGE("music %s: %s", path.c_str(), Mix_GetError()); return false; }
    Mix_VolumeMusic(mixVol(bgmVol * duck));
    currentBgm = path;
    return Mix_PlayMusic(music, 1) == 0;
}

bool Audio::init() {
    if (Mix_OpenAudio(48000, AUDIO_S16SYS, 2, 2048) < 0) { LOGE("audio: %s", Mix_GetError()); return false; }
    Mix_Init(MIX_INIT_OGG);
    Mix_AllocateChannels(NCH);
    Mix_ReserveChannels(2);
    int fq = 0, ch = 0; Uint16 fmt = 0;
    if (Mix_QuerySpec(&fq, &fmt, &ch) && fmt == AUDIO_S16SYS && ch > 0) { g_outCh = ch; Mix_SetPostMix(limiter, nullptr); }
    else LOGE("audio: output format 0x%x, %d ch: no limiter", fmt, ch);
    ok = true; return true;
}
void Audio::shutdown() { stopAll(); if (ok) Mix_CloseAudio(); }

void Audio::playBgm(const std::string& name, int fadeMs, bool loop) {
    if (!ok) return;
    if (name == currentBgm && Mix_PlayingMusic()) return;
    xfCancel();
    Mix_HaltMusic();
    if (music) { Mix_FreeMusic(music); music = nullptr; }
    if (!loadFcd(name, musicData)) return;
    music = Mix_LoadMUS_RW(SDL_RWFromConstMem(musicData.data(), (int)musicData.size()), 1);
    if (!music) { LOGE("bgm %s: %s", name.c_str(), Mix_GetError()); return; }
    Mix_VolumeMusic(mixVol(bgmVol * duck));
    Mix_FadeInMusic(music, loop ? -1 : 1, fadeMs > 0 ? fadeMs : 0);
    currentBgm = name;
    LOGI("bgm: %s", name.c_str());
}
void Audio::stopBgm(int fadeMs) {
    if (!ok) return;
    xfCancel();
    if (fadeMs > 0) Mix_FadeOutMusic(fadeMs); else Mix_HaltMusic();
    currentBgm.clear();
}

double Audio::bgmPos() const { return music ? std::max(0.0, Mix_GetMusicPosition(music)) : 0; }
double Audio::bgmLen() const { return music ? std::max(0.0, Mix_MusicDuration(music)) : 0; }
void Audio::seekBgm(double sec) { if (music && Mix_PlayingMusic()) Mix_SetMusicPosition(sec); }
bool Audio::bgmPaused() const { return ok && Mix_PlayingMusic() && Mix_PausedMusic(); }
bool Audio::bgmPlaying() const { return ok && Mix_PlayingMusic() && !Mix_PausedMusic(); }
double Audio::seLen(const std::string& name) {
    Mix_Chunk* c = chunk(name); int fq = 0, ch = 0; Uint16 fmt = 0;
    if (!c || !Mix_QuerySpec(&fq, &fmt, &ch) || fq <= 0) return 0;
    return (double)c->alen / ((SDL_AUDIO_BITSIZE(fmt) / 8) * ch) / fq;
}

Mix_Chunk* Audio::chunk(const std::string& name) {
    auto it = chunks.find(name);
    if (it != chunks.end()) return it->second.second;
    // chunks hold decoded PCM (a few seconds of SE = ~1 MB): bound both the count and the bytes
    size_t pcm = 0; for (auto& c : chunks) if (c.second.second) pcm += c.second.second->alen;
    if (chunks.size() > 64 || pcm > (size_t)24 * 1024 * 1024) {   // drop chunks that are not playing
        for (auto i = chunks.begin(); i != chunks.end();) {
            bool playing = false;
            for (int c = 0; c < NCH; c++) if (Mix_Playing(c) && Mix_GetChunk(c) == i->second.second) playing = true;
            if (!playing) { Mix_FreeChunk(i->second.second); i = chunks.erase(i); } else ++i;
        }
    }
    auto& e = chunks[name];
    if (!loadFcd(name, e.first)) { e.second = nullptr; return nullptr; }
    e.second = Mix_LoadWAV_RW(SDL_RWFromConstMem(e.first.data(), (int)e.first.size()), 1);
    Bytes().swap(e.first);                       // Mix_LoadWAV decoded it into its own buffer
    if (!e.second) LOGE("se %s: %s", name.c_str(), Mix_GetError());
    return e.second;
}

void Audio::playVoice(const std::string& name) {
    if (!ok) return;
    Mix_HaltChannel(VOICE_CH);
    if (voice) { Mix_FreeChunk(voice); voice = nullptr; }
    if (!loadFcd(name, voiceData)) return;
    voice = Mix_LoadWAV_RW(SDL_RWFromConstMem(voiceData.data(), (int)voiceData.size()), 1);
    Bytes().swap(voiceData);
    if (!voice) { LOGE("voice %s: %s", name.c_str(), Mix_GetError()); return; }
    float g = voiceGain ? voiceGain(name) : 1.f;
    if (g <= 0) return;
    Mix_Volume(VOICE_CH, mixVol(voiceVol * g));
    Mix_PlayChannel(VOICE_CH, voice, 0);
}
void Audio::applyVolumes() {
    if (!ok) return;
    Mix_VolumeMusic(mixVol(bgmVol * duck));
    Mix_Volume(VOICE_CH, mixVol(voiceVol));
    if (xf) Mix_Volume(XF_CH, mixVol(bgmVol * duck));
}
void Audio::stopVoice() { if (ok) Mix_HaltChannel(VOICE_CH); }
bool Audio::voicePlaying() const { return ok && Mix_Playing(VOICE_CH); }

void Audio::playSe(const std::string& name, bool loop, int fadeMs, float vol) {
    if (!ok) return;
    if (loop) stopSe(name, 0);
    Mix_Chunk* c = chunk(name); if (!c) return;
    int ch = fadeMs > 0 ? Mix_FadeInChannel(-1, c, loop ? -1 : 0, fadeMs) : Mix_PlayChannel(-1, c, loop ? -1 : 0);
    if (ch < 0) return;
    Mix_Volume(ch, mixVol(seVol * vol));
    if (loop) loops[name] = ch;
}
void Audio::playSys(const std::string& name) {
    if (!ok || name.empty()) return;
    Mix_Chunk* c = chunk(name); if (!c) return;
    int ch = Mix_PlayChannel(-1, c, 0);
    if (ch >= 0) Mix_Volume(ch, mixVol(sysVol));
}
void Audio::stopSe(const std::string& name, int fadeMs) {
    if (!ok) return;
    auto stop = [&](int ch) { if (fadeMs > 0) Mix_FadeOutChannel(ch, fadeMs); else Mix_HaltChannel(ch); };
    if (name.empty()) { for (int c = SE_FIRST; c < NCH; c++) stop(c); loops.clear(); return; }
    auto it = loops.find(name);
    if (it != loops.end()) { stop(it->second); loops.erase(it); return; }
    for (int c = SE_FIRST; c < NCH; c++) {
        auto ci = chunks.find(name);
        if (ci != chunks.end() && Mix_GetChunk(c) == ci->second.second) stop(c);
    }
}
void Audio::stopAllButBgm() {
    if (!ok) return;
    Mix_HaltChannel(VOICE_CH);
    for (int c = SE_FIRST; c < NCH; c++) Mix_HaltChannel(c);
    loops.clear();
}
void Audio::stopAll() { if (!ok) return; xfCancel(); Mix_HaltChannel(-1); Mix_HaltMusic(); loops.clear(); currentBgm.clear(); }

void Audio::pauseBgm() { if (ok) Mix_PauseMusic(); }
void Audio::resumeBgm() { if (ok) Mix_ResumeMusic(); }

void Audio::xfCancel() {
    pendBgm.clear();
    if (!xf) return;
    Mix_HaltChannel(XF_CH); Mix_FreeChunk(xf); xf = nullptr; xfData.clear(); xfName.clear();
}
void Audio::xchgBgm(const std::string& name, int timeMs, int overlapMs) {
    if (!ok) return;
    if (name == currentBgm && Mix_PlayingMusic()) return;
    if (!Mix_PlayingMusic() || timeMs <= 0) { playBgm(name, timeMs); return; }
#ifdef __vita__
    // the overlap needs the incoming track decoded whole (~30 MB of PCM for a 3 min track): too much for the
    // Vita's heap, so fade the old track out, then fade the new one in (tick)
    xfCancel();
    Mix_FadeOutMusic(timeMs);
    pendBgm = name; pendT = timeMs / 1000.f; pendFade = timeMs;
    currentBgm = name;
    return;
#endif
    xfCancel();
    if (!loadFcd(name, xfData)) return;
    // the incoming track is decoded whole into a chunk so it can play beside the outgoing stream
    xf = Mix_LoadWAV_RW(SDL_RWFromConstMem(xfData.data(), (int)xfData.size()), 1);
    if (!xf) { xfData.clear(); playBgm(name, timeMs); return; }
    // KAG xchgbgm: the old track fades out over `time`; the new one starts (time - overlap) later and
    // fades in over `time`, so both are heard for `overlap` ms
    Mix_FadeOutMusic(timeMs);
    Mix_Volume(XF_CH, mixVol(bgmVol * duck));
    int ov = overlapMs < 0 ? timeMs : std::min(overlapMs, timeMs);
    xfDelay = (timeMs - ov) / 1000.f; xfFade = timeMs;
    if (xfDelay <= 0) Mix_FadeInChannel(XF_CH, xf, -1, timeMs);
    xfName = name; xfT = 0; xfDur = xfDelay + timeMs / 1000.f;
    currentBgm = name;
}
void Audio::tick(float dt) {
    if (!pendBgm.empty() && (pendT -= dt) <= 0) {
        std::string n = pendBgm; pendBgm.clear(); currentBgm.clear();
        playBgm(n, pendFade);
    }
    if (!xf) return;
    float prev = xfT; xfT += dt;
    if (xfDelay > 0 && prev < xfDelay && xfT >= xfDelay) Mix_FadeInChannel(XF_CH, xf, -1, xfFade);
    if (xfT < xfDur) return;
    // hand over: the new track continues as the streamed music from where the chunk is
    double pos = std::max(0.f, xfT - xfDelay); std::string nm = xfName;
    Mix_HaltMusic();
    if (music) { Mix_FreeMusic(music); music = nullptr; }
    musicData.swap(xfData);
    music = Mix_LoadMUS_RW(SDL_RWFromConstMem(musicData.data(), (int)musicData.size()), 1);
    if (music) {
        Mix_VolumeMusic(mixVol(bgmVol * duck));
        Mix_PlayMusic(music, -1);
        Mix_SetMusicPosition(pos);
    }
    Mix_HaltChannel(XF_CH); Mix_FreeChunk(xf); xf = nullptr; xfData.clear(); xfName.clear();
    currentBgm = nm;
    LOGI("bgm crossfade -> %s at %.2fs (%s)", nm.c_str(), pos, music ? "ok" : Mix_GetError());
}
