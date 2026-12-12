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
#include <unordered_map>
#include <cmath>
#include <cctype>
#include <map>
#include <set>


namespace {
using Bytes = std::vector<uint8_t>;
struct Key {
    std::array<uint8_t,65536> fpd{};
    std::array<uint32_t,1042> epk{};
    bool hasEpk = false;
};
using TextMap = std::unordered_map<std::string,std::string>;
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
void scramble(Bytes& b,const Key& k) { for(size_t i=0;i<b.size();++i) b[i]^=k.fpd[i&65535]; }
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
    Key key{}; std::copy(tab,tab+key.fpd.size(),key.fpd.begin()); auto C=[&](uint32_t i){return le32(crc+4*(i&255));};
    for(uint32_t u=0;u<4096;++u) { uint32_t a=C(((u>>24)&255)^0x41)^0x8c0434; a=(a>>8)^C((u>>16)^a); a=(a>>8)^C((u>>8)^a); uint32_t v=~((a>>8)^C(a^u)); uint8_t be[4]={uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)}; Md5 md; md.update(pw,32); md.update(be,4); uint8_t digest[16]; md.final(digest); for(int j=0;j<16;++j) key.fpd[u*16+j]^=digest[j]; }
    // The game-specific table is not the ordinary OpenSSL Blowfish table.
    // Use the locally imported executable only; do not ship any table bytes.
    try {
        const auto* bf=at(0x2509710,1042*4);
        for(size_t i=0;i<key.epk.size();++i) key.epk[i]=be32(bf+i*4);
        key.hasEpk=true;
    } catch(const std::exception&) { key.hasEpk=false; }
    return key;
}
Bytes inflateBounded(const Bytes& src,size_t limit) {
    require(src.size()<=std::numeric_limits<uInt>::max(),"压缩数据块过大"); z_stream z{}; require(inflateInit(&z)==Z_OK,"zlib 初始化失败");
    struct Guard { z_stream* s; ~Guard(){inflateEnd(s);} } guard{&z};
    z.next_in=const_cast<Bytef*>(src.data()); z.avail_in=static_cast<uInt>(src.size()); Bytes out; std::array<uint8_t,65536> buf{};
    for(;;) { z.next_out=buf.data(); z.avail_out=buf.size(); int r=inflate(&z,Z_NO_FLUSH); size_t n=buf.size()-z.avail_out; require(out.size()<=limit&&n<=limit-out.size(),"解压后数据超出大小限制"); out.insert(out.end(),buf.begin(),buf.begin()+n); if(r==Z_STREAM_END) break; require(r==Z_OK&&n+z.avail_in>0,"压缩数据块无效"); } return out;
}
bool ends(const std::string& s,const std::string& suffix) { return s.size()>=suffix.size()&&s.compare(s.size()-suffix.size(),suffix.size(),suffix)==0; }
// FHA and FSN share the game's modified Blowfish algorithm, but have
// different initialization tables. See the validated FHA table above.
struct EpkCipher {
    std::array<uint32_t,1044> m{};
    uint32_t F(uint32_t x) const {
        return (m[18+(x>>24)]+m[22+((x>>16)&255)])^m[26+((x>>8)&255)]^m[30+(x&255)];
    }
    void enc(uint32_t& l,uint32_t& r) const {
        for(int i=0;i<16;++i){l^=m[i];r^=F(l);std::swap(l,r);}
        std::swap(l,r);l^=m[17];r^=m[16];
    }
    void dec(uint32_t& l,uint32_t& r) const {
        for(int i=17;i>1;--i){l^=m[i];r^=F(l);std::swap(l,r);}
        std::swap(l,r);l^=m[0];r^=m[1];
    }
    EpkCipher(const std::string& stem,const std::array<uint32_t,1042>& t) {
        std::copy_n(t.begin(),18,m.begin());
        size_t n=18;
        for(int k=0;k<4;++k)for(int j=0;j<256;++j)m[18+4*k+j]=t[n++];
        size_t i=0;
        for(int p=0;p<18;++p){uint32_t w=0;for(int b=0;b<4;++b){w=(w<<8)|uint8_t(stem[i]);i=(i+1)%stem.size();}m[p]^=w;}
        uint32_t l=0,r=0;
        for(int p=0;p<18;p+=2){enc(l,r);m[p]=l;m[p+1]=r;}
        for(int k=0;k<4;++k)for(int j=0;j<128;++j){enc(l,r);m[18+4*k+2*j]=l;m[19+4*k+2*j]=r;}
    }
};
// Reject malformed UTF-8, surrogate code points, overlong encodings and NUL.
bool validTextUtf8(const Bytes& b) {
    for(size_t i=0;i<b.size();) {
        uint32_t c=b[i++]; if(c==0)return false;if(c<128)continue;
        unsigned extra=0;uint32_t min=0;
        if(c>=0xc2&&c<=0xdf){c&=31;extra=1;min=0x80;}
        else if(c>=0xe0&&c<=0xef){c&=15;extra=2;min=0x800;}
        else if(c>=0xf0&&c<=0xf4){c&=7;extra=3;min=0x10000;}
        else return false;
        if(extra>b.size()-i)return false;
        for(unsigned j=0;j<extra;++j){uint8_t v=b[i++];if((v&0xc0)!=0x80)return false;c=(c<<6)|(v&63);}
        if(c<min||c>0x10ffff||(c>=0xd800&&c<=0xdfff))return false;
    }return true;
}
bool decodeEpk(const std::string& path,Bytes& d,const Key& key) {
    if(!key.hasEpk||d.size()<48||((d.size()-48)&3))return false;
    size_t n=d.size()-48,plain=be32(d.data()+n+16);
    if(plain>n||plain<4)return false;
    size_t slash=path.rfind('/'),start=slash==std::string::npos?0:slash+1;
    if(path.size()<=start+4)return false;
    EpkCipher bf(path.substr(start,path.size()-start-4),key.epk);
    for(size_t i=0;i+8<=n;i+=8){uint32_t l=be32(d.data()+i),r=be32(d.data()+i+4);bf.dec(l,r);for(int j=0;j<4;++j){d[i+j]=uint8_t(l>>(24-8*j));d[i+4+j]=uint8_t(r>>(24-8*j));}}
    d.resize(plain);
    if(!(d.size()>=4&&(!memcmp(d.data(),"DAT\n",4)||(d.size()>=5&&!memcmp(d.data(),"DAT\r\n",5)))))return false;
    return validTextUtf8(d);
}
size_t collectEpkText(const Bytes& d,TextMap& texts) {
    size_t rows=0;std::istringstream in(std::string(d.begin(),d.end()));std::string line;
    while(std::getline(in,line)) {
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        auto a=line.find("::$$$");if(a==std::string::npos||a==0)continue;
        if(!std::all_of(line.begin(),line.begin()+a,[](char c){return c>='0'&&c<='9';}))continue;
        auto b=line.find("$$$::",a+5);if(b==std::string::npos||b==a+5||!ends(line,"::")||b+5>line.size()-2)continue;
        auto label=line.substr(a+5,b-a-5);auto value=line.substr(b+5,line.size()-2-b-5);
        if(label.rfind("message_",0)==0||label.rfind("flowtext_",0)==0||label.rfind("ir_quiz_",0)==0){texts.emplace(std::move(label),std::move(value));}
        ++rows;
    }return rows;
}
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
// The paths are from the user's v0.5 inventory. Prefer the @2x images in
// pack00m, falling back to @4x in pack00d or the ordinary-resolution images.
struct TitleAssets {
    std::array<Bytes,4> images;
    std::array<int,4> quality{};
};
int titleSlot(const std::string& nm,int& quality) {
    const std::string prefix="root/data/fuzz/release/root/resident/gui/textures/02_title/";
    if(nm.compare(0,prefix.size(),prefix)!=0) return -1;
    const char* stems[]={"title_01","title_02","title_03","mainlogo_ck"};
    for(int i=0;i<4;++i) {
        std::string base=prefix+stems[i];
        if(nm==base+"@2x.webp") {quality=3;return i;}
        if(nm==base+".webp") {quality=2;return i;}
        if(nm==base+"@4x.webp") {quality=1;return i;}
    }
    return -1;
}
// Limited linear reader: only the original first KS file, not the game's VM.
// Resolve the official Chinese EPK label first; KS Japanese is an explicit fallback.
std::string cleanText(const std::string& line) {
    std::string result;
    for(size_t i=0;i<line.size();) {
        if(line[i]=='[') {size_t end=line.find(']',i+1); if(end!=std::string::npos) {
            auto tag=line.substr(i+1,end-i-1); if(tag=="r"||tag=="lr") result+='\n';
            i=end+1;continue;
        }}
        result+=line[i++];
    }
    while(!result.empty()&&(result.back()=='\r'||result.back()=='\n'||result.back()==' '))result.pop_back();
    return result;
}
void parseOpening(const Bytes& d,const TextMap& texts,FhaProbeResult& out) {
    std::istringstream in(std::string(d.begin(),d.end())); std::string line,page;
    auto flush=[&](){if(!page.empty()){out.openingPages.push_back(std::move(page));page.clear();}};
    while(std::getline(in,line)) {
        if(line.compare(0,3,"\xef\xbb\xbf")==0)line.erase(0,3);
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.rfind("*page",0)==0){flush();continue;}
        if(!line.empty()&&line[0]=='@') {++out.openingCommands;if(line=="@pg")flush();else if(line=="@r"&&!page.empty())page+='\n';continue;}
        if(line.rfind("$$$message_",0)!=0)continue;
        size_t pos=line.find(";;"),end=line.find("$$$",3);if(end==std::string::npos)continue;
        auto it=texts.find(line.substr(3,end-3));
        std::string text;
        if(it!=texts.end()) { text=cleanText(it->second); if(!text.empty()) ++out.openingChinese; }
        if(text.empty()) {
            if(pos==std::string::npos)continue;
            text=cleanText(line.substr(pos+2));if(text.empty())continue;
            ++out.openingFallback;
        }
        if(!page.empty()&&page.back()!='\n')page+='\n';
        page+=text;++out.openingMessages;
    }flush();
}
// Parse only the verified GUTL string-pool structure. This does not interpret
// widget properties, animation tracks or coordinates.
size_t layoutStringCount(const Bytes& d) {
    if(d.size()<32||memcmp(d.data(),"GUTL",4)||le32(d.data()+4)!=d.size())return 0;
    size_t index=le32(d.data()+16), values=le32(d.data()+24), pool=le32(d.data()+28);
    if(index<32||index>values||values>pool||pool>=d.size()||(values-index)%4)return 0;
    // Offsets in the table may have a different base; count NUL-terminated
    // printable runs in the final string pool, without assigning semantics.
    size_t count=0,len=0;
    for(size_t i=pool;i<d.size();++i){unsigned c=d[i];if(c==0){if(len>=2)++count;len=0;}else if(c>=32&&c<127)++len;else len=0;}
    return count;
}
void collectPreview(const std::string& nm,const Bytes& d,FhaProbeResult& r) {
    const std::string pre="root/data/fuzz/release/root/resident/gui/";
    if(nm==pre+"layers/title_h.gutb")r.layoutStrings=layoutStringCount(d);
    else if(nm==pre+"textures/hollow/mp_huyuki_day.webp")r.mapImage=d;
    else if(nm==pre+"font/FOT-TsukuMinPr6N-M.otf")r.readerFont=d;
    else if(nm==pre+"font/TT-arshanghaisongg30_db.ttf")r.uiFont=d;
    else if(nm=="root/data/fuzz/release/root/resident/sound/se14_decide_title.fcd") {
        // This actual resident SE has an unencrypted Ogg stream at its FCD offset.
        if(d.size()>=16&&!memcmp(d.data(),"FCD\0",4)) {
            size_t off=be32(d.data()+8); if(off>=12&&off<=d.size()-4&&!memcmp(d.data()+off,"OggS",4))r.clickOgg.assign(d.begin()+off,d.end());
        }
    } else {
        const char* stems[]={"t_newgame_3","t_continue_3","t_config_3"};
        for(size_t i=0;i<3;++i)if(nm==pre+"textures/02_title/"+stems[i]+"@2x.webp")r.titleButtons[i]=d;
    }
}
bool previewSample(const std::string& nm) {
    const std::string pre="root/data/fuzz/release/root/resident/gui/";
    return nm=="root/data/kag/真・冒頭-01.ks"||nm==pre+"layers/title_h.gutb"||
        nm==pre+"textures/hollow/mp_huyuki_day.webp"||nm==pre+"font/FOT-TsukuMinPr6N-M.otf"||nm==pre+"font/TT-arshanghaisongg30_db.ttf"||
        nm=="root/data/fuzz/release/root/resident/sound/se14_decide_title.fcd"||
        nm==pre+"textures/02_title/t_newgame_3@2x.webp"||nm==pre+"textures/02_title/t_continue_3@2x.webp"||nm==pre+"textures/02_title/t_config_3@2x.webp";
}
FhaArchiveInfo inspect(const std::string& path,const std::string& name,const Key& key,Bytes& png,TitleAssets& title,FhaProbeResult& preview,std::ostream& inventory,std::ostream& diagnostics) {
    std::ifstream f(path,std::ios::binary); require(bool(f),"无法打开："+name); uint64_t len=length(f); require(len>=56,"FPD 文件不完整："+name); auto h=read(f,0,56); require(!memcmp(h.data(),"FPD\0",4),"不是 FPD 格式："+name); uint32_t ver=be32(h.data()+4); uint64_t n=be64(h.data()+8), base=be64(h.data()+16); require((ver==1||ver==2)&&base>=56&&base<=len&&base-56<=64*1024*1024&&n<=(base-56)/32,"FPD 索引无效："+name);
    auto idx=read(f,56,size_t(base-56)); scramble(idx,key); Bytes names(idx.begin()+size_t(n*32),idx.end()); if(ver==2) names=inflateBounded(names,128*1024*1024);
    FhaArchiveInfo info{name,size_t(n),0,0,0};
    size_t samples=0; Bytes openingScript; TextMap chineseTexts;
    for(uint64_t i=0;i<n;++i) { auto p=idx.data()+i*32; auto no=be64(p), off=be64(p+8), size=be64(p+16), raw=be64(p+24); require(no<names.size()&&off<=len-base&&size<=len-base-off,"FPD 条目无效："+name); auto s=names.begin()+size_t(no), e=std::find(s,names.end(),0); require(e!=names.end(),"FPD 资源名称无效："+name); std::string nm(s,e); inventory<<name<<"\t"<<size<<"\t"<<raw<<"\t"<<nm<<"\n"; if(ends(nm,".ks")||ends(nm,".fcf")) ++info.scenarios; if(ends(nm,".epk")) ++info.textTables; if(nm.find("title")!=std::string::npos&&(ends(nm,".gut")||ends(nm,".gutb"))) ++info.titleLayouts;
        if(name=="obb/pack00m.bin"||name=="obb/pack00d.bin") {
            int quality=0, slot=titleSlot(nm,quality);
            if(slot>=0&&quality>title.quality[slot]&&size>0&&size<=16*1024*1024&&raw<=16*1024*1024) {
                try {
                    auto image=read(f,base+off,size_t(size)); scramble(image,key);
                    if(raw) {image=inflateBounded(image,size_t(raw));require(image.size()==raw,"图片解压长度不匹配");}
                    require(image.size()>=12&&!memcmp(image.data(),"RIFF",4)&&!memcmp(image.data()+8,"WEBP",4),"WebP 文件头无效");
                    title.images[slot]=std::move(image);title.quality[slot]=quality;
                    diagnostics<<"  标题素材读取通过："<<nm<<'\n';
                }catch(const std::exception& e){diagnostics<<"  标题素材读取失败："<<nm<<"："<<e.what()<<'\n';}
            }
        }
        if(name=="obb/pack00m.bin"&&previewSample(nm)&&size>0&&size<=32*1024*1024&&raw<=32*1024*1024) {
            try {auto d=read(f,base+off,size_t(size));scramble(d,key);if(raw){d=inflateBounded(d,size_t(raw));require(d.size()==raw,"预览资源长度错误");}if(nm=="root/data/kag/真・冒頭-01.ks") openingScript=std::move(d); else collectPreview(nm,d,preview);}
            catch(const std::exception& e){diagnostics<<"  预览资源失败："<<nm<<"："<<e.what()<<'\n';}
        }
        if(name=="obb/pack00m.bin"&&nm.rfind("root/data/locale/ck/epk/",0)==0&&ends(nm,".epk")) {
            try {
                require(size>0&&size<=16*1024*1024&&raw<=16*1024*1024,"EPK 大小超出限制");
                auto d=read(f,base+off,size_t(size));scramble(d,key);
                if(raw){d=inflateBounded(d,size_t(raw));require(d.size()==raw,"EPK 解压长度不匹配");}
                require(decodeEpk(nm,d,key),"EPK DAT 文件头或 UTF-8 校验失败");
                preview.chineseRows+=collectEpkText(d,chineseTexts);++preview.chineseTables;
            } catch(const std::exception& e) {
                ++preview.failedChineseTables;
                diagnostics<<"  中文 EPK 读取失败："<<nm<<"："<<e.what()<<'\n';
            }
        }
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
    if(!openingScript.empty())parseOpening(openingScript,chineseTexts,preview);
    return info;
}
}
bool fhaProbe(const std::string& dir,FhaProbeResult& r,std::string& error) {
    r={}; error.clear();
    std::ostringstream report, inventory, diagnostics;
    report<<"FHA 资源检测报告 v0.12（iOS 显示修复）\n";
    inventory<<"资源包\t存储大小（字节）\t原始大小字段（字节）\t资源原始路径\n";
    size_t total=0; TitleAssets title;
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
                Bytes image; TitleAssets localTitle; FhaProbeResult localPreview; std::ostringstream items, samples;
                auto info=inspect(path,name,key,image,localTitle,localPreview,items,samples);
                total+=info.entries;
                report<<name<<": "<<info.entries<<" 个条目，"<<info.scenarios<<" 个剧本，"<<info.textTables<<" 个 EPK 文本表，"<<info.titleLayouts<<" 个标题布局\n";
                inventory<<items.str();
                if(!samples.str().empty()) diagnostics<<"资源包："<<name<<'\n'<<samples.str();
                if(!image.empty()) r.bootImage=std::move(image);
                for(size_t i=0;i<title.images.size();++i) if(localTitle.quality[i]>title.quality[i]) {
                    title.images[i]=std::move(localTitle.images[i]); title.quality[i]=localTitle.quality[i];
                }
                if(name=="obb/pack00m.bin") {
                    r.titleButtons=std::move(localPreview.titleButtons);r.mapImage=std::move(localPreview.mapImage);
                    r.clickOgg=std::move(localPreview.clickOgg);r.readerFont=std::move(localPreview.readerFont);r.uiFont=std::move(localPreview.uiFont);
                    r.openingPages=std::move(localPreview.openingPages);r.openingMessages=localPreview.openingMessages;
                    r.openingCommands=localPreview.openingCommands;r.layoutStrings=localPreview.layoutStrings;
                    r.chineseTables=localPreview.chineseTables;r.failedChineseTables=localPreview.failedChineseTables;r.chineseRows=localPreview.chineseRows;
                    r.openingChinese=localPreview.openingChinese;r.openingFallback=localPreview.openingFallback;
                }
                r.archives.push_back(info);
            } catch(const std::exception& e) {
                ++r.skippedArchives;
                report<<"已跳过："<<name<<(required?"（必需）":"（非启动必需）")<<" - "<<e.what()<<"; "<<describeHeader(path)<<'\n';
                if(required && error.empty()) error=e.what();
            }
        }
        for(size_t i=0;i<3;++i) r.titleBackgrounds[i]=std::move(title.images[i]);
        r.titleLogo=std::move(title.images[3]);
        report<<"\n标题背景素材："<<std::count_if(r.titleBackgrounds.begin(),r.titleBackgrounds.end(),[](const Bytes& b){return !b.empty();})<<"/3；中文 Logo："<<(r.titleLogo.empty()?"未找到":"WebP 文件头校验通过")<<'\n';
        if(r.bootImage.empty()&&error.empty()) error="缺少简体中文启动警告图片";
        report<<"\n通过验证的 FPD 条目总数："<<total<<"；通过的资源包："<<r.archives.size()<<"；缺失的资源包："<<r.missingArchives<<"；跳过的资源包："<<r.skippedArchives<<"\n启动图片 PNG 文件头校验："<<(r.bootImage.empty()?"未通过":"通过")<<"\n";
        if(!error.empty()) report<<"必需启动资源检测失败："<<error<<'\n';
        report<<"\n标题及剧本结构诊断（不包含游戏文本或图片）：\n"<<diagnostics.str();
        report<<"\n完整资源索引已包含所有通过验证的 FPD 条目。\n本版增加按消息边界的剧情演出、内部素材按需读取、明文 Ogg/WAV 播放和四日地图测试入口。原版 GUTL 控件、完整剧情指令、加密语音及原版事件解锁未实现。\n";
        report<<"\n综合预览：首段剧本页="<<r.openingPages.size()<<"，文本段="<<r.openingMessages<<"，@指令行（原始统计）="<<r.openingCommands<<"，GUTL 可打印字符串候选="<<r.layoutStrings<<"；地图贴图="<<(!r.mapImage.empty()?"已读取":"缺失")<<"；菜单 Ogg="<<(!r.clickOgg.empty()?"已读取":"缺失")<<"；阅读字体="<<(!r.readerFont.empty()?"已读取":"缺失")<<'\n';
        report<<"官方简体中文 EPK：通过="<<r.chineseTables<<"；失败="<<r.failedChineseTables<<"；文本记录="<<r.chineseRows<<"；首段中文匹配="<<r.openingChinese<<"/"<<r.openingMessages<<"；日文回退="<<r.openingFallback<<'\n';
        finish(); return error.empty();
    } catch(const std::exception& e) {
        error=e.what(); report<<"资源检测失败："<<error<<'\n'; finish(); return false;
    }
}

// The inner pack files can be gigabytes in size. Keep only their index and
// read individual byte ranges on demand; never inflate/copy the whole pack.
namespace {
struct FhaEntry { std::string file; uint64_t offset=0,size=0,raw=0,keypos=0; float scale=1; };
std::string asciiLower(std::string s){for(char& c:s)if(c>='A'&&c<='Z')c+=32;return s;}
std::string stemName(std::string s){auto slash=s.find_last_of("/\\");if(slash!=std::string::npos)s.erase(0,slash+1);auto dot=s.rfind('.');if(dot!=std::string::npos)s.resize(dot);return asciiLower(s);}
std::vector<std::string> splitBy(const std::string& s,const std::string& delim){std::vector<std::string> v;size_t p=0;for(;;){auto q=s.find(delim,p);v.push_back(s.substr(p,q==std::string::npos?q:q-p));if(q==std::string::npos)break;p=q+delim.size();}return v;}
std::string trimSpace(std::string s){while(!s.empty()&&std::isspace((unsigned char)s.back()))s.pop_back();size_t i=0;while(i<s.size()&&std::isspace((unsigned char)s[i]))++i;return s.substr(i);}
Bytes loadEntry(const FhaEntry& e,const Key& k){
    require(e.size<=64ull*1024*1024&&e.raw<=64ull*1024*1024,"单个资源超过64MB限制");
    std::ifstream f(e.file,std::ios::binary);require(bool(f),"资源包无法打开");auto d=read(f,e.offset,size_t(e.size));
    for(size_t i=0;i<d.size();++i)d[i]^=k.fpd[(e.keypos+i)&65535];
    if(e.raw){d=inflateBounded(d,size_t(e.raw));require(d.size()==e.raw,"资源长度错误");}return d;
}
std::map<std::string,FhaEntry> runtimeIndex(const std::string& path,const Key& k){
    std::ifstream f(path,std::ios::binary);require(bool(f),"无法打开资源包");auto len=length(f);require(len>=56,"资源包太短");auto h=read(f,0,56);require(!memcmp(h.data(),"FPD\0",4),"非FPD资源包");auto n=be64(h.data()+8),base=be64(h.data()+16);auto ver=be32(h.data()+4);
    require((ver==1||ver==2)&&base>=56&&base<=len&&base-56<=64*1024*1024&&n<=(base-56)/32,"FPD索引异常");auto idx=read(f,56,size_t(base-56));scramble(idx,k);Bytes names(idx.begin()+size_t(n*32),idx.end());if(ver==2)names=inflateBounded(names,128*1024*1024);
    std::map<std::string,FhaEntry> entries;
    for(size_t i=0;i<n;++i){auto p=idx.data()+i*32;auto no=be64(p),off=be64(p+8),size=be64(p+16),raw=be64(p+24);require(no<names.size()&&off<=len-base&&size<=len-base-off,"FPD条目范围异常");auto s=names.begin()+size_t(no),e=std::find(s,names.end(),0);require(e!=names.end(),"名称未终止");entries.emplace(std::string(s,e),FhaEntry{path,base+off,size,raw,0,1});}return entries;
}
struct Command {std::string name;std::map<std::string,std::string> a;std::string get(const std::string& k)const{auto i=a.find(k);return i==a.end()?"":i->second;}int num(const std::string& k,int def=0)const{try{return std::stoi(get(k));}catch(...){return def;}}};
Command parseCommand(const std::string& line){Command c;size_t i=1;while(i<line.size()&&!std::isspace((unsigned char)line[i]))c.name+=line[i++];while(i<line.size()){while(i<line.size()&&std::isspace((unsigned char)line[i]))++i;if(i>=line.size()||line[i]==';')break;size_t b=i;while(i<line.size()&&line[i]!='='&&!std::isspace((unsigned char)line[i]))++i;if(i>=line.size()||line[i]!='='){while(i<line.size()&&!std::isspace((unsigned char)line[i]))++i;continue;}auto key=line.substr(b,i-b);++i;std::string val;if(i<line.size()&&(line[i]=='\"'||line[i]=='\'')){char q=line[i++];while(i<line.size()&&line[i]!=q)val+=line[i++];if(i<line.size())++i;}else{while(i<line.size()&&!std::isspace((unsigned char)line[i]))val+=line[i++];}c.a[key]=val;}return c;}
// Layer identity is independent of z/index. Position aliases follow the FSN engine.
std::string normFhaPos(std::string p){if(p=="l")return "left";if(p=="r")return "right";if(p=="lc")return "leftcenter";if(p=="rc")return "rightcenter";if(p=="c")return "center";return p;}
int charSlot(const std::string& p){return p=="left"?0:p=="right"?1:p=="leftcenter"?2:p=="rightcenter"?3:4;}
bool hasNumber(const Command& c,const char* key){auto a=c.get(key);if(a.empty())return false;try{size_t n=0;auto v=std::stoi(a,&n);return n==a.size()&&v>=0&&v<=100000;}catch(...){return false;}}
int fgSlot(const Command& c){return hasNumber(c,"layer")?c.num("layer"):hasNumber(c,"index")?100001+c.num("index"):200001;}
void sortLayers(FhaFrame& st){std::sort(st.layers.begin(),st.layers.end(),[](const FhaLayer&a,const FhaLayer&b){return a.index!=b.index?a.index<b.index:a.slot<b.slot;});}
void applyLayer(FhaFrame& st,FhaLayer l){st.layers.erase(std::remove_if(st.layers.begin(),st.layers.end(),[&](const FhaLayer& a){return a.slot==l.slot||(!l.position.empty()&&a.position==l.position);}),st.layers.end());if(st.layers.size()<64)st.layers.push_back(std::move(l));sortLayers(st);}
FhaVisualState visualState(const FhaFrame& f){return {f.background,f.layers,f.bgScale,f.bgX,f.bgY};}
bool floatValue(const std::string& str,float& v){try{size_t end=0;auto a=trimSpace(str);v=std::stof(a,&end);return end==a.size()&&std::isfinite(v)&&std::abs(v)<=100000;}catch(...){return false;}}
float number(const Command& c,const char* k,float fallback){float v;return floatValue(c.get(k),v)?v:fallback;}
bool groups(const std::string& text,std::vector<std::vector<std::string>>& result,size_t maxFields){size_t p=0;while(p<text.size()){while(p<text.size()&&std::isspace((unsigned char)text[p]))++p;if(p==text.size())break;if(text[p]!='('||result.size()>=64)return false;auto e=text.find(')',p+1);if(e==std::string::npos)return false;auto fields=splitBy(text.substr(p+1,e-p-1),",");if(fields.size()>maxFields)return false;for(auto& f:fields){f=trimSpace(f);float v;if(!f.empty()&&!floatValue(f,v))return false;}result.push_back(std::move(fields));p=e+1;}return !result.empty();}
std::string actorName(const std::string& s){auto n=stemName(s);auto d=n.find_first_of("0123456789");return d==std::string::npos||d==0?std::string():n.substr(0,d);}
void parseScene(const Bytes& bytes,const TextMap& texts,FhaScene& out){
    std::istringstream in(std::string(bytes.begin(),bytes.end()));std::string line;FhaFrame st;st.background="black";size_t pageStart=0;unsigned lineBreaks=0;size_t scriptLine=0;FhaVisualState before,frozen;bool hasFrozen=false;int timelineMs=0;size_t timelineKeys=0;
    auto append=[&](FhaVisualStep step){if(step.ms<=0||step.keys.empty())return;if(st.timeline.size()>=128||timelineMs>=120000||timelineKeys+step.keys.size()>512){++out.unsupported["visual:timeline-limit"];return;}step.ms=std::min(step.ms,120000-timelineMs);timelineMs+=step.ms;timelineKeys+=step.keys.size();st.timeline.push_back(std::move(step));};
    auto emit=[&](std::string text){if(text.empty())return;st.text=std::move(text);st.pageStart=pageStart;st.lineBreaks=lineBreaks;st.scriptLine=scriptLine;lineBreaks=0;out.frames.push_back(st);st.visualTrace.clear();st.text.clear();st.sounds.clear();st.voice.clear();st.transitionMs=0;st.waitMs=0;st.timeline.clear();timelineMs=0;timelineKeys=0;if(hasFrozen){++out.unsupported["visual:back-page-at-message"];hasFrozen=false;}};
    auto duration=[&](const Command& c,int def=0){return std::clamp(c.num("time",def),0,120000);};
    auto transition=[&](const Command& c,FhaVisualStep::Kind kind=FhaVisualStep::Crossfade,int def=0){
        st.transitionMs=duration(c,def);if(c.get("page")=="back"){if(!hasFrozen){frozen=before;hasFrozen=true;}return;}
        if(hasFrozen&&c.name!="transex"&&c.name!="transexT"&&c.name!="transex_w"&&c.name!="trans"&&c.name!="redraw")return;
        FhaVisualStep step;step.kind=kind;step.ms=st.transitionMs;step.accel=std::clamp(number(c,"accel",0),-8.f,8.f);step.keys={hasFrozen?frozen:before,visualState(st)};hasFrozen=false;
        if(c.name=="ld_notrans"||c.name=="cl_notrans")step.ms=0;
        step.rule=c.get("method")=="crossfade"||c.get("rule")=="クロスフェード"?"":c.get("rule");step.vague=std::clamp(number(c,"vague",64)/255.f,0.f,1.f);append(std::move(step));};
    auto geometry=[&](FhaLayer& l,const Command& c){if(hasNumber(c,"index"))l.index=c.num("index");if(c.a.count("left")){l.explicitX=true;l.x=number(c,"left",l.x);l.scriptX=false;}if(c.a.count("top")){l.explicitY=true;l.y=number(c,"top",l.y);l.scriptY=false;}if(c.a.count("opacity"))l.alpha=std::clamp(number(c,"opacity",255),0.f,255.f)/255.f;if(c.a.count("mag"))l.scale=std::clamp(number(c,"mag",l.scale),0.f,16.f);if(c.a.count("deg"))l.rotation=number(c,"deg",l.rotation);if(c.a.count("fliplr"))l.flipX=c.get("fliplr")=="true"||c.get("fliplr")=="1";if(c.a.count("flipud"))l.flipY=c.get("flipud")=="true"||c.get("flipud")=="1";};
    auto fg=[&](const Command& c,const std::string& asset,int slot,std::string pos){if(asset.empty())return;FhaLayer l;l.asset=asset;l.position=pos;l.slot=slot;geometry(l,c);applyLayer(st,std::move(l));};
    auto ld=[&](const Command& c,const std::string& asset,std::string pos){if(asset.empty())return;pos=normFhaPos(pos);int slot=hasNumber(c,"layer")?c.num("layer"):-1;if(slot>=0&&pos.empty())for(auto& l:st.layers)if(l.slot==slot)pos=l.position;if(pos.empty())pos="center";if(slot<0){slot=charSlot(pos);for(auto& l:st.layers)if(l.position==pos){slot=l.slot;break;}}fg(c,asset,slot,pos);};
    auto erase=[&](auto pred){auto before=st.layers.size();st.layers.erase(std::remove_if(st.layers.begin(),st.layers.end(),pred),st.layers.end());return before!=st.layers.size();};
    auto target=[&](const Command& c,const std::string& name){std::vector<size_t> hits;auto pos=normFhaPos(c.get("pos"));auto targetValue=trimSpace(c.get("target"));auto targetPos=normFhaPos(targetValue);bool targetIsPos=targetPos=="left"||targetPos=="right"||targetPos=="leftcenter"||targetPos=="rightcenter"||targetPos=="center"||targetPos=="all";if(targetIsPos)pos=targetPos;std::string wanted=name;auto wantedPos=normFhaPos(wanted);bool wantedIsPos=wantedPos=="left"||wantedPos=="right"||wantedPos=="leftcenter"||wantedPos=="rightcenter"||wantedPos=="center"||wantedPos=="all";if(wantedIsPos){pos=wantedPos;wanted.clear();}if(wanted.empty()&&!targetValue.empty()&&!targetIsPos&&targetValue!="all")wanted=targetValue;for(size_t i=0;i<st.layers.size();++i){auto& l=st.layers[i];if(hasNumber(c,"layer")&&l.slot!=c.num("layer"))continue;if(!hasNumber(c,"layer")&&hasNumber(c,"index")&&l.index!=c.num("index"))continue;if(!pos.empty()&&l.position!=pos)continue;if(!wanted.empty()){auto actual=stemName(l.asset),expected=stemName(wanted);auto actualActor=actorName(l.asset),expectedActor=actorName(wanted);if(actual!=expected&&(actualActor.empty()||actualActor!=expectedActor))continue;}hits.push_back(i);}return hits;};
    while(std::getline(in,line)){
        ++scriptLine;if(line.compare(0,3,"\xef\xbb\xbf")==0)line.erase(0,3);line=trimSpace(line);if(line.rfind("*page",0)==0){pageStart=out.frames.size();lineBreaks=0;continue;}if(line.empty()||line[0]==';'||line[0]=='*')continue;
        if(line.rfind("$$$message_",0)==0){auto end=line.find("$$$",3);if(end==std::string::npos)continue;auto it=texts.find(line.substr(3,end-3));std::string t;if(it!=texts.end())t=cleanText(it->second);if(!t.empty())++out.matched;else{auto pos=line.find(";;");if(pos==std::string::npos)continue;t=cleanText(line.substr(pos+2));if(t.empty())continue;++out.fallback;}emit(std::move(t));continue;}
        if(line[0]!='@')continue;auto c=parseCommand(line);auto n=c.name,s=c.get("storage");if(s.empty())s=c.get("file");++out.commands;before=visualState(st);if((c.get("nowait")=="true"||c.get("nowait")=="1")&&(n=="move"||n=="movefg"||n=="dash"||n=="dashcombo"||n=="quake"||n=="shock"))++out.unsupported[n+":parallel-timing"];
        if(n=="fadein"||n=="bg"){if(!s.empty()){st.background=s;st.bgScale=1;st.bgX=960;st.bgY=540;}if(!c.a.count("noclear"))st.layers.clear();transition(c);}
        else if(n=="blackout"||n=="whiteout"||n=="black"||n=="white"||n=="flushover"){st.background=(n=="blackout"||n=="black")?"black":"white";st.layers.clear();st.bgScale=1;st.bgX=960;st.bgY=540;transition(c,FhaVisualStep::Crossfade,n=="blackout"?1000:0);}
        else if(n=="dash"||n=="dashcombo"||n=="dashcomboT"){if(!s.empty()&&s!=st.background){st.background=s;st.bgScale=1;}if(c.get("hidefg")=="true")st.layers.clear();st.bgX=number(c,"cx",640)*1.5f;st.bgY=number(c,"cy",360)*1.5f;float mag=std::clamp(number(c,"mag",1),.05f,16.f);auto start=visualState(st);start.bgScale=std::clamp(number(c,"imag",mag),.05f,16.f);st.bgScale=mag;if(c.get("page")!="back")before=std::move(start);transition(c,FhaVisualStep::Motion);}
        else if(n=="stopdash")++out.unsupported["stopdash:async-stop"];
        else if(n=="rep"){if(!c.get("bg").empty()){st.background=c.get("bg");st.bgScale=1;st.bgX=960;st.bgY=540;}st.layers.clear();auto a=splitBy(c.get("storages"),","),ids=splitBy(c.get("indexes"),","),xs=splitBy(c.get("lefts"),","),ys=splitBy(c.get("tops"),","),ps=splitBy(c.get("opacities"),","),poss=splitBy(c.get("poss"),",");for(size_t i=0;i<a.size();++i){if(a[i].empty()||a[i]=="white")continue;Command copy;auto put=[&](const char* k,const std::vector<std::string>& v){if(i<v.size()&&!v[i].empty())copy.a[k]=v[i];};put("index",ids);put("left",xs);put("top",ys);put("opacity",ps);auto pos=i<poss.size()?normFhaPos(poss[i]):"";if(!pos.empty())ld(copy,a[i],pos);else fg(copy,a[i],hasNumber(copy,"index")?fgSlot(copy):200002+int(i),"");}transition(c);}
        else if(n=="ld"||n=="ld_auto"||n=="ld_notrans"||n=="ldT"){ld(c,s,c.get("pos"));transition(c);}
        else if(n=="ldall"||n=="ldallT"){erase([](const FhaLayer& l){return !l.position.empty();});for(auto k:{"l","r","c","lc","rc"}){Command copy;auto z=c.get(std::string("i")+k);if(!z.empty())copy.a["index"]=z;ld(copy,c.get(k),k);}transition(c);}
        else if(n=="cl"||n=="cl_auto"||n=="cl_notrans"||n=="clT"||n=="clall"){auto pos=normFhaPos(c.get("pos"));if(n=="clall")pos="all";erase([&](const FhaLayer& l){return !l.position.empty()&&(pos.empty()||pos=="all"||l.position==pos)&&(!hasNumber(c,"layer")||l.slot==c.num("layer"));});transition(c);}
        else if(n=="fg"||n=="imageex"||n=="image"){int slot=fgSlot(c);if(c.get("visible")=="false")erase([&](const FhaLayer& l){return l.slot==slot;});else {auto pos=normFhaPos(c.get("pos"));for(auto& l:st.layers)if(l.slot==slot&&pos.empty())pos=l.position;fg(c,s.empty()?c.get("file"):s,slot,pos);}transition(c);}
        else if(n=="chgfg"){if(s.empty())s=c.get("file");auto selector=!c.get("target").empty()?c.get("target"):c.get("last");auto hits=target(c,selector);bool explicitTarget=hasNumber(c,"layer")||hasNumber(c,"index")||!c.get("pos").empty()||!selector.empty();if(hits.empty()&&explicitTarget)hits=target(c,"");if(!explicitTarget){hits.clear();auto who=actorName(s);if(!who.empty())for(size_t i=0;i<st.layers.size();++i)if(actorName(st.layers[i].asset)==who)hits.push_back(i);if(hits.empty()&&st.layers.size()==1)hits.push_back(0);}if(hits.size()==1&&!s.empty()){auto& l=st.layers[hits[0]];l.asset=s;geometry(l,c);sortLayers(st);}else ++out.unsupported["chgfg:target"];transition(c);}
        else if(n=="clfg"){auto pos=normFhaPos(c.get("pos"));auto names=splitBy(c.get("storages"),",");bool explicitTarget=hasNumber(c,"layer")||hasNumber(c,"index")||!s.empty()||!c.get("storages").empty()||(!pos.empty()&&pos!="all");if(c.a.count("range")){++out.unsupported["clfg:range"];}else if(!erase([&](const FhaLayer& l){if(!explicitTarget)return l.position.empty();return (!hasNumber(c,"layer")||l.slot==c.num("layer"))&&(!hasNumber(c,"index")||l.index==c.num("index"))&&(s.empty()||stemName(s)==stemName(l.asset))&&(c.get("storages").empty()||std::any_of(names.begin(),names.end(),[&](const std::string& a){return stemName(a)==stemName(l.asset);}))&&(pos.empty()||pos=="all"||l.position==pos);})&&explicitTarget)++out.unsupported["clfg:target"];transition(c);}
        else if(n=="movefg"||n=="move"||n=="opacity"){
            bool affine=c.a.count("affine")||c.a.count("base"), path=c.a.count("path");std::vector<std::vector<std::string>> keyGroups;
            if((affine&&path)||(path&&!groups(c.get("path"),keyGroups,4))||(affine&&c.a.count("affine")&&!groups(c.get("affine"),keyGroups,7))){++out.unsupported[n+":keyframes"];continue;}
            auto selector=!c.get("target").empty()?c.get("target"):s;auto hits=target(c,selector);bool explicitSelector=hasNumber(c,"layer")||hasNumber(c,"index")||!c.get("pos").empty()||!c.get("target").empty();if(hits.empty()&&explicitSelector)hits=target(c,"");if(affine&&!c.get("base").empty()){int slot=fgSlot(c);std::string pos;int order=c.num("index",1000);for(auto& l:st.layers)if(l.slot==slot){pos=l.position;order=l.index;break;}FhaLayer l;l.asset=c.get("base");l.slot=slot;l.position=pos;l.index=order;applyLayer(st,l);hits.clear();for(size_t i=0;i<st.layers.size();++i)if(st.layers[i].slot==slot)hits.push_back(i);}
            if(hits.size()!=1){++out.unsupported[n+":target"];continue;}
            auto& l=st.layers[hits[0]];FhaVisualStep step;step.kind=FhaVisualStep::Motion;step.ms=duration(c);step.accel=std::clamp(number(c,"accel",0),-8.f,8.f);
            if(affine){l.affine=true;l.explicitX=l.explicitY=true;l.scriptX=l.scriptY=false;l.x=number(c,"px",640)*1.5f;l.y=number(c,"py",360)*1.5f;l.rotation=number(c,"deg",0);l.scale=std::clamp(number(c,"mag",1),0.f,16.f);l.alpha=std::clamp(number(c,"opacity",255),0.f,255.f)/255.f;l.pivotXSet=c.a.count("cx");l.pivotYSet=c.a.count("cy");l.pivotX=number(c,"cx",0)*1.5f;l.pivotY=number(c,"cy",0)*1.5f;}
            step.keys.push_back(visualState(st));
            if(affine||path){if(path&&(c.a.count("mx")||c.a.count("my")))++out.unsupported[n+":path-pivot"];for(auto& g:keyGroups){auto val=[&](size_t i,float& v){return i<g.size()&&floatValue(g[i],v);};float v;if(val(0,v)){l.explicitX=true;l.scriptX=path;l.x=affine?v*1.5f:v;}if(val(1,v)){l.explicitY=true;l.scriptY=path;l.y=affine?v*1.5f:v;}if(affine){if(val(2,v))l.rotation=v;if(val(3,v))l.scale=std::clamp(v,0.f,16.f);if(val(4,v))l.alpha=std::clamp(v,0.f,255.f)/255.f;if(val(5,v)){l.pivotXSet=true;l.pivotX=v*1.5f;}if(val(6,v)){l.pivotYSet=true;l.pivotY=v*1.5f;}}else{l.affine=false;if(val(2,v))l.alpha=std::clamp(v,0.f,255.f)/255.f;if(val(3,v))l.scale=std::clamp(v,0.f,16.f);}step.keys.push_back(visualState(st));}}
            else{if(l.affine&&(c.a.count("left")||c.a.count("top"))){++out.unsupported[n+":affine-to-top-left"];l.affine=false;}geometry(l,c);step.keys.push_back(visualState(st));}
            sortLayers(st);if(c.get("page")=="back"){if(!hasFrozen){frozen=before;hasFrozen=true;}}else if(!hasFrozen)append(std::move(step));
        }
        else if(n=="quake"||n=="quakeT"||n=="shock"||n=="shockT"){FhaVisualStep step;step.kind=FhaVisualStep::Shake;step.ms=duration(c,500);step.shakeX=std::clamp(number(c,"hmax",10)*1.5f,0.f,300.f);step.shakeY=std::clamp(number(c,"vmax",10)*1.5f,0.f,300.f);step.keys={visualState(st)};append(std::move(step));}
        else if(n=="wm"||n=="wt"||n=="wquake"||n=="wshock"){} // playback is serial, so these waits are implicit
        else if(n=="stopmove"||n=="stopquake")++out.unsupported[n+":async-stop"];
        else if(n=="superpose"){Command copy=c;fg(copy,s,400001,"");for(auto& l:st.layers)if(l.slot==400001){l.index=200000;l.x=l.y=0;l.explicitX=l.explicitY=true;}sortLayers(st);transition(c);}
        else if(n=="superpose_off"){erase([](const FhaLayer& l){return l.slot==400001;});transition(c);}
        else if(n=="play"){st.bgm=s;st.bgmVolume=std::clamp(c.num("volume",100),0,100);st.bgmLoop=c.get("loop")!="false"&&c.get("loop")!="0";}
        else if(n=="fadebgm")st.bgmVolume=std::clamp(c.num("volume",100),0,100);
        else if(n=="playstop")st.bgm.clear();
        else if(n=="say"){st.voice=s;}
        else if(n=="se"&&!s.empty())st.sounds.push_back({s,std::clamp(c.num("volume",100),0,100),false});
        else if(n=="seloop"){st.ambient=s;st.ambientVolume=std::clamp(c.num("volume",100),0,100);}
        else if(n=="sestop"){if(s.empty()||stemName(s)==stemName(st.ambient))st.ambient.clear();}
        else if(n=="fadese"){if(s.empty()||stemName(s)==stemName(st.ambient))st.ambientVolume=std::clamp(c.num("volume",100),0,100);else ++out.unsupported["fadese:target"];}
        else if(n=="setnighttime")st.night=true;
        else if(n=="setdaytime")st.night=false;
        else if(n=="wait"){FhaVisualStep step;step.kind=FhaVisualStep::Hold;step.ms=duration(c);step.keys={hasFrozen?frozen:visualState(st)};append(std::move(step));if(c.get("mode")=="until"||c.get("canskip")=="false")++out.unsupported["wait:mode"];}
        else if(n=="transex"||n=="transexT"||n=="transex_w"||n=="trans"||n=="redraw"){if(hasFrozen)transition(c,FhaVisualStep::Crossfade,500);else ++out.unsupported["transition:no-back-page"];}
        else if(n=="return"){out.ended=true;break;}
        else if(n=="pg"||n=="pgnl"||n=="pgtg"){pageStart=out.frames.size();lineBreaks=0;}
        else if(n=="r"||n=="lr"||n=="br")lineBreaks=std::min(12u,lineBreaks+1);
        else if(n=="p"||n=="setmenumode"){}
        else ++out.unsupported[n];
        // Keep only visual command names/arguments; no dialogue or audio content.
        if(n=="wait"||n=="opacity"||n=="dash"||n=="dashcombo"||n=="dashcomboT"||n=="quake"||n=="shock"||n=="quakeT"||n=="shockT"||n=="transex"||n=="transexT"||n=="transex_w"||n=="superpose"||n=="superpose_off"||n=="rep"||n=="fg"||n=="ld"||n=="ldall"||n=="chgfg"||n=="clfg"||n=="cl"||n=="clall"||n=="movefg"||n=="move"||n=="image"||n=="imageex"||n=="bg"||n=="fadein"||n=="blackout"||n=="whiteout"||n=="ld_auto"||n=="ld_notrans"||n=="ldT"||n=="ldallT"||n=="cl_auto"||n=="cl_notrans"||n=="clT"){
            if(st.visualTrace.size()>=32)st.visualTrace.erase(st.visualTrace.begin());st.visualTrace.push_back(std::to_string(scriptLine)+" "+line.substr(0,512));}
    }
}
}
FhaVisualPose fhaLayerPose(const FhaLayer& l,float w,float h){
    float sc=std::min(1.f,std::min(1920.f/std::max(1.f,w),1080.f/std::max(1.f,h)));float bw=w*sc,bh=h*sc;
    FhaVisualPose p;p.w=bw*l.scale;p.h=bh*l.scale;p.alpha=l.alpha;p.rotation=l.rotation;
    float anchor=l.position=="left"?.25f:l.position=="right"?.75f:l.position=="leftcenter"?.375f:l.position=="rightcenter"?.625f:.5f;
    if(l.affine){float cx=(l.pivotXSet?l.pivotX:bw/2)*l.scale,cy=(l.pivotYSet?l.pivotY:bh/2)*l.scale;p.x=l.x-cx;p.y=l.y-cy;p.cx=l.x;p.cy=l.y;}
    else{p.x=l.explicitX?(l.scriptX?(w==2040?l.x*2.4f-60:l.x*2.f+160):l.x):1920*anchor-p.w/2;p.y=l.explicitY?(l.scriptY?(h==1200?l.y*1.8f-60:l.y*1.8f):l.y):1080-p.h;p.cx=p.x+p.w/2;p.cy=p.y+p.h/2;}return p;
}
FhaVisualPose fhaMixPose(const FhaVisualPose& a,const FhaVisualPose& b,float t){auto m=[&](float x,float y){return x+(y-x)*t;};return {m(a.x,b.x),m(a.y,b.y),m(a.w,b.w),m(a.h,b.h),m(a.alpha,b.alpha),m(a.rotation,b.rotation),m(a.cx,b.cx),m(a.cy,b.cy)};}
FhaVisualSample fhaSampleVisual(const std::vector<FhaVisualStep>& timeline,unsigned elapsed){for(auto& step:timeline){if(step.ms<=0||step.keys.empty())continue;if(elapsed>=unsigned(step.ms)){elapsed-=unsigned(step.ms);continue;}float t=float(elapsed)/step.ms,progress=t;if(step.accel>0)t=std::pow(t,step.accel);else if(step.accel<0)t=1-std::pow(1-t,-step.accel);if(step.keys.size()<2)return {&step,0,t,progress};float k=t*(step.keys.size()-1);size_t i=std::min(step.keys.size()-2,size_t(k));return {&step,i,k-i,progress};}return {};}
void fhaParseSceneForTest(const std::string& script,FhaScene& scene){scene={};parseScene(Bytes(script.begin(),script.end()),{},scene);}

struct FhaRuntime {Key key;std::map<std::string,FhaEntry> files;std::map<std::pair<std::string,std::string>,FhaEntry> assets;TextMap texts;};
std::shared_ptr<FhaRuntime> fhaOpenRuntime(const std::string& dir,std::string& diagnostics){
    auto r=std::make_shared<FhaRuntime>();std::ostringstream log;
    try{r->key=readKey(dir+"/hollow-win64vc14-release.exe");}catch(const std::exception& e){diagnostics=e.what();return {};}
    for(const char* n:{"boot.dat","smashboot.dat","pldep.dat","obb/pack00d.bin","obb/pack00m.bin","obb/pack01d.bin","obb/pack10d.bin","obb/pack11d.bin","obb/pack12d.bin","obb/pack13d.bin","obb/mge00.bin","obb/mge01.bin"}){
        std::string path=dir+"/"+n;if(!exists(path)&&std::string(n).rfind("obb/",0)==0)path=dir+"/"+std::string(n+4);if(!exists(path))continue;
        try{auto index=runtimeIndex(path,r->key);for(auto& kv:index)r->files[kv.first]=kv.second;
            for(auto& kv:index){auto& name=kv.first;if(name.rfind("pack/fileinfo_",0)!=0||!ends(name,".txt"))continue;auto b=loadEntry(kv.second,r->key);std::istringstream in(std::string(b.begin(),b.end()));std::string line;size_t count=0,bad=0;while(std::getline(in,line)){if(line.compare(0,3,"\xef\xbb\xbf")==0)line.erase(0,3);auto a=splitBy(trimSpace(line),"::");if(a.size()<8)continue;auto dat=index.find("pack/"+a[2]);if(dat==index.end()){++bad;continue;}try{uint64_t off=std::stoull(a[3]),sz=std::stoull(a[4]);auto e=dat->second;if(e.raw||off>e.size||sz>e.size-off){++bad;continue;}e.offset+=off;e.keypos=off;e.size=sz;e.raw=0;try{e.scale=std::stof(a[7]);}catch(...){}r->assets[{asciiLower(a[0]),asciiLower(a[1])}]=e;++count;}catch(...){++bad;}}
                log<<"内部资源索引 "<<name<<"："<<count<<" 条，异常 "<<bad<<" 条\n";}
        }catch(const std::exception& e){log<<"运行索引跳过 "<<n<<"："<<e.what()<<'\n';}
    }
    size_t good=0,bad=0;for(auto& kv:r->files)if(kv.first.rfind("root/data/locale/ck/epk/",0)==0&&ends(kv.first,".epk")){try{auto d=loadEntry(kv.second,r->key);require(decodeEpk(kv.first,d,r->key),"EPK 无效");collectEpkText(d,r->texts);++good;}catch(...){++bad;}}
    log<<"运行索引：普通文件 "<<r->files.size()<<"，内部素材 "<<r->assets.size()<<"，中文文本表 "<<good<<"，失败 "<<bad<<'\n';diagnostics=log.str();return r;
}

bool fhaCopyFpdKey(FhaRuntime& r,uint8_t* out,size_t capacity){
    if(!out||capacity<r.key.fpd.size())return false;
    std::copy(r.key.fpd.begin(),r.key.fpd.end(),out);
    return true;
}

std::string fhaPageText(const FhaScene& scene,size_t frame){
    if(frame>=scene.frames.size())return {};
    size_t first=std::min(frame,scene.frames[frame].pageStart);
    // Limit malformed unbroken pages without modifying saved message indices.
    first=std::max(first,frame>128?frame-128:0);
    std::string text;
    for(size_t i=first;i<=frame;++i){const auto& f=scene.frames[i];if(i!=first)text.append(f.lineBreaks,'\n');text+=f.text;}
    return text;
}
FhaTitleLayout fhaTitleLayout(FhaRuntime& r,bool saved){
    const std::string pre="root/data/fuzz/release/root/resident/gui/";
    auto read=[&](const std::string& path,FhaGutTree& g){try{auto it=r.files.find(pre+path);return it!=r.files.end()&&g.parse(loadEntry(it->second,r.key));}catch(...){return false;}};
    FhaGutTree g;if(!read("layers/title_h.gutb",g)){FhaTitleLayout t;t.error="标题布局读取失败";return t;}
    return fhaBuildTitle(g.root,saved,[&](const std::string& file,FhaGutTree& c){return file.find('/')==std::string::npos&&file.find('\\')==std::string::npos&&ends(file,".gut")&&read("components/"+file+"b",c);});
}
bool fhaTitleTexture(FhaRuntime& r,const std::string& path,Bytes& out){
    out.clear();if(!ends(path,".png")||path.find("..")!=std::string::npos)return false;
    auto stem=path.substr(0,path.size()-4);if(stem=="02_title/mainlogo")stem+="_ck";
    for(auto suffix:{"@2x.webp",".webp","@4x.webp",".png"}){auto it=r.files.find("root/data/fuzz/release/root/resident/gui/textures/"+stem+suffix);if(it==r.files.end())continue;try{auto d=loadEntry(it->second,r.key);if(d.size()>=8&&(!memcmp(d.data(),"\x89PNG\r\n\x1a\n",8)||(d.size()>=12&&!memcmp(d.data(),"RIFF",4)&&!memcmp(d.data()+8,"WEBP",4)))){out=std::move(d);return true;}}catch(...){} }
    return false;
}
void fhaLoadUi(FhaRuntime& r,FhaProbeResult& result,std::string& diagnostics){
    std::ostringstream log;size_t total=0,header=0,sections=0,failed=0;
    log<<"\nv0.14 原版 UI 树解析（静态标题，非完整控件解释器）\n";size_t trees=0,records=0;
    for(const auto& kv:r.files){if(!ends(kv.first,".gutb"))continue;++total;try{
        auto d=loadEntry(kv.second,r.key);auto g=fhaGutInfo(d);header+=g.header;sections+=g.sections;FhaGutTree tree;if(tree.parse(d)){++trees;records+=tree.records;}
        if(kv.first.find("title")!=std::string::npos){log<<kv.first<<"："<<g.kind<<"；头校验="<<g.header<<"；索引/数值/字符串区="<<g.index<<"/"<<g.values<<"/"<<g.pool<<"；索引字数="<<g.words<<"；字符串候选="<<g.strings<<'\n';
            for(auto& m:g.markers)log<<"  已知标识 "<<m.first<<" @"<<m.second<<'\n';}
    }catch(const std::exception& e){++failed;log<<"布局读取失败："<<kv.first<<"："<<e.what()<<'\n';}}
    log<<"布局总数="<<total<<"；头部校验="<<header<<"；GUTL 分区校验="<<sections<<"；读取异常="<<failed<<"；完整节点树="<<trees<<"；节点记录="<<records<<"；动画未接入。\n";
    try{const std::string path="root/data/fuzz/release/root/resident/KAGTextConfig.json";
        auto it=r.files.find(path);require(it!=r.files.end(),"未找到 KAGTextConfig.json");auto d=loadEntry(it->second,r.key);require(d.size()<=1024*1024,"文字配置过大");
        bool ok=false;auto j=Json::parse(std::string(d.begin(),d.end()),&ok);require(ok,"文字配置 JSON 无效");auto t=fhaTextLayout(j);require(t.valid,"未识别官方中文配置字段或几何范围");
        auto font=r.files.find("root/data/fuzz/release/root/resident/gui/font/"+t.font);require(font!=r.files.end(),"未找到配置指定的字体");auto b=loadEntry(font->second,r.key);require(!b.empty(),"字体为空");
        result.uiFont=std::move(b);result.textLayout=t;
        log<<"官方中文文字配置："<<t.font<<"；字号="<<t.size<<"；行高="<<t.lineHeight<<"；左="<<t.left<<"；上="<<t.top<<"；宽="<<t.width<<"；最大行="<<t.maxLines<<'\n';
    }catch(const std::exception& e){result.textLayout={};log<<"原版文字配置未启用，保留旧版阅读器："<<e.what()<<'\n';}
    diagnostics=log.str();
}

std::vector<std::string> fhaScenes(const FhaRuntime& r,int day,int location){
    static const char* places[]={"衛宮邸","学校","街編","柳洞寺"};std::vector<std::string> out;if(day<1||day>4||location<0||location>3)return out;std::string prefix="root/data/kag/"+std::string(places[location])+"・"+std::to_string(day)+"日目-";
    for(auto& kv:r.files)if(kv.first.rfind(prefix,0)==0&&ends(kv.first,".ks"))out.push_back(kv.first);return out;
}
bool fhaLoadScene(FhaRuntime& r,const std::string& path,FhaScene& scene,std::string& error){scene={};error.clear();try{auto it=r.files.find(path);require(it!=r.files.end()&&path.rfind("root/data/kag/",0)==0&&ends(path,".ks"),"没有找到指定剧本");auto d=loadEntry(it->second,r.key);parseScene(d,r.texts,scene);require(!scene.frames.empty(),"剧本没有可显示的文本");return true;}catch(const std::exception& e){error=e.what();return false;}}
bool fhaLoadAsset(FhaRuntime& r,const std::string& name,bool audio,Bytes& out,std::string& error){
    out.clear();error.clear();try{FhaEntry e;bool found=false;auto base=stemName(name);auto direct=r.files.find(name);if(direct!=r.files.end()){e=direct->second;found=true;}
        const std::vector<std::string> exts=audio?std::vector<std::string>{"fcd","ogg","wav"}:std::vector<std::string>{"webp","png"};
        for(auto& ext:exts)if(!found){auto it=r.assets.find({base,ext});if(it!=r.assets.end()){e=it->second;found=true;}}
        if(!found)for(auto& kv:r.files){if(stemName(kv.first)!=base)continue;for(auto& ext:exts)if(ends(asciiLower(kv.first),"."+ext)){e=kv.second;found=true;break;}if(found)break;}
        require(found,"未找到素材："+name);auto d=loadEntry(e,r.key);
        if(audio){size_t off=0;if(d.size()>=12&&!memcmp(d.data(),"FCD\0",4)){off=be32(d.data()+8);require(off<=d.size()&&d.size()-off>=4,"FCD 偏移异常");}require(d.size()-off>=4&&(!memcmp(d.data()+off,"OggS",4)||(!memcmp(d.data()+off,"RIFF",4))),"FCD 音频负载未验证（可能为加密音频）");out.assign(d.begin()+off,d.end());}
        else {require(d.size()>=8&&(!memcmp(d.data(),"\x89PNG\r\n\x1a\n",8)||(d.size()>=12&&!memcmp(d.data(),"RIFF",4)&&!memcmp(d.data()+8,"WEBP",4))),"图片文件头异常");out=std::move(d);}return true;
    }catch(const std::exception& e){error=e.what();return false;}
}

namespace {
int flowInt(const std::string& s) {try{size_t used=0;int v=std::stoi(s,&used);return used==s.size()&&v>=0?v:-1;}catch(...){return -1;}}
bool flowFlag(const std::string& raw,FhaFlagOp& out){auto a=splitBy(raw,"//");if(a.size()!=3||a[0].empty())return false;try{size_t x=0,y=0;int op=std::stoi(a[1],&x),v=std::stoi(a[2],&y);if(x!=a[1].size()||y!=a[2].size())return false;out={a[0],op,v};return true;}catch(...){return false;}}
std::string flowLabel(const TextMap& texts,std::string s){auto a=s.find("$$$"),b=a==std::string::npos?a:s.find("$$$",a+3);if(b!=std::string::npos){auto it=texts.find(s.substr(a+3,b-a-3));if(it!=texts.end()&&!it->second.empty())return cleanText(it->second);return {}; }return s;}
}
std::vector<std::string> fhaFlowFiles(const FhaRuntime& r){std::vector<std::string> out;for(auto& kv:r.files)if(kv.first.rfind("root/data/kag/",0)==0&&ends(kv.first,".fcf"))out.push_back(kv.first);return out;}
bool fhaLoadFlow(FhaRuntime& r,const std::string& path,FhaFlow& flow,std::string& error){
    flow={};error.clear();try{auto it=r.files.find(path);require(it!=r.files.end()&&path.rfind("root/data/kag/",0)==0&&ends(path,".fcf"),"找不到 FCF 流程文件");auto data=loadEntry(it->second,r.key);require(validTextUtf8(data),"FCF 不是有效 UTF-8");flow.path=path;std::istringstream in(std::string(data.begin(),data.end()));std::string line;std::getline(in,line);flow.title=trimSpace(line);
    struct Route{int id,from,to;};std::vector<Route> routes;std::map<int,std::map<int,FhaFlowEdge>> selectors,sceneChecks;
    while(std::getline(in,line)){line=trimSpace(line);if(line.empty())continue;auto a=splitBy(line,"'");if(a.size()<11)continue;auto semi=a[0].find(';');if(semi==std::string::npos)continue;auto type=a[0].substr(semi+1);int id=flowInt(a[1]);if(id<0)continue;
        if(type=="ROUTE"){if(a.size()<14){++flow.invalidRoutes;continue;}int from=flowInt(a[12]),to=flowInt(a[13]);if(from<0||to<0){++flow.invalidRoutes;continue;}routes.push_back({id,from,to});continue;}
        FhaFlowNode n;n.id=id;n.type=type;n.label=flowLabel(r.texts,a[10]);n.detail=a[10];
        if(type=="SCENE"){std::ostringstream name;name<<path.substr(0,path.size()-4)<<'-'<<std::setw(2)<<std::setfill('0')<<id<<".ks";n.script=name.str();n.hasScript=r.files.count(n.script)>0;
            int count=a.size()>11?flowInt(a[11]):-1;if(count>=0&&count<=256&&size_t(12+count)<=a.size()){
                for(int i=0;i<count;++i){auto fields=splitBy(a[12+i],":");int checks=fields.empty()?-1:flowInt(fields[0]);if(checks<0||fields.size()!=size_t(checks+4))continue;int to=flowInt(fields[fields.size()-2]),route=flowInt(fields.back());if(to<0||route<0)continue;FhaFlowEdge e{route,to,"",a[12+i]};e.checksKnown=true;e.order=i;for(int j=0;j<checks;++j){FhaFlagOp c;if(!flowFlag(fields[1+j],c)||c.op<0||c.op>5){e.checksKnown=false;break;}e.checks.push_back(c);}sceneChecks[id][route]=std::move(e);}
                if(size_t(12+count)<a.size()){auto fields=splitBy(a[12+count],":");int effects=fields.empty()?-1:flowInt(fields[0]);if(effects>=0&&fields.size()==size_t(effects+1)){for(int j=0;j<effects;++j){FhaFlagOp op;if(flowFlag(fields[1+j],op)&&op.value>=1&&op.value<=3)n.effects.push_back(op);}}}
            }
        }
        else if(type=="OUTERLABEL"){n.outer="root/data/kag/"+a[10];if(a.size()>11)n.outerNode=flowInt(a[11]);}
        else if(type=="SELECTER"&&a.size()>11){int count=flowInt(a[11]);for(int i=0;i<count&&i<64;++i){size_t j=12+3*size_t(i);if(j+2>=a.size())break;int to=flowInt(a[j]),route=flowInt(a[j+1]);if(to<0||route<0)continue;auto text=a[j+2];auto end=text.find("$$$",text.find("$$$")+3);auto& e=selectors[id][route];e={route,to,flowLabel(r.texts,text),end==std::string::npos?text:text.substr(end+3)};e.order=i;
                    // A selector suffix encodes :N:flag//op//value:...:1. Keep other forms unknown.
                    if(end!=std::string::npos){if(e.condition.empty())e.checksKnown=true;else{auto fields=splitBy(e.condition,":");int nc=fields.size()>1?flowInt(fields[1]):-1;if(nc>=0&&fields.size()==size_t(nc+3)&&fields[0].empty()&&fields.back()=="1"){e.checksKnown=true;for(int j=0;j<nc;++j){FhaFlagOp check;if(!flowFlag(fields[2+j],check)||check.op<0||check.op>5){e.checksKnown=false;break;}e.checks.push_back(check);}}}}}}
        flow.nodes.emplace(id,std::move(n));
    }
    for(auto& rt:routes){auto from=flow.nodes.find(rt.from);if(from==flow.nodes.end()||!flow.nodes.count(rt.to)){++flow.invalidRoutes;continue;}FhaFlowEdge edge{rt.id,rt.to,"",""};auto si=selectors.find(rt.from);if(si!=selectors.end()){auto ei=si->second.find(rt.id);if(ei!=si->second.end()&&ei->second.target==rt.to)edge=ei->second;}
        auto ci=sceneChecks.find(rt.from);if(ci!=sceneChecks.end()){auto ei=ci->second.find(rt.id);if(ei!=ci->second.end()&&ei->second.target==rt.to){edge.checks=ei->second.checks;edge.checksKnown=ei->second.checksKnown;edge.condition=ei->second.condition;edge.order=ei->second.order;}}
        if(edge.label.empty())edge.label=flow.nodes.at(rt.to).label;if(edge.label.empty())edge.label="节点 "+std::to_string(rt.to)+" · "+flow.nodes.at(rt.to).type;
        from->second.edges.push_back(std::move(edge));++flow.routes;
    }
    for(auto& kv:flow.nodes)std::stable_sort(kv.second.edges.begin(),kv.second.edges.end(),[](const FhaFlowEdge& a,const FhaFlowEdge& b){return (a.order<0?100000:a.order)<(b.order<0?100000:b.order);});
    require(!flow.nodes.empty(),"FCF 没有可用节点");return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
std::vector<FhaQuiz> fhaLoadQuiz(FhaRuntime& r,std::string& error){std::vector<FhaQuiz> out;error.clear();try{auto it=r.files.find("scenario/iriya/ir_quiz.txt");require(it!=r.files.end(),"缺少 mge00.bin 中的问答数据");auto b=loadEntry(it->second,r.key);std::istringstream in(std::string(b.begin(),b.end()));std::string line,text,key;bool active=false;while(std::getline(in,line)){line=trimSpace(line);if(line=="#q"){active=true;text.clear();key.clear();continue;}if(!active)continue;if(line.rfind("#l ",0)==0){key=line.substr(3);continue;}if(line.rfind("#a ",0)==0){auto ans=trimSpace(line.substr(3));auto tr=r.texts.find(key);if(tr!=r.texts.end()&&!tr->second.empty())text=cleanText(tr->second);if(!text.empty()&&(ans=="true"||ans=="false"))out.push_back({text,ans=="true"});active=false;continue;}if(!line.empty()&&line[0]!='#'){if(!text.empty())text+='\n';text+=line;}}require(!out.empty(),"未找到有效问答");}catch(const std::exception& e){error=e.what();}return out;}

bool fhaFlowEligible(const FhaFlowEdge& e,const FhaFlags& flags){if(!e.checksKnown)return false;for(auto& c:e.checks){auto i=flags.find(c.flag);int v=i==flags.end()?0:i->second;bool ok=false;switch(c.op){case 0:ok=v==c.value;break;case 1:ok=v!=c.value;break;case 2:ok=v<c.value;break;case 3:ok=v<=c.value;break;case 4:ok=v>c.value;break;case 5:ok=v>=c.value;break;}if(!ok)return false;}return true;}
void fhaFlowApply(const FhaFlowNode& n,FhaFlags& flags){for(auto& op:n.effects){auto& v=flags[op.flag];int64_t value=op.value==1?int64_t(v)+op.op:op.value==2?int64_t(v)-op.op:op.op;v=int(std::clamp<int64_t>(value,std::numeric_limits<int>::min(),std::numeric_limits<int>::max()));}}

int fhaAutoRoute(const FhaFlowNode& n,const FhaFlags& flags){
    if(n.type!="SCENE"||n.edges.empty())return -1;
    // Never automatically bypass an unknown condition or a missing route order.
    for(auto& e:n.edges)if(!e.checksKnown||e.order<0)return -1;
    for(size_t i=0;i<n.edges.size();++i)if(!n.edges[i].checks.empty()&&fhaFlowEligible(n.edges[i],flags))return int(i);
    for(size_t i=0;i<n.edges.size();++i)if(n.edges[i].checks.empty())return int(i);
    return -1;
}
std::string fhaAuditScripts(FhaRuntime& r){
    std::map<std::string,size_t> commands,unsupported;std::map<std::string,std::set<std::string>> examples;size_t scripts=0,failed=0,frames=0,matched=0,fallback=0,visualSteps=0;
    const std::set<std::string> visualTags={"move","movefg","opacity","dash","dashcombo","dashcomboT","stopmove","stopdash","quake","quakeT","shock","shockT","stopquake","lquake","stoplquake","wait","wm","wt","wquake","wshock","transex","transexT","transex_w","trans","redraw","superpose","superpose_off","haze","noise","smudge","fadein","blackout","whiteout","rep","ld","cl","fg","chgfg","clfg","image","imageex"};
    for(auto& kv:r.files){if(kv.first.rfind("root/data/kag/",0)!=0||!ends(kv.first,".ks"))continue;try{auto data=loadEntry(kv.second,r.key);FhaScene scene;parseScene(data,r.texts,scene);++scripts;frames+=scene.frames.size();for(auto& f:scene.frames)visualSteps+=f.timeline.size();matched+=scene.matched;fallback+=scene.fallback;for(auto& e:scene.unsupported)unsupported[e.first]+=e.second;std::istringstream in(std::string(data.begin(),data.end()));std::string line;size_t ln=0;while(std::getline(in,line)){++ln;line=trimSpace(line);if(!line.empty()&&line[0]=='@'){auto c=parseCommand(line);++commands[c.name];if(visualTags.count(c.name)&&examples[c.name].size()<4)examples[c.name].insert(kv.first+":"+std::to_string(ln)+" "+line.substr(0,768));}}}catch(...){++failed;}}
    std::ostringstream out;out<<"\n全量 KS 静态兼容检查（不代表正确执行）\n已检查 "<<scripts<<" 份；读取失败 "<<failed<<"；文本快照 "<<frames<<"；中文 "<<matched<<"；回退 "<<fallback<<"\n";
    out<<"演出时间轴步骤："<<visualSteps<<"\n";for(auto& kv:commands)out<<"指令 @"<<kv.first<<"："<<kv.second<<"\n";for(auto& kv:unsupported)out<<"未模拟或目标不明 "<<kv.first<<"："<<kv.second<<"\n";out<<"视觉指令样本（每种最多4条，不含对白行）：\n";for(auto& kv:examples)for(auto& a:kv.second)out<<a<<"\n";return out.str();
}
