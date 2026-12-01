#define PEDESTRIAN_AVOIDANCE_TEST
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <type_traits>
#include <tuple>
#include <xmmintrin.h>

using UInt8 = unsigned char;
using UInt32 = unsigned;
using UInt16 = unsigned short;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct alignas(16) hkVector4 {
	float x = 0, y = 0, z = 0, w = 0;
	hkVector4() = default;
	hkVector4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) {}
	__m128 PS() const { return _mm_load_ps(&x); }
	void SetPS(__m128 v) { _mm_store_ps(&x, v); }
};
struct NiAVObject {};
struct TESObjectCELL { void* worldSpace = nullptr; };
static TESObjectCELL cell;
struct TESForm {
	unsigned refID = 0, typeID = 1;
	bool isActor = false;
	bool IsActor() { return isActor; }
	bool GetIsReference() { return typeID == 1 || isActor; }
};
struct Actor;
struct TESObjectREFR;
struct DialogueItem;
static void (*onSelection)(Actor*) = nullptr;
static void (*onResult)(Actor*) = nullptr;
static bool hasDialogue=true, hasResponse=true, hasVoicePath=true, audioPlaying=true;
static unsigned dialogueAllocated=0, dialogueFreed=0, resultScripts=0, audioQueries=0;
struct TESTopic : TESForm {
	DialogueItem* CreateDialogueItem(TESObjectREFR*, TESObjectREFR*, TESTopic*, void*, bool);
};
struct Sound {
	unsigned soundKey = 0xFFFFFFFF, byte04=0, unk08=0;
	bool IsPlaying() { assert(!byte04); ++audioQueries; return audioPlaying; }
};
struct TESIdleForm {};
struct FixtureString { const char* m_data=nullptr; unsigned m_dataLen=0; };
struct DialogueResponse {
	FixtureString voiceFileName, responseText;
	unsigned emotionType=2;
	int emotionValue=75;
};
struct DialogueItem {
	Actor* speaker;
	TESForm info;
	TESForm* currentTopicInfo=&info;
	DialogueResponse response;
	char path[100]="Data\\Sound\\Voice\\FalloutNV.esm\\MaleAdult04\\genericadu_avoidthreat_00175210_1.ogg";
	char text[20]="Look out!";
	explicit DialogueItem(Actor* a):speaker(a) {
		++dialogueAllocated; info.refID=0x175210;
		response.voiceFileName={hasVoicePath?path:nullptr,(unsigned)std::strlen(path)};
		response.responseText={text,(unsigned)std::strlen(text)};
	}
	bool FirstResponse() { return hasResponse; }
	DialogueResponse* GetCurrentResponse() { return hasResponse?&response:nullptr; }
	void RunResult(unsigned onEnd) { assert(!onEnd); ++resultScripts; if (onResult) onResult(speaker); }
	void Destroy() { ++dialogueFreed; delete this; }
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm = this;
	TESObjectCELL* parentCell = &cell;
	NiAVObject* root = (NiAVObject*)this;
	NiVector3 position, rotation;
	bool disabled = false, deleted = false;
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
	NiAVObject* GetRefNiNode() { return root; }
};
struct TESPackage : TESForm {
	enum { kPackageType_Explore=0, kPackageType_Wander=5, kPackageType_Travel=6,
		kPackageType_Sandbox=12, kPackageType_Patrol=13, kPackageType_Guard=14, kPackageType_DoNothing=27 };
	unsigned type = kPackageType_Sandbox, packageFlags = 0;
	virtual ~TESPackage() = default;
};
constexpr unsigned kFormType_TESObjectREFR = 1, kFormType_TESTopic = 2, LAYER_CAMERAPICK = 37;
constexpr int kAnimAction_None = -1, kAnimAction_Dodge = 11;
constexpr int kAnimAction_Force_Script_Anim = 14;
struct BSAnimGroupSequence {};
struct AnimData {
	enum { kSequence_Movement=1 };
	unsigned animGroupIDs[8] = {};
	BSAnimGroupSequence* animSequence[8] = {};
	void BlendSequence(unsigned slot) { assert(slot==1); animSequence[slot]=nullptr; animGroupIDs[slot]=255; }
};
static unsigned issued = 0;
static bool hasDodge = true;
static bool hasStrafe = true;
static unsigned spoken = 0, voiceHandle = 42;
struct Process {
	void* controller = this;
	void* GetCharacterController() { return controller; }
	unsigned processLevel = 0;
	TESPackage* interrupt = nullptr;
	TESPackage* stable = nullptr;
	int action = kAnimAction_None;
	BSAnimGroupSequence* sequence = nullptr;
	int GetCurrentAction() { return action; }
	BSAnimGroupSequence* GetCurrentSequence() { return sequence; }
	TESPackage* GetInterruptPackage() { return interrupt; }
	TESPackage* GetCurrentPackage() { return interrupt ? interrupt : stable; }
	void StopInterruptPackage() {
		auto old = interrupt; interrupt = nullptr;
		delete old;
	}
};
struct ActorMover {
	enum { kMoveFlag_Forward=1, kMoveFlag_Backward=2, kMoveFlag_Left=4, kMoveFlag_Right=8,
		kMoveFlag_Walking=0x100, kMoveFlag_Running=0x200,
		kMoveFlag_Swimming=0x800, kMoveFlag_Jump=0x1000, kMoveFlag_Flying=0x2000, kMoveFlag_Fall=0x4000 };
	unsigned flags = 0;
	bool forcedMoveMode = false;
	unsigned forcedMovementFlags = 0;
	void ForceMoveMode(unsigned mode) { forcedMoveMode=true; forcedMovementFlags=mode; }
	void ClearForcedMoveMode() { forcedMoveMode=false; forcedMovementFlags=0; }
	unsigned GetMovementFlags() { return flags; }
};
struct Actor;
static void (*onDodge)(Actor*) = nullptr;
static void (*onSpeech)(Actor*) = nullptr;
static Actor* player = nullptr;
struct Actor : TESObjectREFR {
	enum { kLifeState_Alive=0 };
	unsigned lifeState = 0, actorType = 1;
	bool knocked = false, seated = false, combat = false, isTalking = false, processTalking = false, ghost = false;
	Actor* talkedToActor = nullptr;
	Process process;
	Process* baseProcess = &process;
	ActorMover mover;
	ActorMover* actorMover = &mover;
	AnimData animation;
	AnimData* anim = &animation;
	BSAnimGroupSequence sequence;
	AnimData* GetAnimData() { return anim; }
	void PlayAnimGroup(unsigned group) {
		assert(group>=7 && group<=10);
		process.action=kAnimAction_Force_Script_Anim; process.sequence=&sequence;
		animation.animGroupIDs[1]=group; animation.animSequence[1]=&sequence;
		if (onDodge) onDodge(this);
	}
	Actor() { isActor = true; }
	unsigned GetActorType() { return actorType; }
	bool GetHasKnockedState() { return knocked; }
	bool GetSitSleepState() { return seated; }
	bool IsInCombat(bool) { return combat; }
	bool GetIsGhost() { return ghost; }
	float SpeakSoundFunction(const char* path, Sound& sound, unsigned emotion, unsigned intensity,
		int length, TESIdleForm* speakerIdle, TESIdleForm* listenerIdle, TESObjectREFR* listener,
		bool setEmotion, bool sound2D, bool queue, bool lip, bool forceIdle) {
		assert(std::strstr(path,"genericadu_avoidthreat_00175210_1.ogg"));
		assert(emotion==2 && intensity==75 && length==9);
		assert(!speakerIdle && !listenerIdle && !listener && setEmotion && !sound2D && !queue && lip && !forceIdle);
		assert(dialogueAllocated==dialogueFreed);
		sound.soundKey = voiceHandle; sound.byte04=1; sound.unk08=1;
		++spoken;
		if (onSpeech) onSpeech(this);
		return 0.8f;
	}
};
DialogueItem* TESTopic::CreateDialogueItem(TESObjectREFR* speaker, TESObjectREFR* target,
	TESTopic* other, void* items, bool runScripts) {
	assert(refID==0xED && target==player && !other && !items && runScripts);
	if (!hasDialogue) return nullptr;
	auto item=new DialogueItem((Actor*)speaker);
	if (onSelection) onSelection((Actor*)speaker);
	return item;
}
struct PlayerCharacter { static Actor* GetSingleton() { return player; } };
static std::map<unsigned, TESForm*> forms;
TESForm* LookupForm(unsigned id) { auto i=forms.find(id); return i==forms.end() ? nullptr : i->second; }
struct ProcessManager {
	struct Node { Actor* data = nullptr; Node* next = nullptr; };
	struct List { Node* first = nullptr; Node* Head() { return first; } } highActors;
	static ProcessManager* Get() { static ProcessManager pm; return &pm; }
};
struct InterfaceManager {
	unsigned currentMode=1;
	static InterfaceManager* GetSingleton() { static InterfaceManager ui; return &ui; }
};
struct Rotation { __m128 MultiplyVector(__m128 v) const { return v; } };
struct hkpRigidBody {
	void* pWorld = this;
	struct {
		hkVector4 linVelocity;
		struct { struct { Rotation rotation; } transform; } motionState;
	} motion;
};
static hkpRigidBody body;
static bool ground=true, complete=true, walls=false, leftWall=false;
static unsigned rays=0;
static float physicalHeight=0;
static float (*surfaceHeight)(float, float)=nullptr;
template<class R, class... A> R ThisCall(unsigned address, A... args) {
	if constexpr (std::is_same_v<R, bool>) {
		assert(address == 0x8A67F0);
		auto actor = std::get<0>(std::make_tuple(args...));
		return actor->isTalking || actor->processTalking;
	} else if constexpr (std::is_same_v<R, UInt16>) {
		assert(address==0x897910);
		return hasStrafe?std::get<1>(std::make_tuple(args...)):0;
	} else {
		assert(address == 0x894F90);
		auto values=std::make_tuple(args...);
		auto actor=std::get<0>(values);
		unsigned flags=std::get<1>(values);
		assert(flags==1 || flags==2 || flags==4 || flags==8);
		++issued;
		if (!hasDodge || !actor->anim) return 255;
		unsigned group=flags==1?11:flags==2?12:flags==4?13:14;
		actor->process.action=kAnimAction_Dodge;
		actor->process.sequence=&actor->sequence;
		actor->animation.animGroupIDs[1]=group;
		actor->animation.animSequence[1]=&actor->sequence;
		if (onDodge) onDodge(actor);
		return group;
	}
}
namespace FlightShell { struct Vec3 { float x,y,z; }; constexpr float kGameUnitsPerHavokPos=7; }
namespace FlightQuery {
	bool ReadShapeAabb(TESObjectREFR*, FlightShell::Vec3& lo, FlightShell::Vec3& hi) {
		lo={-100,-60,0}; hi={100,60,60}; return true;
	}
}
namespace RagdollSpring { void ToWorld(hkVector4& out, hkpRigidBody*, hkVector4 v) { out=v; } }
namespace Drivables {
	struct Config {
		bool pedestrianAvoidance=true, oneBody=true, havokDrive=true, nodeWheels=true, hopper=false, hoverRigidFlight=false;
		unsigned pedestrianAvoidanceMaxActive=4;
		float pedestrianScareDistance=1400;
	};
	struct Session { bool driving=true, driveActive=true; unsigned vehRefID=99; Config cfg; } s_playerSession;
	static Config& s_cfg=s_playerSession.cfg;
	static unsigned s_hkProxyID=0;
	static float s_hkImpScale=2;
	constexpr float kHavokPerGameVel=0.0699219f;
	struct BankScope { explicit BankScope(Session*) {} };
	bool ConsoleIsOpen() { return false; }
	namespace ConfigMenu { bool IsOpen() { return false; } }
	bool HasExposedRider(const Config&) { return false; }
	bool HkActive() { return true; }
	UInt8* HkResolveBody(TESObjectREFR*, UInt8**, NiAVObject**) { return (UInt8*)&body; }
	unsigned VehicleFilterInfo(Actor*, unsigned layer) { return layer; }
	bool IsRegisteredVehicleActor(Actor*) { return false; }
	bool IsLivingMountActor(Actor*) { return false; }
	bool IsCombatSurrogate(unsigned) { return false; }
	namespace SeatOccupancy { bool IsSeatedOccupant(unsigned) { return false; } }
	bool RideVehicleForDriver(unsigned) { return false; }
	bool RideVehicleRidden(unsigned id) { return id == 99 || id == 100; }
	void Log(const char*, ...) {}
	bool ProbeRay(float x0,float y0,float z0,float x1,float y1,float z1,unsigned,float* fraction,
		unsigned*,TESObjectREFR**,int*,UInt8**,NiVector3* normal,bool skip,bool* done) {
		assert(!skip); ++rays; *done=complete; *fraction=0.5f;
		if (normal) *normal={0,0,1};
		if (x0==x1 && y0==y1) {
			float height=surfaceHeight?surfaceHeight(x0,y0):physicalHeight;
			if (!ground || height>z0 || height<z1) return false;
			*fraction=(z0-height)/(z0-z1);
			return true;
		}
		return walls || (leftWall && y1<0);
	}
}
#include "drivables/PedestrianAvoidance.cpp"

using namespace Drivables::PedestrianAvoidance;
using namespace PedestrianAvoidancePolicy;

struct Fixture
{
	Actor pc, actor;
	TESPackage stable;
	TESObjectREFR hull;
	TESTopic topic;
	ProcessManager::Node node;
	Fixture() : node{&actor,nullptr} {
		Reset(); forms.clear();
		pc.refID=20; player=&pc;
		actor.refID=1; actor.position={600,0,0}; actor.process.stable=&stable;
		hull.refID=99; topic.refID=0xED; topic.typeID=kFormType_TESTopic;
		forms[1]=&actor; forms[99]=&hull; forms[0xED]=&topic;
		ProcessManager::Get()->highActors.first=&node;
		body.motion.linVelocity={400 * Drivables::kHavokPerGameVel * 2,0,0,0};
		Drivables::s_cfg={}; Drivables::s_playerSession.driving=true;
		ground=complete=hasDodge=hasStrafe=hasDialogue=hasResponse=hasVoicePath=audioPlaying=true;
		walls=leftWall=false; physicalHeight=0; surfaceHeight=nullptr;
		onDodge=onSelection=onResult=onSpeech=nullptr;
		issued=spoken=audioQueries=0; voiceHandle=42;
	}
	void Again() {
		Reset(); actor.process.action=kAnimAction_None; actor.process.sequence=nullptr;
		actor.animation={};
	}
	~Fixture() {
		Reset(); actor.process.StopInterruptPackage(); forms.clear(); player=nullptr;
		ProcessManager::Get()->highActors.first=nullptr;
		onDodge=onSelection=onResult=onSpeech=nullptr;
		assert(dialogueAllocated==dialogueFreed);
	}
};

static bool Active()
{
	for (const auto& e:s_entries) if (e.actorID) return true;
	return false;
}

static void Prediction()
{
	Corridor c{{0,0,30},{1,0,0},{0,1,0},400,100,60,0,60};
	EscapePlan e;
	assert(Predict(c,{600,0,0},0,false,e) && e.destination.y < -140 && e.timeToImpact > 1);
	assert(Predict(c,{600,0,0},1,false,e) && e.destination.y > 140);
	assert(!Predict(c,{-600,0,0},0,false,e));
	assert(!Predict(c,{600,85,0},0,false,e));
	assert(!Predict(c,{600,0,200},0,false,e));
	assert(!Predict(c,{150,0,0},0,false,e));
	c.forward={-1,0,0}; c.side={0,-1,0};
	assert(Predict(c,{-600,0,0},0,false,e));
	c.speed=NAN; assert(!Predict(c,{-600,0,0},0,false,e));
	c={{0,0,30},{1,0,0},{0,1,0},1000,100,60,0,60};
	Threat t;
	assert(AssessThreat(c,{1524,0,0},0,1400,t) && t.clearance==1400);
	assert(!AssessThreat(c,{1525,0,0},0,1400,t));
	assert(!AssessThreat(c,{600,0,0},0,0,t));
	assert(!AssessThreat(c,{600,0,0},0,NAN,t));
	assert(!AssessThreat(c,{600,0,0},0,2801,t));
	assert(AssessThreat(c,{150,0,0},0,1400,t) && !Predict(c,{150,0,0},0,false,e));

	constexpr float pi=3.14159265358979323846f;
	const Dodge expected[]={Dodge::Forward,Dodge::Left,Dodge::Back,Dodge::Right};
	for (unsigned i=0;i<4;++i) {
		e={{0,150,0},1,150};
		assert(AlignDodge({},i*pi/2,e)==expected[i]);
		assert(std::fabs(e.destination.x)<0.001f && e.destination.y>199.9f);
	}
	for (unsigned i=0;i<360;++i) {
		float heading=i*pi/180;
		e={{0,150,0},1,150};
		assert(AlignDodge({},heading,e)!=Dodge::None);
		assert(e.destination.y>=149.9f && e.distance>=200 && e.distance<=320);
		float forward=e.destination.x*std::sin(heading)+e.destination.y*std::cos(heading);
		float right=e.destination.x*std::cos(heading)-e.destination.y*std::sin(heading);
		assert(std::fabs(forward)<0.001f || std::fabs(right)<0.001f);
	}
	e={{0,150,0},1,150}; assert(AlignDodge({},NAN,e)==Dodge::None);
	e={{0,320,0},1,320}; assert(AlignDodge({},pi/4,e)==Dodge::None);
	e={{},1,0}; assert(AlignDodge({},0,e)==Dodge::None);
}

static void Movement()
{
	Fixture f;
	Update(0.1f);
	assert(issued==1 && Active() && !f.actor.process.interrupt && f.actor.process.stable==&f.stable);
	assert(f.actor.process.action==kAnimAction_Dodge);
	assert(f.actor.mover.forcedMoveMode && f.actor.mover.forcedMovementFlags);
	f.actor.position.y=85;
	f.actor.process.action=kAnimAction_None;
	Update(0.1f); assert(!Active() && issued==1 && !f.actor.mover.forcedMoveMode);
	f.actor.position.y=0; Update(0.1f); assert(issued==1);

	f.Again(); Update(0.1f); assert(Active());
	Reset(); assert(!Active() && f.actor.process.action==kAnimAction_Dodge && !f.actor.mover.forcedMoveMode);
	f.Again(); hasDodge=false; Update(0.1f); assert(Active() && f.actor.process.action==kAnimAction_Force_Script_Anim);
	assert(f.actor.mover.forcedMovementFlags & ActorMover::kMoveFlag_Running);
	for (int i=0;i<8;++i) Update(0.1f);
	assert(!Active() && !f.actor.mover.forcedMoveMode && !f.actor.animation.animSequence[1]);
	f.Again(); hasStrafe=false; Update(0.1f); assert(!Active() && f.actor.process.action==kAnimAction_None);
	hasDodge=hasStrafe=true;
	f.Again(); f.actor.anim=nullptr; Update(0.1f); assert(!Active()); f.actor.anim=&f.actor.animation;
	f.Again(); f.actor.process.action=14; unsigned before=issued;
	Update(0.1f); assert(issued==before && f.actor.process.action==14);
	f.Again(); f.actor.mover.ForceMoveMode(8); before=issued;
	Update(0.1f); assert(issued==before && f.actor.mover.forcedMoveMode);
	f.actor.mover.ClearForcedMoveMode();
	f.Again(); f.actor.combat=true; Update(0.1f); assert(!Active()); f.actor.combat=false;
	f.actor.seated=true; Update(0.1f); assert(!Active()); f.actor.seated=false;
	f.actor.mover.flags=ActorMover::kMoveFlag_Forward; Update(0.1f); assert(!Active()); f.actor.mover.flags=0;
	Update(0.1f); assert(Active());
	f.actor.knocked=true; Update(0.1f); assert(!Active()); f.actor.knocked=false;

	f.Again(); Update(0.1f);
	f.actor.mover.ForceMoveMode(4); Update(0.1f); Reset();
	assert(!Active() && f.actor.mover.forcedMoveMode && f.actor.mover.forcedMovementFlags==4);
	f.actor.mover.ClearForcedMoveMode();
	f.Again(); Update(0.1f);
	BSAnimGroupSequence replacement;
	f.actor.process.sequence=&replacement;
	Update(0.1f); Reset(); assert(!Active() && f.actor.process.sequence==&replacement);
	f.Again(); Update(0.1f);
	f.actor.animation.animGroupIDs[1]=3;
	Update(0.1f); assert(!Active() && f.actor.animation.animGroupIDs[1]==3);
	f.Again(); Update(0.1f);
	f.actor.process.interrupt=new TESPackage;
	Reset(); assert(f.actor.process.interrupt); f.actor.process.StopInterruptPackage();

	onDodge=[](Actor*) { Update(0.1f); Reset(); };
	f.Again(); before=issued; spoken=0; Update(0.1f);
	assert(issued==before+1 && !Active() && spoken==0 && !f.actor.animation.animSequence[1]);
	f.Again(); hasDodge=false; Update(0.1f);
	assert(!Active() && !f.actor.animation.animSequence[1] && !f.actor.mover.forcedMoveMode);
	hasDodge=true;
	onDodge=[](Actor* a) { a->root=nullptr; };
	f.Again(); Update(0.1f); assert(!Active() && spoken==0); f.actor.root=(NiAVObject*)&f.actor;
	onDodge=[](Actor* a) { a->baseForm=nullptr; };
	f.Again(); Update(0.1f); assert(!Active() && spoken==0); f.actor.baseForm=&f.actor;
	onDodge=[](Actor* a) { a->process.action=14; };
	f.Again(); Update(0.1f); assert(!Active() && f.actor.process.action==14);
	onDodge=nullptr;
	f.Again(); Update(0.1f); Drivables::s_playerSession.driving=false;
	Update(0.1f); assert(!Active() && f.actor.process.action==kAnimAction_Dodge);
	Drivables::s_playerSession.driving=true;

	auto unloaded=new Actor; unloaded->refID=3; unloaded->position={600,0,0};
	forms[3]=unloaded; f.node.data=unloaded;
	onDodge=[](Actor* a) {
		forms.erase(a->refID); ProcessManager::Get()->highActors.first=nullptr; delete a;
	};
	f.Again(); before=issued; Update(0.1f); assert(issued==before+1 && !Active());
}

static void GroundRoutes()
{
	Fixture f;
	rays=0; Update(0.1f); assert(Active() && rays<=28);
	f.Again(); surfaceHeight=[](float,float y) { return std::fabs(y)>80?12.0f:0.0f; };
	Update(0.1f); assert(Active() && std::fabs(s_entries[0].destination.z-14)<0.001f);
	f.Again(); surfaceHeight=[](float,float y) { return std::fabs(y)>80?-64.0f:0.0f; };
	Update(0.1f); assert(!Active());
	f.Again(); surfaceHeight=[](float,float y) { return std::fabs(y)>80?21.0f:0.0f; };
	Update(0.1f); assert(!Active());
	f.Again(); surfaceHeight=[](float,float y) { return std::fmin(40.0f,std::fabs(y)*0.2f); };
	Update(0.1f); assert(!Active()); surfaceHeight=nullptr;
	f.Again(); ground=false; Update(0.1f); assert(!Active()); ground=true;
	f.Again(); physicalHeight=NAN; Update(0.1f); assert(!Active()); physicalHeight=0;
	f.Again(); walls=true; Update(0.1f); assert(!Active()); walls=false;
	f.Again(); complete=false; Update(0.1f); assert(!Active()); complete=true;
	f.Again(); f.actor.position.y=-30; leftWall=true; Update(0.1f);
	assert(Active() && s_entries[0].destination.y>0);
	assert(f.actor.animation.animGroupIDs[1]==11); leftWall=false;
}

static void Speech()
{
	Fixture f;
	walls=true; Update(0.1f);
	assert(spoken==1 && issued==0 && !Active());
	for (unsigned i=0;i<98;++i) Update(0.1f);
	assert(spoken==1);
	for (unsigned i=0;i<4;++i) Update(0.1f);
	assert(spoken==2);

	Actor second; second.refID=2; second.position={600,0,0}; forms[2]=&second;
	ProcessManager::Node node2{&second,nullptr}; f.node.next=&node2;
	f.Again(); spoken=0; Update(0.1f); assert(spoken==1);
	for (unsigned i=0;i<12;++i) Update(0.1f);
	assert(spoken==1); Update(0.1f); assert(spoken==2);
	f.node.next=nullptr; forms.erase(2);

	f.Again(); walls=false; spoken=0; Update(0.1f);
	assert(spoken==1 && Active() && f.actor.process.stable==&f.stable && !f.actor.process.interrupt);
	f.actor.processTalking=true; Update(0.1f); assert(Active()); f.actor.processTalking=false;
	f.Again(); walls=true; spoken=0; f.actor.processTalking=true;
	Update(0.1f); assert(!spoken); f.actor.processTalking=false; Update(0.1f); assert(spoken==1);
	f.Again(); spoken=0; forms.erase(0xED); Update(0.1f); assert(!spoken);
	forms[0xED]=&f.topic; f.topic.typeID=kFormType_TESObjectREFR;
	Update(0.1f); assert(!spoken); f.topic.typeID=kFormType_TESTopic;
	voiceHandle=0xFFFFFFFF; Update(0.1f); assert(spoken==1 && !s_voiceProbe.actorID); voiceHandle=42;
	f.Again(); spoken=0; Drivables::s_cfg.pedestrianScareDistance=400; Update(0.1f); assert(!spoken);
	Drivables::s_cfg.pedestrianScareDistance=1400;
	f.actor.position.x=150; walls=false; unsigned before=issued; Update(0.1f);
	assert(spoken==1 && issued==before && !Active()); f.actor.position.x=600;
	f.Again(); spoken=0; Drivables::s_cfg.pedestrianAvoidance=false;
	Update(0.1f); assert(!spoken && !Active()); Drivables::s_cfg.pedestrianAvoidance=true;

	onSpeech=[](Actor*) { Update(0.1f); Reset(); };
	f.Again(); Update(0.1f); assert(spoken==1 && !Active()); onSpeech=nullptr;
	walls=true;
	f.Again(); spoken=0; hasDialogue=false; Update(0.1f); assert(!spoken); hasDialogue=true;
	f.Again(); hasResponse=false; Update(0.1f); assert(!spoken); hasResponse=true;
	f.Again(); hasVoicePath=false; Update(0.1f); assert(!spoken); hasVoicePath=true;
	onSelection=[](Actor*) { Update(0.1f); Reset(); };
	f.Again(); Update(0.1f); assert(!spoken && dialogueAllocated==dialogueFreed); onSelection=nullptr;
	onResult=[](Actor*) { Update(0.1f); Reset(); };
	f.Again(); Update(0.1f); assert(!spoken && dialogueAllocated==dialogueFreed); onResult=nullptr;
	onSelection=[](Actor* a) { a->root=nullptr; };
	f.Again(); Update(0.1f); assert(!spoken && dialogueAllocated==dialogueFreed);
	f.actor.root=(NiAVObject*)&f.actor; onSelection=nullptr;
	onResult=[](Actor* a) { a->process.interrupt=new TESPackage; };
	f.Again(); Update(0.1f); assert(!spoken && f.actor.process.interrupt);
	f.actor.process.StopInterruptPackage(); onResult=nullptr;
	f.Again(); audioPlaying=false; audioQueries=0; Update(0.1f);
	for (int i=0;i<11;++i) Update(0.1f);
	assert(audioQueries>=9 && audioQueries<=11 && !s_voiceProbe.actorID);
	f.Again(); audioPlaying=true; audioQueries=0; Update(0.1f); Update(0.1f);
	assert(audioQueries==1 && !s_voiceProbe.actorID);

	auto unloaded=new Actor; unloaded->refID=3; unloaded->position={600,0,0};
	forms[3]=unloaded; f.node.data=unloaded;
	onSpeech=[](Actor* a) {
		forms.erase(a->refID); ProcessManager::Get()->highActors.first=nullptr; delete a;
	};
	f.Again(); spoken=0; Update(0.1f); assert(spoken==1); Update(0.1f);
}

struct Crowd
{
	Fixture fixture;
	Actor actors[kCandidatesPerScan + 1];
	ProcessManager::Node nodes[kCandidatesPerScan + 1];
	Crowd(unsigned limit) {
		Drivables::s_cfg.pedestrianAvoidanceMaxActive=limit;
		s_scanOffset=0;
		for (unsigned i=0;i<kCandidatesPerScan+1;++i) {
			actors[i].refID=1000+i;
			actors[i].position={600,0,0};
			forms[actors[i].refID]=&actors[i];
			nodes[i]={&actors[i],i<kCandidatesPerScan?&nodes[i+1]:nullptr};
		}
		ProcessManager::Get()->highActors.first=nodes;
	}
	~Crowd() { Reset(); forms.clear(); ProcessManager::Get()->highActors.first=nullptr; }
	unsigned Moving() const {
		unsigned count=0;
		for (const auto& actor:actors) if (actor.mover.forcedMoveMode) ++count;
		return count;
	}
};

static void Simultaneous()
{
	{
		Crowd crowd(99);
		hasDodge=false;
		Update(0.1f); assert(issued==99 && crowd.Moving()==99);
		for (unsigned i=0;i<99;++i) assert(crowd.actors[i].process.action==kAnimAction_Force_Script_Anim);
	}
	for (unsigned limit : {1u,4u,99u,128u}) {
		Crowd crowd(limit);
		rays=0; Update(0.1f);
		assert(issued==limit && crowd.Moving()==limit && spoken==1 && rays<=28*limit);
		Update(0.1f); assert(issued==limit && crowd.Moving()==limit);
		Drivables::s_cfg.pedestrianAvoidanceMaxActive=1;
		Update(0.1f); assert(issued==limit && crowd.Moving()==limit);
		Reset(); assert(!crowd.Moving());
	}
	{
		Crowd crowd(99);
		Update(0.1f);
		unsigned before=issued;
		for (unsigned i=0;i<99;++i) {
			assert(Cooling(crowd.actors[i].refID));
			crowd.actors[i].process.action=kAnimAction_None;
			crowd.actors[i].process.sequence=nullptr;
		}
		Update(0.1f);
		assert(issued==before+29 && crowd.Moving()==29);
		Update(0.1f);
		assert(issued==before+30 && crowd.Moving()==30);
		for (unsigned i=0;i<99;++i) assert(!crowd.actors[i].mover.forcedMoveMode && Cooling(crowd.actors[i].refID));
	}
	{
		Crowd crowd(99);
		ground=false;
		onSpeech=[](Actor*) { ground=true; };
		Update(0.1f); assert(issued==99 && crowd.Moving()==99 && !crowd.actors[0].mover.forcedMoveMode);
	}
	{
		Crowd crowd(99);
		onDodge=[](Actor*) { Update(0.1f); Reset(); };
		Update(0.1f); assert(issued==1 && !crowd.Moving() && !spoken);
	}
	{
		Crowd crowd(99);
		onSpeech=[](Actor*) { Update(0.1f); Reset(); };
		Update(0.1f); assert(issued==1 && !crowd.Moving() && spoken==1);
	}
	{
		Crowd crowd(99);
		onDodge=[](Actor*) { Drivables::s_playerSession.driving=false; };
		Update(0.1f); assert(issued==1 && spoken==0);
	}
	{
		Crowd crowd(99);
		auto unloaded=new Actor;
		unloaded->refID=crowd.actors[1].refID; unloaded->position={600,0,0};
		forms[unloaded->refID]=unloaded; crowd.nodes[1].data=unloaded;
		onDodge=[](Actor*) {
			auto doomed=(Actor*)forms[1001]; forms.erase(1001); delete doomed;
			ProcessManager::Get()->highActors.first=nullptr; onDodge=nullptr;
		};
		Update(0.1f); assert(issued==99 && crowd.Moving()==99 && !crowd.actors[1].mover.forcedMoveMode);
	}
	{
		Crowd crowd(99);
		auto oldCell=new TESObjectCELL;
		crowd.fixture.hull.parentCell=oldCell;
		crowd.actors[0].parentCell=oldCell;
		onDodge=[](Actor* actor) {
			auto old=actor->parentCell;
			actor->parentCell=&cell; ((TESObjectREFR*)forms[99])->parentCell=&cell;
			delete old; onDodge=nullptr;
		};
		Update(0.1f); assert(issued==99 && crowd.Moving()==99);
	}
}

int main()
{
	Prediction(); Movement(); GroundRoutes(); Speech(); Simultaneous();
	std::puts("pedestrian avoidance: native dodge ABI, facing, collision routes, completion/replacement, callback unload/reset and actor speech checks passed");
}
