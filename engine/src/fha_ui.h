#pragma once
#include "json.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Conservative parser: only accept the GUTL section boundaries already known
// from v0.12. GUTC header recognition is not a widget decoder.
struct FhaGutInfo {
    bool header=false, sections=false;
    std::string kind;
    size_t index=0, values=0, pool=0, words=0, strings=0;
    std::vector<std::pair<std::string,size_t>> markers;
};
inline FhaGutInfo fhaGutInfo(const std::vector<uint8_t>& b) {
    FhaGutInfo g;
    auto u32=[&](size_t p){return uint32_t(b[p])|(uint32_t(b[p+1])<<8)|(uint32_t(b[p+2])<<16)|(uint32_t(b[p+3])<<24);};
    if(b.size()<32||(memcmp(b.data(),"GUTL",4)&&memcmp(b.data(),"GUTC",4)))return g;
    g.kind=std::string(b.begin(),b.begin()+4);g.header=u32(4)==b.size();if(!g.header)return g;
    g.index=u32(16);g.values=u32(24);g.pool=u32(28);
    if(g.kind!="GUTL"||g.index<32||g.index>g.values||g.values>g.pool||g.pool>=b.size()||(g.values-g.index)%4)return g;
    g.sections=true;g.words=(g.values-g.index)/4;
    const char* names[]={"menu_1_1","menu_4_1","Position","Size","ImageAssetLabel","IsHitInput","ActionParam","TimeLine","Children","t_newgame","t_continue","t_config","t_exit","mainlogo"};
    for(size_t p=g.pool;p<b.size();) {
        size_t q=p;while(q<b.size()&&b[q]!=0)++q;
        if(q==b.size())break;
        bool printable=q-p>=2;for(size_t i=p;i<q&&printable;++i)printable=b[i]>=32&&b[i]<127;
        if(printable){++g.strings; if(q-p<=256){std::string s(b.begin()+p,b.begin()+q);for(auto name:names)if(s.find(name)!=std::string::npos&&g.markers.size()<128)g.markers.emplace_back(name,p);}}
        p=q+1;
    }return g;
}
struct FhaTextLayout {
    bool valid=false;
    int size=44,lineHeight=74,left=362,top=82,width=1220,maxLines=12;
    std::string font;
};
// Field names are shared with the existing FSN TextBox; don't guess numeric
// geometry when an FHA config is missing or unrecognized.
inline FhaTextLayout fhaTextLayout(const Json& root) {
    FhaTextLayout t;const auto& f=root["ck"]["main_font"];const auto& w=root["ck"]["scenario_window"];
    auto integer=[](const Json& j,int lo,int hi,int& out){if(j.type!=Json::Num||!std::isfinite(j.n)||j.n<lo||j.n>hi||std::floor(j.n)!=j.n)return false;out=int(j.n);return true;};
    auto optional=[&](const char* name,int& out){if(!w.has(name)){out=0;return true;}return integer(w[name],-1920,1920,out);};
    int left=0,top=0,margin=0,topMargin=0;
    if(!integer(f["textSize_px"],8,160,t.size)||!integer(f["lineHeight_px"],t.size,240,t.lineHeight)||!integer(w["lineWidth_px"],100,1920,t.width)||!optional("left_px",left)||!optional("top_px",top)||!integer(w["leftMargin_px"],0,1920,margin)||!integer(w["topMargin_px"],0,1080,topMargin))return t;
    t.left=left+margin;t.top=top+topMargin;
    if(t.left<0||t.top<0||t.left+t.width>1920||t.top+t.lineHeight>1060)return t;
    t.maxLines=(1060-t.top)/t.lineHeight;
    if(w.has("rowMax")||w.has("maxLines")){int n;if(!integer(w[w.has("rowMax")?"rowMax":"maxLines"],1,100,n))return t;t.maxLines=std::min(t.maxLines,n);}
    t.font=f["file"].str();if(t.font.empty()||t.font.find('/')!=std::string::npos||t.font.find('\\')!=std::string::npos)return t;
    t.valid=t.maxLines>0;return t;
}
