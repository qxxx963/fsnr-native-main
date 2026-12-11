// Synthetic command sequences: no game content required.
#include "fha_probe.h"
#include <cassert>
#include <iostream>
#include <algorithm>
int main(){FhaScene s;fhaParseSceneForTest(R"KS(@bg storage=room
@ld pos=l storage=actorA01 index=1000
@ld pos=r storage=actorB01 index=1000
$$$message_1$$$ ;; first
@ld pos=left storage=actorA02 index=1001
$$$message_2$$$ ;; second
@chgfg storage=actorB02
$$$message_3$$$ ;; third
@cl pos=l
$$$message_4$$$ ;; fourth
@fg storage=overlay01 layer=7 index=1000
@movefg layer=7 left=80
$$$message_5$$$ ;; fifth
@clfg layer=7
$$$message_6$$$ ;; sixth
@rep bg=room2 storages=actorA01,actorB01,actorC01 poss=l,rc,c indexes=1000,1000,1000
$$$message_7$$$ ;; seventh
@ldall l=actorD01 r=actorE01
$$$message_8$$$ ;; eighth
@clall
$$$message_9$$$ ;; ninth
@imageex layer=8 storage=extra index=1000
@imageex layer=8 visible=false
$$$message_10$$$ ;; tenth
@fg layer=9 storage=extra index=1000
@bg storage=room3
$$$message_11$$$ ;; eleventh
)KS",s);assert(s.frames.size()==11);auto has=[&](int n,const char* a){auto& l=s.frames[n].layers;return std::any_of(l.begin(),l.end(),[&](auto& v){return v.asset==a;});};assert(s.frames[0].layers.size()==2);assert(s.frames[1].layers.size()==2&&!has(1,"actorA01")&&has(1,"actorA02"));assert(s.frames[2].layers.size()==2&&has(2,"actorB02")&&!has(2,"actorB01"));assert(s.frames[3].layers.size()==1&&has(3,"actorB02"));assert(s.frames[4].layers.size()==2);for(auto& l:s.frames[4].layers)if(l.slot==7)assert(l.explicitX&&!l.explicitY&&l.x==80);assert(s.frames[5].layers.size()==1&&has(5,"actorB02"));assert(s.frames[6].layers.size()==3);assert(s.frames[7].layers.size()==2&&has(7,"actorD01")&&has(7,"actorE01"));for(int i=8;i<11;++i)assert(s.frames[i].layers.empty());assert(s.frames[0].scriptLine==4&&!s.frames[0].visualTrace.empty());assert(s.unsupported.empty());std::cout<<"11 synthetic frames passed\n";}
