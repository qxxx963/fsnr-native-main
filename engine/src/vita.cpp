// PS Vita platform glue: clocks, memory budget, vitaGL start-up.
#ifdef __vita__
#include <psp2/power.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/modulemgr.h>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <vitaGL.h>
#include "util.h"

// newlib heap for the engine (pak index, decoded images before upload, audio). vitaGL takes the rest of
// the user budget for textures and render targets (see vitaGlInit).
extern "C" {
int _newlib_heap_size_user = 128 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 1 * 1024 * 1024;
}

void vitaPlatformInit() {
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
}

void vitaLogMemory(const char* when) {
    SceKernelFreeMemorySizeInfo m; memset(&m, 0, sizeof m); m.size = sizeof m;
    sceKernelGetFreeMemorySize(&m);
    struct mallinfo mi = mallinfo();       // newlib heap (_newlib_heap_size_user): in use / grown so far
    LOGI("mem %s: heap used %d KB of %d KB arena (max %d MB), free user %d KB, cdram %d KB, phycont %d KB", when,
         (int)(mi.uordblks >> 10), (int)(mi.arena >> 10), _newlib_heap_size_user >> 20,
         m.size_user >> 10, m.size_cdram >> 10, m.size_phycont >> 10);
}

bool vitaGlInit() {
    static bool done = false;
    if (done) return true;
    SceKernelSystemSwVersion sw; memset(&sw, 0, sizeof sw); sw.size = sizeof sw;
    sceKernelGetSystemSwVersion(&sw);
    LOGI("firmware %s", sw.versionString);
    bool shacc = false;
    for (const char* p : {"ur0:data/libshacccg.suprx", "ur0:data/external/libshacccg.suprx"})
        if (FILE* f = fopen(p, "rb")) { fclose(f); shacc = true; LOGI("shader compiler: %s", p); break; }
    if (!shacc) LOGE("libshacccg.suprx missing: put the decrypted shader compiler in ur0:data/ (the same file other vitaGL ports need)");
    vitaLogMemory("before vgl");
    // keep 16 MB of user RAM for thread stacks / modules and 24 MB of phycont for SceAvPlayer movie frames
    // (a 960x540 H.264 movie takes a 14 MB decoder block + 4 MB of output frames; 26 MB is free at boot)
    // the return value only says whether the resolution fell back to a smaller one; there is no failure result
    if (vglInitWithCustomThreshold(0, 960, 544, 16 * 1024 * 1024, 0, 24 * 1024 * 1024,
                                   0x8C6000 /* vitaGL SCE_KERNEL_MAX_MAIN_CDIALOG_MEM_SIZE: no common-dialog pool */,
                                   SCE_GXM_MULTISAMPLE_NONE))
        LOGI("vitaGL: display resolution fell back to the panel maximum");
    vitaLogMemory("after vgl");
    done = true;
    return true;
}
#endif
