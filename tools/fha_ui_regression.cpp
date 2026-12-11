// Synthetic fixtures only; real FHA data is not included.
#include "fha_probe.h"
#include <cassert>
#include <iostream>
int main(){
    bool ok=false;
    auto json=Json::parse(R"({"ck":{"main_font":{"file":"test.ttf","textSize_px":44,"lineHeight_px":74},"scenario_window":{"left_px":0,"top_px":0,"leftMargin_px":362,"topMargin_px":82,"lineWidth_px":1220,"maxLines":12}}})",&ok);
    auto t=fhaTextLayout(json);assert(ok&&t.valid&&t.left==362&&t.top==82&&t.width==1220&&t.maxLines==12);
    assert(!fhaTextLayout(Json::parse("{}")).valid);
    json.o[0].second.o[1].second.o[4].second.n=1920;assert(!fhaTextLayout(json).valid);
    std::vector<uint8_t> b(64,0);memcpy(b.data(),"GUTL",4);
    auto put=[&](size_t p,uint32_t n){for(int i=0;i<4;i++)b[p+i]=uint8_t(n>>(i*8));};
    put(4,b.size());put(16,32);put(24,36);put(28,40);memcpy(b.data()+40,"menu_1_1",8);
    auto g=fhaGutInfo(b);assert(g.header&&g.sections&&g.words==1&&g.strings==1&&g.markers.size()==1);
    put(28,200);assert(!fhaGutInfo(b).sections);assert(!fhaGutInfo({1,2,3}).header);
    FhaScene scene;FhaFrame a,bf,c,d;a.text="甲";bf.text="乙";bf.lineBreaks=1;c.text="丙";c.pageStart=2;d.text="丁";d.pageStart=2;scene.frames={a,bf,c,d};
    assert(fhaPageText(scene,0)=="甲"&&fhaPageText(scene,1)=="甲\n乙"&&fhaPageText(scene,2)=="丙"&&fhaPageText(scene,3)=="丙丁"&&fhaPageText(scene,99).empty());
    std::cout<<"Synthetic config, GUTL bounds and page tests passed\n";
}
