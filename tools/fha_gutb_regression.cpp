#include "fha_gutb.h"
#include "fha_ui.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cassert>
namespace fs=std::filesystem;
static std::vector<uint8_t> read(fs::path p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
int main(int argc,char** argv){if(argc!=2)return 2;fs::path root=argv[1];size_t good=0,bad=0,records=0;fs::path title;
for(auto& p:fs::recursive_directory_iterator(root))if(p.path().extension()==".gutb"){auto b=read(p.path());FhaGutTree g;if(!g.parse(b)){std::cerr<<p.path()<<" "<<g.error<<"\n";++bad;}else {++good;records+=g.records;if(p.path().filename()=="title_h.gutb")title=p.path();}}
std::cout<<"GUTB parsed "<<good<<", failed "<<bad<<", records "<<records<<"\n";if(bad||title.empty())return 1;FhaGutTree g;assert(g.parse(read(title)));
for(bool saved:{false,true}){auto t=fhaBuildTitle(g.root,saved,[&](const std::string& name,FhaGutTree& a){auto p=title.parent_path().parent_path()/"components"/name;p.replace_extension(".gutb");return a.parse(read(p));});if(!t.valid){std::cerr<<t.error<<"\n";return 1;}std::cout<<"saved="<<saved<<" viewport="<<t.viewport.x<<","<<t.viewport.y<<","<<t.viewport.w<<","<<t.viewport.h<<"\n";for(auto& a:t.items)std::cout<<a.name<<" "<<a.action<<" "<<a.asset<<" rect="<<a.draw.x<<","<<a.draw.y<<","<<a.draw.w<<","<<a.draw.h<<" hit="<<a.hit.x<<","<<a.hit.y<<","<<a.hit.w<<","<<a.hit.h<<"\n";}
auto config=read(title.parent_path().parent_path().parent_path()/"KAGTextConfig.json");bool ok=false;auto j=Json::parse(std::string(config.begin(),config.end()),&ok);auto text=fhaTextLayout(j);assert(ok&&text.valid&&text.size==44&&text.lineHeight==74&&text.left==362&&text.top==82&&text.width==1220&&text.maxLines==12);std::cout<<"Real Chinese config: 44/74, left 362, top 82, width 1220, max 12\n";
// Broken/truncated input must fail, not trigger OOB reads.
auto b=read(title);for(size_t n:{size_t(0),size_t(20),b.size()-1}){auto a=b;a.resize(n);assert(!g.parse(a));}b[16]=255;b[17]=255;b[18]=255;b[19]=255;assert(!g.parse(b));
}
