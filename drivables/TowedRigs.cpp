#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/HavokUnits.h"
#include "drivables/CoreState.h"
#include "drivables/TowedRigs.h"
#include "drivables/Trailer.h"
#include "drivables/TowJoint.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficOwnership.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/VehicleAccess.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/HudApi.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneQueries.h"
#include "drivables/ParachuteAccess.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/ParkedDiscovery.h"
#include "drivables/ReferenceLifetimeApi.h"
#include "drivables/VehicleDelivery.h"
#include "drivables/VehicleProfiles.h"
#include "src/RouteAccess.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace Drivables::TowedRigs {
	//s a rig may take to be laid out before it is left uncoupled
	constexpr float kLayWait = 10.0f;
	//the trailer's coupler stands within this of the hitch, level, once laid out, far inside the relatch slack
	constexpr float kLayTolerance = 12.0f;
	//a tug or trailer whose hitch or coupler moved less than this over a frame stands still
	constexpr float kLayStill = 1.0f;
	constexpr UInt32 kLayTries = 3;
	//the steepest nose-up or nose-down a laid trailer takes, the seated hull's own limit
	constexpr float kLaySteepest = 0.6f;
	//the debug rig's trailer ends this far ahead of the player
	constexpr float kPlayerClear = 300.0f;
	constexpr float kTugSearch = 600.0f;
	//the debug rig's trailer stands clear within this of the hitch, or there is no room for it
	constexpr float kTrailerSlack = 40.0f;
	//the debug couple looks this far round the trailer for a tug
	constexpr float kHitchSearch = 2000.0f;

	enum class Stage : UInt8 {
		Settle, //the tug's hull configured and its hitch still, the trailer's hull configured
		Lay, //the trailer moved onto the hitch, waiting for its coupler to stand still
	};

	struct Pending {
		UInt32 tug = 0, tugBase = 0, trailer = 0, trailerBase = 0;
		float age = 0;
		Stage stage = Stage::Settle;
		UInt32 tries = 0, still = 0;
		TowJoint::Vec last;
		bool announce = false; //a console rig says on screen when it cannot be laid out
	};

	static std::vector<Pending> s_pending;

	static const Config* Profile(UInt32 base)
	{
		return base ? ProfileForForm(base) : nullptr;
	}

	bool Fits(UInt32 tugBase, UInt32 trailerBase)
	{
		const Config* tug = Profile(tugBase);
		const Config* trailer = Profile(trailerBase);
		return tug && trailer && Fits(tug->towHitch, tug->livingMount, trailer->trailer, trailer->trailerShafts);
	}

	float Reach(UInt32 tugBase, UInt32 trailerBase)
	{
		const Config* tug = Profile(tugBase);
		const Config* trailer = Profile(trailerBase);
		TESForm* form = trailerBase ? LookupForm(trailerBase) : nullptr;
		if (!tug || !trailer || !form) return 0;
		return Reach(tug->hitchX, trailer->trailerCouplerX, VehicleDelivery::FootprintRadius(form));
	}

	static void Members(UInt32 poolID, std::vector<UInt32>& out)
	{
		TESForm* form = poolID ? LookupForm(poolID) : nullptr;
		if (!form) return;
		if (form->typeID != kFormType_BGSListForm) {
			out.push_back(poolID);
			return;
		}
		for (auto it = static_cast<BGSListForm*>(form)->list.Begin(); it; ++it)
			if (TESForm* member = it.Get()) out.push_back(member->refID);
	}

	UInt32 TrailerFor(UInt32 tugBase, UInt32 trailersPool)
	{
		std::vector<UInt32> trailers, fit;
		Members(trailersPool, trailers);
		for (UInt32 trailer : trailers)
			if (Fits(tugBase, trailer)) fit.push_back(trailer);
		return fit.empty() ? 0 : fit[static_cast<size_t>(rand()) % fit.size()];
	}

	UInt32 TrailerClass(UInt32 trailerBase)
	{
		return RouteAccess::VehicleClass(trailerBase);
	}

	RouteAccess::Pool Tugs(const RouteAccess::Pool& pool, UInt32 trailersPool)
	{
		RouteAccess::Pool out;
		out.shares = pool.shares;
		std::vector<UInt32> trailers;
		Members(trailersPool, trailers);
		for (UInt32 tug : pool.forms) {
			UInt32 classes = 0;
			for (UInt32 trailer : trailers)
				if (Fits(tug, trailer)) classes |= TrailerClass(trailer);
			if (!classes) continue;
			out.forms.push_back(tug);
			out.classes |= RouteAccess::VehicleClass(tug) | classes;
		}
		return out;
	}

	//pairs the two at once so the tug holds still and nothing else takes the trailer, the layout lays it on the hitch
	static bool Lay(TESObjectREFR* tug, TESObjectREFR* trailer, bool announce)
	{
		if (!Trailer::Couple(tug->refID, trailer->refID, 0, false, true)) return false;
		Pending p;
		p.tug = tug->refID;
		p.tugBase = tug->baseForm->refID;
		p.trailer = trailer->refID;
		p.trailerBase = trailer->baseForm->refID;
		p.announce = announce;
		s_pending.push_back(p);
		return true;
	}

	void Discard(UInt32 trailer)
	{
		TESForm* form = trailer ? LookupForm(trailer) : nullptr;
		if (!form || !form->GetIsReference()) return;
		OneBody::ForgetHull(trailer);
		SafeDeleteSpawnedRef((TESObjectREFR*)form);
		ForgetVehicleRef(trailer);
	}

	UInt32 Attach(TESObjectREFR* tug, TESForm* trailerBase, float heading, Actor* owner)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		const Config* tc = tug ? ProfileForVehicle(tug) : nullptr;
		const Config* rc = trailerBase ? Profile(trailerBase->refID) : nullptr;
		if (!pc || !tc || !rc || !tug->baseForm || !Fits(tug->baseForm->refID, trailerBase->refID)) {
			Log("rigs: %08X cannot draw %08X", tug ? tug->refID : 0, trailerBase ? trailerBase->refID : 0);
			return 0;
		}
		float back = Offset(tc->hitchX, rc->trailerCouplerX);
		NiVector3 at = tug->position;
		at.x += sinf(heading) * back;
		at.y += cosf(heading) * back;
		if (!Traffic::GroundSnap(at, tug->position.z)) {
			Log("rigs: no ground behind %08X for %08X at %.0f/%.0f", tug->refID, trailerBase->refID, at.x, at.y);
			return 0;
		}
		UInt32 world = SpawnedActorWorld();
		TESObjectREFR* trailer = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(
			pc, trailerBase, 1, 0, 0, 0);
		if (!trailer) {
			Log("rigs: trailer spawn failed for %08X", trailerBase->refID);
			return 0;
		}
		UInt32 id = trailer->refID;
		Traffic::ForgetRecycledID(id);
		RetainForRetirement(trailer);
		MoveToRefRaw(trailer, pc, at.x - pc->position.x, at.y - pc->position.y, at.z - pc->position.z);
		if (world != SpawnedActorWorld() || trailer->IsDeleted() || !OneBody::EnsureHull(trailer)) {
			Log("rigs: trailer %08X is not a hull, discarded", id);
			OneBody::ForgetHull(id);
			SafeDeleteSpawnedRef(trailer);
			ForgetVehicleRef(id);
			return 0;
		}
		SetAngleZ(trailer, 0, 0, heading - 1.5707963f);
		at.z = VehicleDelivery::RestZ(trailerBase, *rc, at.z, trailer);
		OneBody::Relocate(trailer, at, heading);
		NoteSeenVehicle(id);
		if (owner) TrafficOwnership::Assign(trailer, owner);
		if (!Lay(tug, trailer, false)) {
			Discard(id);
			return 0;
		}
		Log("rigs: %08X placed %.0f behind %08X at %.0f/%.0f/%.0f, owner %08X, laid on the hitch once both stand ready", id, -back,
			tug->refID, at.x, at.y, at.z, owner ? owner->refID : 0);
		return id;
	}

	//the nearest hull within reach of the trailer whose hitch it fits
	static TESObjectREFR* NearestTug(TESObjectREFR* trailer)
	{
		constexpr UInt32 kBatch = 64;
		UInt32 refs[kBatch];
		TESObjectREFR* best = nullptr;
		float bestDist = kHitchSearch;
		for (UInt32 after = 0;;) {
			UInt32 count = OneBody::CopyHullRefsAfter(after, refs, kBatch, false);
			for (UInt32 i = 0; i < count; i++) {
				TESForm* form = refs[i] != trailer->refID ? LookupForm(refs[i]) : nullptr;
				TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
				if (!ref || !ref->baseForm || ref->IsDeleted() || Trailer::IsHitched(ref->refID)
					|| !Fits(ref->baseForm->refID, trailer->baseForm->refID)) continue;
				float dist = std::hypot(ref->position.x - trailer->position.x, ref->position.y - trailer->position.y);
				if (dist < bestDist) {
					bestDist = dist;
					best = ref;
				}
			}
			if (count < kBatch) break;
			after = refs[count - 1];
		}
		return best;
	}

	UInt32 Hitch(TESObjectREFR* trailer, TESObjectREFR* tug, const char** error)
	{
		const char* ignored = nullptr;
		if (!error) error = &ignored;
		*error = nullptr;
		const Config* rc = trailer ? ProfileForVehicle(trailer) : nullptr;
		if (!rc || !rc->trailer || !trailer->baseForm) *error = "Select a trailer or cart in the console first.";
		else if (Trailer::IsHitched(trailer->refID)) *error = "That trailer is hitched already.";
		else if (!tug && !(tug = NearestTug(trailer))) *error = "No vehicle with a hitch it fits nearby, name one: DrvCoupleTrailer <tug ref>.";
		else if (!tug->baseForm || !Fits(tug->baseForm->refID, trailer->baseForm->refID))
			*error = rc->trailerShafts ? "A cart's shafts need a mount." : "A trailer's lunette needs a hitched vehicle.";
		else if (Trailer::IsHitched(tug->refID)) *error = "That vehicle tows a trailer already.";
		if (*error) return 0;
		if (!Lay(tug, trailer, true)) {
			*error = "The trailer could not be paired with the vehicle.";
			return 0;
		}
		Log("rigs: %08X goes onto the hitch of %08X once both stand ready", trailer->refID, tug->refID);
		return tug->refID;
	}

	UInt32 SpawnRig(TESForm* tugBase, TESForm* trailerBase, TESForm* driverBase, const char** error)
	{
		const char* ignored = nullptr;
		if (!error) error = &ignored;
		*error = nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		Config* tc = tugBase ? ProfileForForm(tugBase->refID) : nullptr;
		Config* rc = trailerBase ? ProfileForForm(trailerBase->refID) : nullptr;
		if (!pc || !pc->parentCell) *error = "No player cell.";
		else if (!tc || !rc) *error = "DrvSpawnRig takes a vehicle and a trailer, e.g. DrvSpawnRig DrvOldRustyCar DrvTrailerM8A1.";
		else if (!rc->trailer) *error = "The second base is not a trailer.";
		else if (!tc->towHitch) *error = "The first base has no tow hitch.";
		else if (rc->trailerShafts && !tc->livingMount) *error = "A cart's shafts need a mount.";
		else if (!rc->trailerShafts && tc->livingMount) *error = "A trailer's lunette needs a hitched vehicle, not a mount.";
		if (*error) return 0;
		float heading = pc->rotation.z;
		float lead = kPlayerClear + Reach(tugBase->refID, trailerBase->refID);
		NiVector3 at = pc->position;
		at.x += sinf(heading) * lead;
		at.y += cosf(heading) * lead;
		float pitch = 0, roll = 0, plane = 0;
		if (!VehicleDelivery::ClearGround(pc, tugBase, *tc, at, heading, kTugSearch, lead - 1.0f, &pitch, &roll, &plane)) {
			*error = "No clear ground ahead for the rig.";
			return 0;
		}
		float back = Offset(tc->hitchX, rc->trailerCouplerX);
		NiVector3 spot = at;
		spot.x += sinf(heading) * back;
		spot.y += cosf(heading) * back;
		NiVector3 room = spot;
		if (!VehicleDelivery::ClearGround(pc, trailerBase, *rc, room, heading, kTrailerSlack, 0)
			|| std::hypot(room.x - spot.x, room.y - spot.y) > kTrailerSlack) {
			*error = "No room behind the vehicle for the trailer.";
			return 0;
		}
		UInt32 id = SpawnVehicle(tugBase->refID, pc);
		TESForm* form = id ? LookupForm(id) : nullptr;
		TESObjectREFR* tug = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (!tug) {
			*error = "The vehicle did not spawn.";
			return 0;
		}
		//a horse faces the rig's heading and is held there from the next frame, the layout reads it as it then stands
		if (IsLivingMountActor(tug)) {
			MoveToRefRaw(tug, pc, at.x - pc->position.x, at.y - pc->position.y, plane - pc->position.z);
			SetAngleZ(tug, 0, 0, heading);
		} else {
			at.z = VehicleDelivery::RestZ(tugBase, *tc, plane, tug);
			OneBody::Relocate(tug, at, heading, pitch, roll);
		}
		UInt32 trailer = Attach(tug, trailerBase, heading, nullptr);
		if (!trailer) {
			*error = "The trailer could not be placed.";
			OneBody::ForgetHull(id);
			SafeDeleteSpawnedRef(tug);
			ForgetVehicleRef(id);
			return 0;
		}
		for (Pending& p : s_pending)
			if (p.trailer == trailer) p.announce = true;
		Log("rigs: debug rig %08X from %08X drawing %08X at %.0f/%.0f heading %.2f", id, tugBase->refID, trailerBase->refID, at.x, at.y,
			heading);
		//the driver waits in its queue until the rig is laid out, the same as a traffic ride
		if (driverBase) {
			const char* refusal = nullptr;
			UInt32 driver = AddDriver(tug, driverBase, &refusal);
			if (driver) Log("rigs: debug rig %08X driven by %08X from %08X", id, driver, driverBase->refID);
			else {
				Log("rigs: debug rig %08X has no driver, %s", id, refusal ? refusal : "no reason");
				CornerMessage(refusal ? refusal : "The driver could not take the rig.");
			}
		}
		return id;
	}

	void Leave(UInt32 trailer, UInt32 tug, UInt8 kind)
	{
		//a ref id the ride once held may have been freed and reused, only a trailer is ever left
		TESForm* form = trailer ? LookupForm(trailer) : nullptr;
		const Config* profile = form && form->GetIsReference() ? ProfileForVehicle((TESObjectREFR*)form) : nullptr;
		if (!profile || !profile->trailer || VehicleAccess::IsRetained(trailer)) return;
		if (Trailer::TrailerOf(tug) == trailer && VehicleAccess::IsRetained(tug)) {
			Log("rigs: %08X goes with %08X, the player's now", trailer, tug);
			return;
		}
		TrafficLeftovers::Add(trailer, (TrafficLeftovers::Kind)kind, true, tug);
	}

	static bool Present(UInt32 refID, UInt32 base)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference()) return false;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		return !ref->IsDeleted() && !ref->GetDisabled() && ref->baseForm && ref->baseForm->refID == base;
	}

	//the hitch of a standing tug, false while its hull is not configured or it does not resolve
	static bool HitchOf(const Pending& p, TowJoint::Body& tug, TowJoint::Vec& hitch)
	{
		if (OneBody::IsHull(p.tug) && !OneBody::ReadyForDrive(p.tug)) return false;
		if (!TowJoint::ResolveTug(p.tug, tug, Trailer::MountTrackFor(p.tug)) || !tug.profile) return false;
		hitch = tug.pose.Point(TowJoint::HitchLocal(*tug.profile));
		return true;
	}

	static void Fail(const Pending& p, const char* why)
	{
		Log("rigs: %08X not laid on the hitch of %08X after %.1f s, %s, left uncoupled", p.trailer, p.tug, p.age, why);
		if (p.announce) CornerMessage("The trailer would not sit on the hitch, the log says why.");
		Trailer::Uncouple(p.tug, "layout failed");
	}

	//true while the rig waits or lays, false once it is laid or given up
	static bool Advance(Pending& p, float dt)
	{
		p.age += dt;
		if (!Present(p.tug, p.tugBase) || !Present(p.trailer, p.trailerBase) || Trailer::TrailerOf(p.tug) != p.trailer
			|| !Trailer::Laying(p.tug)) {
			Log("rigs: %08X no longer lays onto %08X", p.trailer, p.tug);
			return false;
		}
		if (p.age > kLayWait) {
			Fail(p, p.stage == Stage::Settle ? "the tug or trailer never stood ready" : "the trailer never stood still");
			return false;
		}
		TowJoint::Body tug, trailer;
		TowJoint::Vec hitch;
		if (!HitchOf(p, tug, hitch) || !OneBody::ReadyForDrive(p.trailer) || !TowJoint::Resolve(p.trailer, trailer) || !trailer.profile) {
			p.still = 0;
			return true;
		}
		TowJoint::Vec moving = p.stage == Stage::Settle ? hitch : trailer.pose.Point(TowJoint::CouplerLocal(*trailer.profile));
		bool still = TowJoint::Length(TowJoint::Sub(moving, p.last)) < kLayStill;
		p.last = moving;
		p.still = still ? p.still + 1 : 0;
		if (p.still < 2) return true;
		if (p.stage == Stage::Lay) {
			float level = 0, height = 0;
			TowJoint::HitchGap(tug.pose, TowJoint::HitchLocal(*tug.profile), trailer.pose, TowJoint::CouplerLocal(*trailer.profile), level,
				height);
			if (level <= kLayTolerance && std::fabs(height) <= kLayTolerance) {
				Trailer::Laid(p.tug);
				Log("rigs: %08X laid on the hitch of %08X, gap %.1f level %.1f high, after %.2f s and %u tries", p.trailer, p.tug, level,
					height, p.age, p.tries);
				return false;
			}
			Log("rigs: %08X stands %.1f level %.1f high from the hitch of %08X, laid again", p.trailer, level, height, p.tug);
			if (p.tries >= kLayTries) {
				Fail(p, "its coupler would not stay on the hitch");
				return false;
			}
		}
		TESObjectREFR* ref = trailer.ref;
		const Config& rc = *trailer.profile;
		UInt32 filter = VehicleFilterInfo(ref, 37);
		GroundProbePolicy policy;
		policy.above = kLayProbeAbove;
		policy.below = kLayProbeBelow;
		GroundContactTrace ray;
		bool hit = false;
		float ground = 0;
		//the probe skips the trailer and its tug, a horse stands over the shafts
		auto datumZ = [&](float x, float y, float z, float& out) {
			ray = GroundContactTrace();
			hit = ProbeGroundSelected(x, y, z, filter, &ground, nullptr, nullptr, ref, tug.ref, nullptr, nullptr, nullptr, &ray, &policy)
				&& std::isfinite(ground);
			if (!hit) return false;
			out = VehicleDelivery::RestZ(ref->baseForm, rc, ground, ref);
			return std::isfinite(out);
		};
		TowJoint::Vec origin;
		float heading = 0, pitch = 0;
		TowJoint::LayTrace trace;
		if (!TowJoint::LayBehind(tug.pose, TowJoint::HitchLocal(*tug.profile), TowJoint::CouplerLocal(rc), kLaySteepest, datumZ, origin, heading,
				pitch, &trace)) {
			char why[384];
			snprintf(why, sizeof why,
				"%s: hitch %.0f/%.0f/%.0f forward level %.3f, step %d probe at %.0f/%.0f from %.0f (%.0f above, %.0f below) hit %d ground %.0f"
				" ray %.0f to %.0f owner %08X busy %d budget %d invalid %d, datum z %.0f lift %.3f pitch %.3f of %.2f",
				TowJoint::Name(trace.refusal), trace.hitch.x, trace.hitch.y, trace.hitch.z, trace.flat, trace.step, origin.x, origin.y, trace.probeZ,
				kLayProbeAbove, kLayProbeBelow, hit ? 1 : 0, ground, ray.rayFromZ, ray.rayToZ, ray.ownerRefID, ray.busy ? 1 : 0, ray.budget ? 1 : 0,
				ray.invalid ? 1 : 0, origin.z, trace.lift, trace.pitch, kLaySteepest);
			Fail(p, why);
			return false;
		}
		NiVector3 at(origin.x, origin.y, origin.z);
		SetAngleZ(ref, 0, 0, heading - 1.5707963f);
		OneBody::Relocate(ref, at, heading, pitch, 0);
		p.tries++;
		p.stage = Stage::Lay;
		p.still = 0;
		p.last = {};
		Log("rigs: %08X laid behind the hitch of %08X at %.0f/%.0f/%.0f heading %.2f pitch %.3f, try %u", p.trailer, p.tug, at.x, at.y, at.z,
			heading, pitch, p.tries);
		return true;
	}

	void Update(float dt)
	{
		for (size_t i = 0; i < s_pending.size();) {
			Pending p = s_pending[i];
			bool keep = Advance(p, dt);
			//laying a trailer may reach code that adds or removes rigs, the entry is found again by its trailer
			for (i = 0; i < s_pending.size() && s_pending[i].trailer != p.trailer; i++) {}
			if (i == s_pending.size()) continue;
			if (keep) s_pending[i++] = p;
			else s_pending.erase(s_pending.begin() + i);
		}
	}

	void Reset()
	{
		s_pending.clear();
	}
}
