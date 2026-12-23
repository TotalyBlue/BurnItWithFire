#include "../src/Config.h"
#include "../src/Host.h"
#include "../src/SpiderClimb.h"
#include "../src/SpiderLegs.h"
#include "../src/SpiderLurk.h"
#include <functional>
#include <random>
using V=RE::NiPoint3; using namespace RE;
Config::Data g; namespace Config{const Data&Get(){return g;}}
namespace Host{bool Enabled(){return true;}bool Traversing(FormID){return false;}void Claim(FormID,float){}bool OnNavmesh(Actor*,Actor*){return true;}void NoteDriven(FormID,float){}}
namespace SpiderLegs{bool Has(FormID){return true;}}
struct World{TESObjectCELL cell;TESBoundObject stat,cage;TESObjectREFR rs{&stat},rc{&cage};hkpCollidable solid{COL_LAYER::kStatic,&rs},bars{COL_LAYER::kStatic,&rc};PlayerCharacter pl;std::vector<std::unique_ptr<Actor>> sp;ProcessLists pr;
 World(){cage.m.m="dungeons\\cage01.nif";PlayerCharacter::s=&pl;ProcessLists::s=&pr;pl.id=0x14;pl.cell=&cell;pl.actor=true;SpiderLurk::Reset();SpiderClimb::Reset();}
 void quad(V a,V b,V c,V d,V in,hkpCollidable*k=nullptr){V n=(b-a).Cross(c-a);n=n*(1/n.Length());if(n.Dot(in-a)<0)n=n*-1;k=k?k:&solid;cell.w.tris.push_back({a,b,c,n,k});V m=(c-a).Cross(d-a);m=m*(1/m.Length());if(m.Dot(in-a)<0)m=m*-1;cell.w.tris.push_back({a,c,d,m,k});}
 // room with each face split into a grid and pushed around by "rough" units
 void room(V lo,V hi,float rough,unsigned seed,bool ceiling=true,hkpCollidable*ck=nullptr){V mid=(lo+hi)*.5f;std::mt19937 r(seed);std::uniform_real_distribution<float> u(-1,1);std::unordered_map<std::string,V> off;
  auto P=[&](V p){auto k=std::format("{:.0f},{:.0f},{:.0f}",p.x,p.y,p.z);if(!off.count(k))off[k]={u(r)*rough,u(r)*rough,p.z<=lo.z+1?u(r)*rough*.2f:u(r)*rough};return p+off[k];};
  for(int ax=0;ax<3;ax++)for(int s=0;s<2;s++){if(ax==2&&s==1&&!ceiling)continue;int b=(ax+1)%3,c=(ax+2)%3;int N=std::max(1,(int)std::lround((hi[b]-lo[b])/150)),M=std::max(1,(int)std::lround((hi[c]-lo[c])/150));for(int i=0;i<N;i++)for(int j=0;j<M;j++){auto Q=[&](int i,int j){V p;p[ax]=s?hi[ax]:lo[ax];p[b]=lo[b]+(hi[b]-lo[b])*i/N;p[c]=lo[c]+(hi[c]-lo[c])*j/M;return P(p);};quad(Q(i,j),Q(i+1,j),Q(i+1,j+1),Q(i,j+1),mid,(ax==2&&s==1)?ck:nullptr);}}}
 Actor*spider(V p,const char*race="FrostbiteSpiderRace"){auto a=std::make_unique<Actor>();a->id=0xFF000800+sp.size();a->actor=true;a->pos=p;a->cell=&cell;a->race.formEditorID=race;pr.highActorHandles.push_back({a.get()});sp.push_back(std::move(a));return sp.back().get();}
 float floorAt(V p){bhkPickData d;d.rayInput.from={p.x,p.y,p.z+30,0};d.rayInput.to={p.x,p.y,p.z-3000,0};cell.w.PickObject(d);return d.rayOutput.HasHit()?p.z+30-3030*d.rayOutput.hitFraction:-1e9f;}
 void step(float dt){SpiderLurk::OnFrame(dt);SpiderClimb::OnFrame(dt);for(auto&a:sp)if(!SpiderClimb::Active(a->id)){float f=floorAt(a->pos);if(a->pos.z>f+1){a->vz-=1370*dt;a->pos.z=std::max(f,a->pos.z+a->vz*dt);}if(a->pos.z<=f+1){a->vz=0;a->cc.context.currentState=hkpCharacterStateType::kOnGround;}}}
};
int fails=0;void check(const char*n,bool ok){std::cout<<(ok?"  PASS ":"  FAIL ")<<n<<"\n";fails+=!ok;}
bool holds(Actor*a){return SpiderClimb::PerchState(a->id)==SpiderClimb::Perch::kHolding;}
float run(World&w,float sec,float fps,std::function<bool()> until){float t=0;while(t<sec){w.step(1/fps);t+=1/fps;if(until())return t;}return -1;}
int main(){
 g.climb.noCrawl={"cage","grate"};g.lurk.races={"Frostbite"};g.lurk.excludeRaces={"Giant"};
 const V lo{-600,-600,0},hi{600,600,450};
 std::cout<<"Square room, climb, wait, drop\n";{World w;w.room(lo,hi,0,1);w.pl.pos={0,5000,0};auto*a=w.spider({100,50,0});
  float t=run(w,30,60,[&]{return holds(a);});std::cout<<"    up after "<<t<<"s at z="<<a->pos.z<<"\n";check("reaches the ceiling",t>0);check("hitbox hangs below the ceiling",std::fabs(a->pos.z-380)<8);
  run(w,90,60,[]{return false;});check("still hanging after 90 s",holds(a));SpiderClimb::Pose p;SpiderClimb::Get(a->id,p);check("body is upside down",p.normal.z<-.99f);
  V before=a->pos;SpiderClimb::OnSave();check("on the floor in the save",a->pos.z<5);w.step(1/60.f);check("back on the ceiling next frame",(a->pos-before).Length()<3);
  float x=a->pos.x;w.pl.pos={x,-560,0};auto y=a->pos.y;run(w,1,60,[]{return false;});bool early=!holds(a)&&std::fabs(-560-y)>400;check("does not drop while the player is far",!early);
  float dropd=-1;run(w,10,60,[&]{w.pl.pos.y+=(y>w.pl.pos.y?1:-1)*200/60.f;if(!SpiderClimb::Active(a->id)&&dropd<0){dropd=std::fabs(y-w.pl.pos.y);}return a->started&&a->pos.z<2;});std::cout<<"    lets go at "<<dropd<<", lands "<<std::fabs(a->pos.y-w.pl.pos.y)<<" from the player\n";check("drops and starts the fight",a->started==1&&a->pos.z<2);check("lands close to a walking player",std::fabs(a->pos.y-w.pl.pos.y)<100);}
 std::cout<<"Unloading, damage and being spotted\n";{World w;w.room(lo,hi,0,1);w.pl.pos={0,5000,0};auto*a=w.spider({0,0,0});run(w,30,60,[&]{return holds(a);});w.step(1/60.f);a->av.hp=60;w.step(1/60.f);check("shot while hanging: drops",!SpiderClimb::Active(a->id)&&a->started==1);}
 {World w;w.room(lo,hi,0,1);w.pl.pos={0,5000,0};auto*a=w.spider({0,0,0});run(w,30,60,[&]{return holds(a);});a->loaded=false;w.step(1/60.f);check("unloaded while hanging: left on the floor",a->pos.z<5);}
 {World w;w.room(lo,hi,0,1);w.pl.pos={0,5000,0};auto*a=w.spider({0,0,0});run(w,30,60,[&]{return a->pos.z>150;});a->combat=true;w.step(1/60.f);w.step(1/60.f);check("spotted mid-climb: lets go",SpiderClimb::PerchState(a->id)==SpiderClimb::Perch::kNone);}
 {World w;w.room(lo,hi,0,1);w.pl.pos={0,5000,0};auto*a=w.spider({0,0,0});run(w,30,60,[&]{return holds(a);});a->combat=true;float t=run(w,30,60,[&]{return !SpiderClimb::Active(a->id);});check("fight out of reach: gives up waiting after 20 s",t>19&&t<21);}
 std::cout<<"Should stay on the floor\n";
 auto stays=[&](const char*n,auto setup,V l=V{-600,-600,0},V h=V{600,600,450}){World w;w.pl.pos={0,5000,0};auto*a=w.spider({0,0,0});setup(w,a,l,h);bool up=false;run(w,20,60,[&]{up|=a->pos.z>60;return false;});check(n,!up);};
 stays("no ceiling",[](World&w,Actor*,V l,V h){w.room(l,h,0,1,false);});
 stays("ceiling is a grate",[](World&w,Actor*,V l,V h){w.room(l,h,0,1,true,&w.bars);});
 stays("low corridor",[](World&w,Actor*,V l,V){w.room(l,{600,600,150},0,1);});
 stays("giant spider",[](World&w,Actor*a,V l,V h){w.room(l,h,0,1);a->race.formEditorID="FrostbiteSpiderRaceGiant";});
 stays("scripted ambush spider",[](World&w,Actor*a,V l,V h){w.room(l,h,0,1);a->av.ag=0;});
 stays("player already close",[](World&w,Actor*,V l,V h){w.room(l,h,0,1);w.pl.pos={200,0,0};});
 std::cout<<"Groups and stalking\n";
 for(auto [n,want]:{std::pair{1,1},{2,1},{3,2},{5,3},{9,4}}){World w;w.room({-900,-900,0},{900,900,450},0,1);w.pl.pos={0,5000,0};for(int i=0;i<n;i++)w.spider({float(i%3)*220-220,float(i/3)*220-220,0});int up=0;run(w,60,30,[&]{up=0;for(auto&a:w.sp)up+=holds(a.get());return false;});check(std::format("group of {}: {} hang",n,up).c_str(),up==want);}
 for(float rough:{0.f,20.f}){int close=0,fell=0,total=0;float worst=0;for(int sd=0;sd<12;sd++){World w;w.room({-500,-1000,0},{500,1000,420},rough,300+sd);w.pl.pos={0,850,0};std::vector<Actor*> v;for(int i=0;i<4;i++)v.push_back(w.spider({float(i%2)*250-125,-750+float(i/2)*250,5}));run(w,90,30,[&]{for(auto*a:v)if(a->started)fell++;return fell>0;});std::vector<Actor*> up;for(auto*a:v)if(holds(a))up.push_back(a);for(auto*a:up){total++;float d=std::hypot(a->pos.x-w.pl.pos.x,a->pos.y-w.pl.pos.y);worst=std::max(worst,d);close+=d<480&&d>220;for(auto*b:up)if(a!=b&&(a->pos-b->pos).Length()<90)fell+=100;}}std::cout<<std::format("    ceiling bumps {}: {}/{} crept close, farthest {:.0f}, dropped or overlapping {}\n",rough,close,total,worst,fell);check("creep close to a player who stands still, without dropping",fell==0&&close>=total*8/10&&total>=20);}
 {World w;w.room({-500,-1000,0},{500,1000,420},0,1);w.pl.pos={0,850,0};std::vector<Actor*> v;for(int i=0;i<5;i++)v.push_back(w.spider({float(i%3)*200-200,-750+float(i/3)*250,0}));run(w,80,30,[]{return false;});int up=0;for(auto*a:v)up+=holds(a);for(auto*a:v)a->combat=true;std::vector<float> at;std::vector<bool> was;for(auto*a:v)was.push_back(holds(a));float t=0,far=0;run(w,40,30,[&]{t+=1/30.f;for(size_t i=0;i<v.size();i++){bool h=holds(v[i]);if(was[i]&&!h){at.push_back(t);far=std::max(far,std::hypot(v[i]->pos.x-w.pl.pos.x,v[i]->pos.y-w.pl.pos.y));}was[i]=h;}return false;});float gap=99;for(size_t i=1;i<at.size();i++)gap=std::min(gap,at[i]-at[i-1]);std::cout<<std::format("    {} hanging when the fight starts; drops at:",up);for(float x:at)std::cout<<std::format(" {:.1f}s",x);std::cout<<std::format(", farthest {:.0f} from the player\n",far);check("fight goes on: they close in and drop one after another",(int)at.size()==up&&at[0]>10&&gap>=1.4f&&far<200);}
 {World w;w.room({-500,-1000,0},{500,1000,420},0,1);w.quad({-500,0,340},{500,0,340},{500,0,420},{-500,0,420},{0,-100,380});w.pl.pos={0,850,0};auto*a=w.spider({0,-600,0});float m=-1e9;run(w,70,30,[&]{m=std::max(m,a->pos.y);return false;});check("a beam across the ceiling: stays hanging on its side",holds(a)&&m<0);}
 std::cout<<"Chasing the player onto a ledge\n";g.lurk.enabled=false;
 auto ledge=[&](const char*n,float H,float lip,float py,bool want,float roof){int ok=0;for(int s=0;s<6;s++){World w;w.room({-800,-800,0},{800,800,roof},0,1);auto box=[&](V l,V h){V m=(l+h)*.5f;auto q=[&](V a,V b,V c,V d){V o=(a+c)*.5f;w.quad(a,b,c,d,o+(o-m));};q({l.x,l.y,l.z},{h.x,l.y,l.z},{h.x,l.y,h.z},{l.x,l.y,h.z});q({l.x,l.y,l.z},{l.x,h.y,l.z},{l.x,h.y,h.z},{l.x,l.y,h.z});q({h.x,l.y,l.z},{h.x,h.y,l.z},{h.x,h.y,h.z},{h.x,l.y,h.z});q({l.x,l.y,l.z},{h.x,l.y,l.z},{h.x,h.y,l.z},{l.x,h.y,l.z});q({l.x,l.y,h.z},{h.x,l.y,h.z},{h.x,h.y,h.z},{l.x,h.y,h.z});};box({-801,300,-20},{801,801,H});if(lip>0)box({-801,300-lip,H-30},{801,301,H});w.pl.pos={0,py,H};auto*a=w.spider({float(s%3)*90-90,float(s/3)*-120,0});w.pr.highActorHandles.push_back({&w.pl});a->combat=true;a->target={&w.pl};ok+=run(w,40,60,[&]{return (a->pos-w.pl.pos).Length()<150&&a->pos.z>H-20;})>0;}check(std::format("{}: {}/6",n,ok).c_str(),ok==(want?6:0));};
 ledge("plain ledge",300,0,480,true,900);ledge("small lip",300,40,480,true,900);ledge("wide lip",300,120,480,true,900);ledge("wide lip, player at the edge",300,120,220,true,900);ledge("high ledge with lip",600,60,400,true,1200);g.lurk.enabled=true;
 for(float rough:{15.f,30.f,50.f}){int up=0,none=0,fell=0;logger::quiet=true;for(int s=0;s<40;s++){World w;w.room(lo,hi,rough,100+s);w.pl.pos={0,5000,0};auto*a=w.spider({float(s%5)*60-120,float(s%7)*50-150,5});bool tried=false;bool ok=run(w,60,s%2?60:30,[&]{tried|=SpiderClimb::Active(a->id);return holds(a);})>0;if(ok){run(w,20,60,[]{return false;});ok=holds(a);}up+=ok;none+=!ok&&!tried;fell+=!ok&&tried;}logger::quiet=false;std::cout<<"Lumpy cave, bumps up to "<<rough<<": "<<up<<"/40 hang, "<<none<<" found no route, "<<fell<<" failed the climb\n";}
 std::cout<<"Search cost\n";for(int lumpy:{0,1}){World w;w.room(lo,hi,lumpy?50:0,7);w.cell.w.casts=0;Raycast::Caster r;Actor*a=w.spider({0,0,0});r.Init(a);SpiderLurk::Plan p;bool f=SpiderLurk::FindSpot(r,a->pos,1,{0,5000,0},{},p);std::cout<<"    found="<<f<<" rays="<<w.cell.w.casts<<"\n";}
 std::cout<<(fails?"FAILED\n":"ALL PASSED\n");return fails;}
