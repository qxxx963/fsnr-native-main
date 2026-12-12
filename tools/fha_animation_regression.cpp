// Synthetic visual timeline test. No game data needed.
#include "fha_probe.h"
#include <cassert>
#include <cmath>
#include <iostream>
static bool near(float a,float b){return std::fabs(a-b)<.02f;}
int main(){FhaScene s;fhaParseSceneForTest(R"KS(@bg storage=room
@ld pos=l file=actorA01
$$$message_1$$$ ;; one
@movefg pos=l left=300 top=150 opacity=128 time=1000 accel=2
@wait time=100
$$$message_2$$$ ;; two
@move pos=l path=(100,100,255,1)(200,,128,0.5) time=800
$$$message_3$$$ ;; three
@move layer=12 base=fx px=640 py=360 cx=100 cy=120 affine=(740,460,90,2,128,100,120)(,,,1,,,) time=1000 accel=-2
$$$message_4$$$ ;; four
@bg storage=room2 page=back
@ld pos=r storage=actorB01 page=back
@transex rule=RULE_RING_IN2OUT vague=64 time=900
$$$message_5$$$ ;; five
@dash imag=1 mag=1.5 cx=640 cy=360 time=700
@quake time=500 hmax=10 vmax=5
@superpose storage=overlay opacity=128
$$$message_6$$$ ;; six
@superpose_off
@move pos=r path=(nan,50,255) time=100
$$$message_7$$$ ;; seven
@ld pos=r storage=actorB02 time=0
@ld_notrans pos=l storage=actorC01 time=500
$$$message_8$$$ ;; eight
@bg storage=white time=90000
@wait time=90000
$$$message_9$$$ ;; nine
)KS",s);
assert(s.frames.size()==9);auto& f=s.frames;
assert(f[0].layers.size()==1&&f[0].layers[0].asset=="actorA01");
assert(f[1].timeline.size()==2&&f[1].timeline[0].ms==1000&&f[1].timeline[1].ms==100);
auto a=fhaSampleVisual(f[1].timeline,500);assert(a.step&&a.step->kind==FhaVisualStep::Motion&&near(a.t,.25));auto pose=fhaMixPose(fhaLayerPose(a.step->keys[0].layers[0],500,800),fhaLayerPose(a.step->keys[1].layers[0],500,800),a.t);assert(near(pose.x,247.5)&&near(pose.alpha,1+(128/255.f-1)*.25f));
assert(fhaSampleVisual(f[1].timeline,1050).step->kind==FhaVisualStep::Hold);assert(!fhaSampleVisual(f[1].timeline,1100).step);
assert(f[2].timeline.size()==1&&f[2].timeline[0].keys.size()==3);auto& l=f[2].layers[0];assert(l.scriptX&&l.scriptY&&near(l.x,200)&&near(l.y,100)&&near(l.scale,.5));assert(near(fhaLayerPose(l,500,800).x,560));
assert(f[3].timeline.size()==1&&f[3].timeline[0].keys.size()==3&&f[3].layers.size()==2);auto& k=f[3].timeline[0].keys[1].layers[1];assert(k.affine&&near(k.rotation,90)&&near(k.scale,2));auto q=fhaLayerPose(k,500,800);assert(near(q.cx,1110)&&near(q.cy,690)&&near(q.x,810)&&near(q.y,330));auto b=fhaSampleVisual(f[3].timeline,500);assert(b.key==1&&near(b.t,.5));
assert(f[4].timeline.size()==1&&f[4].timeline[0].keys[0].background=="room"&&f[4].timeline[0].keys[1].background=="room2"&&f[4].timeline[0].rule=="RULE_RING_IN2OUT"&&f[4].layers.size()==1);
assert(f[5].timeline.size()==2&&near(f[5].bgScale,1.5)&&f[5].timeline[1].kind==FhaVisualStep::Shake&&near(f[5].timeline[1].shakeX,15)&&f[5].layers.size()==2);
assert(f[6].layers.size()==1&&f[6].timeline.empty()&&s.unsupported.at("move:keyframes")==1);
assert(f[7].timeline.empty()&&f[7].layers.size()==2);assert(f[8].timeline.size()==2&&f[8].timeline[0].ms==90000&&f[8].timeline[1].ms==30000);
assert(!fhaSampleVisual(f[8].timeline,120000).step);
FhaScene targetScene;fhaParseSceneForTest(R"KS(@bg storage=room
@ld pos=l storage=actorA01
$$$message_a$$$ ;; a
@movefg target=left storage=actorB01 left=120 time=200
@chgfg target=actorA01 storage=actorA02 time=100
$$$message_b$$$ ;; b
)KS",targetScene);
assert(targetScene.frames.size()==2);
assert(targetScene.frames[1].layers.size()==1&&targetScene.frames[1].layers[0].asset=="actorA02");
assert(targetScene.frames[1].timeline.size()==2);
FhaScene capScene;std::string many;for(int i=0;i<130;++i)many+="@wait time=1\n";many+="$$$message_cap$$$ ;; cap\n";fhaParseSceneForTest(many,capScene);
assert(capScene.frames.size()==1&&capScene.frames[0].timeline.size()==128&&capScene.unsupported.at("visual:timeline-limit")==2);
std::cout<<"9 synthetic animation frames + target fallback + 128-step timeline cap passed\n";
}
