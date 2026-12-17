#include "IdleCleanupFixture.h"
#include <cstdio>
#include <IdleCleanupImplementation.inc>
#include "../drivables/IdleQueue.h"
#include "../src/BuildMode.h"
#include <cmath>
#include <chrono>
void Log(const char*, ...) {}
#include <IdleQueueImplementation.inc>

namespace Drivables {
	struct {
		bool fitted = false;
		void Release() { fitted = false; }
	} s_driverSeatScale;
}

namespace CarAnim {
	struct Rider { bool active=false; };
	bool Active(const Rider& r) { return r.active; }
	void End(Rider& r, Actor*)
	{
		assert(!Drivables::s_driverSeatScale.fitted);
		r.active = false;
	}
}

#include "../drivables/SeatNodeEpoch.h"
UInt32 Drivables::SeatNodeEpoch::g_current = 0;

namespace Drivables {
	namespace RiderFirstPerson {
		unsigned resets = 0;
		void Reset() { ++resets; }
	}
	constexpr UInt32 kFormID_ChairDynamicIdle=0x3BCB;
	struct Session {
		IdleQueue::Request driverIdle;
		bool mountCarAnimated = false;
		unsigned rootMotionDriverRefID = 0;
		struct { bool enteringCar = false; } transition;
	};
	void SetSeatedRiderAxis() {}
	Session s_playerSession;
	Session* s_cur=&s_playerSession;
	CarAnim::Rider s_carAnim;
	bool s_seatedRiderActive=false, s_seatedRiderIdleActive=false;
	bool s_seatedRiderIdleEverActive=false, s_seatedRiderWorldValid=false;
	bool s_seatedRiderVehicleFrameMissingLogged=false, s_seatedRiderWeaponStateSaved=false;
	bool s_seatedRiderSavedWantsWeaponOut=false, s_seatedRiderSavedWeaponOut=false;
	unsigned s_seatedRiderIdleFormID=0, s_seatedRiderIdleRequests=0, s_seatedRiderBaseLow=0;
	float s_seatedRiderIdleRetry=0;
	struct { float x=0,y=0,z=0; } s_seatedRiderSeatLocal;
	void* s_seatedRiderVehicleSceneRoot=nullptr;
	void* s_seatedRiderVehicleFrame=nullptr;
	TESForm* selectedForm=nullptr;
	TESForm* LookupForm(UInt32 id) { return selectedForm && selectedForm->refID==id ? selectedForm : nullptr; }
	void ClearDriverExitBlend(Actor*) {}
	void RemoveAiRootMotionDriver(unsigned) {}
	void ResetSeatedRiderVisual(Actor*) {}
	void SetBicycleWeaponCulled(PlayerCharacter*, bool) {}
	unsigned seatPartDrops = 0;
	static void DropDriverSeatParts(Actor*) { ++seatPartDrops; }
	void Log(const char*, ...) {}
#include <DriverIdleStopImplementation.inc>
#include <DriverIdleSelectImplementation.inc>
}

struct Fixture {
	TESIdleForm golf, chair, foreign;
	NiControllerSequence sequence, other;
	AnimIdle idle, queued;
	AnimData data;
	Process process;
	Actor actor;
	Fixture() {
		golf.refID=0x55000B48;
		chair.refID=Drivables::kFormID_ChairDynamicIdle;
		foreign.refID=0x12345;
		idle={&golf,&sequence,AnimData::kSequence_SpecialIdle};
		queued={&golf,nullptr,AnimData::kSequence_SpecialIdle};
		data.idleAnim=&idle;
		data.animSequence[AnimData::kSequence_SpecialIdle]=&sequence;
		process.data=&data;
		actor.baseProcess=&process;
		data.actor=&actor;
		PlayerCharacter::player=&actor;
		Drivables::s_seatedRiderIdleFormID=golf.refID;
		Drivables::s_seatedRiderActive=true;
		Drivables::s_seatedRiderWeaponStateSaved=false;
		Drivables::s_seatedRiderSavedWantsWeaponOut=false;
		Drivables::s_seatedRiderSavedWeaponOut=false;
		Drivables::selectedForm=&golf;
	}
	void Exit()
	{
		Drivables::s_driverSeatScale.fitted = true;
		auto& request = Drivables::s_cur->driverIdle;
		request.Bind(&data);
		if (data.idleAnim && data.idleAnim->idleForm == &golf) request.active = {data.idleAnim, &golf};
		if (data.queuedIdleAnim && data.queuedIdleAnim->idleForm == &golf) request.queued = {data.queuedIdleAnim, &golf};
		Drivables::StopSeatedRider(&actor, true);
		assert(!Drivables::s_driverSeatScale.fitted);
	}
	void AssertStopped() {
		assert(!IdleCleanup::Owns(&data,golf.refID));
		assert(!data.refusedStops);
		assert(!Drivables::s_seatedRiderActive && !Drivables::s_seatedRiderIdleFormID);
	}
};

int main()
{
	for (unsigned slot : {AnimData::kSequence_Idle,AnimData::kSequence_SpecialIdle}) {
		for (unsigned state : {NiControllerSequence::kState_Animating,
			NiControllerSequence::kState_EaseIn,NiControllerSequence::kState_TransDest}) {
			for (bool queuedOnly : {false,true}) {
				for (unsigned ride=0;ride<50;++ride) {
					Fixture f;
					f.data.animSequence[AnimData::kSequence_SpecialIdle]=nullptr;
					f.data.animSequence[slot]=&f.sequence;
					f.idle.sequenceID=slot;
					f.sequence.state=state;
					if (queuedOnly) {
						f.data.idleAnim=nullptr;
						f.data.queuedIdleAnim=&f.idle;
					}
					f.Exit();
					f.AssertStopped();
					assert(!f.data.animSequence[slot]);
				}
			}
		}
	}
	{
		Fixture f;
		f.data.idleAnim=nullptr;
		f.data.queuedIdleAnim=&f.queued;
		f.data.animSequence[AnimData::kSequence_SpecialIdle]=nullptr;
		f.Exit();
		f.AssertStopped();
		assert(f.data.stops==1 && !f.data.blends);
	}
	{
		Fixture f;
		f.idle.idleForm=&f.foreign;
		f.sequence.state=NiControllerSequence::kState_EaseIn;
		f.data.queuedIdleAnim=&f.queued;
		f.Exit();
		f.AssertStopped();
		//a foreign current idle stays, only our queued one goes
		assert(f.data.idleAnim == &f.idle && !f.data.queuedIdleAnim && !f.data.blends);
	}
	{
		Fixture f;
		f.idle.idleForm=&f.foreign;
		f.sequence.state=NiControllerSequence::kState_EaseIn;
		f.Exit();
		assert(f.data.idleAnim==&f.idle && !f.data.stops && !f.data.blends);
	}
	{
		Fixture f;
		f.data.animSequence[AnimData::kSequence_SpecialIdle]=&f.other;
		f.Exit();
		f.AssertStopped();
		assert(f.data.animSequence[AnimData::kSequence_SpecialIdle]==&f.other);
		assert(!f.data.blends);
	}
	for (bool queuedChair : {false,true}) {
		Fixture f;
		Drivables::s_seatedRiderIdleFormID=f.chair.refID;
		f.idle.idleForm=&f.chair;
		f.sequence.state=NiControllerSequence::kState_TransDest;
		if (queuedChair) {
			f.data.idleAnim=nullptr;
			f.data.queuedIdleAnim=&f.idle;
		}
		auto& request = Drivables::s_cur->driverIdle;
		request.Bind(&f.data);
		(queuedChair ? request.queued : request.active) = {&f.idle, &f.chair};
		Drivables::SetSeatedRiderIdleForm(&f.actor,f.golf.refID);
		assert(!IdleCleanup::Owns(&f.data,f.chair.refID) && !f.data.refusedStops);
		assert(Drivables::s_seatedRiderIdleFormID==f.golf.refID);
		f.Exit();
		f.AssertStopped();
	}
	{
		Fixture f;
		Drivables::SetSeatedRiderIdleForm(&f.actor,f.golf.refID);
		assert(!f.data.stops && f.data.idleAnim==&f.idle);
		Drivables::SetSeatedRiderIdleForm(&f.actor,0);
		Drivables::SetSeatedRiderIdleForm(&f.actor,f.foreign.refID);
		f.golf.typeID=0;
		Drivables::SetSeatedRiderIdleForm(&f.actor,f.golf.refID);
		assert(!f.data.stops && Drivables::s_seatedRiderIdleFormID==f.golf.refID);
	}
	{
		Fixture f;
		Drivables::s_seatedRiderWeaponStateSaved=true;
		Drivables::s_seatedRiderSavedWantsWeaponOut=true;
		f.Exit();
		f.AssertStopped();
		assert(f.actor.wantsWeaponOut);
	}
	{
		Fixture f;
		f.actor.baseProcess=nullptr;
		f.Exit();
		assert(!Drivables::s_seatedRiderIdleFormID);
		Drivables::StopSeatedRider(nullptr,false);
		IdleCleanup::StopOwned(nullptr,f.golf.refID);
		IdleCleanup::StopOwned(&f.data,0);
		assert(!f.data.stops);
	}
	std::puts("driver idle exit: active/queued blends, unloaded requests, mixed ownership, chair replacement and repeated exits passed");
}
