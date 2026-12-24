// Minimal stand-in for the parts of the game that SpiderClimb.cpp and SpiderLurk.cpp touch.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <format>
#include <functional>
#include <optional>
#include <unordered_set>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
using namespace std::literals;
namespace logger { inline bool quiet=false; template<class... A> void info(std::format_string<A...> f, A&&... a){ if(quiet)return; std::cout << "    " << std::format(f, std::forward<A>(a)...) << "\n"; } template<class... A> void error(std::format_string<A...> f, A&&... a){ info(f, std::forward<A>(a)...); } }
namespace RE {
using FormID = std::uint32_t;
struct NiPoint3 { float x=0,y=0,z=0;
 float& operator[](int i){return (&x)[i];} float operator[](int i) const {return (&x)[i];}
 NiPoint3 operator+(const NiPoint3&o)const{return{x+o.x,y+o.y,z+o.z};} NiPoint3 operator-(const NiPoint3&o)const{return{x-o.x,y-o.y,z-o.z};}
 NiPoint3 operator*(float s)const{return{x*s,y*s,z*s};} float Dot(const NiPoint3&o)const{return x*o.x+y*o.y+z*o.z;}
 NiPoint3 Cross(const NiPoint3&o)const{return{y*o.z-z*o.y,z*o.x-x*o.z,x*o.y-y*o.x};} float Length()const{return std::sqrt(Dot(*this));} };
struct NiMatrix3 { float entry[3][3]{{1,0,0},{0,1,0},{0,0,1}};
 NiMatrix3 Transpose()const{NiMatrix3 r;for(int i=0;i<3;i++)for(int j=0;j<3;j++)r.entry[i][j]=entry[j][i];return r;}
 NiMatrix3 operator*(const NiMatrix3&o)const{NiMatrix3 r;for(int i=0;i<3;i++)for(int j=0;j<3;j++){r.entry[i][j]=0;for(int k=0;k<3;k++)r.entry[i][j]+=entry[i][k]*o.entry[k][j];}return r;}
 NiPoint3 operator*(const NiPoint3&v)const{NiPoint3 r;for(int i=0;i<3;i++)r[i]=entry[i][0]*v.x+entry[i][1]*v.y+entry[i][2]*v.z;return r;} };
struct NiTransform { NiMatrix3 rotate; NiPoint3 translate; float scale=1; NiTransform operator*(const NiTransform&)const{return*this;} };
struct NiNode; struct NiAVObject { NiTransform world, local, previousWorld; NiAVObject* parent=nullptr; NiNode* AsNode(){return nullptr;} void UpdateWorldBound(){} };
template<class T> struct NiPointer{T*p=nullptr;T*get()const{return p;}T*operator->()const{return p;}explicit operator bool()const{return p;}};
struct NiNode:NiAVObject{std::vector<NiPointer<NiAVObject>> c;auto&GetChildren(){return c;}};
struct hkVector4{float v[4]{};hkVector4()=default;hkVector4(float a,float b,float c,float d):v{a,b,c,d}{}};
enum class FormType{Static,MovableStatic,Tree,Door,ActorCharacter};
enum class COL_LAYER{kUnidentified,kStatic,kTrees,kTrigger,kNonCollidable,kCloudTrap,kPortal,kAcousticSpace,kActorZone,kProjectileZone,kGasTrap,kInvisibleWall,kWard,kAvoidBox,kCollisionBox,kCameraSphere,kDoorDetection,kWater,kTrap,kCharController};
inline const char* CollisionLayerToString(COL_LAYER){return"";}
struct TESModel{const char*m="";const char*GetModel()const{return m;}};
struct TESBoundObject{FormID fid=0;FormID GetFormID()const{return fid;}FormType t=FormType::Static;TESModel m;bool Is(FormType f)const{return f==t;}template<class T>T*As(){return&m;}};
struct TESObjectREFR{TESBoundObject*base=nullptr;FormID fid=0;FormID GetFormID()const{return fid;}struct B3{struct{NiPoint3 center;float radius=0;}worldBound;};B3*Get3D()const{return nullptr;}bool Is3DLoaded()const{return true;}NiPoint3 at;NiPoint3 GetPosition()const{return at;}bool actor=false;TESBoundObject*GetBaseObject()const{return base;}static inline std::function<TESObjectREFR*(TESObjectREFR*)> placeAt;NiPointer<TESObjectREFR>PlaceObjectAtMe(TESBoundObject*,bool){return{placeAt?placeAt(this):nullptr};}bool Is(FormType)const{return actor;}template<class T>T*As(){return static_cast<T*>(this);}};
struct hkpCollidable{COL_LAYER l;TESObjectREFR*r;COL_LAYER GetCollisionLayer()const{return l;}};
struct TESHavokUtilities{static TESObjectREFR*FindCollidableRef(const hkpCollidable&c){return c.r;}};
struct CFilter{std::uint32_t filter=0;};
struct bhkPickData{struct{hkVector4 from,to;CFilter filterInfo;}rayInput;struct{bool hit=false;float hitFraction=1;hkVector4 normal;const hkpCollidable*rootCollidable=nullptr;bool HasHit()const{return hit;}}rayOutput;};
struct Tri{NiPoint3 a,b,c,n;hkpCollidable*body;};
// Bounding boxes over the triangles, for scenes with many of them.
struct Bvh{struct N{NiPoint3 lo,hi;int l=-1,r=-1,a=0,b=0;};std::vector<N> n;std::vector<int> id;
 int make(const std::vector<Tri>&t,int a,int b){N x;x.lo={1e9f,1e9f,1e9f};x.hi={-1e9f,-1e9f,-1e9f};x.a=a;x.b=b;for(int i=a;i<b;i++)for(auto*p:{&t[id[i]].a,&t[id[i]].b,&t[id[i]].c})for(int k=0;k<3;k++){x.lo[k]=std::min(x.lo[k],(*p)[k]);x.hi[k]=std::max(x.hi[k],(*p)[k]);}
  int me=(int)n.size();n.push_back(x);if(b-a>6){auto d=x.hi-x.lo;int k=d.x>d.y?(d.x>d.z?0:2):(d.y>d.z?1:2);int m=(a+b)/2;std::nth_element(id.begin()+a,id.begin()+m,id.begin()+b,[&](int p,int q){return t[p].a[k]+t[p].b[k]+t[p].c[k]<t[q].a[k]+t[q].b[k]+t[q].c[k];});int l=make(t,a,m),r=make(t,m,b);n[me].l=l;n[me].r=r;}return me;}
 void build(const std::vector<Tri>&t){n.clear();id.resize(t.size());for(int i=0;i<(int)t.size();i++)id[i]=i;make(t,0,(int)t.size());}
 template<class F>void visit(const NiPoint3&o,const NiPoint3&d,const float&best,F f)const{int st[64],s=0;st[s++]=0;while(s){const N&x=n[st[--s]];float a=0,b=best;for(int k=0;k<3;k++){float inv=1/(std::fabs(d[k])<1e-9f?1e-9f:d[k]),p=(x.lo[k]-.01f-o[k])*inv,q=(x.hi[k]+.01f-o[k])*inv;if(p>q)std::swap(p,q);a=std::max(a,p);b=std::min(b,q);}if(a>b)continue;if(x.l<0)for(int i=x.a;i<x.b;i++)f(id[i]);else{st[s++]=x.l;st[s++]=x.r;}}}};
struct bhkWorld{std::vector<Tri> tris;std::shared_ptr<Bvh> bvh;long casts=0;static float GetWorldScale(){return 1.0f;}
 void PickObject(bhkPickData&d){++casts;NiPoint3 o{d.rayInput.from.v[0],d.rayInput.from.v[1],d.rayInput.from.v[2]},e{d.rayInput.to.v[0],d.rayInput.to.v[1],d.rayInput.to.v[2]};auto dir=e-o;
  auto test=[&](const Tri&t){auto e1=t.b-t.a,e2=t.c-t.a,p=dir.Cross(e2);float det=e1.Dot(p);if(std::fabs(det)<1e-9f)return;auto s=o-t.a;float u=s.Dot(p)/det;if(u<0||u>1)return;auto q=s.Cross(e1);float v=dir.Dot(q)/det;if(v<0||u+v>1)return;float f=e2.Dot(q)/det;if(f<0||f>d.rayOutput.hitFraction)return;d.rayOutput.hit=true;d.rayOutput.hitFraction=f;d.rayOutput.normal={t.n.x,t.n.y,t.n.z,0};d.rayOutput.rootCollidable=t.body;};if(bvh)bvh->visit(o,dir,d.rayOutput.hitFraction,[&](int i){test(tris[i]);});else for(auto&t:tris)test(t);}};
struct TESObjectCELL{bhkWorld w;bool interior=true;bhkWorld*GetbhkWorld(){return&w;}bool IsInteriorCell()const{return interior;}};
struct TESRace{std::string formEditorID;const char*GetName(){return"";}};
enum class hkpCharacterStateType{kOnGround,kInAir};
struct bhkCharacterController{struct{hkpCharacterStateType currentState=hkpCharacterStateType::kOnGround;}context;float fallStartHeight=0,fallTime=0,radius=.4f,actorHeight=1;hkVector4 vel;void SetLinearVelocityImpl(const hkVector4&v){vel=v;}};
enum class KNOCK_STATE_ENUM{kNormal};enum class SIT_SLEEP_STATE{kNormal,kSitting,kIsSleeping,kWantToWake};enum class ActorValue{kHealth,kAggression,kAttackDamageMult,kMagicka,kSpeedMult};enum class ACTOR_VALUE_MODIFIER{kPermanent};
struct BGSLocation{BGSLocation*parentLoc=nullptr;bool HasKeywordString(std::string_view)const{return true;}};struct TESWorldSpace{FormID GetFormID()const{return 0x3C;}};
struct ActorState{SIT_SLEEP_STATE s=SIT_SLEEP_STATE::kNormal;KNOCK_STATE_ENUM GetKnockState()const{return KNOCK_STATE_ENUM::kNormal;}bool stag=false;bool IsStaggered()const{return stag;}SIT_SLEEP_STATE GetSitSleepState()const{return s;}};
struct ActorValueOwner{float hp=100,ag=1,dmg=1,base=100,mp=50,sp=100;float GetActorValue(ActorValue v){return v==ActorValue::kHealth?hp:v==ActorValue::kAttackDamageMult?dmg:v==ActorValue::kMagicka?mp:v==ActorValue::kSpeedMult?sp:ag;}float GetBaseActorValue(ActorValue v){return v==ActorValue::kHealth?base:v==ActorValue::kAttackDamageMult?dmg:v==ActorValue::kMagicka?mp:v==ActorValue::kSpeedMult?sp:ag;}void SetBaseActorValue(ActorValue v,float x){if(v==ActorValue::kHealth){hp+=x-base;base=x;}else if(v==ActorValue::kMagicka)mp=x;else if(v==ActorValue::kSpeedMult)sp=x;else if(v==ActorValue::kAggression)ag=x;else dmg=x;}void ModActorValue(ACTOR_VALUE_MODIFIER,ActorValue v,float x){(v==ActorValue::kMagicka?mp:hp)+=x;}};struct TESObjectARMO{};struct TESNPC:TESBoundObject{TESObjectARMO*skin=nullptr;};
struct Calendar{float d=1;static Calendar*GetSingleton(){static Calendar c;return&c;}float GetDaysPassed()const{return d;}};struct TESDataHandler{static TESDataHandler*GetSingleton(){return nullptr;}template<class T>T*LookupForm(FormID,std::string_view){return nullptr;}};
struct Actor;struct ActorHandle{Actor*p=nullptr;NiPointer<Actor>get()const{return{p};}};
struct Actor:TESObjectREFR{TESWorldSpace ws;TESWorldSpace*GetWorldspace(){return&ws;}BGSLocation*loc=nullptr;BGSLocation*GetCurrentLocation()const{return loc;}bool gone=false,off=false;bool IsDeleted()const{return gone;}void Disable(){off=true;}void SetDelete(bool b){gone=b;}TESObjectARMO*GetSkin()const{return nullptr;}struct Ref{Actor*p=nullptr;template<class T>T*As()const{return p;}Ref*operator->(){return this;}explicit operator bool()const{return p;}Ref()=default;Ref(Actor*a):p(a){}Ref(NiPointer<TESObjectREFR>){}};FormID id=0;NiPoint3 pos;struct{NiPoint3 angle;}data;bool dead=false,combat=false,loaded=true,mate=false;TESObjectCELL*cell=nullptr;NiAVObject node;bhkCharacterController cc;ActorState st;ActorValueOwner av;TESRace race;ActorHandle target;int started=0;float vz=0;
 struct RT{ActorHandle currentCombatTarget;};RT GetActorRuntimeData(){return{target};}
 FormID GetFormID()const{return id;}const char*GetName()const{return"Frostbite Spider";}NiPoint3 GetPosition()const{return pos;}void SetPosition(const NiPoint3&p,bool){pos=p;}void SetHeading(float y){data.angle.z=y;}struct RR{unsigned short refScale=100;}rr;RR&GetReferenceRuntimeData(){return rr;}float full=0;void SetScale(float s){if(full<=0)full=node.world.scale;node.world.scale=full*s;}
 bool IsDead()const{return dead;}bool Is3DLoaded()const{return loaded;}bool IsInRagdollState()const{return false;}TESObjectREFR*bed=nullptr;NiPointer<TESObjectREFR>bedp;struct BedH{TESObjectREFR*p;NiPointer<TESObjectREFR>get()const{return{p};}};BedH GetOccupiedFurniture()const{return{bed};}TESBoundObject*GetActorBase()const{return nullptr;}int events=0;bool NotifyAnimationGraph(const char*){++events;return true;}void StopInteractingQuick(bool){st.s=SIT_SLEEP_STATE::kNormal;bed=nullptr;}bool kill=false;bool IsInKillMove()const{return kill;}bool IsInCombat()const{return combat;}bool IsPlayerTeammate()const{return mate;}bool IsCommandedActor()const{return false;}bool IsHostileToActor(Actor*){return true;}int notice=50;int RequestDetectionLevel(Actor*){return notice;}
 NiAVObject*Get3D(bool){return&node;}bhkCharacterController*GetCharController(){return&cc;}ActorState*AsActorState(){return&st;}ActorValueOwner*AsActorValueOwner(){return&av;}TESObjectCELL*GetParentCell(){return cell;}void GetCollisionFilterInfo(CFilter&){}
 float GetHeight()const{return 128;}float GetBoundRadius()const{return 30;}ActorHandle GetHandle(){return{this};}TESRace*GetRace(){return&race;}bool StartCombat(Actor*t){combat=true;target={t};++started;return true;}};
struct BSContainer{enum class ForEachResult{kContinue};};struct TES{std::vector<TESObjectREFR*> refs;static inline TES*s=nullptr;static TES*GetSingleton(){return s;}template<class F>void ForEachReferenceInRange(TESObjectREFR*o,float d,F f){for(auto*r:refs)if((r->GetPosition()-static_cast<Actor*>(o)->pos).Length()<d)f(r);}};
struct NiCamera:NiAVObject{struct{float fLeft=-1,fRight=1.0f,fTop=.5625f,fBottom=-.5f;}f;struct D{decltype(f)&viewFrustum;};D GetRuntimeData2(){return{f};}};struct Main{static inline NiCamera*cam=nullptr;static NiCamera*WorldRootCamera(){return cam;}};
struct PlayerCharacter:Actor{static inline PlayerCharacter*s=nullptr;static PlayerCharacter*GetSingleton(){return s;}};
struct ProcessLists{std::vector<ActorHandle> highActorHandles;static inline ProcessLists*s=nullptr;static ProcessLists*GetSingleton(){return s;}};
struct TESForm{static inline TESNPC npc;template<class T>static T*LookupByID(FormID i){if constexpr(std::is_same_v<T,TESNPC>)return&npc;else for(auto&h:ProcessLists::s->highActorHandles)if(h.p->id==i)return h.p;return nullptr;}};
}

namespace SKSE{struct SerializationInterface{std::vector<std::string>*box=nullptr;using CB=void(SerializationInterface*);mutable CB*save=nullptr,*load=nullptr,*rev=nullptr;mutable std::string buf;mutable size_t at=0;mutable bool given=false;
 void SetUniqueID(std::uint32_t)const{}void SetSaveCallback(CB*c)const{save=c;}void SetLoadCallback(CB*c)const{load=c;}void SetRevertCallback(CB*c)const{rev=c;}
 bool OpenRecord(std::uint32_t,std::uint32_t)const{buf.clear();at=0;given=false;return true;}template<class T>bool WriteRecordData(const T&t)const{buf.append((const char*)&t,sizeof t);return true;}
 bool GetNextRecordInfo(std::uint32_t&t,std::uint32_t&v,std::uint32_t&l)const{if(given)return false;given=true;t='BROD';v=2;l=buf.size();return true;}template<class T>std::uint32_t ReadRecordData(T&t)const{if(at+sizeof t>buf.size())return 0;std::memcpy(&t,buf.data()+at,sizeof t);at+=sizeof t;return sizeof t;}
 bool ResolveFormID(RE::FormID a,RE::FormID&b)const{b=a;return true;}};inline SerializationInterface g_ser;inline const SerializationInterface*GetSerializationInterface(){return&g_ser;}}
