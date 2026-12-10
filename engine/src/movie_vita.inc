// PS Vita: OP / logo movies through the hardware H.264 decoder (SceAvPlayer). tools/mkvita.py writes them
// as <data>/movie/<stem>.mp4 (960x540, no audio); the .fcd soundtrack still goes through the mixer.
#include <psp2/avplayer.h>
#include <psp2/sysmodule.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <malloc.h>
void vitaLogMemory(const char* tag);
#include <algorithm>
#include <cstring>

namespace {
void* avAlloc(void*, uint32_t align, uint32_t size) { return memalign(std::max<uint32_t>(align, 64), size); }
void avFree(void*, void* p) { free(p); }
// decoded frames + decoder memory: the codec engine opens this memory as a whole memblock
// (sceCodecEngineOpenUnmapMemBlock), so each allocation must be its own USER_MAIN_PHYCONT block of exactly the
// 1 MB-aligned size, at the block base (as in vitaGL's video_playback sample). A sub-allocation from a pool or
// a padded block fails with 0x80020001 "Vdec Codec Engine cannot be Opened".
struct Block { void* p; SceUID uid; };
std::vector<Block> g_blocks;
void* avAllocFrame(void*, uint32_t align, uint32_t size) {
    const uint32_t sz = (size + 0xFFFFF) & ~0xFFFFFu;          // block bases are 1 MB aligned, so any align <= 1 MB holds
    if (align > 0x100000) { LOGE("avplayer frame alloc %u: alignment %u not supported", size, align); return nullptr; }
    SceUID uid = sceKernelAllocMemBlock("fsnr_avframe", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, sz, nullptr);
    if (uid < 0) { LOGE("avplayer frame alloc %u: phycont 0x%08X", size, (unsigned)uid); return nullptr; }
    void* base = nullptr; sceKernelGetMemBlockBase(uid, &base);
    g_blocks.push_back({base, uid});
    LOGI("avplayer frame alloc %u (align %u): phycont block %u KB", size, align, sz >> 10);
    return base;
}
void freeBlock(const Block& b) { sceKernelFreeMemBlock(b.uid); }
void avFreeFrame(void*, void* p) {
    for (size_t i = 0; i < g_blocks.size(); i++) if (g_blocks[i].p == p) { freeBlock(g_blocks[i]); g_blocks.erase(g_blocks.begin() + i); return; }
}
void avEvent(void*, int32_t id, int32_t src, void*) { LOGI("avplayer event 0x%X (source %d)", (unsigned)id, (int)src); }
std::string baseName(const std::string& stem) { size_t s = stem.rfind('/'); return s == std::string::npos ? stem : stem.substr(s + 1); }
}

struct MovieImpl {
    SceAvPlayerHandle h = 0;
    bool hasAudio = false, got = false;
    int frames = 0; uint64_t t0 = 0; bool ended = false;
    SceAvPlayerFrameInfo fr{};
};

Movie::~Movie() { close(); }

bool Movie::open(const std::string& stem) {
    close();
    static bool loaded = false;
    if (!loaded) { sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER); loaded = true; }
    std::string path = g_vfs.root + "/movie/" + baseName(stem) + ".mp4";
    SceAvPlayerInitData init{};
    init.memoryReplacement.allocate = avAlloc; init.memoryReplacement.deallocate = avFree;
    init.memoryReplacement.allocateTexture = avAllocFrame; init.memoryReplacement.deallocateTexture = avFreeFrame;
    init.eventReplacement.eventCallback = avEvent;
    init.basePriority = 0xA0;
    init.numOutputVideoFrameBuffers = 4;   // vitaGL sample: >= 3 with double buffering
    init.autoStart = SCE_TRUE;
    auto* m = new MovieImpl;
    m->t0 = sceKernelGetProcessTimeWide();
    vitaLogMemory("movie open");
    m->h = sceAvPlayerInit(&init);
    // the handle is a pointer (often >= 0x80000000, i.e. negative as an int); SCE errors are 0x80xxxxxx
    auto isErr = [](int r) { return ((unsigned)r >> 24) == 0x80; };
    int src = 0;
    if (m->h == 0 || isErr(m->h) || (src = sceAvPlayerAddSource(m->h, path.c_str())) < 0) {
        LOGE("movie %s: cannot open (init 0x%08X, add source 0x%08X)", path.c_str(), (unsigned)m->h, (unsigned)src);
        if (m->h != 0 && !isErr(m->h)) sceAvPlayerClose(m->h);
        delete m; return false;
    }
    LOGI("movie %s (avplayer)", path.c_str());
    m->hasAudio = g_audio.playFile(stem + ".fcd");
    impl = m;
    return true;
}

bool Movie::update(float) {
    if (!impl) return false;
    SceAvPlayerFrameInfo f{};
    if (sceAvPlayerGetVideoData(impl->h, &f)) {
        if (!impl->frames++) LOGI("movie: first frame %ux%u after %llu ms", (unsigned)f.details.video.width, (unsigned)f.details.video.height,
                                  (unsigned long long)((sceKernelGetProcessTimeWide() - impl->t0) / 1000));
        impl->fr = f; impl->got = true;
    }
    SceAvPlayerFrameInfo a{};
    for (int i = 0; i < 16 && sceAvPlayerGetAudioData(impl->h, &a); i++) {}   // a file with an audio track: drain it (the soundtrack plays from the .fcd)
    bool active = sceAvPlayerIsActive(impl->h) == SCE_TRUE;
    if (!active && !impl->ended) impl->ended = true, LOGI("movie: ended after %d frames, %llu ms", impl->frames, (unsigned long long)((sceKernelGetProcessTimeWide() - impl->t0) / 1000));
    return active;
}

void Movie::draw() {
    const float W = (float)Gfx::W, H = (float)Gfx::H;
    g_gfx.fillRectF(0, 0, W, H, Rgba{0, 0, 0, 1});
    if (!impl || !impl->got || !impl->fr.pData) return;
    const int w = (int)impl->fr.details.video.width, h = (int)impl->fr.details.video.height;
    const int stride = (w + 15) & ~15, rows = (h + 15) & ~15;    // decoder buffers are macroblock aligned
    const int vis = h == 544 ? 540 : h;                           // mkvita encodes 960x540 (one padded macroblock row)
    const float s = std::min(W / w, H / vis), dw = w * s, dh = vis * s;
    g_gfx.drawNV12(impl->fr.pData, impl->fr.pData + (size_t)stride * rows, stride, rows, w, vis, SDL_FRect{(W - dw) / 2, (H - dh) / 2, dw, dh});
}

void Movie::close() {
    if (!impl) return;
    if (impl->hasAudio) g_audio.stopBgm(0);
    sceAvPlayerStop(impl->h);
    sceAvPlayerClose(impl->h);
    // AvPlayer does not always hand its frame buffers back through deallocateTexture: free what is left,
    // otherwise the next movie finds no phycont memory
    if (!g_blocks.empty()) LOGI("movie: freeing %d leftover frame blocks", (int)g_blocks.size());
    for (auto& b : g_blocks) freeBlock(b);
    g_blocks.clear();
    delete impl; impl = nullptr;
}

// gallery buttons: mkvita.py stores the PC's 20 s frame as <stem>.thumb.png (design size 1280x720)
TexPtr Movie::frameAt(const std::string& stem, float) { return g_gfx.vfsImage(stem + ".thumb.png"); }

