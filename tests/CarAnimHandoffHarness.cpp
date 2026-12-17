#include "../drivables/CarAnim.h"
#include "../dynamics/RiderAlignment.h"
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <initializer_list>
#include <cstring>

#include "IdleCleanupFixture.h"
#include "../drivables/CarAnimAddonAssets.h"
#include <IdleCleanupImplementation.inc>
#include "../drivables/IdleQueue.h"
#include "../src/BuildMode.h"
#include <cmath>
#include <chrono>
void Log(const char*, ...) {}
#include <IdleQueueImplementation.inc>

namespace CarAnimAssets {
	static Driver driver;
	static Drivables::VehicleFeatures::DriverPack definition;
	const Driver* GetDriver(Handle handle) { return handle == 300 ? &driver : nullptr; }
	const Drivables::VehicleFeatures::DriverPack* DriverDefinition(Handle handle) { return handle == 300 ? &definition : nullptr; }
	bool Owns(TESIdleForm* form) {
		if (form) for (auto owned : driver.forms) if (form == owned) return true;
		return false;
	}
}

namespace CarAnim {
	using namespace CarAnimPolicy;
	static unsigned traceLines=0;
	static void Log(const char* fmt, ...) { if (!strncmp(fmt,"carhandoff:",11)) ++traceLines; }
#include <CarAnimEntriesImplementation.inc>
	static const char* IdlePath(AnimIdle* idle) { return idle && idle->idleForm ? idle->idleForm->anim.nifPath.m_data : "none"; }
#include <CarAnimTraceImplementation.inc>
	struct Pack { TESIdleForm* forms[kGroupCount]={}; Available have; };
	static Pack s_packs[1];
	constexpr unsigned kPackCount=1;
	constexpr unsigned kTransitionNone=0, kTransitionClear=0;
	constexpr unsigned kTransitionCount=3;
	static TESIdleForm* s_transitionForms[CarTransitionProfile::kCount][kTransitionCount]={};
	constexpr float kTransitionStartTimeout=2;
	static struct { float length; const char* name; } kTransitions[3]={{0,"none"},{3,"mount"},{3,"dismount"}};
	static float TransitionLength(const Rider&, UInt8 transition) { return kTransitions[transition].length; }
	static AnimData* BodyAnimData(Actor* actor) { return actor && actor->baseProcess ? actor->baseProcess->data : nullptr; }
	static void RestoreTransitionBlend(Rider&, AnimData*) {}
	static void RestoreTransitionRate(Rider&, AnimData*) {}
	static unsigned transitionUpdates=0;
	static void UpdateTransition(Rider&, Actor*, AnimData*, float) { ++transitionUpdates; }
#include <CarAnimOwnershipImplementation.inc>
#include <CarAnimStopImplementation.inc>
#include <CarAnimSuspendImplementation.inc>
#include <CarAnimEndImplementation.inc>
#include <CarAnimPlayImplementation.inc>
#include <CarAnimDoneImplementation.inc>
#include <CarAnimUpdateImplementation.inc>
}

struct Fixture {
	TESIdleForm forms[CarAnimPolicy::kGroupCount], foreign;
	NiControllerSequence sequence;
	AnimIdle idle;
	AnimData data;
	Process process;
	Actor actor;
	CarAnim::Rider rider;
	CarAnimPolicy::Signals signals;
	Fixture() {
		using namespace CarAnimPolicy;
		for (unsigned i=0; i<kGroupCount; ++i) {
			CarAnim::s_packs[0].forms[i]=&forms[i];
			CarAnim::s_packs[0].have.group[i]=true;
		}
		idle={ &forms[kGGear], &sequence };
		data.idleAnim=&idle;
		data.animSequence[AnimData::kSequence_Idle]=&sequence;
		data.actor=&actor;
		PlayerCharacter::player=&actor;
		CarAnim::HandoffTrace::Reset(&actor,true);
		process.data=&data;
		actor.baseProcess=&process;
		rider.active=true; rider.pack=0; rider.current=idle.idleForm;
		rider.machine.state=kSGear; rider.seenActive=rider.everActive=true;
		rider.oneshotCap=1.65f;
	}
	void Update() { CarAnim::Update(rider, &actor, signals, 1.0f/60); }
};

int main()
{
	using namespace CarAnimPolicy;
	for (unsigned slot : {AnimData::kSequence_Idle, AnimData::kSequence_SpecialIdle}) {
		for (unsigned state : {NiControllerSequence::kState_EaseIn,
			NiControllerSequence::kState_TransDest}) {
			for (bool queued : {false,true}) {
				for (bool suspend : {false,true}) {
					Fixture f;
					f.sequence.state=state;
					f.data.animSequence[AnimData::kSequence_Idle]=nullptr;
					f.data.animSequence[slot]=&f.sequence;
					f.idle.sequenceID=slot;
					if (queued) {
						f.data.queuedIdleAnim=&f.idle;
						f.data.idleAnim=nullptr;
					}
					f.data.StopIdle();
					assert(f.data.refusedStops==1 && CarAnim::OwnsOurs(&f.data));
					if (suspend) CarAnim::Suspend(f.rider,&f.actor);
					else CarAnim::End(f.rider,&f.actor);
					assert(!CarAnim::OwnsOurs(&f.data) && f.rider.active==suspend);
					assert(f.data.refusedStops==1 && f.data.blends==1);
					assert(!f.data.animSequence[slot]);
				}
			}
		}
	}
	{
		Fixture f;
		NiControllerSequence queued, foreign;
		f.sequence.state=NiControllerSequence::kState_TransDest;
		queued.state=NiControllerSequence::kState_EaseIn;
		foreign.state=NiControllerSequence::kState_Animating;
		AnimIdle request{&f.forms[kGIdle],&queued,AnimData::kSequence_SpecialIdle};
		f.data.queuedIdleAnim=&request;
		f.data.animSequence[AnimData::kSequence_SpecialIdle]=&queued;
		f.data.animSequence[AnimData::kSequence_Movement]=&foreign;
		CarAnim::End(f.rider,&f.actor);
		assert(!f.data.idleAnim && !f.data.queuedIdleAnim && !f.data.refusedStops);
		assert(f.data.blends==2);
		assert(foreign.state==NiControllerSequence::kState_Animating);
		assert(f.data.animSequence[AnimData::kSequence_Movement]==&foreign);
	}
	for (unsigned state : {NiControllerSequence::kState_Inactive,
		NiControllerSequence::kState_Animating, NiControllerSequence::kState_EaseOut,
		NiControllerSequence::kState_TransSource}) {
		Fixture f;
		f.sequence.state=state;
		CarAnim::End(f.rider,&f.actor);
		assert(!f.data.idleAnim && !f.data.queuedIdleAnim && !f.data.refusedStops);
	}
	{
		Fixture f;
		NiControllerSequence outgoing;
		outgoing.state=NiControllerSequence::kState_TransSource;
		f.sequence.state=NiControllerSequence::kState_TransDest;
		f.sequence.transitionSource=&outgoing;
		AnimIdle prior{&f.forms[kGIdle],&outgoing};
		f.data.idleAnim=&prior;
		f.data.queuedIdleAnim=&f.idle;
		CarAnim::End(f.rider,&f.actor);
		assert(!f.data.idleAnim && !f.data.queuedIdleAnim && !f.data.refusedStops);
		assert(outgoing.state==NiControllerSequence::kState_EaseOut);
		assert(f.sequence.state==NiControllerSequence::kState_EaseOut);
	}
	{
		Fixture f;
		f.sequence.state=NiControllerSequence::kState_EaseIn;
		f.rider.transitionProfile=CarTransitionProfile::kType736;
		CarAnim::Suspend(f.rider,&f.actor);
		assert(!CarAnim::OwnsOurs(&f.data) && !f.data.refusedStops);
		assert(f.rider.active && f.rider.pack==0
			&& f.rider.transitionProfile==CarTransitionProfile::kType736);
		assert(!f.rider.current && !f.rider.machine.pending);
	}
	{
		Fixture f;
		f.idle.idleForm=&f.foreign;
		f.sequence.state=NiControllerSequence::kState_EaseIn;
		CarAnim::End(f.rider,&f.actor);
		assert(f.data.idleAnim==&f.idle && !f.data.stops && !f.data.blends);
	}
	{
		Fixture f;
		f.idle.idleForm=&f.foreign;
		f.sequence.state=NiControllerSequence::kState_EaseIn;
		f.data.queue.idleForm=&f.forms[kGIdle];
		f.data.queuedIdleAnim=&f.data.queue;
		//native stopidle cancels both records when either belongs to the departing rider
		CarAnim::End(f.rider,&f.actor);
		assert(!CarAnim::OwnsOurs(&f.data) && !f.data.refusedStops);
	}
	{
		Fixture f;
		NiControllerSequence foreign;
		foreign.state=NiControllerSequence::kState_EaseIn;
		f.data.animSequence[AnimData::kSequence_Idle]=&foreign;
		CarAnim::End(f.rider,&f.actor);
		assert(!CarAnim::OwnsOurs(&f.data) && !f.data.blends);
		assert(f.data.animSequence[AnimData::kSequence_Idle]==&foreign);
		assert(foreign.state==NiControllerSequence::kState_EaseIn);
	}
	{
		Fixture f;
		f.idle.agSequence=nullptr;
		f.data.animSequence[AnimData::kSequence_Idle]=nullptr;
		CarAnim::End(f.rider,&f.actor);
		assert(!f.data.idleAnim && !f.data.blends && !f.data.refusedStops);
	}
	{
		Fixture f;
		CarAnim::StopOurs(nullptr);
		CarAnim::End(f.rider,nullptr);
		assert(!f.rider.active && !f.data.stops);
	}
	std::puts("seat exit: native stop refusal reproduced; exit/suspend release active and queued blends, transition partners, and leave unowned idles alone");
	assert(!HandoffDue(0.79f,0,0.9f) && HandoffDue(0.81f,0,0.9f));
	assert(!HandoffDue(0.01f,0,0.4f) && HandoffDue(0.35f,0,0.4f));
	assert(!HandoffDue(0.8f,1,1.9f) && HandoffDue(1.81f,1,1.9f));
	assert(HandoffDue(0.9f,0,0.9f));
	const float bad=std::numeric_limits<float>::quiet_NaN();
	assert(!HandoffDue(bad,0,1) && !HandoffDue(1,bad,2) && !HandoffDue(1,0,bad));
	assert(!HandoffDue(1,1,1) && !HandoffDue(1,2,1));
	{
		Fixture f;
		f.sequence.lastScaledTime=0.79f; f.Update();
		assert(f.data.plays==0 && f.rider.machine.state==kSGear);
		f.sequence.lastScaledTime=0.81f; f.Update();
		assert(f.data.plays==1 && f.data.stops==0 && f.data.requestedWhileAnimating);
		assert(f.data.idleAnim==&f.idle && f.data.queuedIdleAnim->idleForm==&f.forms[kGIdle]);
		assert(f.rider.machine.state==kSIdle);
		for (int i=0; i<30; ++i) f.Update();
		assert(f.data.plays==1 && f.data.stops==0);
		f.idle.idleForm=&f.forms[kGIdle]; f.data.queuedIdleAnim=nullptr;
		f.sequence.cycleType=NiControllerSequence::kCycle_Loop;
		for (int i=0; i<120; ++i) f.Update();
		assert(f.data.plays==1 && f.rider.seenActive);
	}
	{
		Fixture f;
		f.sequence.lastScaledTime=0.81f;
		f.data.queue.idleForm=&f.foreign; f.data.queuedIdleAnim=&f.data.queue;
		f.Update();
		assert(f.data.plays==0 && f.data.queuedIdleAnim->idleForm==&f.foreign);
	}
	for (unsigned state : {NiControllerSequence::kState_EaseIn,
		NiControllerSequence::kState_EaseOut, NiControllerSequence::kState_TransDest}) {
		Fixture f;
		f.sequence.lastScaledTime=0.85f; f.sequence.state=state; f.Update();
		assert(f.data.plays==0);
	}
	{
		Fixture f;
		f.sequence.lastScaledTime=0.85f; f.sequence.cycleType=NiControllerSequence::kCycle_Loop;
		f.Update(); assert(f.data.plays==0);
		f.sequence.cycleType=NiControllerSequence::kCycle_Clamp;
		f.rider.currentLoop=true; f.Update(); assert(f.data.plays==0);
	}
	{
		Fixture f;
		f.idle.agSequence=nullptr; f.Update(); assert(f.data.plays==0);
	}
	{
		Fixture f;
		f.rider.transition=1; f.sequence.lastScaledTime=0.85f;
		unsigned before=CarAnim::transitionUpdates; f.Update();
		assert(f.data.plays==0 && CarAnim::transitionUpdates==before+1);
	}
	{
		Fixture f;
		f.rider.machine.state=kSSteerLStart; f.rider.machine.steerSmooth=-1;
		f.signals.steer=-1; f.sequence.lastScaledTime=0.85f; f.Update();
		assert(f.rider.machine.state==kSSteerLLoop && f.data.stops==0);
	}
	{
		Fixture f;
		NotifyGear(f.rider.machine); f.sequence.lastScaledTime=0.85f; f.Update();
		assert(f.rider.machine.state==kSGear && f.data.plays==1 && !f.rider.machine.pending);
	}
	{
		Fixture f;
		f.signals.reverse=f.signals.reverseGear=true; f.Update();
		assert(f.rider.machine.state==kSReverseLoop && f.data.stops==1);
	}
	{
		Fixture f;
		using namespace CarAnim::HandoffTrace;
		unsigned initial=CarAnim::traceLines;
		for (unsigned window=0; window<32; ++window) {
			Begin(&f.data,kSGear,kSIdle);
			for (unsigned tick=0; tick<25; ++tick) Advance(&f.data);
		}
		assert(s_windows==kWindows && !s_recording && s_count==0);
		assert(CarAnim::traceLines-initial==kWindows*(1+kFrames*kSlots));
		Actor npc;
		f.data.actor=&npc;
		Reset(&npc,true); Begin(&f.data,kSIdle,kSGear);
		assert(s_windows==kWindows && !s_recording);
		f.data.actor=&f.actor;
		Reset(&f.actor,true); Begin(&f.data,kSGear,kSIdle);
		assert(s_count==1 && s_recording && s_windows==1);
		Reset(&f.actor,false);
		assert(!s_recording && s_count==0 && s_windows==1);
	}
	{
		Fixture f;
		using namespace CarAnim::HandoffTrace;
		Sequence snapshot;
		ReadSequence(snapshot,nullptr);
		assert(!strcmp(snapshot.name,"none") && snapshot.bones[0]==-1);
		int interp;
		Blend::Item item{ &interp,0.75f };
		Blend blend{ &item,1,2,nullptr };
		NiControllerSequence::Block block{ &interp,&blend,0 };
		NiControllerSequence::Tag tag{{ "Bip01 L Foot" }};
		f.sequence.controlledBlocks=&block; f.sequence.idTags=&tag; f.sequence.numControlledBlocks=1;
		ReadSequence(snapshot,&f.sequence);
		assert(snapshot.bones[1]==0.75f && snapshot.bones[0]==-1 && item.normalizedWeight==0.75f);
		blend.interpCount=1; blend.singleInterp=&interp;
		ReadSequence(snapshot,&f.sequence); assert(snapshot.bones[1]==1);
		block.blendIdx=2;
		ReadSequence(snapshot,&f.sequence); assert(snapshot.bones[1]==0);
		f.sequence.numControlledBlocks=kBlockLimit+1;
		ReadSequence(snapshot,&f.sequence); assert(snapshot.bones[1]==-1);
		f.sequence.numControlledBlocks=1; f.sequence.idTags=nullptr;
		ReadSequence(snapshot,&f.sequence); assert(snapshot.bones[1]==-1);
	}
	{
		Fixture f;
		CarAnimAssets::driver.forms[kGGear] = &f.foreign;
		CarAnimAssets::driver.have.group[kGGear] = true;
		CarAnimAssets::definition.clips[kGGear].seconds = 2.25f;
		CarAnimAssets::definition.clips[kGGear].loop = false;
		f.rider.pack = 0xFF;
		f.rider.addonDriver = 300;
		f.rider.addonTransition = 400;
		CarAnim::Play(f.rider, &f.data, kSIdle, kSGear, kGGear);
		assert(f.data.queue.idleForm == &f.foreign && f.rider.oneshotCap == 3.0f);
		assert(CarAnim::IsOurs(&f.foreign));
		CarAnim::Suspend(f.rider, &f.actor);
		assert(f.rider.active && f.rider.addonDriver == 300 && f.rider.addonTransition == 400);
		CarAnim::End(f.rider, &f.actor);
		assert(!f.rider.active && f.rider.addonDriver == CarAnim::kInvalidAddon);
		CarAnimAssets::driver = {};
	}
	std::puts("native-queue adapter: early handoff preserves the outgoing idle, waits without requeueing, and leaves foreign queues, loops and car transitions alone; add-on duration and wide handles survive suspension; trace storage, ownership, sampling and output are bounded");
}
