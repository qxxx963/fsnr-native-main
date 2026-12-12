// iOS FHA experimental bootstrap. Never enters FSN's Game class.
#include "fha_probe.h"
#include "fha_report_zip.h"
#include "gfx.h"
#include "gut.h"
#include "text.h"
#include <SDL_main.h>
#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_mixer.h>
#include <cstdio>
#include <cctype>
#include <memory>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <map>
#include <random>
#include <iomanip>
#include <functional>
#include <cmath>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
bool fsnrMountFhaVfs(const std::string& gameDir,const uint8_t* fpdKey);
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
// This is a manually composed artwork preview, not the original GUTL layout.
static void fit(const Tex& tex,float x,float y,float w,float h) {
    float sc=std::min(w/tex.w,h/tex.h); float iw=tex.w*sc,ih=tex.h*sc;
    g_gfx.draw(tex,x+(w-iw)/2,y+(h-ih)/2,iw,ih);
}
// Save only the linear reader position, never claim compatibility with original saves.
static size_t savedPage(const std::string& dir,size_t count) {
    std::ifstream f(dir+"/fha-reader-v1.save");std::string version;size_t page=0;
    if(!(f>>version>>page)||version!="FHAREADER1"||page>=count)return 0;
    return page;
}
static bool savePage(const std::string& dir,size_t page) {
    auto path=dir+"/fha-reader-v1.save";auto tmp=path+".tmp";
    std::ofstream f(tmp);f<<"FHAREADER1 "<<page<<'\n';f.close();
    return bool(f)&&std::rename(tmp.c_str(),path.c_str())==0;
}
static TexPtr texture(const std::vector<uint8_t>& b) {return b.empty()?TexPtr{}:g_gfx.fromMemory(b.data(),b.size());}
using FontPtr=std::unique_ptr<TTF_Font,decltype(&TTF_CloseFont)>;
static FontPtr openFont(const std::vector<uint8_t>& data,int size) {
    FontPtr f(nullptr,TTF_CloseFont);
    if(!data.empty()&&TTF_WasInit())f.reset(TTF_OpenFontRW(SDL_RWFromConstMem(data.data(),int(data.size())),1,size));
    return f;
}
static TexPtr label(TTF_Font* f,const char* value) {
    if(!f)return {};SDL_Color c{255,255,255,255};auto surf=TTF_RenderUTF8_Blended(f,value,c);
    return surf?g_gfx.fromSurface(surf):TexPtr{};
}
static bool nextTap(float& x,float& y,bool& quit) {
    SDL_Event e;bool tapped=false;
    while(SDL_PollEvent(&e)) {
        if(e.type==SDL_QUIT)quit=true;
        if(e.type==SDL_KEYDOWN&&e.key.keysym.sym==SDLK_ESCAPE){x=-1;y=-1;tapped=true;}
        if(e.type==SDL_FINGERUP||(e.type==SDL_MOUSEBUTTONUP&&e.button.which!=SDL_TOUCH_MOUSEID)) {
            int w=0,h=0;SDL_GetWindowSize(g_gfx.win,&w,&h);
            float wx=e.type==SDL_FINGERUP?e.tfinger.x*w:float(e.button.x);
            float wy=e.type==SDL_FINGERUP?e.tfinger.y*h:float(e.button.y);
            g_gfx.windowToLogicalF(wx,wy,x,y);tapped=true;
        }
    }return tapped;
}
struct PreviewSound {
    bool opened=false, initialized=false;Mix_Chunk* click=nullptr;
    explicit PreviewSound(const FhaProbeResult& r) {
        if(SDL_InitSubSystem(SDL_INIT_AUDIO)!=0)return;
        Mix_Init(MIX_INIT_OGG);initialized=true;
        if(Mix_OpenAudio(48000,AUDIO_S16SYS,2,1024)!=0)return;opened=true;
        if(!r.clickOgg.empty())click=Mix_LoadWAV_RW(SDL_RWFromConstMem(r.clickOgg.data(),int(r.clickOgg.size())),1);
        if(click)Mix_VolumeChunk(click,48);
    }
    void play(){if(click)Mix_PlayChannel(-1,click,0);}
    ~PreviewSound(){if(opened)Mix_HaltChannel(-1);if(click)Mix_FreeChunk(click);if(opened)Mix_CloseAudio();if(initialized)Mix_Quit();}
};
// Linear reader, not a KAG VM. Text is resolved from the official ck EPK; KS is the fallback.
static bool openingReader(const FhaProbeResult& r,const std::string& dir,size_t page,PreviewSound& sound) {
    if(r.openingPages.empty()){msg("缺少开头 KS 剧本。请检查 pack00m.bin。");return false;}
    msg(std::string("开头剧情阅读测试：")+(r.openingChinese==r.openingMessages?"官方简体中文文本已全部匹配。":("官方中文匹配 "+std::to_string(r.openingChinese)+"/"+std::to_string(r.openingMessages)+" 段，缺少的文本使用日文原文。"))+"\n暂不执行剧情特效、语音或分支。点击右侧下一页，左侧上一页，顶部返回标题。阅读进度自动保存。");
    auto font=openFont(r.openingChinese?r.uiFont:r.readerFont,44);
    if(!font)font=openFont(r.openingChinese?r.readerFont:r.uiFont,44);
    auto ui=openFont(r.uiFont,42);
    auto back=label(ui.get(),"返回标题"),prev=label(ui.get(),"上一页"),next=label(ui.get(),"下一页");
    auto makeText=[&](const std::string& value,Uint32 wrap)->TexPtr {
        if(!font)return {};SDL_Color white{242,242,246,255};
        auto surf=TTF_RenderUTF8_Blended_Wrapped(font.get(),value.c_str(),white,wrap);
        return surf?g_gfx.fromSurface(surf):TexPtr{};
    };
    bool quit=false,done=false;size_t last=static_cast<size_t>(-1);TexPtr text,heading;
    while(!done&&!quit){
        if(page!=last){last=page;text=makeText(r.openingPages[page],1570);heading=makeText(std::to_string(page+1)+" / "+std::to_string(r.openingPages.size()),500);savePage(dir,page);}
        if(!text){ // UIKit/SDL native message fallback if the original font cannot be opened.
            SDL_MessageBoxButtonData b[]={{0,1,"上一页"},{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,2,"下一页"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回标题"}};
            int v=dialog(r.openingChinese==r.openingMessages?"开头剧情（官方简体中文）":r.openingChinese?"开头剧情（中日混合）":"开头剧情（日文原文）",r.openingPages[page],SDL_MESSAGEBOX_INFORMATION,b,3);
            if(v==1&&page) --page;else if(v==2&&page+1<r.openingPages.size())++page;else if(v==2){msg("已读完当前测试剧本，后续剧情流程尚未实现。");done=true;}else if(v!=1)done=true;
            continue;
        }
        g_gfx.beginFrame();g_gfx.clear(.045f,.05f,.075f,1);
        g_gfx.fillRectF(0,0,Gfx::W,120,{.14f,.16f,.22f,1});
        if(heading)fit(*heading,710,15,500,90);if(back)fit(*back,55,15,250,90);
        fit(*text,135,155,1650,760);
        g_gfx.fillRectF(0,960,940,120,{.15f,.18f,.26f,1});g_gfx.fillRectF(980,960,940,120,{.20f,.24f,.34f,1});
        if(prev)fit(*prev,300,977,340,85);if(next)fit(*next,1280,977,340,85);
        g_gfx.present();float x=0,y=0;
        if(nextTap(x,y,quit)){sound.play();if(y<120||x<0){done=true;}else if(x<960){if(page)--page;}else if(page+1<r.openingPages.size())++page;else{msg("已读完当前测试剧本，后续剧情流程尚未实现。");done=true;}}
        pump();
    }
    return quit;
}
static bool mapPreview(const FhaProbeResult& r) {
    auto map=texture(r.mapImage);if(!map){msg("地图素材缺失或无法解码。");return false;}
    msg("原版冬木地图素材预览：尚未实现地图事件、地点选择或四日循环。点击地图返回。");
    bool quit=false;for(;;){g_gfx.beginFrame();g_gfx.clear(0,0,0,1);fit(*map,0,0,Gfx::W,Gfx::H);g_gfx.present();float x=0,y=0;if(nextTap(x,y,quit)||quit)return quit;pump();}
}
// Experimental message-driven scene renderer. The real FCF unlock conditions,
// animation tracks and full KAG control flow are deliberately not simulated.
struct SceneAudio {
    FhaRuntime& runtime; bool opened; std::ostream& log;
    Mix_Music* music=nullptr; std::vector<uint8_t> musicData;
    std::string playing,ambience; Mix_Chunk* ambient=nullptr;Mix_Chunk* voice=nullptr;std::vector<Mix_Chunk*> effects;
    SceneAudio(FhaRuntime& r,bool ok,std::ostream& l):runtime(r),opened(ok),log(l){if(opened)Mix_AllocateChannels(16);}
    void stopMusic(){if(!opened)return;Mix_HaltMusic();if(music)Mix_FreeMusic(music);music=nullptr;musicData.clear();}
    Mix_Chunk* chunk(const std::string& name){std::vector<uint8_t> d;std::string error;if(!fhaLoadAsset(runtime,name,true,d,error)){log<<"音频："<<error<<'\n';return nullptr;}auto p=Mix_LoadWAV_RW(SDL_RWFromConstMem(d.data(),int(d.size())),1);if(!p)log<<"音频解码失败："<<name<<'\n';return p;}
    void update(const FhaFrame& f){if(!opened)return;
        Mix_HaltChannel(0);if(voice)Mix_FreeChunk(voice);voice=nullptr;
        for(int ch=2;ch<16;++ch)Mix_HaltChannel(ch);for(auto* p:effects)Mix_FreeChunk(p);effects.clear();
        if(f.bgm!=playing){stopMusic();playing=f.bgm;if(!playing.empty()){std::string e;if(fhaLoadAsset(runtime,playing,true,musicData,e)){music=Mix_LoadMUS_RW(SDL_RWFromConstMem(musicData.data(),int(musicData.size())),1);if(music){Mix_VolumeMusic(42);if(Mix_PlayMusic(music,f.bgmLoop?-1:0)!=0)log<<"BGM播放失败："<<playing<<'\n';}else log<<"BGM解码失败："<<playing<<'\n';}else log<<"BGM："<<e<<'\n';}}
        if(music)Mix_VolumeMusic(f.bgmVolume*42/100);
        if(f.ambient!=ambience){Mix_HaltChannel(1);if(ambient)Mix_FreeChunk(ambient);ambient=nullptr;ambience=f.ambient;if(!ambience.empty()&&(ambient=chunk(ambience))){Mix_VolumeChunk(ambient,38);Mix_PlayChannel(1,ambient,-1);}}
        if(ambient)Mix_VolumeChunk(ambient,f.ambientVolume*38/100);
        if(!f.voice.empty()&&(voice=chunk(f.voice))){Mix_VolumeChunk(voice,90);Mix_PlayChannel(0,voice,0);}
        for(size_t i=0;i<std::min<size_t>(f.sounds.size(),14);++i)if(auto* p=chunk(f.sounds[i].asset)){effects.push_back(p);Mix_VolumeChunk(p,f.sounds[i].volume*70/100);Mix_PlayChannel(int(i)+2,p,0);}
    }
    ~SceneAudio(){if(!opened)return;stopMusic();Mix_HaltChannel(-1);if(ambient)Mix_FreeChunk(ambient);if(voice)Mix_FreeChunk(voice);for(auto* p:effects)Mix_FreeChunk(p);}
};
struct ScenePosition {std::string path="root/data/kag/真・冒頭-01.ks";size_t frame=0;int day=1,location=0;};
static bool saveScenePosition(const std::string& dir,const ScenePosition& pos,bool graph=false){auto path=dir+(graph?"/fha-graph-scene-v1.save":"/fha-scene-v1.save"),tmp=path+".tmp";std::ofstream f(tmp);f<<"FHASCENE1\n"<<pos.day<<' '<<pos.location<<' '<<pos.frame<<'\n'<<pos.path<<'\n';f.close();return bool(f)&&std::rename(tmp.c_str(),path.c_str())==0;}
static ScenePosition readScenePosition(const std::string& dir,bool graph=false){ScenePosition p;std::ifstream f(dir+(graph?"/fha-graph-scene-v1.save":"/fha-scene-v1.save"));std::string version,path;int day,location;size_t frame;if(std::getline(f,version)&&version=="FHASCENE1"&&(f>>day>>location>>frame)){f.ignore(4096,'\n');if(std::getline(f,path)&&day>=1&&day<=4&&location>=0&&location<=3&&path.rfind("root/data/kag/",0)==0){p={path,frame,day,location};}}return p;}
// Wrap at UTF-8 character boundaries with SDL_ttf's actual glyph advances.
// This is a page preview; original punctuation/ruby/timeline rules are not yet implemented.
static std::vector<std::string> wrapPage(TTF_Font* font,const std::string& text,int width){
    std::vector<std::string> lines;std::string line;
    for(size_t i=0;i<text.size();){size_t j=i+1;while(j<text.size()&&(static_cast<unsigned char>(text[j])&0xc0)==0x80)++j;
        auto c=text.substr(i,j-i);i=j;if(c=="\r")continue;if(c=="\n"){lines.push_back(line);line.clear();continue;}
        auto candidate=line+c;int w=0,h=0;
        if(!line.empty()&&TTF_SizeUTF8(font,candidate.c_str(),&w,&h)==0&&w>width){lines.push_back(line);line=c;}else line=std::move(candidate);
    }lines.push_back(line);return lines;
}
struct PageLine {TexPtr text,outline;};
static std::vector<PageLine> makePage(TTF_Font* font,TTF_Font* edge,const std::string& text,const FhaTextLayout& cfg){
    auto lines=wrapPage(font,text,cfg.width);std::vector<PageLine> out;
    // Show the latest text when an unsupported script produces an overfull page.
    size_t start=lines.size()>size_t(cfg.maxLines)?lines.size()-size_t(cfg.maxLines):0;
    for(size_t i=start;i<lines.size();++i){PageLine l;if(!lines[i].empty()){
        l.text=label(font,lines[i].c_str());if(edge){SDL_Color dark{0,0,0,255};auto surf=TTF_RenderUTF8_Blended(edge,lines[i].c_str(),dark);if(surf)l.outline=g_gfx.fromSurface(surf);}}
        out.push_back(std::move(l));}return out;
}
static bool scenePlayer(const FhaProbeResult& r,FhaRuntime& runtime,const std::string& dir,ScenePosition pos,PreviewSound& sound,bool& completed,bool graph=false,const std::function<bool(size_t)>& checkpoint={}){
    completed=false;FhaScene scene;std::string error;if(!fhaLoadScene(runtime,pos.path,scene,error)){msg(error,SDL_MESSAGEBOX_ERROR);return false;}pos.frame=std::min(pos.frame,scene.frames.size()-1);
    std::ofstream log(dir+"/fha-probe.txt",std::ios::app);log<<"\n剧情演出测试："<<pos.path<<"；文本="<<scene.frames.size()<<"；中文="<<scene.matched<<"；日文回退="<<scene.fallback<<"；指令="<<scene.commands<<"；返回标记="<<(scene.ended?"存在":"无")<<'\n';for(auto& kv:scene.unsupported)log<<"未模拟指令 "<<kv.first<<"："<<kv.second<<'\n';log.flush();
    const auto& cfg=r.textLayout;auto font=openFont(r.uiFont,cfg.valid&&r.originalTextEnabled?cfg.size:44);
    bool originalText=cfg.valid&&r.originalTextEnabled&&bool(font);if(!font)font=openFont(r.readerFont,44);
    auto edge=openFont(r.uiFont,originalText?cfg.size:44);if(edge)TTF_SetFontOutline(edge.get(),2);
    auto ui=openFont(r.uiFont,36);std::vector<PageLine> pageLines;
    auto back=label(ui.get(),"返回"),prev=label(ui.get(),"上一段"),next=label(ui.get(),"下一段");
    SceneAudio audio(runtime,sound.opened,log);std::map<std::string,TexPtr> images;
    auto getImage=[&](const std::string& name)->TexPtr{if(name.empty()||name=="black"||name=="white")return {};auto it=images.find(name);if(it!=images.end())return it->second;std::vector<uint8_t> data;std::string e;TexPtr t;if(fhaLoadAsset(runtime,name,false,data,e))t=texture(data);else log<<"图像："<<e<<'\n';if(images.size()>=20)images.clear();images[name]=t;return t;};
    bool quit=false,done=false;size_t last=size_t(-1);TexPtr text,heading,oldTarget;Uint32 started=0;bool skipVisual=false, targetAttempted=false;
    std::map<std::string,TexPtr> active;const FhaVisualStep* activeStep=nullptr;bool activeReady=false;
    auto prepare=[&](const FhaVisualState& state){auto add=[&](const std::string& name){if(!name.empty()&&!active.count(name))active[name]=getImage(name);};add(state.background);for(auto& l:state.layers)add(l.asset);};
    auto cached=[&](const std::string& name)->TexPtr{auto it=active.find(name);return it==active.end()?TexPtr{}:it->second;};
    auto drawState=[&](const FhaVisualState& a,const FhaVisualState* b,float t,float ox=0,float oy=0){
        auto mix=[&](float x,float y){return x+(y-x)*t;};float c=a.background=="white"?1.f:0.f;g_gfx.clear(c,c,c,1);auto bg=cached(a.background);
        if(bg){float z=b?mix(a.bgScale,b->bgScale):a.bgScale,px=b?mix(a.bgX,b->bgX):a.bgX,py=b?mix(a.bgY,b->bgY):a.bgY;float sc=std::min(float(Gfx::W)/bg->w,float(Gfx::H)/bg->h);float w=bg->w*sc,h=bg->h*sc;g_gfx.draw(*bg,px+((Gfx::W-w)/2-px)*z+ox,py+((Gfx::H-h)/2-py)*z+oy,w*z,h*z);}
        for(auto& l:a.layers){const FhaLayer* dest=nullptr;if(b){auto it=std::find_if(b->layers.begin(),b->layers.end(),[&](const FhaLayer& r){return r.slot==l.slot&&r.asset==l.asset;});if(it!=b->layers.end())dest=&*it;}
            if(l.asset=="white"||l.asset=="black"){float v=l.asset=="white"?1.f:0.f;g_gfx.fillRectF(0,0,Gfx::W,Gfx::H,{v,v,v,dest?mix(l.alpha,dest->alpha):l.alpha});continue;}
            auto tex=cached(l.asset);if(!tex)continue;auto pose=fhaLayerPose(l,tex->w,tex->h);if(dest)pose=fhaMixPose(pose,fhaLayerPose(*dest,tex->w,tex->h),t);if(l.slot==400001){pose.x=pose.y=0;pose.w=Gfx::W;pose.h=Gfx::H;}
            g_gfx.drawEx(*tex,nullptr,SDL_FRect{pose.x+ox,pose.y+oy,pose.w,pose.h},Rgba{1,1,1,pose.alpha},Blend::Alpha,l.flipX,l.flipY,pose.rotation*3.14159265f/180.f,pose.cx+ox,pose.cy+oy);
        }
    };
    while(!done&&!quit){const auto& f=scene.frames[pos.frame];if(last!=pos.frame){skipVisual=(last==size_t(-1)?pos.frame!=0:pos.frame!=last+1);last=pos.frame;activeReady=false;active.clear();if(checkpoint?!checkpoint(pos.frame):!saveScenePosition(dir,pos,graph)){msg("无法保存当前剧情进度，已暂停。",SDL_MESSAGEBOX_ERROR);return false;}text={};pageLines.clear();if(originalText){pageLines=makePage(font.get(),edge.get(),fhaPageText(scene,pos.frame),cfg);}if(font&&!originalText){SDL_Color white{242,242,246,255};auto surf=TTF_RenderUTF8_Blended_Wrapped(font.get(),f.text.c_str(),white,1680);if(surf)text=g_gfx.fromSurface(surf);}heading=label(ui.get(),(std::to_string(pos.frame+1)+" / "+std::to_string(scene.frames.size())).c_str());audio.update(f);started=SDL_GetTicks();log<<"剧情帧 "<<pos.frame<<"；脚本行="<<f.scriptLine<<"；背景="<<f.background<<"；图层="<<f.layers.size()<<'\n';for(auto& tr:f.visualTrace)log<<"  指令 "<<tr<<'\n';for(auto& l:f.layers)log<<"  slot="<<l.slot<<" z="<<l.index<<" pos="<<l.position<<" asset="<<l.asset<<" xy="<<l.explicitX<<":"<<l.x<<","<<l.explicitY<<":"<<l.y<<" alpha="<<l.alpha<<" mag="<<l.scale<<" deg="<<l.rotation<<'\n';log<<"  动画步骤="<<f.timeline.size()<<"；恢复静态="<<skipVisual<<'\n';for(auto& step:f.timeline)log<<"  动画 kind="<<step.kind<<" ms="<<step.ms<<" keys="<<step.keys.size()<<" rule="<<step.rule<<'\n';log.flush();}
        if((!originalText&&!text)||(originalText&&std::none_of(pageLines.begin(),pageLines.end(),[](const PageLine& l){return bool(l.text);} ))){SDL_MessageBoxButtonData b[]={{0,1,"上一段"},{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,2,"下一段"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回"}};int v=dialog("剧情演出测试",f.text,SDL_MESSAGEBOX_INFORMATION,b,3);if(v==1){if(pos.frame)--pos.frame;}else if(v==2){if(pos.frame+1<scene.frames.size())++pos.frame;else{completed=true;done=true;}}else done=true;continue;}
        auto elapsed=SDL_GetTicks()-started;auto sample=skipVisual?FhaVisualSample{}:fhaSampleVisual(f.timeline,elapsed);
        FhaVisualState finalState{f.background,f.layers,f.bgScale,f.bgX,f.bgY};
        if(!activeReady||activeStep!=sample.step){auto loadStarted=SDL_GetTicks();active.clear();activeStep=sample.step;activeReady=true;if(sample.step){for(auto& key:sample.step->keys)prepare(key);if(!sample.step->rule.empty()){auto rule=getImage(sample.step->rule);active[sample.step->rule]=rule;if(!rule)log<<"  转场遮罩未加载，使用交叉淡入淡出："<<sample.step->rule<<'\n';}}else prepare(finalState);started+=SDL_GetTicks()-loadStarted;}
        g_gfx.beginFrame();
        if(!sample.step)drawState(finalState,nullptr,0);
        else {auto& step=*sample.step;auto& a=step.keys[sample.key];auto& b=step.keys[std::min(sample.key+1,step.keys.size()-1)];
            if(step.kind==FhaVisualStep::Motion)drawState(a,&b,sample.t);
            else if(step.kind==FhaVisualStep::Shake){float decay=1-sample.progress,phase=sample.progress*step.ms*.055f;drawState(a,nullptr,0,std::sin(phase)*step.shakeX*decay,std::cos(phase*1.31f)*step.shakeY*decay);}
            else if(step.kind==FhaVisualStep::Crossfade){if(!targetAttempted){targetAttempted=true;oldTarget=g_gfx.makeTarget();if(!oldTarget)log<<"  转场离屏缓冲创建失败，直接显示目标画面\n";}if(oldTarget){g_gfx.setTarget(oldTarget);drawState(a,nullptr,0);g_gfx.setTarget(nullptr);drawState(b,nullptr,0);auto rule=cached(step.rule);if(rule)g_gfx.drawRule(*oldTarget,*rule,SDL_FRect{0,0,float(Gfx::W),float(Gfx::H)},sample.t*(1+step.vague),step.vague,1);else g_gfx.draw(*oldTarget,0,0,Gfx::W,Gfx::H,1-sample.t);}else drawState(b,nullptr,0);}
            else drawState(a,nullptr,0);
        }
        if(sample.step){ // The next message is shown only once its serial visual timeline finishes.
            g_gfx.fillRectF(1690,20,210,65,{0,0,0,.50f});if(back)fit(*back,1700,23,190,58);
        }else if(originalText){
            // Resource-defined full-screen text area; keep a small, clearly separate
            // navigation control outside the text area. No original GUTL button claim.
            SDL_Rect clip{cfg.left,cfg.top,cfg.width,cfg.maxLines*cfg.lineHeight};g_gfx.clip(&clip);
            for(size_t i=0;i<pageLines.size();++i){auto& l=pageLines[i];float y=cfg.top+float(i*cfg.lineHeight);if(l.outline)g_gfx.draw(*l.outline,cfg.left-2,y-2,l.outline->w,l.outline->h);if(l.text)g_gfx.draw(*l.text,cfg.left,y,l.text->w,l.text->h);}
            g_gfx.clip(nullptr);g_gfx.fillRectF(1690,20,210,65,{0,0,0,.50f});if(back)fit(*back,1700,23,190,58);
        }else{
            g_gfx.fillRectF(30,25,250,85,{0,0,0,.65f});if(back)fit(*back,45,30,220,70);g_gfx.fillRectF(710,25,500,85,{0,0,0,.65f});if(heading)fit(*heading,730,30,460,70);
            g_gfx.fillRectF(60,680,1800,350,{.03f,.04f,.08f,.86f});fit(*text,120,705,1680,235);if(prev)fit(*prev,140,950,250,60);if(next)fit(*next,1530,950,250,60);
        }g_gfx.present();
        float x=0,y=0;if(nextTap(x,y,quit)){if(x<0||((originalText||sample.step)?(x>=1690&&y>=0&&y<=85):y<120)){done=true;}else if(sample.step){skipVisual=true;}else if(y>940&&x<(originalText?300:960)){if(pos.frame)--pos.frame;}else{if(pos.frame+1<scene.frames.size())++pos.frame;else{completed=true;done=true;}}}pump();
    }return quit;
}
// Sandbox day/location selector. It reads real scene files but does not claim
// the original FCF flags, unlock order or day/night events are implemented.
static bool dayExplorer(const FhaProbeResult& r,FhaRuntime& runtime,const std::string& dir,PreviewSound& sound){
    int day=1;auto map=texture(r.mapImage);auto ui=openFont(r.uiFont,44);bool quit=false;size_t completedCount=0;
    const char* places[]={"卫宫邸","学校","街道","柳洞寺"};
    for(;;){if(map){g_gfx.beginFrame();g_gfx.clear(0,0,0,1);fit(*map,0,0,Gfx::W,Gfx::H);g_gfx.present();}
        SDL_MessageBoxButtonData b[]={{0,1,places[0]},{0,2,places[1]},{0,3,places[2]},{0,4,places[3]},{0,5,"选择日期"},{0,6,"进入下一天"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回标题"}};
        int v=dialog("四日地图测试 · 第"+std::to_string(day)+"天","自由选择真实剧本进行演出测试。已读完 "+std::to_string(completedCount)+" 个场景；不执行原版事件解锁条件。",SDL_MESSAGEBOX_INFORMATION,b,7);if(v<=0)return quit;if(v==6){day=day%4+1;continue;}if(v==5){SDL_MessageBoxButtonData ds[]={{0,1,"第1天"},{0,2,"第2天"},{0,3,"第3天"},{0,4,"第4天"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"取消"}};int d=dialog("选择测试日期","四日循环仅为测试导航。",SDL_MESSAGEBOX_INFORMATION,ds,5);if(d>=1&&d<=4)day=d;continue;}if(v>4)continue;
        auto paths=fhaScenes(runtime,day,v-1);if(paths.empty()){msg("该地点没有找到剧本。");continue;}size_t start=0;bool picking=true;while(picking){std::vector<std::string> labels;size_t count=std::min<size_t>(5,paths.size()-start);labels.reserve(count);for(size_t i=0;i<count;++i){auto p=paths[start+i];labels.push_back(p.substr(p.rfind('/')+1));}std::vector<SDL_MessageBoxButtonData> buttons;for(size_t i=0;i<count;++i)buttons.push_back({0,int(i+1),labels[i].c_str()});if(start)buttons.push_back({0,101,"上一组"});if(start+count<paths.size())buttons.push_back({0,102,"下一组"});buttons.push_back({SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回地点"});int choice=dialog(places[v-1],"选择原始剧本编号（非原版剧情顺序）",SDL_MESSAGEBOX_INFORMATION,buttons.data(),int(buttons.size()));if(choice==101){start-=5;continue;}if(choice==102){start+=5;continue;}if(choice<=0||size_t(choice)>count)break;bool complete=false;ScenePosition p{paths[start+choice-1],0,day,v-1};quit=scenePlayer(r,runtime,dir,p,sound,complete);if(quit)return true;if(complete){++completedCount;msg("本次场景测试完成。可选择其他地点或进入下一天。");}picking=false;}
    }
}
// Graph save is independent from FSN/original saves and the free scene browser.
struct FlowPosition {std::string path="root/data/kag/真・冒頭.fcf";int node=1;bool read=false;size_t visits=0;FhaFlags flags;size_t frame=0;};
static bool saveFlow(const std::string& dir,const FlowPosition& p,bool sandbox=false){
    auto path=dir+(sandbox?"/fha-flow-sandbox.save":"/fha-flow-v1.save"),tmp=path+".tmp";std::ofstream f(tmp);f<<"FHAFLOW3\n"<<p.node<<' '<<p.read<<' '<<p.visits<<' '<<p.frame<<'\n'<<p.path<<'\n'<<p.flags.size()<<'\n';for(auto& kv:p.flags)f<<std::quoted(kv.first)<<' '<<kv.second<<'\n';f.close();return bool(f)&&std::rename(tmp.c_str(),path.c_str())==0;
}
static bool readFlow(const std::string& dir,FlowPosition& p,bool sandbox=false){
    std::ifstream f(dir+(sandbox?"/fha-flow-sandbox.save":"/fha-flow-v1.save"));std::string v,path;int node,read;size_t visits,frame=0;
    if(!std::getline(f,v)||(v!="FHAFLOW2"&&v!="FHAFLOW3")||!(f>>node>>read>>visits)||node<0||(read!=0&&read!=1))return false;
    if(v=="FHAFLOW3"&&(!(f>>frame)||frame>1000000))return false;
    f.ignore(4096,'\n');if(!std::getline(f,path)||path.rfind("root/data/kag/",0)!=0||path.size()>=300||path.size()<=4||path.substr(path.size()-4)!=".fcf")return false;
    size_t count=0;if(!(f>>count)||count>10000)return false;FhaFlags flags;
    for(size_t i=0;i<count;++i){std::string key;int val;if(!(f>>std::quoted(key)>>val)||key.size()>1024)return false;flags[key]=val;}
    // Migrate the old separate cursor only if it belongs to this scene.
    if(v=="FHAFLOW2"&&!read&&!sandbox){auto old=readScenePosition(dir,true);std::ostringstream name;name<<path.substr(0,path.size()-4)<<'-'<<std::setw(2)<<std::setfill('0')<<node<<".ks";if(old.path==name.str())frame=old.frame;}
    p={path,node,read!=0,visits,std::move(flags),frame};return true;
}
static int choosePaged(const std::string& title,const std::string& detail,const std::vector<std::string>& labels){size_t start=0;while(start<labels.size()){size_t n=std::min<size_t>(5,labels.size()-start);std::vector<SDL_MessageBoxButtonData> b;for(size_t i=0;i<n;++i)b.push_back({0,int(i+1),labels[start+i].c_str()});if(start)b.push_back({0,101,"上一组"});if(start+n<labels.size())b.push_back({0,102,"下一组"});b.push_back({SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回"});int v=dialog(title,detail,SDL_MESSAGEBOX_INFORMATION,b.data(),int(b.size()));if(v==101){start-=5;continue;}if(v==102){start+=5;continue;}return v>0&&size_t(v)<=n?int(start+v-1):-1;}return -1;}
static bool graphPlayer(const FhaProbeResult& r,FhaRuntime& runtime,const std::string& dir,PreviewSound& sound,FlowPosition pos,bool resume,bool sandbox=false){
    auto map=texture(r.mapImage);std::ofstream log(dir+"/fha-probe.txt",std::ios::app);FhaFlow graph;std::string error;size_t autoSteps=0;
    if(!resume&&!saveFlow(dir,pos,sandbox)){msg("无法保存流程位置。",SDL_MESSAGEBOX_ERROR);return false;}
    for(;;){if(graph.path!=pos.path){if(!fhaLoadFlow(runtime,pos.path,graph,error)){reportDialog(dir,error,SDL_MESSAGEBOX_ERROR);return false;}}
        auto it=graph.nodes.find(pos.node);if(it==graph.nodes.end()){reportDialog(dir,"流程目标节点不存在，已保留当前位置。",SDL_MESSAGEBOX_ERROR);return false;}const auto& n=it->second;
        std::string title=n.label.empty()?graph.title:n.label;std::string detail=graph.title+" · 节点 "+std::to_string(n.id)+" · 已阅读场景 "+std::to_string(pos.visits)+"\n"+(sandbox?"独立测试（不影响主线存档）":"主线兼容模式（FSN 条件规则试算，未完整验证 FHA）");
        log<<"流程节点："<<graph.path<<" #"<<n.id<<" "<<n.type<<"；连接="<<n.edges.size()<<'\n';log.flush();
        if(n.type=="SCENE"&&n.hasScript&&!pos.read){ScenePosition sp;sp.path=n.script;sp.frame=pos.frame;bool complete=false;auto checkpoint=[&](size_t frame){pos.frame=frame;return saveFlow(dir,pos,sandbox);};if(scenePlayer(r,runtime,dir,sp,sound,complete,true,checkpoint))return true;if(!complete)return false;++pos.visits;autoSteps=0;}
        if(!pos.read&&n.type=="SCENE"){fhaFlowApply(n,pos.flags);pos.read=true;pos.frame=0;if(!saveFlow(dir,pos,sandbox)){msg("无法保存流程状态。",SDL_MESSAGEBOX_ERROR);return false;}}
        if(n.type=="OPTION"&&map){g_gfx.beginFrame();g_gfx.clear(0,0,0,1);fit(*map,0,0,Gfx::W,Gfx::H);g_gfx.present();detail+="\n原版地图参数："+n.detail;}
        std::vector<std::string> labels;std::vector<int> choices;
        bool outer=n.type=="OUTERLABEL"&&!n.outer.empty()&&n.outerNode>=0;
        int choice=-1;
        if(!sandbox&&autoSteps<64){choice=fhaAutoRoute(n,pos.flags);if(outer&&n.edges.empty())choice=int(n.edges.size());if(choice>=0){++autoSteps;log<<"兼容自动跳转："<<choice<<'\n';log.flush();}}
        if(choice<0){autoSteps=0;for(size_t i=0;i<n.edges.size();++i){auto& e=n.edges[i];if(!sandbox&&e.checksKnown&&!fhaFlowEligible(e,pos.flags))continue;choices.push_back(int(i));labels.push_back(e.label+" ["+std::to_string(e.target)+"]"+(e.checksKnown?(fhaFlowEligible(e,pos.flags)?"（试算可进入）":"（试算未解锁）"):"（条件未知）"));}
            if(outer){choices.push_back(int(n.edges.size()));labels.push_back("前往关联流程 · 节点 "+std::to_string(n.outerNode));}
            if(labels.empty()){reportDialog(dir,detail+"\n没有满足已知条件的后续连接。可导出报告，已保存当前位置。",SDL_MESSAGEBOX_INFORMATION);return false;}
            int picked=choosePaged(title,detail+"\n"+(sandbox?"可手动测试所有路线。":"未知条件需要手动确认；不会自动跳转。"),labels);if(picked<0)return false;choice=choices[size_t(picked)];}
        FlowPosition next=pos;next.read=false;next.frame=0;if(size_t(choice)<n.edges.size())next.node=n.edges[choice].target;else{next.path=n.outer;next.node=n.outerNode;FhaFlow target;if(!fhaLoadFlow(runtime,next.path,target,error)||!target.nodes.count(next.node)){reportDialog(dir,"目标流程不可用："+next.path+" #"+std::to_string(next.node)+"\n"+error,SDL_MESSAGEBOX_ERROR);return false;}}
        if(!saveFlow(dir,next,sandbox)){msg("无法保存流程位置。",SDL_MESSAGEBOX_ERROR);return false;}pos=std::move(next);
    }
}
static bool chooseFlow(const FhaProbeResult& r,FhaRuntime& runtime,const std::string& dir,PreviewSound& sound){auto paths=fhaFlowFiles(runtime);std::vector<std::string> labels;for(auto& p:paths)labels.push_back(p.substr(p.rfind('/')+1));int choice=choosePaged("原版流程图选择","从真实 FCF 文件进入独立测试；不改变原版事件解锁。",labels);if(choice<0)return false;FhaFlow f;std::string e;if(!fhaLoadFlow(runtime,paths[choice],f,e)){msg(e,SDL_MESSAGEBOX_ERROR);return false;}labels.clear();std::vector<int> ids;for(auto& kv:f.nodes){ids.push_back(kv.first);labels.push_back(std::to_string(kv.first)+" · "+(kv.second.label.empty()?kv.second.type:kv.second.label));}choice=choosePaged("选择起点",f.title,labels);if(choice<0)return false;return graphPlayer(r,runtime,dir,sound,{f.path,ids[choice],false,0},false,true);}
static void quizGame(FhaRuntime& runtime){std::string e;auto q=fhaLoadQuiz(runtime,e);if(q.empty()){msg(e,SDL_MESSAGEBOX_ERROR);return;}std::mt19937 rng(std::random_device{}());std::shuffle(q.begin(),q.end(),rng);int score=0,answered=0;for(size_t i=0;i<std::min<size_t>(10,q.size());++i){SDL_MessageBoxButtonData b[]={{0,1,"正确"},{0,2,"错误"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"退出"}};int v=dialog("伊莉雅城原版题库 · "+std::to_string(i+1)+"/10",q[i].text,SDL_MESSAGEBOX_INFORMATION,b,3);if(v<=0)break;++answered;bool right=(v==1)==q[i].answer;score+=right;msg(right?"答对了！":"答错了。正确答案："+std::string(q[i].answer?"正确":"错误"));}msg("答题结束："+std::to_string(score)+" / "+std::to_string(answered)+"。独立问答测试，不触发原版剧情奖励。");}
// Independent month-matching practice, not Fate's Koi-Koi rules or special skills.
static void cardPractice(){std::vector<int> deck(48);for(int i=0;i<48;++i)deck[i]=i/4+1;std::mt19937 rng(std::random_device{}());std::shuffle(deck.begin(),deck.end(),rng);std::vector<int> hand,cpu,table;auto draw=[&](){int c=deck.back();deck.pop_back();return c;};for(int i=0;i<8;++i){hand.push_back(draw());cpu.push_back(draw());table.push_back(draw());}int a=0,b=0;auto play=[&](int c,int& score){auto it=std::find(table.begin(),table.end(),c);if(it==table.end())table.push_back(c);else{table.erase(it);score+=2;}};for(int round=0;round<8;++round){std::string detail="按月份配对捕获，每对2张。不是原版花札规则，无牌型、技能或剧情奖励。\n场牌：";for(int c:table)detail+=std::to_string(c)+"月 ";detail+="\n你："+std::to_string(a)+" 张　电脑："+std::to_string(b)+" 张";std::vector<std::string> labels;for(int c:hand)labels.push_back(std::to_string(c)+"月");int i=choosePaged("花札配对练习 · 第"+std::to_string(round+1)+"轮",detail,labels);if(i<0)return;play(hand[i],a);hand.erase(hand.begin()+i);if(!deck.empty())play(draw(),a);auto ci=std::find_if(cpu.begin(),cpu.end(),[&](int c){return std::find(table.begin(),table.end(),c)!=table.end();});if(ci==cpu.end())ci=cpu.begin();play(*ci,b);cpu.erase(ci);if(!deck.empty())play(draw(),b);}msg("配对练习结束：你 "+std::to_string(a)+" 张，电脑 "+std::to_string(b)+" 张。"+(a==b?"平局。":a>b?"你赢了。":"电脑获胜。"));}
static void originalUiLayoutPreview(const std::string& dir){
    const std::vector<std::pair<std::string,std::string>> pages={
        {"标题菜单","title_h.gutb"},{"设置","config_h.gutb"},{"存档","savegame_h.gutb"},
        {"读档","loadgame_h.gutb"},{"历史记录","history_h.gutb"},{"画廊","gallery_h.gutb"},
        {"冬木地图","map_h.gutb"},{"日期地图","mapdate_h.gutb"},{"剧情界面","play_h.gutb"},
        {"剧情操作菜单","playmenu_h.gutb"},{"剧情选择","select_h.gutb"},{"确认弹窗","dialog_h.gutb"}
    };
    std::vector<std::string> labels;for(const auto& p:pages)labels.push_back(p.first);
    int selected=choosePaged("PC 原版 UI 布局预览","直接读取已挂载的 FHA GUTB，不是手工绘制。动态列表数据和完整菜单业务动作仍在接入。",labels);
    if(selected<0)return;
    gut::Layout layout;
    if(!layout.load(pages[size_t(selected)].second)){
        reportDialog(dir,"无法读取原版布局："+pages[size_t(selected)].second+"\n请导出报告检查 VFS 和资源包。",SDL_MESSAGEBOX_ERROR);return;
    }
    std::ofstream log(dir+"/fha-probe.txt",std::ios::app);
    log<<"\n原版 GUTB 页面预览："<<pages[size_t(selected)].first<<" / "<<pages[size_t(selected)].second<<"；顶层控件="<<layout.widgets.size()<<'\n';log.flush();
    bool done=false;std::string lastAction;
    layout.onClick=[&](gut::Node& n){lastAction=n.action;log<<"UI 点击："<<n.name<<" action="<<n.action<<'\\n';log.flush();
        std::string a=n.action;std::transform(a.begin(),a.end(),a.begin(),[](unsigned char c){return char(std::tolower(c));});
        if(a.find("back")!=std::string::npos||a.find("cancel")!=std::string::npos||a.find("return")!=std::string::npos||a.find("close")!=std::string::npos)done=true;
    };
    Uint32 last=SDL_GetTicks();
    while(!done){Uint32 now=SDL_GetTicks();float dt=std::min(0.1f,float(now-last)/1000.f);last=now;layout.update(dt);
        g_gfx.beginFrame();g_gfx.clear(0,0,0,1);layout.draw();g_gfx.present();
        float x=0,y=0;bool quit=false;if(nextTap(x,y,quit)){if(quit||x<0)done=true;else{lastAction.clear();layout.mouseMove(x,y);layout.mouseDown(x,y);layout.mouseUp(x,y);}}
        pump();
    }
}
static void miniMenu(FhaRuntime& runtime){SDL_MessageBoxButtonData b[]={{0,1,"伊莉雅城问答"},{0,2,"花札配对练习"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回"}};while(true){int v=dialog("小游戏测试","问答读取原版题库；花札仅为独立配对练习，原版对战、技能和剧情接口未实现。",SDL_MESSAGEBOX_INFORMATION,b,3);if(v==1)quizGame(runtime);else if(v==2)cardPractice();else return;}}

static bool titlePreview(FhaProbeResult& r,const std::string& dir) {
    std::vector<TexPtr> backgrounds;
    for(const auto& b:r.titleBackgrounds)if(auto t=texture(b))backgrounds.push_back(std::move(t));
    auto logo=texture(r.titleLogo);std::vector<TexPtr> buttons;for(auto& b:r.titleButtons)buttons.push_back(texture(b));
    PreviewSound sound(r);std::ofstream log(dir+"/fha-probe.txt",std::ios::app);
    log<<"\niOS 图像解码：背景 "<<backgrounds.size()<<"/3；Logo "<<(logo?"成功":"失败或缺失")<<"；按钮 "<<std::count_if(buttons.begin(),buttons.end(),[](const TexPtr& p){return bool(p);})<<"/3；菜单音效 "<<(sound.click?"解码成功":"失败或缺失")<<'\n';log.close();
    std::string runtimeLog,uiLog;auto runtime=fhaOpenRuntime(dir,runtimeLog);
    if(runtime)fhaLoadUi(*runtime,r,uiLog);
    static bool uiVfsAttempted=false,uiVfsReady=false;
    std::string vfsLog;
    if(runtime&&!uiVfsAttempted){std::vector<uint8_t> fpdKey(65536);uiVfsReady=fhaCopyFpdKey(*runtime,fpdKey.data(),fpdKey.size())&&fsnrMountFhaVfs(dir,fpdKey.data());vfsLog=uiVfsReady?"FHA UI VFS：原版资源档案已挂载，标题 GUTB 可读取。\n":"FHA UI VFS：未能从资源档案读取原版标题 GUTB。\n";uiVfsAttempted=true;}
    {std::ofstream f(dir+"/fha-probe.txt",std::ios::app);f<<"\n"<<runtimeLog<<uiLog<<vfsLog;}
    bool fontInit=TTF_Init()==0;
    if(fontInit&&uiVfsReady)g_textbox.init("ck");
    gut::g_lang="ck";
    gut::Layout pcTitle;bool pcTitleReady=uiVfsReady&&pcTitle.load("title_h.gutb");
    size_t titleImageRefs=0,titleImagesLoaded=0;
    if(pcTitleReady){auto normal=pcTitle.widget("title_normal");pcTitleReady=normal&&normal->find("menu_1_1")&&normal->find("menu_4_1");
        std::function<void(gut::Node&)> checkImages=[&](gut::Node& n){if(!n.image.empty()){++titleImageRefs;auto im=pcTitle.image(n.image);if(im&&im->tex)++titleImagesLoaded;}for(auto& c:n.kids)checkImages(*c);};
        for(auto& w:pcTitle.widgets)checkImages(*w);
        pcTitleReady=pcTitleReady&&titleImagesLoaded>=3&&titleImagesLoaded*2>=std::max<size_t>(1,titleImageRefs);
    }
    {std::ofstream f(dir+"/fha-probe.txt",std::ios::app);f<<"标题 GUTB 贴图预检："<<titleImagesLoaded<<"/"<<titleImageRefs<<'\n';}
    if(backgrounds.empty()&&!pcTitleReady){reportDialog(dir,"没有可显示的标题背景，且原版 GUTB 标题贴图未通过预检。请导出报告。",SDL_MESSAGEBOX_ERROR);return false;}
    std::string pcAction;
    if(pcTitleReady)pcTitle.onClick=[&](gut::Node& n){pcAction=n.action;};
    {std::ofstream f(dir+"/fha-probe.txt",std::ios::app);f<<"\nPC GUTB 标题运行时："<<(pcTitleReady?"加载成功（原版控件/时间轴）":"不可用，使用兼容标题")<<'\n';}
    auto ui=openFont(r.uiFont,46);std::vector<TexPtr> captions;
    for(const char* t:{"新游戏","继续游戏","设置"})captions.push_back(label(ui.get(),t));
    size_t current=0;bool quit=false,done=false;bool firstPresent=true;
    FhaTitleLayout title;std::vector<TexPtr> titleTextures;int titleSaved=-1;bool useOriginal=false,forcePreview=false;
    auto refreshTitle=[&](){FlowPosition savedPos;int saved=readFlow(dir,savedPos)?1:0;if(saved==titleSaved)return;titleSaved=saved;titleTextures.clear();useOriginal=false;
        if(pcTitleReady){auto normal=pcTitle.widget("title_normal");if(normal){if(auto n=normal->find("menu_1_1"))n->visible=!saved;if(auto n=normal->find("menu_4_1"))n->visible=bool(saved);return;}}
        if(!runtime)return;
        title=fhaTitleLayout(*runtime,saved!=0);std::ofstream report(dir+"/fha-probe.txt",std::ios::app);report<<"\n原版静态标题回退："<<(title.valid?"布局读取成功":title.error)<<"；存档状态="<<saved<<'\n';if(!title.valid)return;
        for(auto& item:title.items){std::vector<uint8_t> data;TexPtr tex;if(fhaTitleTexture(*runtime,item.asset,data))tex=texture(data);report<<item.name<<" "<<item.asset<<" "<<item.draw.x<<","<<item.draw.y<<","<<item.draw.w<<","<<item.draw.h<<"；动作="<<item.action<<"；图片="<<(tex?"成功":"失败")<<'\n';titleTextures.push_back(tex);}
        useOriginal=std::all_of(titleTextures.begin(),titleTextures.end(),[](const TexPtr& p){return bool(p);});report<<"原版静态标题输出="<<useOriginal<<"（失败则回退旧版）\n";
    };
    auto screenRect=[&](FhaGutRect r){float sx=float(Gfx::W)/title.viewport.w,sy=float(Gfx::H)/title.viewport.h;return FhaGutRect{(r.x-title.viewport.x)*sx,(r.y-title.viewport.y)*sy,r.w*sx,r.h*sy};};
    msg("综合流程测试：新游戏从开头剧本进入真实 FCF 节点连接，继续读取独立流程存档。设置可进入四日地点、流程图和小游戏测试。原版条件为兼容规则试算。"+std::string(r.textLayout.valid?"\n已读取官方文字配置。剧情中点击画面推进，左下角上一段，右上角返回；设置中可切换旧版文字模式。":"\n未启用官方文字配置，已保留旧版阅读器。"));
    refreshTitle();
    Uint32 lastUiTick=SDL_GetTicks();
    while(!done&&!quit){
        Uint32 nowUiTick=SDL_GetTicks();float uiDt=std::min(0.1f,float(nowUiTick-lastUiTick)/1000.f);lastUiTick=nowUiTick;
        bool nativeTitle=pcTitleReady&&!forcePreview;bool original=useOriginal&&!forcePreview;
        if(nativeTitle)pcTitle.update(uiDt);
        g_gfx.beginFrame();g_gfx.clear(0,0,0,1);
        if(nativeTitle)pcTitle.draw();
        else if(original){for(size_t i=0;i<title.items.size();++i){auto rect=screenRect(title.items[i].draw);g_gfx.draw(*titleTextures[i],rect.x,rect.y,rect.w,rect.h);}}
        else {fit(*backgrounds[current],0,0,Gfx::W,Gfx::H);if(logo)fit(*logo,90,60,850,530);
        for(size_t i=0;i<buttons.size();++i){float y=380+135*i;g_gfx.fillRectF(1250,y,520,108,{0,0,0,.35f});if(buttons[i])fit(*buttons[i],1250,y,300,108);if(captions[i])fit(*captions[i],1550,y+10,205,88);}}
        g_gfx.present(firstPresent);
        if(firstPresent){std::ofstream f(dir+"/fha-probe.txt",std::ios::app);f<<"\n标题画面输出："<<g_gfx.displayReport()<<'\n';firstPresent=false;}
        float x=0,y=0;
        if(nextTap(x,y,quit)){
            sound.play();int b=-1;
            if(nativeTitle){
                pcAction.clear();pcTitle.mouseMove(x,y);pcTitle.mouseDown(x,y);pcTitle.mouseUp(x,y);
                if(pcAction=="to_scenario")b=1;else if(pcAction=="to_continue")b=2;else if(pcAction=="to_config")b=3;
                else if(pcAction=="sel_exit"){SDL_MessageBoxButtonData opts[]={{0,0,"返回资源检测"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,1,"取消"}};if(dialog("退出","返回资源检测界面？",SDL_MESSAGEBOX_INFORMATION,opts,2)==0)b=0;else b=9;}
                if(x<0)b=0;if(b==9){pump();continue;}if(b<0){pump();continue;}
            }
            else if(original){for(auto& item:title.items){if(item.action.empty()||!screenRect(item.hit).hit(x,y))continue;if(item.action=="to_scenario")b=1;else if(item.action=="to_continue")b=2;else if(item.action=="to_config")b=3;else if(item.action=="sel_exit"){SDL_MessageBoxButtonData opts[]={{0,0,"返回资源检测"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,1,"取消"}};if(dialog("退出","返回资源检测界面？",SDL_MESSAGEBOX_INFORMATION,opts,2)==0)b=0;else b=9;}break;}if(b==9){pump();continue;}if(b<0&&x>=0&&y>=0){pump();continue;}}
            else if(x>=1250&&x<=1770&&y>=380&&y<758){int ix=int((y-380)/135);if(ix<3&&y<380+ix*135+108)b=ix==0?1:ix==1?2:3;}
            if(b<0){SDL_MessageBoxButtonData opts[]={{0,1,"新游戏（剧情演出测试）"},{0,2,"继续游戏"},{0,3,"设置、流程及小游戏测试"},{0,4,"一键导出报告"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回检测结果"}};b=dialog("FHA 综合预览","请选择操作（尚不是原版游戏）",SDL_MESSAGEBOX_INFORMATION,opts,5);}
            if(b==1||b==2){if(runtime){FlowPosition pos;if(b==2&&!readFlow(dir,pos)){msg("没有可用的主线存档，请选择新游戏。");}else if(b==1&&access((dir+"/fha-flow-v1.save").c_str(),F_OK)==0){SDL_MessageBoxButtonData confirm[]={{0,1,"开始新游戏"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"取消"}};if(dialog("新游戏","将覆盖独立主线测试存档。",SDL_MESSAGEBOX_WARNING,confirm,2)==1)quit=graphPlayer(r,*runtime,dir,sound,pos,false);}else quit=graphPlayer(r,*runtime,dir,sound,pos,b==2);}else quit=openingReader(r,dir,b==1?0:savedPage(dir,r.openingPages.size()),sound);}
            else if(b==3){SDL_MessageBoxButtonData opts[]={{0,1,"切换标题背景"},{0,2,"四日地点自由测试"},{0,3,"试听菜单音效"},{0,4,"原版 FCF 流程图测试"},{0,5,"小游戏测试"},{0,6,"全量剧情指令检查"},{0,7,"继续独立流程测试"},{0,8,"切换文字排版"},{0,9,"切换原版标题/旧预览"},{0,10,"一键导出报告"},{0,11,"PC 原版 UI 页面预览"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"返回"}};int v=dialog("设置及综合测试","原版 UI 页面预览直接读取 GUTB 和原版贴图；动态列表数据及业务动作仍在接入。",SDL_MESSAGEBOX_INFORMATION,opts,12);if(v==9){forcePreview=!forcePreview;}else if(v==10)exportReports(dir);else if(v==11)originalUiLayoutPreview(dir);else if(v==1){forcePreview=true;current=(current+1)%backgrounds.size();}else if(v==2)quit=runtime?dayExplorer(r,*runtime,dir,sound):mapPreview(r);else if(v==3){if(sound.click)sound.play();else msg("菜单音效暂不可用。");}else if(v==4&&runtime)quit=chooseFlow(r,*runtime,dir,sound);else if(v==5&&runtime)miniMenu(*runtime);else if(v==6&&runtime){auto audit=fhaAuditScripts(*runtime);std::ofstream f(dir+"/fha-probe.txt",std::ios::app);f<<audit;f.close();reportDialog(dir,"全量剧情指令检查完成，结果已加入中文报告。",SDL_MESSAGEBOX_INFORMATION);}else if(v==8){if(!r.textLayout.valid)msg("原版文字配置未通过校验，请导出报告。 ");else{r.originalTextEnabled=!r.originalTextEnabled;msg(r.originalTextEnabled?"已启用原版配置排版。":"已切换旧版文字框。 ");}}else if(v==7&&runtime){FlowPosition test;if(readFlow(dir,test,true))quit=graphPlayer(r,*runtime,dir,sound,test,true,true);else msg("没有独立流程测试存档。");}}
            else if(b==4)exportReports(dir);else done=true;
            if(!done&&!quit)refreshTitle();
        }pump();
    }ui.reset();if(fontInit)TTF_Quit();return quit;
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
    g_gfx.beginFrame();g_gfx.clear(0,0,0,1);float sc=std::min(float(Gfx::W)/tex->w,float(Gfx::H)/tex->h);float w=tex->w*sc,h=tex->h*sc;g_gfx.draw(*tex,(Gfx::W-w)/2,(Gfx::H-h)/2,w,h);g_gfx.present(true);
    {std::ofstream f(dir+"/fha-probe.txt",std::ios::app);f<<"\n启动画面输出："<<g_gfx.displayReport()<<'\n';}
    std::string summary="FHA 综合流程测试 v0.16：\n通过："+std::to_string(r.archives.size())+" 个资源包；跳过："+std::to_string(r.skippedArchives)+" 个；缺失："+std::to_string(r.missingArchives)+" 个。\n";
    summary+="官方简体中文 EPK：通过 "+std::to_string(r.chineseTables)+" 个，失败 "+std::to_string(r.failedChineseTables)+" 个；首段中文匹配 "+std::to_string(r.openingChinese)+"/"+std::to_string(r.openingMessages)+" 段。\n";
    summary+="已生成检测报告。可进入标题、中文剧情演出及四日地图测试。新增原版中文文字配置与布局结构检测；标题仍为素材预览；原版事件解锁、花札完整规则和加密音频未实现。";
    bool quit=false;
    while(!quit) {
        // Redraw the boot warning when returning from the artwork preview.
        g_gfx.beginFrame();g_gfx.clear(0,0,0,1);fit(*tex,0,0,Gfx::W,Gfx::H);g_gfx.present();
        const SDL_MessageBoxButtonData buttons[]={{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,4,"进入综合预览"},{0,3,"一键导出报告"},{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"关闭"}};
        int b=dialog("FHA 综合流程测试 v0.16",summary,SDL_MESSAGEBOX_INFORMATION,buttons,3);
        if(b==4) quit=titlePreview(r,dir);
        else if(b==3) exportReports(dir);
        else break;
    }
    // Remain responsive on the boot screen rather than exiting the iOS process.
    bool done=quit;
    while(!done){SDL_Event e;while(SDL_PollEvent(&e)){if(e.type==SDL_QUIT)done=true;}pump();}
    tex.reset();g_gfx.shutdown();SDL_Quit();return 0;
}
