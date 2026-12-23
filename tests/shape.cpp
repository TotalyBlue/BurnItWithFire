// Leg measuring and IK against bone data of two real skeletons: vanilla, and one that resizes nearly every leg bone
// and hangs the legs from extra nodes (Spider SE by 4thUnknown, bone offsets and scales only).
#include "../src/SpiderShape.h"
using namespace SpiderShape;
namespace {
const float T[4][5][3]={{{-0.7765f,7.702f,13.3392f},{13.1243f,0,0},{32.8448f,0,0},{30.1025f,0,0},{28.6498f,0,0}},{{-0.7765f,0.6276f,13.3392f},{14.6993f,0,0},{33.84f,0,0},{30.1024f,0,0},{28.6498f,0,0}},{{0,-7.5925f,11.7356f},{14.9352f,0,0},{36.0892f,0,0},{30.058f,0,0},{29.828f,0,0}},{{0,-15.8128f,10.4684f},{14.914f,0,0},{32.4053f,0,0},{29.4936f,0,0},{28.6349f,0,0}}};
const float Toe[4][3]={{12.7f,.7f,.2f},{12.7f,.7f,.2f},{12.2f,.9f,0},{13.2f,.3f,0}};
const float S[4][5]={{1.8f,.54f,.73f,1.03f,1},{1.86f,.6f,.8f,.84f,2.17f},{2.81f,.54f,1.65f,.54f,1.34f},{2.64f,.62f,.73f,.9f,1.64f}};
const float PT[4][3]={{8,-6,-2},{2,-10,2},{-3,-15,2.5f},{0,-21,-4.5f}};
const float PR[8][9]={{.88302f,-.32139f,-.34202f,.34202f,.93969f,0,.32139f,-.11698f,.93969f},{.88302f,-.32139f,.34202f,.34202f,.93969f,0,-.32139f,.11698f,.93969f},{.93969f,0,-.34202f,0,1,0,.34202f,0,.93969f},{.93969f,0,.34202f,0,1,0,-.34202f,0,.93969f},{.93969f,-.34202f,0,.34015f,.93454f,-.10453f,.03575f,.09822f,.99452f},{.93969f,-.34202f,0,.34202f,.93969f,0,0,0,1},{.99027f,0,-.13917f,.03602f,.96593f,.2563f,.13443f,-.25882f,.95653f},{.99027f,0,.13917f,.03602f,.96593f,-.2563f,-.13443f,.25882f,.95653f}};
// Height of each foot joint above the lowest point of its foot in the Spider SE mesh, measured from the skinned mesh.
const float Mesh[8]={12.1f,12.f,23.4f,23.1f,14.9f,14.4f,21.5f,21.2f};
const float Home[8][2]={{-34.8f,35.2f},{34.9f,34.9f},{-60.2f,11.5f},{62.6f,7.1f},{-99.6f,-104.f},{109.4f,-92.5f},{-72.6f,-107.f},{72.8f,-106.5f}};
void legs(bool se,LegIn*in){for(int i=0;i<8;i++){int r=i/2;float m=i&1?-1.f:1.f;for(int k=0;k<5;k++){in[i].lt[k]={T[r][k][0],T[r][k][1],T[r][k][2]*(k?1:m)};in[i].ls[k]=se?S[r][k]:1;}in[i].toe={Toe[r][0],Toe[r][1],Toe[r][2]*m};in[i].hasToe=true;if(se){in[i].baseT={PT[r][0],PT[r][1],PT[r][2]*m};for(int a=0;a<9;a++)in[i].baseR.entry[a/3][a%3]=PR[i][a];}}}
int fails=0;void check(std::string n,bool ok){std::cout<<(ok?"  PASS ":"  FAIL ")<<n<<"\n";fails+=!ok;}
// Same steps as SpiderLegs::Post for one leg, standing on flat ground with the foot pushed off its rest place.
float ik(const SpiderRig::Rig&rig,const LegIn*in,const Shape&s,int i,float ps,float bs,V3 push,bool scales){M3 B;B.entry[0][0]=0;B.entry[0][2]=-1;B.entry[2][0]=1;B.entry[2][2]=0;V3 bt=V3{-.592f,1.167f,rig.bodyZ}*ps;Chain C;C.n=5;C.pr=B*in[i].baseR;C.pt=bt+(B*in[i].baseT)*(ps*bs);C.sc=ps*bs;for(int k=0;k<5;k++){C.lt[k]=in[i].lt[k];C.ls[k]=scales?in[i].ls[k]:1;C.lr[k]=FromQuat(rig.legs[i].rest[k]);}C.Fk(0);
 V3 up{0,0,1},goal=V3{s.home[i].x,s.home[i].y,0}+push+up*s.tipH[i];V3 P=C.wt[0],vr=C.wt[4]-P,vg=goal-P;C.Rot(0,AxisAngle(up,Clamp(Wrap(std::atan2(vr.x,vr.y)-std::atan2(vg.x,vg.y)),-1.2f,1.2f)));C.Fk(0);V3 off=s.ankle[i],ankle=goal+off;V3 P1=C.wt[1];float reach=((C.wt[2]-P1).Length()+(C.wt[3]-C.wt[2]).Length())*.97f;if((ankle-P1).Length()>reach){V3 q=P1-goal;q.z=0;V3 hz=Norm(q,{0,1,0});for(int d=2;d<80;d+=2){float ph=d*kPi/180;ankle=goal+(up*std::cos(ph)+hz*std::sin(ph))*off.Length();if((ankle-P1).Length()<=reach)break;}}V3 ob=P-bt;ob.z=0;V3 pole=Norm(up+Norm(ob,{0,1,0})*.3f,up);Solve2(C,1,2,3,ankle,pole);V3 lo=C.wt[3];C.Rot(3,RotBetween(Norm(C.wt[4]-lo,up*-1),Norm(goal-lo,up*-1)));C.Fk(3);
 for(int k=0;k<5;k++)C.ls[k]=in[i].ls[k];C.Fk(0);return (C.wt[4]-goal).Length();}  // what the game shows: real scales
}
int main(){const auto&rig=SpiderRig::kFrostbite;LegIn v[8],e[8];legs(false,v);legs(true,e);
 auto sv=Measure(rig,v,1,1);check("vanilla skeleton keeps the tuned vanilla numbers",!sv.measured&&sv.tipH[0]==10&&sv.size==1);
 auto tw=v[0];(void)tw;auto se=Measure(rig,e,1.2f,.8f);check("resized skeleton is recognised",se.measured);float h=0,t=0;for(int i=0;i<8;i++){h=std::max(h,std::hypot(se.home[i].x-Home[i][0],se.home[i].y-Home[i][1]));t=std::max(t,std::fabs(se.tipH[i]-Mesh[i]));}
 std::cout<<std::format("    size {:.2f}, foot place off by {:.1f} at most, foot height off by {:.1f} at most\n",se.size,h,t);check("feet stand where the skeleton puts them",h<1);check("feet touch the ground within 3 units",t<3);
 float now=0,old=0,van=0;auto o=Vanilla(rig);for(int i=0;i<8;i++)for(V3 p:{V3{},V3{0,25,0},V3{0,-25,0},V3{15,0,0},V3{-15,0,0}}){now=std::max(now,ik(rig,e,se,i,1.2f,.8f,p,true));old=std::max(old,ik(rig,e,o,i,1.2f,.8f,p,false));van=std::max(van,ik(rig,v,sv,i,1,1,p,true));}
 std::cout<<std::format("    worst distance from foot to its target: vanilla {:.1f}, resized {:.1f} (0.1.0 code: {:.1f})\n",van,now,old);check("vanilla legs reach",van<1.5f);check("resized legs reach",now<3);
 LegIn bad[8];legs(true,bad);bad[3].ls[2]=0;check("broken skeleton falls back safely",!Measure(rig,bad,1,1).measured);std::cout<<(fails?"FAILED\n":"ALL PASSED\n");return fails;}
