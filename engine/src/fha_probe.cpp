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
    if(!f) return "cannot open";
    f.seekg(0,std::ios::end); auto len=f.tellg(); f.seekg(0);
    unsigned char b[16]{}; f.read(reinterpret_cast<char*>(b),sizeof(b));
    std::ostringstream out;
    out<<"bytes="<<len<<", first bytes="<<std::hex<<std::setfill('0');
    for(std::streamsize i=0;i<f.gcount();++i) out<<(i?" ":"")<<std::setw(2)<<unsigned(b[i]);
    return out.str();
}
void require(bool ok,const std::string& why) { if(!ok) throw std::runtime_error(why); }
uint64_t length(std::ifstream& f) { f.seekg(0,std::ios::end); auto n=f.tellg(); require(n>=0,"Cannot determine file length"); f.seekg(0); return uint64_t(n); }
Bytes read(std::ifstream& f,uint64_t off,size_t n) { Bytes d(n); f.clear(); f.seekg(static_cast<std::streamoff>(off)); if(n) f.read(reinterpret_cast<char*>(d.data()),static_cast<std::streamsize>(n)); require(bool(f),"Truncated file"); return d; }
bool exists(const std::string& p) { return bool(std::ifstream(p,std::ios::binary)); }
void scramble(Bytes& b,const Key& k) { for(size_t i=0;i<b.size();++i) b[i]^=k[i&65535]; }
Key readKey(const std::string& path) {
    std::ifstream f(path,std::ios::binary); require(bool(f),"Missing hollow-win64vc14-release.exe");
    uint64_t len=length(f); require(len>=64&&len<=128*1024*1024,"Unsupported EXE size");
    auto d=read(f,0,size_t(len)); require(d[0]=='M'&&d[1]=='Z',"Invalid DOS header");
    size_t pe=le32(d.data()+60); require(pe<=d.size()&&d.size()-pe>=24,"Invalid PE header"); require(!memcmp(d.data()+pe,"PE\0\0",4)&&le16(d.data()+pe+4)==0x8664,"Expected Windows x64 FHA executable");
    size_t ns=le16(d.data()+pe+6), start=pe+24+le16(d.data()+pe+20);
    require(start<=d.size()&&ns<100&&ns*40<=d.size()-start,"Invalid PE section table");
    auto at=[&](uint32_t rva,size_t n)->const uint8_t* { for(size_t i=0;i<ns;i++) { auto s=d.data()+start+i*40; uint64_t va=le32(s+12), sz=le32(s+16), off=le32(s+20); if(rva>=va && uint64_t(rva)-va<=sz && n<=sz-(uint64_t(rva)-va)) { off+=uint64_t(rva)-va; require(off<=d.size()&&n<=d.size()-off,"Invalid PE section range"); return d.data()+off; } } throw std::runtime_error("Unsupported FHA EXE version (table RVA not found)"); };
    // RVAs validated against the user's Steam FHA executable. Never run the PE.
    const uint8_t* tab=at(0x2bf88a0,65536), *pw=at(0x24e75c0,32), *crc=at(0x23aef90,1024);
    require(le32(crc+4)==0x77073096,"Unsupported FHA EXE CRC table");
    for(int i=0;i<32;++i) require((pw[i]>='0'&&pw[i]<='9')||(pw[i]>='a'&&pw[i]<='f'),"Unsupported FHA EXE passphrase location");
    Key key{}; std::copy(tab,tab+key.size(),key.begin()); auto C=[&](uint32_t i){return le32(crc+4*(i&255));};
    for(uint32_t u=0;u<4096;++u) { uint32_t a=C(((u>>24)&255)^0x41)^0x8c0434; a=(a>>8)^C((u>>16)^a); a=(a>>8)^C((u>>8)^a); uint32_t v=~((a>>8)^C(a^u)); uint8_t be[4]={uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)}; Md5 md; md.update(pw,32); md.update(be,4); uint8_t digest[16]; md.final(digest); for(int j=0;j<16;++j) key[u*16+j]^=digest[j]; }
    return key;
}
Bytes inflateBounded(const Bytes& src,size_t limit) {
    require(src.size()<=std::numeric_limits<uInt>::max(),"Compressed block too large"); z_stream z{}; require(inflateInit(&z)==Z_OK,"zlib init failed");
    struct Guard { z_stream* s; ~Guard(){inflateEnd(s);} } guard{&z};
    z.next_in=const_cast<Bytef*>(src.data()); z.avail_in=static_cast<uInt>(src.size()); Bytes out; std::array<uint8_t,65536> buf{};
    for(;;) { z.next_out=buf.data(); z.avail_out=buf.size(); int r=inflate(&z,Z_NO_FLUSH); size_t n=buf.size()-z.avail_out; require(out.size()<=limit&&n<=limit-out.size(),"Inflated block exceeds limit"); out.insert(out.end(),buf.begin(),buf.begin()+n); if(r==Z_STREAM_END) break; require(r==Z_OK&&n+z.avail_in>0,"Invalid compressed block"); } return out;
}
bool ends(const std::string& s,const std::string& suffix) { return s.size()>=suffix.size()&&s.compare(s.size()-suffix.size(),suffix.size(),suffix)==0; }
FhaArchiveInfo inspect(const std::string& path,const std::string& name,const Key& key,Bytes& png,std::ostream& inventory) {
    std::ifstream f(path,std::ios::binary); require(bool(f),"Cannot open "+name); uint64_t len=length(f); require(len>=56,"Truncated FPD: "+name); auto h=read(f,0,56); require(!memcmp(h.data(),"FPD\0",4),"Not FPD: "+name); uint32_t ver=be32(h.data()+4); uint64_t n=be64(h.data()+8), base=be64(h.data()+16); require((ver==1||ver==2)&&base>=56&&base<=len&&base-56<=64*1024*1024&&n<=(base-56)/32,"Invalid FPD index: "+name);
    auto idx=read(f,56,size_t(base-56)); scramble(idx,key); Bytes names(idx.begin()+size_t(n*32),idx.end()); if(ver==2) names=inflateBounded(names,128*1024*1024);
    FhaArchiveInfo info{name,size_t(n),0,0,0};
    for(uint64_t i=0;i<n;++i) { auto p=idx.data()+i*32; auto no=be64(p), off=be64(p+8), size=be64(p+16), raw=be64(p+24); require(no<names.size()&&off<=len-base&&size<=len-base-off,"Invalid FPD entry: "+name); auto s=names.begin()+size_t(no), e=std::find(s,names.end(),0); require(e!=names.end(),"Invalid FPD name: "+name); std::string nm(s,e); if(ends(nm,".ks")||ends(nm,".fcf")||ends(nm,".epk")||ends(nm,".gut")||ends(nm,".gutb")||nm.find("KAG")!=std::string::npos) inventory<<name<<"\t"<<size<<"\t"<<raw<<"\t"<<nm<<"\n"; if(ends(nm,".ks")||ends(nm,".fcf")) ++info.scenarios; if(ends(nm,".epk")) ++info.textTables; if(nm.find("title")!=std::string::npos&&(ends(nm,".gut")||ends(nm,".gutb"))) ++info.titleLayouts;
        if(nm=="root/data/bootlogo/attention_ck.png"&&name=="boot.dat") { require(size<=64*1024*1024&&raw<=64*1024*1024,"Boot image too large"); png=read(f,base+off,size_t(size)); scramble(png,key); if(raw) {png=inflateBounded(png,size_t(raw)); require(png.size()==raw,"Invalid boot image length");} const uint8_t sig[]={137,80,78,71,13,10,26,10}; require(png.size()>=8&&!memcmp(png.data(),sig,8),"Boot PNG check failed"); }
    }
    return info;
}
}
bool fhaProbe(const std::string& dir,FhaProbeResult& r,std::string& error) {
    r={}; error.clear();
    std::ostringstream report, inventory;
    report<<"FHA resource probe v0.2 (diagnostic only)\n";
    inventory<<"archive\tstored_bytes\traw_bytes\tpath\n";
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
                report<<"Missing: "<<name<<(required?" (required)":" (optional)")<<'\n';
                ++r.missingArchives;
                if(required && error.empty()) error="Missing "+name;
                continue;
            }
            // Stage each archive's output. An invalid archive must not publish
            // partially validated entries or invalidate the other archives.
            try {
                Bytes image; std::ostringstream items;
                auto info=inspect(path,name,key,image,items);
                total+=info.entries;
                report<<name<<": "<<info.entries<<" entries, "<<info.scenarios<<" scripts, "<<info.textTables<<" EPK, "<<info.titleLayouts<<" title layouts\n";
                inventory<<items.str();
                if(!image.empty()) r.bootImage=std::move(image);
                r.archives.push_back(info);
            } catch(const std::exception& e) {
                ++r.skippedArchives;
                report<<"Skipped: "<<name<<(required?" (required)":" (optional)")<<" - "<<e.what()<<"; "<<describeHeader(path)<<'\n';
                if(required && error.empty()) error=e.what();
            }
        }
        if(r.bootImage.empty()&&error.empty()) error="Chinese boot warning image missing";
        report<<"\nFPD entries validated: "<<total<<"; archives validated: "<<r.archives.size()<<"; archives missing: "<<r.missingArchives<<"; archives skipped: "<<r.skippedArchives<<"\nBoot PNG signature: "<<(r.bootImage.empty()?"NOT validated":"OK")<<"\n";
        if(!error.empty()) report<<"Required startup check failed: "<<error<<'\n';
        report<<"EPK, title menu, scenario execution and audio: NOT implemented in this probe.\n";
        finish(); return error.empty();
    } catch(const std::exception& e) {
        error=e.what(); report<<"Probe failed: "<<error<<'\n'; finish(); return false;
    }
}
