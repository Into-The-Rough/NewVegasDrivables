#pragma once

#include <cassert>
#include <cstdint>
#include <initializer_list>

class Actor;
using UInt8 = std::uint8_t;
using UInt32 = std::uint32_t;
struct Blend {
	struct Item { void* interpolator=nullptr; float normalizedWeight=0; };
	Item* interpArray=nullptr;
	unsigned arraySize=0, interpCount=0;
	void* singleInterp=nullptr;
};
struct NiControllerSequence {
	enum { kState_Inactive, kState_Animating, kState_EaseIn, kState_EaseOut,
		kState_TransSource, kState_TransDest };
	enum { kCycle_Loop, kCycle_Reverse, kCycle_Clamp };
	unsigned state=kState_Animating, cycleType=kCycle_Clamp;
	NiControllerSequence* transitionSource=nullptr;
	float lastScaledTime=0, beginKeyTime=0, endKeyTime=0.9f;
	const char* sequenceName="fixture";
	float weight=1;
	struct Block { void* interpolator=nullptr; Blend* blendInterpolator=nullptr; unsigned blendIdx=0; };
	struct Name { const char* value=nullptr; const char* operator*() const { return value; } };
	struct Tag { Name m_kAVObjectName; };
	unsigned numControlledBlocks=0;
	Block* controlledBlocks=nullptr;
	Tag* idTags=nullptr;
};
constexpr unsigned kFormType_TESIdleForm=0x48;
class TESForm { public: unsigned refID=0, typeID=kFormType_TESIdleForm; };
class TESIdleForm : public TESForm {
public:
	struct { struct { const char* m_data="fixture.kf"; } nifPath; } anim;
};
struct AnimIdle {
	TESIdleForm* idleForm=nullptr;
	NiControllerSequence* agSequence=nullptr;
	unsigned sequenceID = 0, unk08 = 0, unk10 = 0;
};
struct AnimData {
	void* nSceneRoot = this;
	void* controllerMngr = this;
	unsigned byte0CD = 0;
	enum { kSequence_Idle=0, kSequence_Movement=1, kSequence_SpecialIdle=7 };
	Actor* actor=nullptr;
	NiControllerSequence* animSequence[8]={};
	AnimIdle* idleAnim=nullptr;
	AnimIdle* queuedIdleAnim=nullptr;
	AnimIdle queue;
	unsigned plays=0, stops=0, blends=0, refusedStops=0;
	bool requestedWhileAnimating=false;
	void PlayIdle(TESIdleForm* form) {
		++plays;
		requestedWhileAnimating = idleAnim && idleAnim->agSequence
			&& idleAnim->agSequence->state == NiControllerSequence::kState_Animating;
		queue.idleForm=form;
		queuedIdleAnim=&queue;
	}
	void BlendSequence(unsigned slot) {
		NiControllerSequence* sequence=animSequence[slot];
		if (!sequence) return;
		++blends;
		if (sequence->transitionSource)
			sequence->transitionSource->state=NiControllerSequence::kState_EaseOut;
		sequence->state=NiControllerSequence::kState_EaseOut;
		animSequence[slot]=nullptr;
	}
	static unsigned RecordSlot(const AnimIdle* record)
	{
		unsigned slot = record->sequenceID;
		if (slot == 20) slot = 1;
		else if (slot == 21) slot = 4;
		assert(slot < 8);
		return slot;
	}
	void StopIdle(bool clearQueue = true)
	{
		++stops;
		//0x498910 refuses the matching slot in states 2/5 before retiring either record
		for (AnimIdle** record : {&idleAnim, &queuedIdleAnim}) {
			if (record == &queuedIdleAnim && !clearQueue) {
				idleAnim = queuedIdleAnim;
				queuedIdleAnim = nullptr;
				return;
			}
			if (!*record) continue;
			unsigned slot = RecordSlot(*record);
			if (*record && (*record)->agSequence
				&& (*record)->agSequence==animSequence[slot]) {
				unsigned state=(*record)->agSequence->state;
				if (state==NiControllerSequence::kState_EaseIn
					|| state==NiControllerSequence::kState_TransDest) {
					++refusedStops;
					return;
				}
				BlendSequence(slot);
			}
			*record=nullptr;
		}
	}
	void FreeRecord(AnimIdle** record)
	{
		++stops;
		if (!*record) return;
		//0x498670 retires the record's slot through 0x496080 with no refusal, then frees the record
		unsigned slot = RecordSlot(*record);
		if ((*record)->agSequence && (*record)->agSequence == animSequence[slot]) BlendSequence(slot);
		*record = nullptr;
	}
};
template<class Result> Result ThisCall(UInt32 address, AnimData* data, AnimIdle** record)
{
	assert(address == 0x498670 && (record == &data->idleAnim || record == &data->queuedIdleAnim));
	data->FreeRecord(record);
	return Result();
}
template<class Result> Result ThisCall(UInt32 address, AnimData* data, bool clearQueue, bool instant)
{
	assert(address == 0x498910 && !instant);
	data->StopIdle(clearQueue);
	return Result();
}
template<class Result> Result ThisCall(UInt32 address, AnimData* data)
{
	assert(address == 0x498F80);
	return Result(data->idleAnim && !data->idleAnim->agSequence && data->idleAnim->unk08 != 3);
}
struct BaseProcess { AnimData* data=nullptr; AnimData* GetAnimData() { return data; } };
using Process = BaseProcess;
class Actor {
public:
	Process* baseProcess=nullptr;
	unsigned refID=0x14;
	bool wantsWeaponOut=false;
	void SetWantsWeaponOut(bool value) { wantsWeaponOut=value; }
};
class PlayerCharacter {
public:
	static inline Actor* player=nullptr;
	static Actor* GetSingleton() { return player; }
};

#include "../drivables/RideContinuation.h"
namespace Drivables::RideContinuation {
	inline Token Capture(Actor* actor, AnimData* animation, bool firstPerson) {
		Token token;
		token.actor=actor;
		token.process=actor?actor->baseProcess:nullptr;
		token.animation=animation?animation:token.process?actor->baseProcess->GetAnimData():nullptr;
		token.firstPerson=firstPerson;
		return token;
	}
	inline bool Current(const Token& token) {
		return !token.actor || (token.actor->baseProcess==token.process
			&& (!token.animation || (token.process
				&& token.actor->baseProcess->GetAnimData()==token.animation)));
	}
}
