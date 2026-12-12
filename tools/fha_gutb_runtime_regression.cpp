#include "fha_gutb_xml.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
namespace fs = std::filesystem;
static std::vector<uint8_t> read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static void scan(const FhaGutXmlNode& n, size_t& nodes, size_t& images, size_t& refs,
                 std::set<std::string>& tracks, size_t& actions) {
    if (n.tag.size() > 4 && (n.tag.compare(n.tag.size()-4,4,"Node")==0 || n.tag.find("RefNodeOf")!=std::string::npos)) {
        ++nodes;
        if (n.tag == "ImageNode" || n.tag == "NineGridNode" || n.tag == "PadImageNode") ++images;
        if (n.tag.find("RefNodeOf") != std::string::npos) ++refs;
    }
    if (n.tag == "AnimationKeyFrameListBase") {
        auto it=n.attr.find("xsi:type"); if(it!=n.attr.end()) tracks.insert(it->second);
    }
    if (n.tag == "ActionParam" && !n.text.empty()) ++actions;
    for (const auto& c : n.kids) scan(*c,nodes,images,refs,tracks,actions);
}
int main(int argc,char**argv) {
    if(argc!=2)return 2;
    fs::path root=argv[1]; size_t files=0,bad=0,nodes=0,images=0,refs=0,actions=0;
    std::set<std::string> tracks; std::set<std::string> required={"title_h.gutb","config_h.gutb","savegame_h.gutb","loadgame_h.gutb","history_h.gutb"};
    for(auto& p:fs::recursive_directory_iterator(root)) if(p.path().extension()==".gutb") {
        ++files; FhaGutTree tree; auto b=read(p.path());
        if(!tree.parse(b)){std::cerr<<p.path()<<": "<<tree.error<<"\n";++bad;continue;}
        auto doc=fhaGutbToXml(tree); if(!doc||doc->kids.size()!=1){++bad;continue;}
        scan(*doc,nodes,images,refs,tracks,actions);
        if(required.count(p.path().filename().string())) required.erase(p.path().filename().string());
    }
    std::cout<<"GUTB files="<<files<<" bad="<<bad<<" converted nodes="<<nodes
             <<" image nodes="<<images<<" refs="<<refs<<" action fields="<<actions<<"\n";
    std::cout<<"timeline tracks="<<tracks.size()<<"\n";
    for(const auto& t:tracks)std::cout<<"  "<<t<<"\n";
    if(files!=215||bad||!required.empty()||nodes<1000||images<100||refs<50||actions<20)return 1;
    if(!tracks.count("AnimationKeyFrameListOfTransformKey")||!tracks.count("AnimationKeyFrameListOfAlphaKey")||!tracks.count("AnimationKeyFrameListOfLabelKey"))return 1;
    return 0;
}
