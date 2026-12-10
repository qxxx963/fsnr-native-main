// iOS FHA experimental bootstrap. Never enters FSN's Game class.
#include "fha_probe.h"
#include "fha_report_zip.h"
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
extern "C" void fha_ios_begin_report_share(const char*);
extern "C" int fha_ios_report_share_status(void);
extern "C" char* fha_ios_report_share_error(void);

static int dialog(const std::string& title,const std::string& text,int flags,
                  const SDL_MessageBoxButtonData* buttons,int count) {
    SDL_MessageBoxData box={static_cast<Uint32>(flags),g_gfx.win,title.c_str(),text.c_str(),count,buttons,nullptr};
    int selected=-1;
    return SDL_ShowMessageBox(&box,&selected)==0?selected:-1;
}
static void msg(const std::string& text,int flags=SDL_MESSAGEBOX_INFORMATION) {
    const SDL_MessageBoxButtonData button={SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT|SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"确定"};
    dialog("SmashPlayer FHA - 资源检测",text,flags,&button,1);
}
static void pump() {SDL_PumpEvents();fsnr_ios_pump_runloop();SDL_Delay(16);}
static bool reportsReady(const std::string& dir) {
    return access((dir+"/fha-probe.txt").c_str(),R_OK)==0 && access((dir+"/fha-inventory.tsv").c_str(),R_OK)==0;
}
static void exportReports(const std::string& dir) {
    const std::string zip=dir+"/FHA-检测报告.zip";
    std::string error;
    if(!fha_report_zip::create(dir,zip,error)) {msg(error,SDL_MESSAGEBOX_ERROR);return;}
    fha_ios_begin_report_share(zip.c_str());
    int status;
    while((status=fha_ios_report_share_status())==0) pump();
    if(status==-2) {
        char* e=fha_ios_report_share_error();
        std::string detail=e?e:"无法打开系统分享菜单"; std::free(e);
        msg(detail+"\n压缩包已保存在“文件”App 的 SmashPlayer FHA/fha 中。",SDL_MESSAGEBOX_ERROR);
    }
    // Cancelling the system share returns to the original dialog. No success is
    // claimed merely because the share sheet was presented.
}
static void reportDialog(const std::string& dir,const std::string& text,int flags) {
    const SDL_MessageBoxButtonData buttons[]={{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,3,"一键导出报告"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"确定"}};
    while(dialog("SmashPlayer FHA - 资源检测",text,flags,buttons,2)==3) exportReports(dir);
}
static bool importFolder(const std::string& dir) {
    fsnr_ios_begin_import(dir.c_str()); int s;
    while((s=fsnr_ios_import_status())==0) pump();
    if(s==1) return true;
    if(s!=-1) {char* e=fsnr_ios_import_error();msg(e?e:"导入失败",SDL_MESSAGEBOX_ERROR);std::free(e);}
    return false;
}
int main(int,char**) {
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)!=0) return 1;
    SDL_SetHint(SDL_HINT_ORIENTATIONS,"LandscapeLeft LandscapeRight");
    if(!g_gfx.init()) {msg(std::string("图形初始化失败：")+SDL_GetError(),SDL_MESSAGEBOX_ERROR);return 1;}
    char* p=fsnr_ios_documents_path();std::string dir=p?p:"";std::free(p);
    if(dir.empty()){msg("无法获取应用的文稿目录",SDL_MESSAGEBOX_ERROR);return 1;}
    dir+="/fha";mkdir(dir.c_str(),0755);
    auto ready=[&](){return access((dir+"/hollow-win64vc14-release.exe").c_str(),R_OK)==0&&access((dir+"/boot.dat").c_str(),R_OK)==0&&access((dir+"/smashboot.dat").c_str(),R_OK)==0;};
    // Re-export saved reports without running a new scan or copying game data.
    while(ready()||reportsReady(dir)) {
        SDL_MessageBoxButtonData buttons[4]; int n=0;
        if(ready()) buttons[n++]={SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,1,"检测已有游戏数据"};
        buttons[n++]={0,2,"导入游戏文件夹"};
        if(reportsReady(dir)) buttons[n++]={0,3,"导出上次检测报告"};
        buttons[n++]={SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"取消"};
        int b=dialog("FHA 游戏资源检测","请选择操作",SDL_MESSAGEBOX_INFORMATION,buttons,n);
        if(b==3){exportReports(dir);continue;}
        if(b==1)break;
        if(b==2){if(!importFolder(dir))return 1;break;}
        return 0;
    }
    if(!ready()&&!importFolder(dir))return 1;
    FhaProbeResult r;std::string err;
    const bool ok=fhaProbe(dir,r,err);
    std::ofstream log(dir+"/fha-probe.txt");log<<"\xEF\xBB\xBF"<<r.report;log.close();
    std::ofstream inventory(dir+"/fha-inventory.tsv");inventory<<"\xEF\xBB\xBF"<<r.inventory;inventory.close();
    if(!log||!inventory){msg("无法保存检测报告到 Documents/fha，请检查剩余存储空间。",SDL_MESSAGEBOX_ERROR);return 1;}
    if(!ok){reportDialog(dir,err+"\n检测报告已保存，可一键导出。",SDL_MESSAGEBOX_ERROR);return 1;}
    auto tex=g_gfx.fromMemory(r.bootImage.data(),r.bootImage.size());
    if(!tex){reportDialog(dir,"FPD 资源检测通过，但图片解码失败。\n检测报告已保存，可一键导出。",SDL_MESSAGEBOX_ERROR);return 1;}
    g_gfx.beginFrame();g_gfx.clear(0,0,0,1);float sc=std::min(float(Gfx::W)/tex->w,float(Gfx::H)/tex->h);float w=tex->w*sc,h=tex->h*sc;g_gfx.draw(*tex,(Gfx::W-w)/2,(Gfx::H-h)/2,w,h);g_gfx.present();
    std::string summary="FHA 资源检测 v0.5：\n通过："+std::to_string(r.archives.size())+" 个资源包；跳过："+std::to_string(r.skippedArchives)+" 个；缺失："+std::to_string(r.missingArchives)+" 个。\n";
    summary+="已生成完整资源索引和标题布局结构诊断。点击“一键导出报告”，可将两份报告打包分享。\n显示的图片为原版启动警告，并非标题菜单。目前尚未实现 EPK 文本和剧情运行。";
    reportDialog(dir,summary,r.skippedArchives?SDL_MESSAGEBOX_WARNING:SDL_MESSAGEBOX_INFORMATION);
    bool quit=false;while(!quit){SDL_Event e;while(SDL_PollEvent(&e)){if(e.type==SDL_QUIT)quit=true;}SDL_Delay(30);}tex.reset();g_gfx.shutdown();SDL_Quit();return 0;
}
