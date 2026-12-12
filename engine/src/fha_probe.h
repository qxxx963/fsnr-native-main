#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <memory>
#include <map>
#include "fha_ui.h"
#include "fha_gutb.h"
// FHA resource bootstrap diagnostic. Does not execute Windows code.
struct FhaArchiveInfo {
    std::string path;
    size_t entries = 0;
    size_t scenarios = 0, textTables = 0, titleLayouts = 0;
};
struct FhaProbeResult {
    std::vector<FhaArchiveInfo> archives;
    size_t missingArchives = 0, skippedArchives = 0;
    std::vector<uint8_t> bootImage;
    // Original title artwork kept in memory; never included in exported reports.
    std::vector<std::vector<uint8_t>> titleBackgrounds = std::vector<std::vector<uint8_t>>(3);
    std::vector<uint8_t> titleLogo;
    // Runtime-only assets, loaded from the user's own archive.
    std::vector<std::vector<uint8_t>> titleButtons = std::vector<std::vector<uint8_t>>(3);
    std::vector<uint8_t> mapImage, clickOgg, readerFont, uiFont;
    std::vector<std::string> openingPages;
    size_t openingMessages = 0, openingCommands = 0, layoutStrings = 0;
    size_t chineseTables = 0, failedChineseTables = 0, chineseRows = 0;
    size_t openingChinese = 0, openingFallback = 0;
    FhaTextLayout textLayout;
    bool originalTextEnabled=true;
    std::string report;
    std::string inventory;
};
bool fhaProbe(const std::string& gameDir, FhaProbeResult& result, std::string& error);

// Experimental scene player: state snapshots at individual message boundaries.
struct FhaLayer {
    std::string asset, position; int index=1000; float x=0,y=0,alpha=1; bool explicitX=false,explicitY=false; int slot=0;
    float scale=1, rotation=0, pivotX=0, pivotY=0; bool affine=false, pivotXSet=false, pivotYSet=false; bool flipX=false,flipY=false; bool scriptX=false,scriptY=false;
};
struct FhaVisualState {
    std::string background;
    std::vector<FhaLayer> layers;
    float bgScale=1, bgX=960, bgY=540;
};
struct FhaVisualStep {
    enum Kind { Crossfade, Motion, Hold, Shake } kind=Hold;
    std::vector<FhaVisualState> keys;
    int ms=0; float accel=0, shakeX=0, shakeY=0;
    std::string rule; float vague=0;
};
struct FhaVisualPose { float x=0,y=0,w=0,h=0,alpha=1,rotation=0,cx=0,cy=0; };
FhaVisualPose fhaLayerPose(const FhaLayer& l,float w,float h);
FhaVisualPose fhaMixPose(const FhaVisualPose& a,const FhaVisualPose& b,float t);
struct FhaVisualSample { const FhaVisualStep* step=nullptr; size_t key=0; float t=1, progress=1; };
FhaVisualSample fhaSampleVisual(const std::vector<FhaVisualStep>& timeline,unsigned elapsed);
struct FhaCue { std::string asset; int volume=100; bool loop=false; };
struct FhaFrame {
    std::string text, background, bgm, ambient, voice;
    std::vector<FhaLayer> layers;
    std::vector<FhaCue> sounds;
    size_t pageStart=0; unsigned lineBreaks=0; size_t scriptLine=0; std::vector<std::string> visualTrace;
    float bgScale=1, bgX=960, bgY=540;
    std::vector<FhaVisualStep> timeline;
    int transitionMs=0, waitMs=0, bgmVolume=100, ambientVolume=100; bool bgmLoop=true; bool night=false;
};
struct FhaScene {
    std::vector<FhaFrame> frames;
    std::map<std::string,size_t> unsupported;
    size_t matched=0, fallback=0, commands=0;
    bool ended=false;
};
struct FhaRuntime;
std::shared_ptr<FhaRuntime> fhaOpenRuntime(const std::string& dir,std::string& diagnostics);
bool fhaCopyFpdKey(FhaRuntime& runtime,uint8_t* out,size_t capacity);
FhaTitleLayout fhaTitleLayout(FhaRuntime& r,bool saved);
bool fhaTitleTexture(FhaRuntime& r,const std::string& path,std::vector<uint8_t>& out);
void fhaLoadUi(FhaRuntime& r,FhaProbeResult& result,std::string& diagnostics);
std::string fhaPageText(const FhaScene& scene,size_t frame);
std::vector<std::string> fhaScenes(const FhaRuntime& r,int day,int location);
void fhaParseSceneForTest(const std::string& script,FhaScene& scene);
bool fhaLoadScene(FhaRuntime& r,const std::string& path,FhaScene& scene,std::string& error);
bool fhaLoadAsset(FhaRuntime& r,const std::string& name,bool audio,std::vector<uint8_t>& out,std::string& error);

// Original FCF graph structure. Conditions are preserved, not interpreted.
struct FhaFlagOp { std::string flag; int op=0,value=0; };
using FhaFlags=std::map<std::string,int>;
struct FhaFlowEdge { int id=-1, target=-1; std::string label, condition; std::vector<FhaFlagOp> checks; bool checksKnown=false; int order=-1; };
struct FhaFlowNode { int id=-1, outerNode=-1; std::string type, label, script, outer, detail; bool hasScript=false; std::vector<FhaFlowEdge> edges; std::vector<FhaFlagOp> effects; };
struct FhaFlow { std::string path, title; std::map<int,FhaFlowNode> nodes; size_t routes=0, invalidRoutes=0; };
std::vector<std::string> fhaFlowFiles(const FhaRuntime& r);
bool fhaLoadFlow(FhaRuntime& r,const std::string& path,FhaFlow& flow,std::string& error);
struct FhaQuiz { std::string text; bool answer=false; };
std::vector<FhaQuiz> fhaLoadQuiz(FhaRuntime& r,std::string& error);

// FSN-compatible priority, not a claim of verified FHA behavior. -1 = require manual review.
int fhaAutoRoute(const FhaFlowNode& n,const FhaFlags& flags);
std::string fhaAuditScripts(FhaRuntime& r);
bool fhaFlowEligible(const FhaFlowEdge& e,const FhaFlags& flags);
void fhaFlowApply(const FhaFlowNode& n,FhaFlags& flags);
