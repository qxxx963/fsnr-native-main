#include "fha_probe.h"
#include "md5.h"
#include <zlib.h>
#include <array>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <iomanip>
#include <utility>

namespace {
using Bytes = std::vector<uint8_t>;
using Key = std::array<uint8_t,65536>;
uint16_t le16(const uint8_t* p) { return uint16_t(p[0]) | uint16_t(p[1])<<8; }
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24; }
uint64_t be64(const uint8_t* p) { uint64_t n=0; for(int i=0;i<8;++i) n=(n<<8)|p[i]; return n; }
uint32_t be32(const uint8_t* p) { return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|uint32_t(p[3]); }
std::string describeHeader(const std::string& path) {
    std::ifstream f(path,std::ios::binary);
    if(!f) return "无法打开文件";
    f.seekg(0,std::ios::end); auto len=f.tellg(); f.seekg(0);
    unsigned char b[16]{}; f.read(reinterpret_cast<char*>(b),sizeof(b));
    std::ostringstream out;
    out<<"文件大小（字节）="<<len<<"，文件头="<<std::hex<<std::setfill('0');
    for(std::streamsize i=0;i<f.gcount();++i) out<<(i?" ":"")<<std::setw(2)<<unsigned(b[i]);
    return out.str();
}
void require(bool ok,const std::string& why) { if(!ok) throw std::runtime_error(why); }
uint64_t length(std::ifstream& f) { f.seekg(0,std::ios::end); auto n=f.tellg(); require(n>=0,"无法获取文件长度"); f.seekg(0); return uint64_t(n); }
Bytes read(std::ifstream& f,uint64_t off,size_t n) { Bytes d(n); f.clear(); f.seekg(static_cast<std::streamoff>(off)); if(n) f.read(reinterpret_cast<char*>(d.data()),static_cast<std::streamsize>(n)); require(bool(f),"文件不完整或读取失败"); return d; }
bool exists(const std::string& p) { return bool(std::ifstream(p,std::ios::binary)); }
void scramble(Bytes& b,const Key& k) { for(size_t i=0;i<b.size();++i) b[i]^=k[i&65535]; }
Key readKey(const std::string& path) {
    std::ifstream f(path,std::ios::binary); require(bool(f),"缺少 hollow-win64vc14-release.exe");
    uint64_t len=length(f); require(len>=64&&len<=128*1024*1024,"不支持该 EXE 文件大小");
    auto d=read(f,0,size_t(len)); require(d[0]=='M'&&d[1]=='Z',"DOS 文件头无效");
    size_t pe=le32(d.data()+60); require(pe<=d.size()&&d.size()-pe>=24,"PE 文件头无效"); require(!memcmp(d.data()+pe,"PE\0\0",4)&&le16(d.data()+pe+4)==0x8664,"需要 Windows x64 版 FHA 主程序");
    size_t ns=le16(d.data()+pe+6), start=pe+24+le16(d.data()+pe+20);
    require(start<=d.size()&&ns<100&&ns*40<=d.size()-start,"PE 节表无效");
    auto at=[&](uint32_t rva,size_t n)->const uint8_t* { for(size_t i=0;i<ns;i++) { auto s=d.data()+start+i*40; uint64_t va=le32(s+12), sz=le32(s+16), off=le32(s+20); if(rva>=va && uint64_t(rva)-va<=sz && n<=sz-(uint64_t(rva)-va)) { off+=uint64_t(rva)-va; require(off<=d.size()&&n<=d.size()-off,"PE 节范围无效"); return d.data()+off; } } throw std::runtime_error("不支持该 FHA 主程序版本（未找到数据表 RVA）"); };
    // RVAs validated against the user's Steam FHA executable. Never run the PE.
    const uint8_t* tab=at(0x2bf88a0,65536), *pw=at(0x24e75c0,32), *crc=at(0x23aef90,1024);
    require(le32(crc+4)==0x77073096,"不支持该 FHA 主程序的 CRC 表");
    for(int i=0;i<32;++i) require((pw[i]>='0'&&pw[i]<='9')||(pw[i]>='a'&&pw[i]<='f'),"不支持该 FHA 主程序的数据位置");
    Key key{}; std::copy(tab,tab+key.size(),key.begin()); auto C=[&](uint32_t i){return le32(crc+4*(i&255));};
    for(uint32_t u=0;u<4096;++u) { uint32_t a=C(((u>>24)&255)^0x41)^0x8c0434; a=(a>>8)^C((u>>16)^a); a=(a>>8)^C((u>>8)^a); uint32_t v=~((a>>8)^C(a^u)); uint8_t be[4]={uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)}; Md5 md; md.update(pw,32); md.update(be,4); uint8_t digest[16]; md.final(digest); for(int j=0;j<16;++j) key[u*16+j]^=digest[j]; }
    return key;
}
Bytes inflateBounded(const Bytes& src,size_t limit) {
    require(src.size()<=std::numeric_limits<uInt>::max(),"压缩数据块过大"); z_stream z{}; require(inflateInit(&z)==Z_OK,"zlib 初始化失败");
    struct Guard { z_stream* s; ~Guard(){inflateEnd(s);} } guard{&z};
    z.next_in=const_cast<Bytef*>(src.data()); z.avail_in=static_cast<uInt>(src.size()); Bytes out; std::array<uint8_t,65536> buf{};
    for(;;) { z.next_out=buf.data(); z.avail_out=buf.size(); int r=inflate(&z,Z_NO_FLUSH); size_t n=buf.size()-z.avail_out; require(out.size()<=limit&&n<=limit-out.size(),"解压后数据超出大小限制"); out.insert(out.end(),buf.begin(),buf.begin()+n); if(r==Z_STREAM_END) break; require(r==Z_OK&&n+z.avail_in>0,"压缩数据块无效"); } return out;
}
bool ends(const std::string& s,const std::string& suffix) { return s.size()>=suffix.size()&&s.compare(s.size()-suffix.size(),suffix.size(),suffix)==0; }
// Only structural metadata is exported, never decoded game contents.
std::string hexPrefix(const Bytes& d,size_t limit) {
    std::ostringstream o; o<<std::hex<<std::setfill('0');
    for(size_t i=0;i<std::min(limit,d.size());++i) o<<(i?" ":"")<<std::setw(2)<<unsigned(d[i]);
    return o.str();
}
bool isSample(const std::string& nm) {
    return ends(nm,"/title_h.gutb") || ends(nm,"/subtitle_h.gutb") ||
           ends(nm,"/00_but_b_title.gutb") || ends(nm,"/title.gutb") ||
           ends(nm,"/真・冒頭.fcf") || nm.find("/真・冒頭-")!=std::string::npos ||
           nm.find("/KAG")!=std::string::npos ||
           nm==".smash/locale/ck/epk/smashsysteminternalstring.epk";
}
void sampleInfo(std::ostream& diagnostics,const std::string& nm,const Bytes& d) {
    diagnostics<<"  "<<nm<<"：解包长度="<<d.size();
    if(ends(nm,".gutb")) {
        bool gut=d.size()>=32&&(!memcmp(d.data(),"GUTL",4)||!memcmp(d.data(),"GUTC",4));
        diagnostics<<"；布局格式="<<(gut?std::string(d.begin(),d.begin()+4):"未知");
        if(gut) {
            diagnostics<<"；头部长度字段="<<le32(d.data()+4)
                       <<"；长度字段校验="<<(le32(d.data()+4)==d.size()?"通过":"不一致")
                       <<"；头部字段（小端，含义待定）=";
            for(size_t i=8;i<32;i+=4) diagnostics<<(i==8?"":"/")<<le32(d.data()+i);
        }
        diagnostics<<"；前32字节="<<hexPrefix(d,32);
        // Count known layout field names without exporting arbitrary strings.
        const char* fields[]={"ImageAssets","ImageAssetList","ImageAssetLabel","ImageNode","FilePath","TextNode","ActionParam","ResolutionWidth","ResolutionHeight","ComponentNode","TimeLine","Children","Position","Size","ButtonNode","IsHitInput"};
        diagnostics<<"；已知字段=";
        for(const char* field:fields) if(std::search(d.begin(),d.end(),field,field+strlen(field))!=d.end()) diagnostics<<field<<' ';
    } else if(ends(nm,".epk")) {
        if(d.size()>=48) diagnostics<<"；EPK 尾部长度字段（大端，待验证）="<<be32(d.data()+d.size()-32)<<"；加密区长度="<<d.size()-48;
    } else {
        diagnostics<<"；UTF-8 BOM="<<(d.size()>=3&&d[0]==0xef&&d[1]==0xbb&&d[2]==0xbf?"有":"无");
        size_t start=0; if(d.size()>=3&&d[0]==0xef&&d[1]==0xbb&&d[2]==0xbf)start=3;
        while(start<d.size()&&(d[start]==' '||d[start]=='\t'||d[start]=='\r'||d[start]=='\n'))++start;
        bool json=start<d.size()&&(d[start]=='{'||d[start]=='[');
        diagnostics<<"；JSON 起始特征="<<(json?"有":"无");
        if(ends(nm,".ks")) {
            size_t tags=0,labels=0; bool line=true;
            for(auto c:d){if(line&&c=='@')++tags;if(line&&c=='*')++labels;line=c=='\n';}
            diagnostics<<"；@ 指令行="<<tags<<"；* 标签行="<<labels;
        }
    }
    diagnostics<<'\n';
}
FhaArchiveInfo inspect(const std::string& path,const std::string& name,const Key& key,Bytes& png,std::ostream& inventory,std::ostream& diagnostics) {
    std::ifstream f(path,std::ios::binary); require(bool(f),"无法打开："+name); uint64_t len=length(f); require(len>=56,"FPD 文件不完整："+name); auto h=read(f,0,56); require(!memcmp(h.data(),"FPD\0",4),"不是 FPD 格式："+name); uint32_t ver=be32(h.data()+4); uint64_t n=be64(h.data()+8), base=be64(h.data()+16); require((ver==1||ver==2)&&base>=56&&base<=len&&base-56<=64*1024*1024&&n<=(base-56)/32,"FPD 索引无效："+name);
    auto idx=read(f,56,size_t(base-56)); scramble(idx,key); Bytes names(idx.begin()+size_t(n*32),idx.end()); if(ver==2) names=inflateBounded(names,128*1024*1024);
    FhaArchiveInfo info{name,size_t(n),0,0,0};
    size_t samples=0;
    for(uint64_t i=0;i<n;++i) { auto p=idx.data()+i*32; auto no=be64(p), off=be64(p+8), size=be64(p+16), raw=be64(p+24); require(no<names.size()&&off<=len-base&&size<=len-base-off,"FPD 条目无效："+name); auto s=names.begin()+size_t(no), e=std::find(s,names.end(),0); require(e!=names.end(),"FPD 资源名称无效："+name); std::string nm(s,e); inventory<<name<<"\t"<<size<<"\t"<<raw<<"\t"<<nm<<"\n"; if(ends(nm,".ks")||ends(nm,".fcf")) ++info.scenarios; if(ends(nm,".epk")) ++info.textTables; if(nm.find("title")!=std::string::npos&&(ends(nm,".gut")||ends(nm,".gutb"))) ++info.titleLayouts;
        if(isSample(nm)&&size&&samples<48&&size<=4*1024*1024&&raw<=4*1024*1024) {
            ++samples;
            try {
                auto d=read(f,base+off,size_t(size)); scramble(d,key);
                if(raw){ d=inflateBounded(d,size_t(raw)); require(d.size()==raw,"样本解压长度不匹配"); }
                sampleInfo(diagnostics,nm,d);
            }catch(const std::exception& e){ diagnostics<<"  "<<nm<<"：样本读取失败："<<e.what()<<'\n'; }
        }
        if(nm=="root/data/bootlogo/attention_ck.png"&&name=="boot.dat") { require(size<=64*1024*1024&&raw<=64*1024*1024,"启动图片过大"); png=read(f,base+off,size_t(size)); scramble(png,key); if(raw) {png=inflateBounded(png,size_t(raw)); require(png.size()==raw,"启动图片长度无效");} const uint8_t sig[]={137,80,78,71,13,10,26,10}; require(png.size()>=8&&!memcmp(png.data(),sig,8),"启动 PNG 图片校验失败"); }
    }
    return info;
}
}
bool fhaProbe(const std::string& dir,FhaProbeResult& r,std::string& error) {
    r={}; error.clear();
    std::ostringstream report, inventory, diagnostics;
    report<<"FHA 资源检测报告 v0.5（仅用于诊断）\n";
    inventory<<"资源包\t存储大小（字节）\t原始大小字段（字节）\t资源原始路径\n";
    size_t total=0;
    auto finish=[&](){ r.report=report.str(); r.inventory=inventory.str(); };
    try {
        auto key=readKey(dir+"/hollow-win64vc14-release.exe");
        const char* files[]={"boot.dat","smashboot.dat","pldep.dat","obb/pack00d.bin","obb/pack00m.bin","obb/pack01d.bin","obb/pack10d.bin","obb/pack11d.bin","obb/pack12d.bin","obb/pack13d.bin","obb/mge00.bin","obb/mge01.bin"};
        for(const auto* n:files) {
            std::string name=n,path=dir+"/"+n;
            const bool required=name=="boot.dat"||name=="smashboot.dat";
            if(!exists(path)&&name.rfind("obb/",0)==0) path=dir+"/"+name.substr(4);
            if(!exists(path)) {
                report<<"缺失："<<name<<(required?"（必需）":"（非启动必需）")<<'\n';
                ++r.missingArchives;
                if(required && error.empty()) error="缺失："+name;
                continue;
            }
            // Stage each archive's output. An invalid archive must not publish
            // partially validated entries or invalidate the other archives.
            try {
                Bytes image; std::ostringstream items, samples;
                auto info=inspect(path,name,key,image,items,samples);
                total+=info.entries;
                report<<name<<": "<<info.entries<<" 个条目，"<<info.scenarios<<" 个剧本，"<<info.textTables<<" 个 EPK 文本表，"<<info.titleLayouts<<" 个标题布局\n";
                inventory<<items.str();
                if(!samples.str().empty()) diagnostics<<"资源包："<<name<<'\n'<<samples.str();
                if(!image.empty()) r.bootImage=std::move(image);
                r.archives.push_back(info);
            } catch(const std::exception& e) {
                ++r.skippedArchives;
                report<<"已跳过："<<name<<(required?"（必需）":"（非启动必需）")<<" - "<<e.what()<<"; "<<describeHeader(path)<<'\n';
                if(required && error.empty()) error=e.what();
            }
        }
        if(r.bootImage.empty()&&error.empty()) error="缺少简体中文启动警告图片";
        report<<"\n通过验证的 FPD 条目总数："<<total<<"；通过的资源包："<<r.archives.size()<<"；缺失的资源包："<<r.missingArchives<<"；跳过的资源包："<<r.skippedArchives<<"\n启动图片 PNG 文件头校验："<<(r.bootImage.empty()?"未通过":"通过")<<"\n";
        if(!error.empty()) report<<"必需启动资源检测失败："<<error<<'\n';
        report<<"\n标题及剧本结构诊断（不包含游戏文本或图片）：\n"<<diagnostics.str();
        report<<"\n完整资源索引已包含所有通过验证的 FPD 条目。\nEPK 文本、标题菜单、剧情执行及音频：本检测版尚未实现。\n";
        finish(); return error.empty();
    } catch(const std::exception& e) {
        error=e.what(); report<<"资源检测失败："<<error<<'\n'; finish(); return false;
    }
}
