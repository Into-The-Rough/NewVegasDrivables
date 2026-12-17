#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/HavokUnits.h"
#include "drivables/CoreState.h"
#include "drivables/Trailer.h"
#include "drivables/TrailerHitching.h"
#include "drivables/TowJoint.h"
#include "drivables/TowPairs.h"
#include "drivables/OneBody.h"
#include "drivables/VehicleAccess.h"
#include "drivables/RideApi.h"
#include "drivables/HudApi.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/HorseTethers.h"
#include "drivables/HorseCommandRuntime.h"
#include "drivables/WorldClock.h"
#include "dynamics/HavokBody.h"
#include <cmath>
#include <cstring>
#include <map>

namespace Drivables::Trailer
{
	using TowJoint::Body;
	using TowJoint::Vec;

	constexpr UInt32 kRecordType = 'DTRL';
	constexpr UInt32 kRecordVersion = 2;
	constexpr float kRelatchSlack = 3.0f;
	constexpr float kParkedFriction = 0.8f;

	struct Pair {
		UInt32 tug = 0, trailer = 0;
		TowJoint::Coupling joint;
		TowJoint::MountTrack mount;
		bool relatchPending = false;
		float rideSeconds = 0;
		float drawnWeight = 0;
		UInt32 stepped = 0; //the frame a ride pass ran the joint
		bool lostLogged = false;
		bool tugHere = false, trailerHere = false;
		float lost = 0; //s one side has been missing
		bool laying = false; //a rig's trailer not yet laid on the hitch, no joint runs
	};

	struct Released {
		float age = 0;
		float fold = 0;
		float spin = 0;
	};

	//a harnessed mount stands where it was left, restrained like a waiting horse until the
	//cart comes off, a ride owns the restraint while it lasts
	struct MountHold {
		UInt32 refID = 0;
		UInt8 saved = 0;
		bool owns = false;
	};

	static TowPairs::Table<Pair> s_pairs;
	static MountHold s_holds[TowPairs::kMaxPairs];
	static std::map<UInt32, Released> s_released;
	static std::map<UInt32, bool> s_hitchShown;
	//a living mount the player rides before it tows anything
	static TowJoint::MountTrack s_scanMount;
	static UInt32 s_frame = 0;

	void ShowHitch(const Body& tug, bool show)
	{
		NiAVObject* node = TowJoint::Child(tug.root, "TowHitch");
		if (!node) return;
		bool hidden = (node->m_flags & NiAVObject::kNiFlag_Hidden) != 0;
		if (hidden != show) return;
		if (show) node->m_flags &= ~NiAVObject::kNiFlag_Hidden;
		else node->m_flags |= NiAVObject::kNiFlag_Hidden;
		s_hitchShown[tug.ref->refID] = show;
		Log("trailer: hitch %s on %08X", show ? "shown" : "hidden", tug.ref->refID);
	}

	static Pair* PairOfTug(UInt32 tugRefID)
	{
		int32_t i = s_pairs.OfTug(tugRefID);
		return i >= 0 ? &s_pairs.entries[i] : nullptr;
	}

	static void Release(UInt32 index, const char* reason, Body* trailer)
	{
		if (!s_pairs.Live(index)) return;
		Pair& p = s_pairs.entries[index];
		Log("trailer: unhitch %08X from %08X reason %s after %.1f s ride, handed to bump settle",
			p.trailer, p.tug, reason, p.rideSeconds);
		Released released;
		released.fold = p.joint.fold;
		released.spin = p.joint.spin;
		s_released[p.trailer] = released;
		TrailerHitching::NoteReleased(p.trailer, p.tug);
		UInt32 trailerID = p.trailer;
		s_pairs.Remove(index);
		if (trailer && trailer->body) {
			trailer->body->friction = kParkedFriction;
			TowJoint::PinVisual(*trailer, Vec(), false, 0);
			OneBody::WakeHull(trailerID, 0);
		}
	}

	//the joint tore the coupling off, the trailer is dropped where it is
	static void Break(UInt32 index, TowJoint::Outcome outcome, Body& trailer)
	{
		//a rig the player drives or owns says so, someone else's breaks unannounced
		const Pair& p = s_pairs.entries[index];
		if (p.tug == GetPlayerVehicle() || VehicleAccess::IsRetained(p.trailer)) CornerMessage("The hitch snapped.");
		Release(index, outcome == TowJoint::Outcome::Snapped ? "snapped" : "jackknife", &trailer);
	}

	//the trailer joins the joint: woken at the closing speed and freed of friction
	static void Engaged(UInt32 tugRefID, UInt32 trailerRefID, float closing)
	{
		bool woke = OneBody::WakeHull(trailerRefID, closing);
		Body trailer;
		TowJoint::Resolve(trailerRefID, trailer);
		if (trailer.body) {
			trailer.body->friction = 0;
			TowJoint::LogBody("body", trailer);
		}
		Log("trailer: hitched %08X -> %08X woke %u stand raising", tugRefID, trailerRefID, woke ? 1u : 0);
	}

	bool Couple(UInt32 tugRefID, UInt32 trailerRefID, float closing, bool verify, bool laying)
	{
		int32_t index = s_pairs.Add(tugRefID, trailerRefID);
		if (index < 0) {
			Log("trailer: couple %08X -> %08X refused, %s", tugRefID, trailerRefID,
				s_pairs.Count() >= TowPairs::kMaxPairs ? "every pair slot is taken" : "one of them is in a pair");
			return false;
		}
		Pair& p = s_pairs.entries[index];
		p.joint.standUp = true;
		p.joint.fold = 0;
		p.relatchPending = verify;
		if (s_scanMount.valid && s_scanMount.refID == tugRefID) p.mount = s_scanMount;
		auto released = s_released.find(trailerRefID);
		if (released != s_released.end()) {
			p.joint.fold = released->second.fold;
			p.joint.spin = released->second.spin;
			s_released.erase(released);
		}
		p.laying = laying;
		if (laying) Log("trailer: paired %08X -> %08X, laid on the hitch before it tows", tugRefID, trailerRefID);
		else Engaged(tugRefID, trailerRefID, closing);
		return true;
	}

	bool Laying(UInt32 tugRefID)
	{
		Pair* p = PairOfTug(tugRefID);
		return p && p->laying;
	}

	bool Laid(UInt32 tugRefID)
	{
		Pair* p = PairOfTug(tugRefID);
		if (!p || !p->laying) return false;
		p->laying = false;
		Engaged(p->tug, p->trailer, 0);
		return true;
	}

	static bool HitchedPair(Pair& p, Body& tug, Body& trailer, const char* phase)
	{
		bool tugOk = TowJoint::ResolveTug(p.tug, tug, p.mount) && tug.profile && tug.profile->towHitch;
		bool trailerOk = TowJoint::Resolve(p.trailer, trailer) && trailer.profile && trailer.profile->trailer;
		p.tugHere = tugOk;
		p.trailerHere = trailerOk;
		if (tugOk && trailerOk) {
			p.lostLogged = false;
			return true;
		}
		if (!p.lostLogged) {
			p.lostLogged = true;
			Log("trailer: pair %08X -> %08X unresolved in %s, tug %u trailer %u", p.tug, p.trailer, phase, tugOk ? 1u : 0, trailerOk ? 1u : 0);
		}
		return false;
	}

	UInt32 TrailerOf(UInt32 tugRefID)
	{
		Pair* p = PairOfTug(tugRefID);
		return p ? p->trailer : 0;
	}

	TowJoint::MountTrack& MountTrackFor(UInt32 tugRefID)
	{
		Pair* p = PairOfTug(tugRefID);
		return p ? p->mount : s_scanMount;
	}

	bool Engage(Body& tug, Body& trailer, float dt)
	{
		int32_t index = tug.ref ? s_pairs.OfTug(tug.ref->refID) : -1;
		if (index < 0) return false;
		Pair& p = s_pairs.entries[index];
		if (p.laying || !HitchedPair(p, tug, trailer, "driving")) return false;
		ShowHitch(tug, true);
		p.rideSeconds += dt;
		if (p.relatchPending) {
			float dist = TowJoint::Length(TowJoint::Sub(tug.pose.Point(TowJoint::HitchLocal(*tug.profile)),
				trailer.pose.Point(TowJoint::CouplerLocal(*trailer.profile))));
			p.relatchPending = false;
			if (dist > trailer.profile->trailerCatch * kRelatchSlack) {
				Log("trailer: relatch %08X -> %08X dist %.1f too far, pair dropped", p.tug, p.trailer, dist);
				Release(index, "relatch", &trailer);
				return false;
			}
			Log("trailer: relatch %08X -> %08X dist %.1f ok", p.tug, p.trailer, dist);
		}
		return true;
	}

	void Pull(Body& tug, Body& trailer, float dt, float brake)
	{
		int32_t index = tug.ref ? s_pairs.OfTug(tug.ref->refID) : -1;
		if (index < 0) return;
		Pair& p = s_pairs.entries[index];
		float speed = TowJoint::Length(tug.velocity) / HavokBody::kMetresToGame;
		if (!OneBody::WakeHull(p.trailer, speed)) {
			if (s_cfgGlobal.trailerLog >= 2) Log("trailer: wake %08X refused", p.trailer);
		}
		if (!TowJoint::Resolve(p.trailer, trailer)) return;
		if (!trailer.dynamic) {
			p.joint.telemetry -= dt;
			if (p.joint.telemetry <= 0) {
				p.joint.telemetry = 1.0f;
				TowJoint::LogBody("waiting dynamic", trailer);
			}
			return;
		}
		trailer.body->friction = 0;
		p.stepped = s_frame;
		TowJoint::Outcome outcome = TowJoint::UpdateJoint(p.joint, tug, trailer, dt, true, brake);
		if (outcome != TowJoint::Outcome::Held) Break(index, outcome, trailer);
	}

	void Tow(TESObjectREFR* vehicle, float dt, float brake)
	{
		if (!s_cfgGlobal.trailers || !vehicle || !std::isfinite(dt) || dt <= 0) return;
		Pair* p = PairOfTug(vehicle->refID);
		if (!p) return;
		if (IsLivingMountActor(vehicle)) TowJoint::TrackMount(p->mount, vehicle, dt);
		Body tug, trailer;
		if (!TowJoint::ResolveTug(vehicle->refID, tug, p->mount) || !tug.profile || !tug.profile->towHitch) return;
		if (Engage(tug, trailer, dt)) Pull(tug, trailer, dt, brake);
	}

	bool Uncouple(UInt32 tugRefID, const char* reason)
	{
		int32_t index = s_pairs.OfTug(tugRefID);
		if (index < 0) return false;
		Body trailer;
		bool resolved = TowJoint::Resolve(s_pairs.entries[index].trailer, trailer);
		Release(index, reason, resolved ? &trailer : nullptr);
		return true;
	}

	bool UncouplePair(UInt32 refID, const char* reason)
	{
		int32_t index = s_pairs.Find(refID);
		return index >= 0 && Uncouple(s_pairs.entries[index].tug, reason);
	}

	static Actor* HoldActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || (form->typeID != kFormType_Character && form->typeID != kFormType_Creature)) return nullptr;
		Actor* horse = (Actor*)form;
		return !horse->IsDeleted() && !horse->GetDead() && horse->parentCell ? horse : nullptr;
	}

	static void ReleaseHold(MountHold& hold)
	{
		if (!hold.refID) return;
		Actor* horse = HoldActor(hold.refID);
		if (horse && AnySessionDriving(horse->refID)) return;
		if (horse && hold.owns && horse->lifeState == Actor::kLifeState_Restrained
			&& !HorseTethers::Contains(horse->refID) && !HorseWaitOwnsRestraint(horse->refID)) {
			SetVehicleLifeState(horse, hold.saved);
			Log("trailer: harness lets %08X go", horse->refID);
		}
		hold = MountHold();
	}

	static MountHold* HoldOf(UInt32 refID, bool create)
	{
		MountHold* free = nullptr;
		for (MountHold& hold : s_holds) {
			if (refID && hold.refID == refID) return &hold;
			if (!hold.refID && !free) free = &hold;
		}
		return create ? free : nullptr;
	}

	static void HoldMount(const Body& tug)
	{
		if (!tug.mount || !tug.ref) return;
		Actor* horse = HoldActor(tug.ref->refID);
		if (!horse) return;
		MountHold* held = HoldOf(horse->refID, true);
		if (!held) return;
		MountHold& hold = *held;
		hold.refID = horse->refID;
		if (hold.owns && horse->lifeState != Actor::kLifeState_Restrained) hold.owns = false;
		if (HorseInteractionActive(horse->refID)) {
			if (hold.owns && !AnySessionDriving(horse->refID) && !HorseTethers::Contains(horse->refID)
				&& !HorseWaitOwnsRestraint(horse->refID)) {
				SetVehicleLifeState(horse, hold.saved);
				Log("trailer: harness eases %08X for the rider", horse->refID);
			}
			hold.owns = false;
			return;
		}
		if (hold.owns) return;
		if (horse->lifeState == Actor::kLifeState_Alive) {
			hold.saved = (UInt8)horse->lifeState;
			SetVehicleLifeState(horse, Actor::kLifeState_Restrained);
			hold.owns = true;
			Log("trailer: harness holds %08X", horse->refID);
		} else if (horse->lifeState == Actor::kLifeState_Restrained && !HorseTethers::Contains(horse->refID)
			&& !HorseWaitOwnsRestraint(horse->refID)) {
			//a save made while held comes back restrained with no owner
			hold.saved = Actor::kLifeState_Alive;
			hold.owns = true;
		}
	}

	//a ref that will not come back: deleted, disabled, a dead mount or no longer a reference
	static bool Gone(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference()) return true;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		return ref->IsDeleted() || ref->GetDisabled() || (ref->IsActor() && ((Actor*)ref)->GetDead());
	}

	static void UpdatePair(UInt32 index, float dt)
	{
		Pair& p = s_pairs.entries[index];
		bool jointDone = p.stepped && p.stepped + 1 == s_frame;
		//a mount walking on its own still tows, its motion is sampled here when no ride frame did
		if (!p.mount.fresh) {
			TESForm* form = LookupForm(p.tug);
			if (form && (form->typeID == kFormType_Character || form->typeID == kFormType_Creature)
				&& IsLivingMountActor((TESObjectREFR*)form))
				TowJoint::TrackMount(p.mount, (TESObjectREFR*)form, dt);
		}
		p.mount.fresh = false;
		Body tug, trailer;
		//a rig being laid out holds its horse still, the layout owns the trailer until it is on the hitch
		if (p.laying) {
			if (TowJoint::ResolveTug(p.tug, tug, p.mount) && tug.profile && tug.profile->towHitch) {
				ShowHitch(tug, true);
				HoldMount(tug);
			}
			return;
		}
		if (!HitchedPair(p, tug, trailer, "update")) {
			bool gone = Gone(p.tugHere ? p.trailer : p.tug);
			if (TowPairs::Lost(p.lost, p.tugHere, p.trailerHere, gone, AnySessionDriving(p.tug), dt)) {
				Log("trailer: pair %08X -> %08X without its %s for %.1f s, %s", p.tug, p.trailer, p.tugHere ? "trailer" : "tug", p.lost,
					gone ? "gone" : "driven on");
				Release(index, "lost", p.trailerHere ? &trailer : nullptr);
			}
			return;
		}
		p.lost = 0;
		ShowHitch(tug, true);
		p.drawnWeight = TowJoint::DrawnWeight(tug, trailer);
		HoldMount(tug);
		if (!jointDone && !p.relatchPending && trailer.dynamic) {
			trailer.body->friction = 0;
			TowJoint::Outcome outcome = TowJoint::UpdateJoint(p.joint, tug, trailer, dt, false, 1.0f);
			if (outcome != TowJoint::Outcome::Held) Break(index, outcome, trailer);
			else TowJoint::Resolve(p.trailer, trailer);
		}
		if (s_pairs.Live(index) && trailer.ref) {
			TowJoint::PinVisual(trailer, p.joint.visualGap, p.joint.visualGapValid && trailer.dynamic, p.joint.visualYaw);
			TowJoint::AnimateStand(p.joint.fold, p.joint.standUp, dt, p.trailer);
			TowJoint::PresentStand(trailer.root, p.joint.fold);
			if (trailer.dynamic) TowJoint::PresentWheels(trailer, dt, p.joint.spin);
		}
	}

	void Update(float dt)
	{
		if (WorldClock::Held() || !std::isfinite(dt) || dt <= 0) return;
		++s_frame;
		for (UInt32 i = 0; i < TowPairs::kMaxPairs; i++)
			if (s_pairs.Live(i)) UpdatePair(i, dt);
		s_scanMount.fresh = false;
		for (MountHold& hold : s_holds)
			if (hold.refID && s_pairs.OfTug(hold.refID) < 0) ReleaseHold(hold);
		for (auto it = s_released.begin(); it != s_released.end();) {
			Released& state = it->second;
			state.age += dt;
			Body body;
			if (!TowJoint::Resolve(it->first, body) || !body.profile || !body.profile->trailer) {
				Log("trailer: released %08X gone after %.1f s", it->first, state.age);
				it = s_released.erase(it);
				continue;
			}
			TowJoint::AnimateStand(state.fold, false, dt, it->first);
			TowJoint::PresentStand(body.root, state.fold);
			if (body.dynamic && OneBody::IsBumped(it->first)) {
				TowJoint::RestOnTips(body, dt);
				TowJoint::ParkingBrake(body, dt);
				TowJoint::PresentWheels(body, dt, state.spin);
				++it;
				continue;
			}
			if (!body.dynamic && state.fold == 0) {
				Log("trailer: released %08X parked after %.1f s", it->first, state.age);
				it = s_released.erase(it);
				continue;
			}
			++it;
		}
		s_pairs.Sweep();
	}

	void HideIdleHitches()
	{
		for (UInt32 i = 0; i < TowPairs::kMaxPairs; i++)
			if (s_pairs.Live(i))
				Log("trailer: ride ended with %08X hitched to %08X, pair kept", s_pairs.entries[i].trailer, s_pairs.entries[i].tug);
		for (auto it = s_hitchShown.begin(); it != s_hitchShown.end();) {
			Body tug;
			if (s_pairs.OfTug(it->first) < 0 && it->second && TowJoint::Resolve(it->first, tug)) ShowHitch(tug, false);
			it = it->second ? ++it : s_hitchShown.erase(it);
		}
	}

	void Forget(UInt32 refID)
	{
		int32_t index = s_pairs.Find(refID);
		if (index >= 0) {
			const Pair& p = s_pairs.entries[index];
			Log("trailer: pair %08X -> %08X forgotten, ref %08X retired", p.tug, p.trailer, refID);
			//the trailer outlives a retired tug and is parked, a retired trailer is never touched
			Body trailer;
			bool parked = p.trailer != refID && TowJoint::Resolve(p.trailer, trailer);
			Release(index, "retired", parked ? &trailer : nullptr);
		}
		s_released.erase(refID);
		TrailerHitching::Forget(refID);
		s_hitchShown.erase(refID);
		if (MountHold* hold = HoldOf(refID, false)) *hold = MountHold();
		if (s_scanMount.refID == refID) s_scanMount = TowJoint::MountTrack();
	}

	bool IsHitched(UInt32 refID)
	{
		return s_pairs.Find(refID) >= 0;
	}

	float DrawnWeight(UInt32 tugRefID)
	{
		Pair* p = PairOfTug(tugRefID);
		return p ? p->drawnWeight : 0;
	}

	void Reset()
	{
		for (UInt32 i = 0; i < TowPairs::kMaxPairs; i++)
			if (s_pairs.Live(i)) Log("trailer: reset drops pair %08X -> %08X", s_pairs.entries[i].tug, s_pairs.entries[i].trailer);
		s_pairs.Clear();
		s_scanMount = TowJoint::MountTrack();
		for (MountHold& hold : s_holds) hold = MountHold();
		s_released.clear();
		TrailerHitching::Reset();
		s_hitchShown.clear();
		s_frame = 0;
	}

	void PrepareLoad()
	{
		Reset();
	}

	void Save(NVSESerializationInterface* ser)
	{
		TowPairs::Saved saved[TowPairs::kMaxPairs];
		UInt32 count = 0;
		for (UInt32 i = 0; i < TowPairs::kMaxPairs; i++) {
			if (!s_pairs.Live(i) || s_pairs.entries[i].laying) continue;
			const Pair& p = s_pairs.entries[i];
			TowPairs::Saved& s = saved[count++];
			s.tug = p.tug;
			s.trailer = p.trailer;
			memcpy(&s.fold, &p.joint.fold, sizeof(s.fold));
			s.standUp = p.joint.standUp ? 1 : 0;
		}
		if (!count || !ser->OpenRecord(kRecordType, kRecordVersion)) return;
		uint32_t words[TowPairs::kRecordWords];
		uint32_t used = TowPairs::Encode(saved, count, words);
		for (uint32_t i = 0; i < used; i++) ser->WriteRecord32(words[i]);
		for (UInt32 i = 0; i < count; i++) {
			float fold;
			memcpy(&fold, &saved[i].fold, sizeof(fold));
			Log("trailer: save pair %08X -> %08X fold %.2f", saved[i].tug, saved[i].trailer, fold);
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		uint32_t words[TowPairs::kRecordWords];
		uint32_t wordCount = length / sizeof(UInt32);
		if (wordCount > TowPairs::kRecordWords) wordCount = TowPairs::kRecordWords;
		TowPairs::Saved saved[TowPairs::kMaxPairs];
		uint32_t count = 0;
		if (version == 1 || version == 2) {
			for (uint32_t i = 0; i < wordCount; i++) words[i] = ser->ReadRecord32();
			count = TowPairs::Decode(version, words, wordCount, saved, TowPairs::kMaxPairs);
		}
		if (!count) {
			Log("trailer: ignored pair record version %u length %u", version, length);
			return;
		}
		for (uint32_t i = 0; i < count; i++) {
			UInt32 tug = 0, trailer = 0;
			bool tugOk = ser->ResolveRefID(saved[i].tug, &tug), trailerOk = ser->ResolveRefID(saved[i].trailer, &trailer);
			if (!tugOk || !trailerOk || !tug || !trailer) {
				Log("trailer: load pair %08X -> %08X unresolved, tug %u trailer %u", saved[i].tug, saved[i].trailer, tugOk ? 1u : 0, trailerOk ? 1u : 0);
				continue;
			}
			int32_t index = s_pairs.Add(tug, trailer);
			if (index < 0) {
				Log("trailer: load pair %08X -> %08X refused, one of them is in a pair already", tug, trailer);
				continue;
			}
			Pair& p = s_pairs.entries[index];
			memcpy(&p.joint.fold, &saved[i].fold, sizeof(p.joint.fold));
			if (!std::isfinite(p.joint.fold)) p.joint.fold = 0;
			p.joint.standUp = saved[i].standUp != 0;
			p.relatchPending = true;
			Log("trailer: load pair %08X -> %08X fold %.2f, relatch on the next drive", tug, trailer, p.joint.fold);
		}
	}
}
