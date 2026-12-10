#pragma once
#include <functional>
#include "util.h"
#include <SDL_mixer.h>
#include <memory>
class Audio {
public:
    bool init();
    void shutdown();
    void playBgm(const std::string& name, int fadeMs, bool loop = true);
    void stopBgm(int fadeMs);
    double bgmPos() const;                                // seconds into the current track (music gallery)
    double bgmLen() const;
    void seekBgm(double sec);
    bool bgmPlaying() const;
    bool bgmPaused() const;
    double seLen(const std::string& name);
    void pauseBgm(); void resumeBgm();
    void xchgBgm(const std::string& name, int timeMs, int overlapMs = -1);   // crossfade: both tracks audible during the change
    void tick(float dt);
    bool playFile(const std::string& vfsPath);           // one-shot music from a plain vfs file (movie soundtrack)
    void playVoice(const std::string& name);
    std::function<float(const std::string&)> voiceGain;   // per-character volume (config), by voice file name
    void stopVoice();
    bool voicePlaying() const;
    void playSe(const std::string& name, bool loop, int fadeMs, float vol = 1.f);
    void playSys(const std::string& name);              // menu sounds at the system volume
    void stopSe(const std::string& name, int fadeMs);   // "" = all
    void stopAll();
    void stopAllButBgm();                                 // voice + SE (rewind: the music keeps playing)
    float bgmVol = 0.7f, seVol = 0.8f, voiceVol = 1.0f, sysVol = 0.8f, duck = 1.0f;
    void applyVolumes();                                  // live update after a config change / ducking
    std::string currentBgm;
private:
    Mix_Chunk* chunk(const std::string& name);
    bool ok = false;
    Mix_Music* music = nullptr; Bytes musicData, b2;
    Mix_Chunk* xf = nullptr; Bytes xfData; std::string xfName; float xfT = 0, xfDur = 0, xfDelay = 0; int xfFade = 0;
    void xfCancel();
    std::string pendBgm; float pendT = 0; int pendFade = 0;   // Vita xchgbgm: next track after the fade-out
    std::unordered_map<std::string, std::pair<Bytes, Mix_Chunk*>> chunks;
    std::unordered_map<std::string, int> loops;   // se name -> channel
    Mix_Chunk* voice = nullptr; Bytes voiceData;
};
extern Audio g_audio;
// strip "FCD\0" container -> ogg
bool loadFcd(const std::string& name, Bytes& out);
bool decodeFcd(Bytes& in, Bytes& out);                   // FCD container -> ogg (passes plain ogg through)
