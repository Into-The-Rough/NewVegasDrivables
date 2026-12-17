#include "audio/ContextActionAudio.h"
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
#include "drivables/Trailer.h"
#include "drivables/TrailerHitching.h"
#include "drivables/TowJoint.h"
#include "drivables/VehicleAccess.h"
#include "drivables/OneBody.h"
#include "drivables/HudApi.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/MountNoun.h"
#include "drivables/RideControls.h"
#include "drivables/RideApi.h"
#include "drivables/HorseOwnership.h"
#include "dynamics/HavokBody.h"
#include <cmath>
#include <map>

namespace Drivables::TrailerHitching {
	using TowJoint::Body;
	using TowJoint::Vec;

	constexpr float kScanRadius = 1500.0f;
	constexpr float kHintRadius = 1400.0f;
	constexpr float kHintReset = 2000.0f;
	constexpr float kHitchShowRadius = 350.0f;
	constexpr float kDetachHold = 0.6f;

	static std::map<UInt32, UInt32> s_rearm;
	static UInt32 s_hintedTrailer = 0;
	static UInt32 s_refusedTrailer = 0;
	static float s_scanLog = 0;
	static float s_holdDetach = 0;

	void NoteReleased(UInt32 trailerRefID, UInt32 tugRefID)
	{
		s_rearm[trailerRefID] = tugRefID;
	}

	void Forget(UInt32 refID)
	{
		s_rearm.erase(refID);
		if (s_hintedTrailer == refID) s_hintedTrailer = 0;
		if (s_refusedTrailer == refID) s_refusedTrailer = 0;
	}

	void Reset()
	{
		s_rearm.clear();
		s_hintedTrailer = 0;
		s_refusedTrailer = 0;
		s_holdDetach = 0;
	}

	static void Latch(const Body& tug, Body& trailer, float dist, float angle, float closing)
	{
		Log("trailer: catch %08X dist %.1f angle %.1f closing %.2f -> latch", trailer.ref->refID, dist, angle, closing);
		if (!Trailer::Couple(tug.ref->refID, trailer.ref->refID, closing, false)) return;
		s_holdDetach = 0;
		s_hintedTrailer = 0;
		TowJoint::PlayClunk(trailer);
		CornerMessage(trailer.profile && trailer.profile->trailerShafts ? "Cart harnessed." : "Trailer hitched.");
		if (tug.ref->refID == GetPlayerVehicle()) VehicleAccess::Mounted(trailer.ref->refID);
	}

	static void ScanForTrailer(Body& tug, float dt)
	{
		const Config& g = s_cfgGlobal;
		constexpr UInt32 kBatch = 64;
		UInt32 refs[kBatch];
		Body best;
		float bestDist = kScanRadius;
		UInt32 candidates = 0, hulls = 0;
		Vec hitch = tug.pose.Point(TowJoint::HitchLocal(*tug.profile));
		//the registry outgrows one batch, the cart sorts after every plugin-placed hull
		for (UInt32 after = 0;;) {
			UInt32 count = OneBody::CopyHullRefsAfter(after, refs, kBatch, false);
			hulls += count;
			for (UInt32 i = 0; i < count; i++) {
				//a trailer behind another tug has its coupler taken
				if (refs[i] == tug.ref->refID || Trailer::IsHitched(refs[i])) continue;
				Body candidate;
				if (!TowJoint::Resolve(refs[i], candidate) || !candidate.profile || !candidate.profile->trailer) continue;
				//shafts take a draught animal, a lunette takes a tow ball
				if (candidate.profile->trailerShafts != tug.mount) continue;
				float dist = TowJoint::Length(TowJoint::Sub(hitch, candidate.pose.Point(TowJoint::CouplerLocal(*candidate.profile))));
				auto rearm = s_rearm.find(refs[i]);
				if (rearm != s_rearm.end()) {
					if (dist < candidate.profile->trailerCatch * 2.0f) continue;
					Log("trailer: %08X back in reach of %08X at %.0f", refs[i], tug.ref->refID, dist);
					s_rearm.erase(rearm);
				}
				candidates++;
				if (dist < bestDist) {
					bestDist = dist;
					best = candidate;
				}
			}
			if (count < kBatch) break;
			after = refs[count - 1];
		}
		if (!best.ref) {
			s_hintedTrailer = s_refusedTrailer = 0;
			Trailer::ShowHitch(tug, false);
			s_scanLog -= dt;
			if (g.trailerLog >= 1 && s_scanLog <= 0) {
				s_scanLog = 10.0f;
				Log("trailer: scan tug %08X %s hulls %u, no trailer within %.0f", tug.ref->refID, tug.mount ? "mount" : "hull", hulls, kScanRadius);
			}
			return;
		}
		//shafts take a horse of the stable, the wheel that unharnesses a cart opens for no other
		bool stranger = tug.mount && !HorseOwnership::IsStabled(tug.ref->refID);
		Trailer::ShowHitch(tug, !stranger && bestDist < kHitchShowRadius);
		Vec coupler = best.pose.Point(TowJoint::CouplerLocal(*best.profile));
		Vec offset = TowJoint::Sub(hitch, coupler);
		float horizontal = sqrtf(offset.x * offset.x + offset.y * offset.y), vertical = fabsf(offset.z);
		//the trailer's axle sits behind the hitch along the tug, whatever side the coupler reaches to
		Vec toAxle = TowJoint::Sub(best.pose.origin, hitch);
		float behind = TowJoint::Dot(toAxle, tug.pose.Axis(0));
		float lateral = TowJoint::Dot(toAxle, tug.pose.Axis(1));
		float angle = fabsf(TowJoint::Yaw(tug.pose.Axis(0), best.pose.Axis(0))) * TowJoint::kDegrees;
		Vec couplerVel = TowJoint::PointVelocity(best, coupler, TowJoint::CentreLocal(*best.profile));
		float closing = TowJoint::Length(TowJoint::Sub(tug.velocity, couplerVel)) / HavokBody::kMetresToGame;
		s_scanLog -= dt;
		if (g.trailerLog >= 2 || (g.trailerLog >= 1 && s_scanLog <= 0)) {
			s_scanLog = 1.0f;
			Log("trailer: scan tug %08X %s hitch %.0f/%.0f/%.0f candidates %u nearest %08X coupler dist %.1f flat %.1f drop %.1f axle behind %.0f lateral %.0f angle %.1f closing %.2f tug %.2f motion %u",
				tug.ref->refID, tug.mount ? "mount" : "hull", hitch.x, hitch.y, hitch.z, candidates, best.ref->refID, bestDist, horizontal, offset.z, -behind, lateral, angle,
				closing, TowJoint::Length(tug.velocity) / HavokBody::kMetresToGame, best.body->motion.type);
		}
		if (stranger) {
			s_hintedTrailer = 0;
			//told once as it backs up to the poles, again after it has ridden clear
			if (behind < 0 && bestDist < kHitchShowRadius && s_refusedTrailer != best.ref->refID) {
				s_refusedTrailer = best.ref->refID;
				char refusal[96];
				CornerMessage(MountNoun::Expand("Only a {mount} from your stable will take a cart.", MountNounOf(tug.ref), refusal));
				Log("trailer: cart %08X refused, mount %08X is in no stable", best.ref->refID, tug.ref->refID);
			}
			if (bestDist > kHintRadius) s_refusedTrailer = 0;
			return;
		}
		s_refusedTrailer = 0;
		//the hint lives while the trailer is behind the tug and in reach, wider once shown
		bool inReach = behind < 0 && bestDist < (s_hintedTrailer == best.ref->refID ? kHintReset : kHintRadius);
		if (inReach && s_hintedTrailer != best.ref->refID) {
			s_hintedTrailer = best.ref->refID;
			Log("trailer: hint %08X at %.0f", best.ref->refID, bestDist);
		}
		if (!inReach && s_hintedTrailer == best.ref->refID) s_hintedTrailer = 0;
		//a lunette slides over the ball at whatever height the tongue rests at, the joint lifts it
		//the trailer's own profile owns its coupling, unset keys inherit the global section
		const Config& tc = *best.profile;
		if (horizontal < tc.trailerCatch && vertical < tc.trailerCatchHeight && angle < tc.trailerCatchAngle
			&& closing < tc.trailerCatchSpeed && behind < 0)
			Latch(tug, best, horizontal, angle, closing);
	}

	static void UpdateDriving(TESObjectREFR* vehicle, float dt)
	{
		if (!s_cfgGlobal.trailers || !vehicle || !std::isfinite(dt) || dt <= 0) return;
		TowJoint::MountTrack& track = Trailer::MountTrackFor(vehicle->refID);
		if (IsLivingMountActor(vehicle)) TowJoint::TrackMount(track, vehicle, dt);
		Body tug;
		if (!TowJoint::ResolveTug(vehicle->refID, tug, track) || !tug.profile || !tug.profile->towHitch) return;
		if (!Trailer::TrailerOf(vehicle->refID)) {
			ScanForTrailer(tug, dt);
			return;
		}
		s_hintedTrailer = 0;
		Body trailer;
		if (!Trailer::Engage(tug, trailer, dt)) return;
		//a pair the player drives off with is theirs the way a hitched trailer is, theft when it had an owner
		if (vehicle->refID == GetPlayerVehicle() && !VehicleAccess::IsRetained(trailer.ref->refID)) VehicleAccess::Mounted(trailer.ref->refID);
		float speed = TowJoint::Length(tug.velocity) / HavokBody::kMetresToGame;
		//the jump control has no job on a stopped car, holding it drops the trailer, a
		//living mount answers it from a standstill so the command wheel drops a cart
		if (!tug.profile->livingMount && RideControls::Held(RideControls::Action::Jump) && speed < 1.0f) {
			s_holdDetach += dt;
			if (s_holdDetach >= kDetachHold) {
				TowJoint::PlayClunk(trailer);
				CornerMessage(trailer.profile->trailerShafts ? "Cart unharnessed." : "Trailer unhitched.");
				Trailer::Uncouple(vehicle->refID, "jump hold");
				return;
			}
		} else s_holdDetach = 0;
		Trailer::Pull(tug, trailer, dt, fmaxf(s_actions.brake, s_actions.handbrake));
	}

	static bool NearTrailer()
	{
		return s_hintedTrailer != 0 && !Trailer::IsHitched(s_hintedTrailer);
	}

	static bool Unhitch(UInt32 tugRefID)
	{
		UInt32 trailerID = Trailer::TrailerOf(tugRefID);
		if (!trailerID) return false;
		Body trailer;
		bool resolved = TowJoint::Resolve(trailerID, trailer);
		bool cart = resolved && trailer.profile && trailer.profile->trailerShafts;
		Trailer::Uncouple(tugRefID, "command wheel");
		if (resolved) ContextActionAudio::Play(trailerID, cart ? ContextActionAudio::Cue::Cart : ContextActionAudio::Cue::Trailer);
		CornerMessage(cart ? "Cart unharnessed." : "Trailer unhitched.");
		return true;
	}
}

namespace Drivables::Trailer {
	void UpdateDriving(TESObjectREFR* vehicle, float dt) { TrailerHitching::UpdateDriving(vehicle, dt); }

	void OnRideEnd() { HideIdleHitches(); }

	bool NearTrailer() { return TrailerHitching::NearTrailer(); }

	bool Unhitch(UInt32 tugRefID) { return TrailerHitching::Unhitch(tugRefID); }
}
