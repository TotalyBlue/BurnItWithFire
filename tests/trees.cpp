// Spiders outdoors: small, and up in the trees.
#define main sim_main
#include "sim.cpp"
#undef main
#include <deque>
#include "../src/SpiderFight.h"
#include "../src/SpiderBrood.h"
#include "../src/SpiderTrees.h"
extern int g_lunges;
struct Wood:World{std::deque<TESBoundObject> b;std::deque<TESObjectREFR> r;std::deque<hkpCollidable> k;TES tes;std::mt19937 rnd;float slope=0;
 float ground(float x,float y){return slope*x+(slope?25*std::sin(x*.006f)*std::cos(y*.005f):0);}
 Wood(unsigned seed,float sl):rnd(seed),slope(sl){SpiderTrees::Reset();SpiderFight::Reset();TES::s=&tes;cell.interior=false;for(int i=-20;i<20;i++)for(int j=-20;j<20;j++){auto P=[&](int i,int j){V p{i*200.f,j*200.f,0};p.z=ground(p.x,p.y);return p;};quad(P(i,j),P(i+1,j),P(i+1,j+1),P(i,j+1),V{0,0,1e6f});}}
 ~Wood(){TES::s=nullptr;}
 TESObjectREFR*add(V at,FormType t,COL_LAYER l){b.push_back({});b.back().t=t;r.push_back({&b.back()});r.back().fid=0x100+(unsigned)r.size();r.back().at=at;k.push_back({l,&r.back()});tes.refs.push_back(&r.back());return&r.back();}
 // capsule from below the ground up, as in the game's own trees, a little crooked
 void tree(float x,float y,float rad,float high,V lean={}){V at{x,y,ground(x,y)};add(at,FormType::Tree,COL_LAYER::kTrees);auto*c=&k.back();const int N=12;for(int i=0;i<N;i++){auto P=[&](int i,float z){float a=i*2*3.14159265f/N;return at+V{std::sin(a)*rad,std::cos(a)*rad,z}+lean*(z/1000);};V a=P(i,-40),b=P(i+1,-40),d=P(i,high),e=P(i+1,high);V n=(a+b)*.5f-at;n.z=0;n=n*(1/n.Length());cell.w.tris.push_back({a,b,e,n,c});cell.w.tris.push_back({a,e,d,n,c});}}
 void go(float t,std::function<bool()> f=[]{return false;}){for(float s=0;s<t;s+=1/60.f){SpiderTrees::OnFrame(1/60.f);SpiderFight::OnFrame(1/60.f);step(1/60.f);if(f())return;}}
};
int main(){g.climb.noCrawl={"cage"};g.lurk.races={"Frostbite"};g.lurk.excludeRaces={"Giant"};g.fight.races={"Frostbite"};logger::quiet=std::getenv("V")==nullptr;
 const float rad[]={13,21,49,17,28};
 auto up=[](Actor*a){SpiderClimb::Pose p;return SpiderClimb::Get(a->id,p)&&p.trunk>0&&holds(a)?p.anchor.z:-1.f;};
 {int in=0,offb=0,n=0;float t=0,hi=0,lo=1e9;for(int k=0;k<20;k++){Wood w(k,k%2?.25f:0);for(int i=0;i<4;i++){float a=i*1.6f+k,d=350+i*120;w.tree(d*std::sin(a),d*std::cos(a),rad[(i+k)%5],1000,V{float(k%3*20),0,0});}w.add({60,60,w.ground(60,60)},FormType::Tree,COL_LAYER::kTrees);
   auto*a=w.spider({0,0,w.ground(0,0)});a->node.world.scale=.75f;a->notice=-50;w.pl.pos={0,-900,w.ground(0,-900)};w.pl.notice=0;float s=0;bool h=false;w.go(40,[&]{s+=1/60.f;if(up(a)>0){h=true;}return h;});if(!h)continue;in++;t+=s;
   V last;bool have=false;w.go(40,[&]{SpiderClimb::Pose p;if(!SpiderClimb::Get(a->id,p)||p.trunk<=0){offb++;return true;}V off=p.anchor-p.trunkAt;off=off-p.trunkUp*off.Dot(p.trunkUp);n++;float z=p.anchor.z-p.trunkAt.z;hi=std::max(hi,z);lo=std::min(lo,z);if(std::fabs(off.Length()-p.trunk)>.35f*p.trunk+4)offb++;have=true;return false;});
   if(k==0){check("smaller out there",std::fabs(a->node.world.scale-.45f)<.02f);SpiderTrees::OnSave();check("full size in the save",std::fabs(a->node.world.scale-.75f)<.01f);w.go(.05f);check("small again after",std::fabs(a->node.world.scale-.45f)<.02f);}}
  std::cout<<std::format("    {}/20 walk to a tree and climb it, {:.1f}s on average; then between {:.0f} and {:.0f} up, {} of {} frames off the bark\n",in,in?t/in:0,lo,hi,offb,n);check("hides in a tree",in>=19&&offb<n/200&&lo>150&&hi<520);}
 {Wood w(3,.1f);w.tree(300,1500,21,1200);auto*a=w.spider({0,1500,0});a->notice=-50;w.pl.pos={0,-900,0};w.go(4);check("nobody near: is up there at once",up(a)>150);}
 {int hit=0,n=0,under=0;float d=0,took=0;for(int k=0;k<20;k++){Wood w(50+k,k%2?.2f:0);w.tree(0,0,rad[k%5],1000);auto*a=w.spider({150,200,w.ground(150,200)});a->notice=-50;w.pl.pos={0,-1500,0};w.go(30,[&]{return up(a)>0;});if(up(a)<0)continue;n++;a->notice=50;g_lunges=0;float x=float(k%4)*90,t=0;bool l=false;w.go(20,[&]{w.pl.pos.x=x;w.pl.pos.y+=300/60.f;w.pl.pos.z=w.ground(x,w.pl.pos.y);t+=1/60.f;if(SpiderClimb::Leaping(a->id))l=true;return l&&!SpiderClimb::Active(a->id);});float e=std::hypot(a->pos.x-w.pl.pos.x,a->pos.y-w.pl.pos.y);if(l&&g_lunges&&a->combat){hit++;d+=e;under+=std::fabs(a->pos.z-w.ground(a->pos.x,a->pos.y))<12;}}
  std::cout<<std::format("    player walks past: {}/{} leap, land {:.0f} away\n",hit,n,hit?d/hit:0);check("leaps at a player who passes",n>=19&&hit>=n-1&&d/hit<160&&under==hit);}
 {Wood w(5,0);w.tree(0,0,28,1000);auto*a=w.spider({150,200,0});a->notice=-50;w.pl.pos={0,-1500,0};w.go(30,[&]{return up(a)>0;});w.pl.pos={100,-100,0};w.go(15);check("unnoticed player right below: stays put",up(a)>0&&!a->combat);
  a->notice=50;w.pl.pos={900,0,0};int behind=0,tot=0;float ang=0;w.go(20,[&]{ang+=.15f/60;w.pl.pos={900*std::cos(ang),900*std::sin(ang),0};SpiderClimb::Pose p;if(SpiderClimb::Get(a->id,p)&&tot++>120)behind+=p.normal.Dot(w.pl.pos*(1/900.f))<0;return false;});std::cout<<std::format("    noticed, player circles at 900: behind the trunk {:.0f}% of the time\n",100.f*behind/tot);check("keeps the trunk in between",behind>tot*.75f&&!a->combat);
  a->combat=true;a->target={&w.pl};w.go(14);check("long fight at a distance: comes down",up(a)<0&&a->pos.z<30);}
 {Wood w(6,0);w.tree(0,0,28,1000);auto*a=w.spider({150,200,0});a->notice=-50;w.pl.pos={0,-1500,0};w.go(30,[&]{return up(a)>0;});for(int i=0;i<3;i++){a->av.hp-=20;w.go(1.5f);}w.go(1);check("shot three times from afar: comes down and fights",!SpiderClimb::Active(a->id)&&a->combat);}
 {Wood w(7,0);w.tree(0,0,28,1000);auto*a=w.spider({150,200,0},"FrostbiteSpiderRaceGiant");w.spider({-150,200,0});w.pl.pos={0,-1500,0};w.pl.notice=0;w.go(20);check("giants stay on the ground, full size",!SpiderClimb::Active(a->id)&&a->node.world.scale==1);}
 {Wood w(8,0);auto*a=w.spider({150,200,0});a->notice=-50;w.pl.pos={0,-1500,0};w.go(20);check("no tree: nothing changes",a->node.world.scale==1&&!SpiderClimb::Active(a->id));}
 {Wood w(9,0);w.tree(0,0,28,1000);w.cell.interior=true;auto*a=w.spider({150,200,0});a->notice=-50;w.pl.pos={0,-1500,0};g.lurk.enabled=false;w.go(20);check("not indoors",!SpiderClimb::Active(a->id));g.lurk.enabled=true;}
 {Wood w(10,0);w.tree(0,0,28,1000);w.tree(500,0,21,1000);std::vector<Actor*>v;for(int i=0;i<4;i++){v.push_back(w.spider({150.f+i*60,300,0}));v.back()->notice=-50;}w.pl.pos={0,-1500,0};w.go(40);int n=0;for(auto*a:v)n+=up(a)>0;check("one to a tree",n==2);}
 // One in Falkreath's woods.
 {logger::quiet=std::getenv("V")==nullptr;g.young.wild=0;g.trees.falkreath=100;SpiderBrood::Listen();int up1=0,n=0,left=0,fought=0,early=0;for(int k=0;k<12;k++){SKSE::g_ser.rev(&SKSE::g_ser);SpiderBrood::Reset();RE::Calendar::GetSingleton()->d=300+k;Wood w(70+k,0);const V o{-40000,-70000,0};for(auto&t:w.cell.w.tris){t.a=t.a+o;t.b=t.b+o;t.c=t.c+o;}
   for(int i=0;i<30;i++){float a=i*.61f+k,d=500+i*55;V at=o+V{d*std::sin(a),d*std::cos(a),0};w.tree(at.x,at.y,rad[i%5],1000);w.r.back().base->m.m="Landscape\\Trees\\TreePineForest02.nif";}
   TESObjectREFR::placeAt=[&](TESObjectREFR*m){auto*a=w.spider(m->at);a->node.world.scale=.75f;return a;};
   w.pl.pos=o+V{0,(k%2)*2500.f-1000,0};w.pl.pos.y=o.y+(k%2?300.f:-1600.f)*.2f;w.pl.pos.x=o.x+(k%2?900.f:-950.f);Actor*a=nullptr;w.go(3,[&]{SpiderBrood::OnFrame(1/60.f);return false;});if(w.sp.empty())continue;n++;a=w.sp[0].get();a->notice=-50;w.go(25,[&]{SpiderBrood::OnFrame(1/60.f);return up(a)>0;});if(up(a)<0)continue;up1++;
   SpiderClimb::Pose p;SpiderClimb::Get(a->id,p);a->notice=50;w.pl.pos=p.trunkAt+V{150,60,0};w.go(12,[&]{SpiderBrood::OnFrame(1/60.f);return false;});left+=up(a)>0&&!a->combat&&a->av.ag==0;early+=a->combat;a->av.hp-=20;w.go(4,[&]{SpiderBrood::OnFrame(1/60.f);return false;});fought+=a->combat&&up(a)<0;}
  std::cout<<std::format("    Falkreath: {} of 12 walks have one, {} in a tree, {} leave a player below alone, {} fight back when hurt\n",n,up1,left,fought);check("a calm one in the trees near Falkreath",n>=8&&up1==n&&left==n&&!early&&fought==n);TESObjectREFR::placeAt={};}
 std::cout<<(fails?"FAILED\n":"ALL PASSED\n");return fails;}
