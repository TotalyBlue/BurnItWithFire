// Giant spiders rushing over walls and ceilings, in simulated rooms.
#define main sim_main
#include "sim.cpp"
#undef main
#include "../src/SpiderFight.h"
struct R{float upT=0,dist=0,drop=-1,travel=0,turnErr=0,speed=0;int n=0;bool up=false,ceil=false,wall=false;std::string how;};
R rush(World&w,Actor*a,float secs,bool move=false,std::function<void(float)> each={}){R r;std::vector<V> tr;float t=0;bool was=false;V start=a->pos;float d0=(a->pos-w.pl.pos).Length();
 while(t<secs){SpiderFight::OnFrame(1/60.f);w.step(1/60.f);t+=1/60.f;if(move){w.pl.pos.x=250*std::sin(t*.6f);}if(each)each(t);SpiderClimb::Pose p;bool act=SpiderClimb::Get(a->id,p);if(act){tr.push_back(p.anchor);if(p.normal.z<.35f){r.up=true;(p.normal.z<-.6f?r.ceil:r.wall)=true;}}
  if(was&&!act&&r.up){r.drop=std::hypot(a->pos.x-w.pl.pos.x,a->pos.y-w.pl.pos.y);break;}was=act;}
 r.upT=t;for(size_t i=1;i<tr.size();i++)r.travel+=(tr[i]-tr[i-1]).Length();if(tr.size()>1)r.speed=r.travel/((tr.size()-1)/60.f);
 for(size_t i=6;i+30<tr.size();i+=3){V v=(tr[i]-tr[i-6])*(1/.1f);V pr=tr[i]+v*.5f;r.turnErr+=(pr-tr[i+30]).Length();r.n++;}if(r.n)r.turnErr/=r.n;r.dist=d0;return r;}
Actor*giant(World&w,V p){auto*a=w.spider(p,"FrostbiteSpiderRaceGiant");a->node.world.scale=1.9f;a->av.hp=500;a->combat=true;a->target={&w.pl};return a;}
int main(){g.climb.noCrawl={"cage"};g.lurk.races={"Frostbite"};g.lurk.excludeRaces={"Giant"};g.fight.races={"Frostbite"};g.fight.rushRaces={"Giant"};logger::quiet=std::getenv("V")==nullptr;
 const float every=g.fight.pounceEvery;g.fight.pounceEvery=0;
 float straight=0,weaved=0;
 for(int mode=0;mode<4;mode++){const char*nm[]={"no weaving, for comparison","smooth room","bumpy cave","bumpy cave, player moving"};g.fight.rushWeave=mode?35:0;int ok=0,c=0,wl=0;float dd=0,tt=0,sp=0,te=0,ratio=0;for(int k=0;k<20;k++){SpiderFight::Reset();World w;w.room({-600,-1100,0},{600,1100,k%2?450.f:650.f},mode>1?35:0,2000+k);w.pl.pos={0,700,0};auto*a=giant(w,{float(k%5)*120-240,-600-float(k%4)*80,5});auto r=rush(w,a,30,mode==3);if(r.up&&r.drop>=0&&r.drop<330){ok++;dd+=r.drop;tt+=r.upT;sp+=r.speed;te+=r.turnErr;ratio+=r.travel/r.dist;c+=r.ceil;wl+=r.wall;}}
  std::cout<<std::format("    {}: {}/20 land on target ({:.0f} away), {:.1f}s, speed {:.0f}, {:.1f}x the straight distance, {} used the ceiling; an aimed shot half a second ahead misses by {:.0f}\n",nm[mode],ok,ok?dd/ok:0,ok?tt/ok:0,ok?sp/ok:0,ok?ratio/ok:0,c,ok?te/ok:0);(mode==0?straight:weaved)=ok?te/ok:0;check(nm[mode],ok>=(mode>1?17:19));}
 check("weaving makes them harder to lead",weaved>straight*1.3f);
 {SpiderFight::Reset();World w;w.room({-600,-1100,0},{600,1100,450},0,1);w.pl.pos={0,700,0};auto*a=giant(w,{0,-600,0});bool hit=false;auto r=rush(w,a,30,false,[&](float){SpiderClimb::Pose p;if(!hit&&SpiderClimb::Get(a->id,p)&&p.normal.z<.1f&&p.anchor.z>150){a->av.hp-=100;hit=true;}});check("a hard hit knocks it off the wall",hit&&r.drop>400);}
 {SpiderFight::Reset();World w;w.room({-4000,-4000,0},{4000,4000,3000},0,1);w.pl.pos={0,700,0};auto*a=giant(w,{0,-600,0});auto r=rush(w,a,20);check("open ground, no walls near: fights on foot",!r.up);}
 {SpiderFight::Reset();World w;w.room({-600,-1100,0},{600,1100,450},0,1);w.pl.pos={0,700,0};auto*a=giant(w,{0,560,0});float gone=0;int rushes=0;bool was=false;float t=0;while(t<60){SpiderFight::OnFrame(1/60.f);w.step(1/60.f);t+=1/60.f;bool n=SpiderClimb::Active(a->id);rushes+=n&&!was;gone+=n/60.f;was=n;}std::cout<<std::format("    next to its target for 60 s: {} rushes, {:.0f} s of it on the walls\n",rushes,gone);check("mixes biting and rushing",rushes>=3&&gone>8&&gone<40);}
 {SpiderFight::Reset();World w;w.room({-900,-1100,0},{900,1100,450},0,1);w.pl.pos={0,700,0};auto*a=w.spider({0,-300,0});a->combat=true;a->target={&w.pl};auto*b=w.spider({200,-900,0}),*c=w.spider({0,-1050,0},"FrostbiteSpiderRaceLarge"),*far=w.spider({-800,1000,0});far->pos.z=0;a->pos={0,-700,0};for(int i=0;i<60;i++){SpiderFight::OnFrame(1/60.f);w.step(1/60.f);}check("nearby spiders join the fight, far ones don't",b->combat&&c->combat&&!far->combat);}
 // Leaping bite from the floor.
 g.fight.pounceEvery=every;g.fight.rushRaces={"Giant"};
 auto leap=[&](float dist,float yaw,V pv,auto setup){struct{int n=0;float when=-1,land=-1,high=0,took=0;}r;SpiderFight::Reset();World w;w.room({-900,-1100,0},{900,1100,450},0,1);w.pl.pos={0,300,0};auto*a=w.spider({0,300-dist,0});a->combat=true;a->target={&w.pl};a->data.angle.z=yaw;setup(w,a);float t=0,t0=0;bool was=false;while(t<30){SpiderFight::OnFrame(1/60.f);bool n=SpiderClimb::Pouncing(a->id);if(n&&!was){r.n++;if(r.n==1){r.when=t;t0=t;}}if(n){r.high=std::max(r.high,a->pos.z);w.pl.pos=w.pl.pos+pv*(1/60.f);}w.step(1/60.f);t+=1/60.f;if(n&&!SpiderClimb::Active(a->id)&&r.n==1&&r.land<0){r.land=std::hypot(a->pos.x-w.pl.pos.x,a->pos.y-w.pl.pos.y);r.took=t-t0;}if(!SpiderClimb::Active(a->id)){a->pos={0,300-dist,0};a->data.angle.z=yaw;}was=n;}return r;};
 auto none=[](World&,Actor*){};
 {auto r=leap(450,0,{},none);std::cout<<std::format("    from 450 away: first after {:.1f}s, takes {:.2f}s, {:.0f} high, lands {:.0f} from a player who stands still; {} leaps in 30 s\n",r.when,r.took,r.high,r.land,r.n);check("leaps off the ground at its target",r.n>=3&&r.n<=8&&r.land<110&&r.took>.6f&&r.took<.8f&&r.high>50);}
 {auto r=leap(450,0,{370,0,0},none);check(std::format("running sideways dodges it (lands {:.0f} away)",r.land).c_str(),r.n&&r.land>200);}
 check("too close, too far, or not facing: no leap",!leap(120,0,{},none).n&&!leap(800,0,{},none).n&&!leap(450,3.14f,{},none).n);
 check("something in the way: no leap",!leap(450,0,{},[](World&w,Actor*){w.quad({-200,100,0},{200,100,0},{200,100,300},{-200,100,300},{0,-1000,100});w.quad({-200,100,0},{200,100,0},{200,100,300},{-200,100,300},{0,1000,100});}).n);
 {auto r=leap(450,0,{},[](World&,Actor*a){a->st.stag=true;});check("not while staggered",!r.n);}
 check("never during a killmove",!leap(450,0,{},[](World&,Actor*a){a->kill=true;}).n);
 {SpiderFight::Reset();World w;w.room({-900,-1100,0},{900,1100,450},0,1);w.pl.pos={0,300,0};std::vector<Actor*> v;for(int i=0;i<4;i++){auto*a=w.spider({float(i)*150-225,-150,0});a->combat=true;a->target={&w.pl};a->data.angle.z=std::atan2(-a->pos.x,450.f);v.push_back(a);}int most=0;for(int i=0;i<1200;i++){SpiderFight::OnFrame(1/60.f);w.step(1/60.f);int n=0;for(auto*a:v)n+=SpiderClimb::Pouncing(a->id);most=std::max(most,n);}check("a group leaps one at a time",most==1);}
 std::cout<<(fails?"FAILED\n":"ALL PASSED\n");return fails;}
