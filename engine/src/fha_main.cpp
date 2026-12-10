// iOS FHA experimental bootstrap. Never enters FSN's Game class.
#include "fha_probe.h"
#include "gfx.h"
#include <SDL_main.h>
#include <SDL.h>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
extern "C" char* fsnr_ios_documents_path(void);
extern "C" void fsnr_ios_begin_import(const char*);
extern "C" int fsnr_ios_import_status(void);
extern "C" char* fsnr_ios_import_error(void);
extern "C" void fsnr_ios_pump_runloop(void);
static void msg(const std::string& text,int flags=SDL_MESSAGEBOX_INFORMATION) { SDL_ShowSimpleMessageBox(flags,"SmashPlayer FHA - FPD probe",text.c_str(),g_gfx.win); }
int main(int,char**) {
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)!=0) return 1;
    SDL_SetHint(SDL_HINT_ORIENTATIONS,"LandscapeLeft LandscapeRight");
    if(!g_gfx.init()) { msg(SDL_GetError(),SDL_MESSAGEBOX_ERROR); return 1; }
    char* p=fsnr_ios_documents_path(); std::string dir=p?p:""; std::free(p); if(dir.empty()) {msg("Documents directory unavailable",SDL_MESSAGEBOX_ERROR);return 1;} dir+="/fha"; mkdir(dir.c_str(),0755);
    auto ready=[&](){return access((dir+"/hollow-win64vc14-release.exe").c_str(),R_OK)==0&&access((dir+"/boot.dat").c_str(),R_OK)==0&&access((dir+"/smashboot.dat").c_str(),R_OK)==0;};
    // Explicit import on every launch, with option to reuse a prior import.
    if(ready()) { SDL_MessageBoxButtonData btns[]={{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,1,"Verify existing data"},{0,2,"Import folder"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"Cancel"}}; SDL_MessageBoxData box={SDL_MESSAGEBOX_INFORMATION,g_gfx.win,"FHA resource test","Choose an action",3,btns,nullptr}; int b=0; if(SDL_ShowMessageBox(&box,&b)!=0||b==0) return 0; if(b==2) { fsnr_ios_begin_import(dir.c_str()); int s; while((s=fsnr_ios_import_status())==0){SDL_PumpEvents();fsnr_ios_pump_runloop();SDL_Delay(16);} if(s!=1){if(s!=-1){char* e=fsnr_ios_import_error();msg(e?e:"Import failed",SDL_MESSAGEBOX_ERROR);std::free(e);}return 1;} } }
    else { fsnr_ios_begin_import(dir.c_str()); int s; while((s=fsnr_ios_import_status())==0){SDL_PumpEvents();fsnr_ios_pump_runloop();SDL_Delay(16);} if(s!=1){if(s!=-1){char* e=fsnr_ios_import_error();msg(e?e:"Import failed",SDL_MESSAGEBOX_ERROR);std::free(e);}return 1;} }
    FhaProbeResult r; std::string err;
    const bool ok=fhaProbe(dir,r,err);
    // Persist diagnostics even when a required resource is invalid.
    std::ofstream log(dir+"/fha-probe.txt"); log<<r.report; log.close();
    std::ofstream inventory(dir+"/fha-inventory.tsv"); inventory<<r.inventory; inventory.close();
    if(!log||!inventory){msg("Could not save diagnostic reports in Documents/fha. Check available storage.",SDL_MESSAGEBOX_ERROR);return 1;}
    if(!ok){msg(err+"\nSee fha-probe.txt in Files / SmashPlayer FHA / fha.",SDL_MESSAGEBOX_ERROR);return 1;}
    auto tex=g_gfx.fromMemory(r.bootImage.data(),r.bootImage.size()); if(!tex){msg("FPD passed, but image decoder failed",SDL_MESSAGEBOX_ERROR);return 1;}
    g_gfx.beginFrame();g_gfx.clear(0,0,0,1); float sc=std::min(float(Gfx::W)/tex->w,float(Gfx::H)/tex->h); float w=tex->w*sc,h=tex->h*sc; g_gfx.draw(*tex,(Gfx::W-w)/2,(Gfx::H-h)/2,w,h);g_gfx.present();
    std::string summary="FHA resource probe v0.2: "+std::to_string(r.archives.size())+" archives validated, "+std::to_string(r.skippedArchives)+" skipped, "+std::to_string(r.missingArchives)+" missing.\n";
    summary+="The image is the original boot warning, not the title menu.\nSee fha-probe.txt and fha-inventory.tsv in Files / SmashPlayer FHA / fha.\nEPK and gameplay are not implemented.";
    msg(summary,r.skippedArchives?SDL_MESSAGEBOX_WARNING:SDL_MESSAGEBOX_INFORMATION);
    bool quit=false; while(!quit){SDL_Event e; while(SDL_PollEvent(&e)){if(e.type==SDL_QUIT)quit=true;} SDL_Delay(30);} tex.reset();g_gfx.shutdown();SDL_Quit();return 0;
}
