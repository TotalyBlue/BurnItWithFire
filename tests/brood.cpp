// Young spiders around the grown ones.
#define main sim_main
#include "sim.cpp"
#undef main
#include "../src/SpiderBrood.h"
struct Nest:World{Nest(){SKSE::g_ser.rev(&SKSE::g_ser);SpiderBrood::Reset();room({-2000,-900,0},{2000,900,450},0,1);Actor::place=[this](Actor*m){auto*a=spider(m->pos,"FrostbiteSpiderRace");a->node.world.scale=.75f;return a;};}~Nest(){Actor::place={};}
 void go(float t){for(float s=0;s<t;s+=1/60.f){SpiderBrood::OnFrame(1/60.f);step(1/60.f);}}
 int young(bool alive=true){int n=0;for(auto&a:sp)n+=SpiderBrood::IsYoung(a->id)&&(!alive||!a->dead);return n;}};
int main(){SpiderBrood::Listen();g.lurk.enabled=false;g.lurk.races={"Frostbite"};g.fight.races={"Frostbite"};g.fight.rushRaces={"Giant"};logger::quiet=std::getenv("V")==nullptr;g.young.chance=100;
 {int lo=99,hi=0,seen=0,near=0,bad=0;for(int k=0;k<40;k++){Nest w;w.pl.pos={-1800,0,0};w.pl.data.angle.z=3.14159f*1.5f;auto*m=w.spider({float(k%5)*100,float(k%3)*150,0});w.go(12);int n=w.young();lo=std::min(lo,n);hi=std::max(hi,n);for(auto&a:w.sp)if(SpiderBrood::IsYoung(a->id)){V d=a->pos-m->pos;near+=std::hypot(d.x,d.y)<330;seen++;bad+=std::fabs(a->pos.z)>6||a->av.hp>5.01f||a->av.dmg>.31f||a->node.world.scale>.36f;}}
  std::cout<<std::format("    one spider has between {} and {} young; {} of {} close to it\n",lo,hi,near,seen);check("a few tiny weak ones around it",lo>=1&&hi==3&&near==seen&&!bad);}
 {Nest w;w.pl.pos={-1800,0,0};w.pl.data.angle.z=1.5708f;w.spider({0,0,0});w.go(10);int a=w.young();w.pl.data.angle.z=-1.5708f;w.go(12);check("never appear in front of the player's eyes",a==0&&w.young()>0);}
 {Nest w;w.pl.pos={-1900,0,0};w.pl.data.angle.z=-1.5708f;for(int i=0;i<9;i++)w.spider({-900.f+i*300,float(i%2)*300,0},"FrostbiteSpiderRaceGiant");w.go(40);std::cout<<"    nine giants: "<<w.young()<<" young\n";check("no more than the limit",w.young()==g.young.most);}
 {Nest w;w.pl.pos={-1900,0,0};w.pl.data.angle.z=-1.5708f;auto*m=w.spider({0,0,0});w.go(12);int n=w.young();Actor*dead=nullptr;for(auto&a:w.sp)if(SpiderBrood::IsYoung(a->id)){dead=a.get();break;}dead->dead=true;w.go(3);for(auto&a:w.sp)a->loaded=false;w.go(8);int left=w.young(false);int deleted=0;for(auto&a:w.sp)deleted+=a->gone;
  SKSE::g_ser.save(&SKSE::g_ser);SKSE::g_ser.rev(&SKSE::g_ser);SKSE::g_ser.load(&SKSE::g_ser);m->loaded=true;w.go(12);std::cout<<std::format("    {} young, one killed, player leaves: {} deleted, back later (save loaded in between): {}\n",n,deleted,w.young());check("gone when out of sight, the living come back",left==0&&deleted==n&&w.young()==n-1);
  for(auto&a:w.sp)if(SpiderBrood::IsYoung(a->id))a->dead=true;w.go(30);check("killed ones are not replaced",w.young()==0);RE::Calendar::GetSingleton()->d=20;w.go(12);check("but a spider that is back after ten days has new ones",w.young()>0);RE::Calendar::GetSingleton()->d=1;}
 {Nest w;w.pl.pos={-1900,0,0};w.pl.data.angle.z=-1.5708f;auto*m=w.spider({0,0,0});m->mate=true;auto*b=w.spider({300,0,0});b->st.s=SIT_SLEEP_STATE::kIsSleeping;w.go(12);check("pets and sleepers have none",w.young()==0);}
 {Nest w;g.lurk.enabled=true;g.lurk.share=100;g.lurk.maxLurkers=12;w.pl.pos={-1900,0,0};w.pl.data.angle.z=-1.5708f;w.spider({0,0,0});w.go(60);int up=0;for(auto&a:w.sp)up+=SpiderBrood::IsYoung(a->id)&&SpiderClimb::Active(a->id);check("young ones stay on the floor",w.young()>0&&up==0);}
 std::cout<<(fails?"FAILED\n":"ALL PASSED\n");return fails;}
