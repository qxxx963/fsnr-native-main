#pragma once
// GUTB v0x00080001 typed tree reader. Tested against FHA layout samples.
#include <vector>
#include <string>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <functional>
#include <algorithm>
struct FhaGutNode {
    std::string key, text; uint16_t type=0, flags=0; uint32_t raw=0;
    std::vector<FhaGutNode> children; double number=0; bool numeric=false;
    const FhaGutNode* get(const std::string& k) const {for(auto& n:children)if(n.key==k)return &n;return nullptr;}
    std::string str(const std::string& k)const{auto n=get(k);return n?n->text:std::string{};}
    bool num(const std::string& k,double& out)const{auto n=get(k);if(!n)return false;if(n->numeric){out=n->number;return true;}if(n->type==1&&!n->text.empty()){char* e=nullptr;out=std::strtod(n->text.c_str(),&e);return e!=n->text.c_str()&&*e==0&&std::isfinite(out);}return false;}
};
struct FhaGutTree {
    FhaGutNode root; size_t records=0, strings=0; std::string error,kind;
    bool parse(const std::vector<uint8_t>& b){
        *this={};try{
            auto req=[](bool v){if(!v)throw std::runtime_error("GUTB 边界或类型异常");};
            auto read=[&](size_t p,size_t w)->uint32_t{req(p<=b.size()&&w<=b.size()-p);uint32_t n=0;for(size_t i=0;i<w;++i)n|=uint32_t(b[p+i])<<(8*i);return n;};
            req(b.size()>=44&&b.size()<=32*1024*1024&&(!memcmp(b.data(),"GUTL",4)||!memcmp(b.data(),"GUTC",4))&&read(4,4)==b.size()&&read(8,4)==0x80001);
            kind=std::string(b.begin(),b.begin()+4);size_t idx=read(16,4),v32=read(20,4),v16=read(24,4),v8=read(28,4),end32=v16?v16:v8,endidx=v32?v32:end32;
            req(idx>=44&&idx<=endidx&&endidx<=end32&&end32<=v8&&v8<b.size()&&(endidx-idx)%4==0);
            req((!v32||(end32-v32)%4==0)&&(!v16||(v8-v16)%2==0));
            std::vector<std::string> pool;size_t first=b.size();
            for(size_t p=idx;p<endidx;p+=4){uint64_t o=uint64_t(idx)+read(p,4);req(o>=v8&&o<b.size());first=std::min(first,size_t(o));auto z=std::find(b.begin()+o,b.end(),0);req(z!=b.end());pool.emplace_back(b.begin()+o,z);}
            strings=pool.size();req(!pool.empty());
            std::function<FhaGutNode(size_t,size_t,unsigned)> parseNode=[&](size_t p,size_t end,unsigned depth){
                req(depth<100&&p<=end&&end<=idx&&end-p>=12&&++records<=1000000);req((end-p)%65536==read(p,2));size_t id=read(p+2,2);req(id<pool.size());
                FhaGutNode n;n.key=pool[id];n.flags=read(p+4,2);n.type=read(p+6,2);n.raw=read(p+8,4);
                if(n.type==0||n.type==16||n.type==32){size_t w=n.type==0?1:n.type==16?2:4;size_t count=read(p+8,w);req(count<=(end-p-8)/w&&count+1<=(end-p-8)/w);size_t prev=0;
                    for(size_t i=0;i<count;++i){size_t a=read(p+8+w*(i+1),w),z=i+1<count?read(p+8+w*(i+2),w):end-p;req(a>=8+w*(count+1)&&a>prev&&a<z&&z<=end-p);n.children.push_back(parseNode(p+a,p+z,depth+1));prev=a;}
                }else{req(end-p==12);size_t v=n.raw;
                    if(n.type==1){req(v<pool.size());n.text=pool[v];}
                    else if(n.type==2||n.type==4||n.type==132){req(v<first-v8);n.numeric=true;n.number=read(v8+v,1);if(n.type==132)n.number=-n.number;}
                    else if(n.type==20||n.type==148){req(v16&&v<(v8-v16)/2);auto a=read(v16+v*2,2);n.numeric=true;n.number=n.type==148?double(int16_t(a)):double(a);}
                    else if(n.type==36){req(v32&&v<(end32-v32)/4);n.numeric=true;n.number=read(v32+v*4,4);}
                    else throw std::runtime_error("未知 GUTB 标量类型 "+std::to_string(n.type));
                }return n;
            };root=parseNode(32,idx,0);req(root.key==(kind=="GUTL"?"AppDocument":root.key));return true;
        }catch(const std::exception& e){error=e.what();root={};return false;}
    }
};
struct FhaGutRect {float x=0,y=0,w=0,h=0;bool hit(float a,float b)const{return a>=x&&b>=y&&a<x+w&&b<y+h;}};
inline bool fhaGutRect(const FhaGutNode& n,FhaGutRect& r){auto p=n.get("Position"),s=n.get("Size");double x,y,w,h;if(!p||!s||!p->num("X",x)||!p->num("Y",y)||!s->num("Width",w)||!s->num("Height",h)||w<=0||h<=0||w>10000||h>10000||std::abs(x)>10000||std::abs(y)>10000)return false;r={float(x),float(y),float(w),float(h)};return true;}
inline const FhaGutNode* fhaGutNamed(const FhaGutNode* n,const std::string& name,const std::string& prop="Name"){if(n)for(auto& c:n->children)if(c.str(prop)==name)return &c;return nullptr;}
inline std::string fhaGutAsset(const FhaGutNode& doc,const std::string& label){auto list=doc.get("ImageAssets");if(!list)list=doc.get("ImageAssetList");if(list&&list->get("ImageAssets"))list=list->get("ImageAssets");auto a=fhaGutNamed(list,label,"Label");return a?a->str("Path"):std::string{};}
struct FhaTitleItem {std::string name,asset,action;FhaGutRect draw,hit;};
struct FhaTitleLayout {bool valid=false;FhaGutRect viewport;std::vector<FhaTitleItem> items;std::string error;};
// The 1280x960 editor canvas contains a 1280x720 title viewport. Use the
// background node as viewport instead of inventing a different aspect ratio.
// Only the normal static title state, using the base ImageNode of each button.
inline FhaTitleLayout fhaBuildTitle(const FhaGutNode& root,bool saved,const std::function<bool(const std::string&,FhaGutTree&)>& component){
    FhaTitleLayout t;auto fail=[&](const char* e){t.error=e;return t;};auto ws=root.get("Widgets"),bg=fhaGutNamed(ws,"title_normal"),menu=fhaGutNamed(ws,saved?"menu_4_1":"menu_1_1");if(!bg||!menu)return fail("标题组缺失");
    auto bgChildren=bg->get("Children");auto backdrop=fhaGutNamed(bgChildren,"bg");FhaGutRect m;if(!backdrop||!fhaGutRect(*backdrop,t.viewport)||!fhaGutRect(*menu,m))return fail("标题几何无效");
    for(auto name:{"bg","img_logo","cplogo"}){auto n=fhaGutNamed(bgChildren,name);FhaTitleItem a;a.name=name;if(!n||!fhaGutRect(*n,a.draw))return fail("标题图像几何缺失");a.asset=fhaGutAsset(root,n->str("ImageAssetLabel"));if(a.asset.empty())return fail("标题贴图引用缺失");t.items.push_back(a);}
    auto kids=menu->get("Children"),comps=menu->get("Components");if(!kids||!comps)return fail("菜单组件缺失");
    for(auto& n:kids->children){auto action=n.str("ActionParam");if(action.empty())continue;auto ref=n.get("Reference");if(!ref)return fail("按钮引用缺失");auto c=fhaGutNamed(comps,ref->str("Label"),"Label");if(!c)return fail("按钮组件标签缺失");auto file=c->str("FilePath");FhaGutTree ct;if(!component(file,ct))return fail("组件读取失败");auto ck=ct.root.get("Children");auto im=fhaGutNamed(ck,"image"),col=fhaGutNamed(ck,n.str("CollisionName"));FhaGutRect base;FhaTitleItem a;a.name=n.str("Name");a.action=action;
        if(!im||!col||!fhaGutRect(n,base)||!fhaGutRect(*im,a.draw)||!fhaGutRect(*col,a.hit))return fail("按钮图像或碰撞区域缺失");a.asset=fhaGutAsset(ct.root,im->str("ImageAssetLabel"));if(a.asset.empty()){t.error="按钮贴图路径缺失："+file+" "+im->str("ImageAssetLabel");return t;}a.draw.x+=base.x+m.x;a.draw.y+=base.y+m.y;a.hit.x+=base.x+m.x;a.hit.y+=base.y+m.y;
        if(a.hit.x<t.viewport.x||a.hit.y<t.viewport.y||a.hit.x+a.hit.w>t.viewport.x+t.viewport.w||a.hit.y+a.hit.h>t.viewport.y+t.viewport.h)return fail("按钮碰撞超出标题视口");t.items.push_back(a);
    }
    t.valid=t.items.size()==(saved?7:6);if(!t.valid)t.error="按钮数量异常";return t;
}
