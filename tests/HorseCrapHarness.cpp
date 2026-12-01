#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <cstdio>
#include <strings.h>
#include "../drivables/HorseIdlePolicy.h"
#include "../drivables/HorseCrap.h"

using UInt32 = std::uint32_t;
constexpr unsigned kFormType_TESObjectREFR = 1, kFormType_BGSMovableStatic = 2;
constexpr unsigned kHorseBase = 0x100, kPileBase = 0x01000C17;
#define _stricmp strcasecmp
struct NiVector3 { float x=0,y=0,z=0; };
struct NiAVObject {
	NiVector3 pos{0,-43,98};
	NiAVObject* m_parent=this;
	bool shown=false;
	NiVector3& WorldTranslate() { return pos; }
};
struct NiNode : NiAVObject { struct {float scale=1;} m_transformWorld; };
struct TESWorldSpace {};
struct TESObjectCELL { unsigned refID=0x10; TESWorldSpace* worldSpace=nullptr; };
struct ExtraDataList {};
struct TESForm {
	virtual ~TESForm() = default;
	unsigned refID=0,typeID=0;
	virtual bool IsActor() {return false;}
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm=nullptr;
	TESObjectCELL* parentCell=nullptr;
	NiVector3 position{},rotation{};
	NiNode node;
	bool deleted=false,disabled=false,loaded=true;
	bool IsDeleted() {return deleted;}
	bool GetDisabled() {return disabled;}
	NiNode* GetRefNiNode() {return loaded ? &node : nullptr;}
};
struct Actor : TESObjectREFR {
	bool calm=true,willPlay=true,playing=false;
	float progress=-1;
	bool IsActor() override {return true;}
};
struct PlayerCharacter : Actor {
	static PlayerCharacter* GetSingleton() {static PlayerCharacter player;return &player;}
};
struct ModInfo {
	const char* name = "New Vegas Drivables.esm";
	unsigned modIndex = 1;
};
struct DataHandler {
	ModInfo mod;
	struct {unsigned loadedModCount=1;ModInfo* loadedMods[1];} modList;
	DataHandler() {modList.loadedMods[0]=&mod;}
	static DataHandler* GetSingleton() {static DataHandler d;return &d;}
};
struct InterfaceManager {
	unsigned currentMode=1; bool pipBoyMode=false;
	static InterfaceManager* GetSingleton() {static InterfaceManager x;return &x;}
};
struct TimeGlobal {
	float secondsPassed=.1f;
	static TimeGlobal* Get() {static TimeGlobal x;return &x;}
};
static std::map<UInt32,TESForm*> forms;
static std::vector<std::unique_ptr<TESObjectREFR>> allocated;
static unsigned nextID=0xFF000010, spawns=0, deletes=0, starts=0, stops=0;
static unsigned reveals=0;
static bool loadImmediately=true, attachImmediately=true;
static std::function<void()> duringPlace, duringReveal;
static TESObjectCELL cell;
static NiVector3 dropPosition;
struct NVSESerializationInterface {
	std::vector<unsigned char> bytes;
	unsigned cursor=0;
	bool OpenRecord(unsigned type,unsigned version) {assert(type=='HCRP' && version==1);bytes.clear();return true;}
	void WriteRecordData(const void* p,unsigned size) {auto b=(const unsigned char*)p;bytes.insert(bytes.end(),b,b+size);}
	void WriteRecord32(UInt32 v) {WriteRecordData(&v,4);}
	unsigned ReadRecordData(void* p,unsigned size) {assert(cursor+size<=bytes.size());memcpy(p,bytes.data()+cursor,size);cursor+=size;return size;}
	UInt32 ReadRecord32() {UInt32 v;ReadRecordData(&v,4);return v;}
	bool ResolveRefID(UInt32 from,UInt32* to) {*to=from;return true;}
};
namespace Drivables {
 namespace HorseDroppings { void Observe(unsigned) {} void Completed(unsigned) {} }
 namespace HorseVoice { void Foley(unsigned,const char*,float) {} }
 namespace ConfigMenu { bool IsOpen() {return false;} }
 bool ConsoleIsOpen() {return false;}

	constexpr unsigned kAddr_GetObjectByName=0x4AAE30;
	TESForm* LookupForm(UInt32 id) {auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
	void DeleteTemporaryReference(TESObjectREFR* ref) {assert(!ref->IsActor());ref->deleted=true;++deletes;}
	namespace HorseAppearance { bool IsBase(unsigned id) {return id==kHorseBase;} }
	namespace BonnetDebris {
		void ShowImmediately(NiAVObject* root) {
			assert(root && root->m_parent && !root->shown);
			root->shown=true; ++reveals;
			if(duringReveal) duringReveal();
		}
	}
}
namespace HorseMount {
	bool CanCrap(Actor* a) {return a->calm;}
	bool BeginCrapIdle(Actor* a) {++starts;a->playing=a->willPlay;return a->willPlay;}
	float CrapProgress(Actor* a) {return a->playing?a->progress:-1;}
	void StopCrapIdle(Actor* a) {a->playing=false;++stops;}
	void DeferCrap(unsigned) {}
}
void Log(const char*,...) {}
template<class T> T CdeclCall(unsigned address,NiNode* node,const char* name)
{assert(address==0x4AAE30 && !strcmp(name,"Bip01 Tail01"));return static_cast<NiAVObject*>(node);}
template<class T> T ThisCall(unsigned address,DataHandler*,TESForm* base,NiVector3* pos,
	NiVector3*,TESObjectCELL* at,TESWorldSpace*,TESObjectREFR*,int,ExtraDataList*)
{
	assert(address==0x4698A0 && base->refID==kPileBase && at==&cell);
	auto object=std::make_unique<TESObjectREFR>();
	object->refID=nextID++;object->typeID=kFormType_TESObjectREFR;object->baseForm=base;object->parentCell=at;
	object->loaded=loadImmediately;
	if(!attachImmediately)object->node.m_parent=nullptr;
	T result=object.get();forms[object->refID]=result;allocated.push_back(std::move(object));
	dropPosition=*pos;++spawns;
	if(duringPlace) duringPlace();
	return result;
}
#define HORSE_CRAP_TEST
#include "../drivables/HorseCrap.cpp"

static unsigned livePiles()
{unsigned count=0;for(const auto& ref:allocated)if(!ref->deleted)++count;return count;}

int main()
{
	using namespace Drivables::HorseCrap;
	TESForm base,manure; base.refID=kHorseBase;manure.refID=kPileBase;manure.typeID=kFormType_BGSMovableStatic;
	forms[kHorseBase]=&base;forms[kPileBase]=&manure;
	Actor horse;horse.refID=0x123;horse.baseForm=&base;horse.parentCell=&cell;forms[horse.refID]=&horse;
	PlayerCharacter::GetSingleton()->parentCell=&cell;
	Init();
	assert(!Request(&horse)); //no transient props without pre-save cleanup
	SetSaveCleanupReady(true);
	assert(!Request(nullptr));
	TESObjectREFR wrong;assert(!Request(&wrong));
	horse.calm=false;assert(!Request(&horse));horse.calm=true;
	assert(Request(&horse));assert(!Request(&horse));
	InterfaceManager::GetSingleton()->currentMode=2;
	Update();assert(starts==0 && spawns==0);
	InterfaceManager::GetSingleton()->currentMode=1;
	Update();assert(starts==1 && spawns==0);
	horse.progress=.5f;
	for(int i=0;i<25;++i)Update();
	assert(spawns==0); //elapsed wall time cannot substitute for the animation cue
	horse.progress=1.8f;Update();assert(spawns==1);
	assert(dropPosition.y==-67 && dropPosition.z==80);
	assert(reveals==1 && allocated.back()->node.shown);
	for(int i=0;i<10;++i)Update();assert(spawns==1);
	assert(reveals==1);
	horse.progress=4;Update();assert(!Busy(horse.refID));
	assert(livePiles()==1);
	assert(Request(&horse));horse.position.x=2;horse.rotation.z=1;horse.progress=0;Update();assert(Busy(horse.refID) && spawns==1);
 horse.calm=false;Update();assert(!Busy(horse.refID));horse.calm=true;horse.rotation.z=0;
	horse.position.x=0;horse.willPlay=false;assert(Request(&horse));Update();assert(!Busy(horse.refID) && spawns==1);
	horse.willPlay=true;horse.progress=-1;assert(Request(&horse));
	for(int i=0;i<20;++i)Update();assert(!Busy(horse.refID) && spawns==1);
	for(int i=0;i<30;++i) {
		horse.progress=1.8f;assert(Request(&horse));Update();horse.progress=4;Update();
	}
	assert(livePiles()==24 && deletes==7);
	NVSESerializationInterface oldSave;
	oldSave.OpenRecord('HCRP',1);
	for(const auto& ref:allocated)if(!ref->deleted) {
		oldSave.WriteRecord32(ref->refID);
		float age=10;oldSave.WriteRecordData(&age,sizeof(age));
	}
	horse.progress=.5f;assert(Request(&horse));Update();
	Reset(); //the existing native pre-save hook calls this before serialization
	assert(livePiles()==0 && !Busy(horse.refID) && !horse.playing);
	horse.progress=1.8f;Update();assert(livePiles()==0);
	for(unsigned offset=0;offset<oldSave.bytes.size();offset+=8) {
		UInt32 id;memcpy(&id,oldSave.bytes.data()+offset,4);
		((TESObjectREFR*)forms.at(id))->deleted=false;
	}
	oldSave.cursor=0;LoadRecord(&oldSave,1,oldSave.bytes.size());
	oldSave.cursor=0;LoadRecord(&oldSave,1,oldSave.bytes.size());
	unsigned beforeLegacy=deletes;
	Update();assert(livePiles()==0 && deletes==beforeLegacy+24);
	horse.progress=1.8f;assert(Request(&horse));Update();horse.progress=4;Update();
	TESObjectCELL adjacent;adjacent.refID=0x11;
	//both exterior cells and every pile still have 3d: the player's cell boundary itself clears them
	PlayerCharacter::GetSingleton()->parentCell=&adjacent;
	InterfaceManager::GetSingleton()->currentMode=2;
	TimeGlobal::Get()->secondsPassed=0;
	Update();assert(livePiles()==0);
	InterfaceManager::GetSingleton()->currentMode=1;
	TimeGlobal::Get()->secondsPassed=.1f;
	PlayerCharacter::GetSingleton()->parentCell=&cell;Update();
	horse.progress=1.8f;assert(Request(&horse));Update();horse.progress=4;Update();
	for(int i=0;i<10;++i)Update();assert(livePiles()==1);
	horse.progress=.5f;assert(Request(&horse));Update();
	PlayerCharacter::GetSingleton()->parentCell=nullptr;Update();
	assert(livePiles()==0 && !Busy(horse.refID) && !horse.playing);
	PlayerCharacter::GetSingleton()->parentCell=&cell;Update();
	horse.progress=1.8f;assert(Request(&horse));Update();horse.progress=4;Update();
	for(int i=0;i<3010;++i)Update();assert(livePiles()==0);
	//3d can arrive after placement; cell attachment must finish before revealing.
	loadImmediately=false;attachImmediately=false;
	unsigned beforeReveal=reveals;
	horse.progress=1.8f;assert(Request(&horse));Update();
	auto delayed=allocated.back().get();
	assert(reveals==beforeReveal && !delayed->node.shown);
	delayed->loaded=true;Update();assert(reveals==beforeReveal);
	delayed->node.m_parent=&horse.node;Update();
	assert(reveals==beforeReveal+1 && delayed->node.shown);
	for(int i=0;i<10;++i)Update();assert(reveals==beforeReveal+1);
	Reset();
	//a save while loading discards the waiting prop without revealing it later.
	horse.progress=1.8f;assert(Request(&horse));Update();Reset();
	assert(reveals==beforeReveal+1 && livePiles()==0);
	loadImmediately=true;attachImmediately=true;
	//the update's reset guard also spans the native visibility operation.
	horse.progress=1.8f;assert(Request(&horse));
	duringReveal=[] {
		Reset();
		for(auto& ref:allocated)forms.erase(ref->refID);
		allocated.clear();
	};
	Update();duringReveal={};assert(livePiles()==0 && !Busy(horse.refID));
	SetSaveCleanupReady(false);assert(!Request(&horse));SetSaveCleanupReady(true);
	horse.progress=1.8f;assert(Request(&horse));
	duringPlace=[] {
		assert(!Request((TESObjectREFR*)Drivables::LookupForm(0x123)));
		Reset();
		for(auto& ref:allocated)forms.erase(ref->refID);
		allocated.clear(); //ASan catches any use of the returned ref after the reset
	};
	Update();duringPlace={};assert(livePiles()==0 && !Busy(horse.refID));
	Reset();
	std::puts("horse crap: visible drop, deferred attachment, pre-save/cell cleanup, legacy cleanup, cue, cap, expiry and reentry passed");
}
