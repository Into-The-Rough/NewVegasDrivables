#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameForms.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "audio/CueApi.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/DeckGrindRuntime.h"
#include "drivables/DeckAir.h"
#include "drivables/Racing.h"
#include "drivables/Log.h"
#include "dynamics/DeckGrind.h"
#include "dynamics/DeckTricks.h"
#include "drivables/Hints.h"
#include "src/BuildMode.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace Drivables::DeckGrindRuntime {
	struct Loaded {
		DeckGrind::RailSet set;
		UInt32 world = 0;
	};

	static std::vector<Loaded> s_sets;
	static bool s_loaded = false;
	static UInt32 s_world = 0xFFFFFFFF;
	static int s_set = -1;
	static DeckGrind::State s_state;
	static int s_across = 0;
	static bool s_near = false;
	static float s_clearance = 0, s_drawn = 0;
	static float s_trace = 0;
	constexpr float kLandVolume = 0.9f;

	static void Load()
	{
		s_loaded = true;
		s_sets.clear();
		WIN32_FIND_DATAA found;
		HANDLE search = FindFirstFileA("Data\\config\\drivables\\grinds\\*.txt", &found);
		if (search == INVALID_HANDLE_VALUE) {
			Log("deck grind: no rail files");
			return;
		}
		do {
			std::string path = std::string("Data\\config\\drivables\\grinds\\") + found.cFileName;
			FILE* file = nullptr;
			if (fopen_s(&file, path.c_str(), "rb") || !file) continue;
			std::string text;
			char chunk[4096];
			size_t read;
			while ((read = fread(chunk, 1, sizeof(chunk), file)) > 0) text.append(chunk, read);
			fclose(file);
			s_sets.emplace_back();
			Loaded& entry = s_sets.back();
			char error[96] = {};
			unsigned rejects = 0;
			bool parsed = DeckGrind::Parse(text.c_str(), entry.set, error, sizeof(error), [&](unsigned line, const char* why) {
				rejects++;
				Log("deck grind: %s line %u rejected, %s", found.cFileName, line, why);
			});
			if (!parsed) {
				Log("deck grind: %s rejected, %s", found.cFileName, error);
				s_sets.pop_back();
				continue;
			}
			entry.world = Racing::ResolveForm(entry.set.plugin, entry.set.world);
			if (!entry.world) {
				Log("deck grind: %s skipped, %s is not loaded", found.cFileName, entry.set.plugin);
				s_sets.pop_back();
				continue;
			}
			Log("deck grind: %s world %08X, %u rails, %u rejected", found.cFileName, entry.world, entry.set.count, rejects);
		} while (FindNextFileA(search, &found));
		FindClose(search);
	}

	static const DeckGrind::Rail* CurrentRail()
	{
		if (s_set < 0 || s_set >= (int)s_sets.size()) return nullptr;
		const DeckGrind::RailSet& set = s_sets[s_set].set;
		return s_state.grind.rail < set.count ? &set.rails[s_state.grind.rail] : nullptr;
	}

	static void Report(DeckGrind::Exit exit)
	{
		const DeckGrind::Grind& g = s_state.grind;
		const DeckGrind::Rail* rail = CurrentRail();
		Log("deck grind: exit %s off %s after %.2fs, %.0f units, %.1f m/s, %u handovers", DeckGrind::ExitName(exit),
			rail ? rail->name : "?", g.seconds, g.distance, g.speed, g.handovers);
	}

	static void Ended(DeckGrind::Exit exit)
	{
		Report(exit);
		if (exit == DeckGrind::Exit::End) PlayAttachedVehicleSound(s_cfg.sndGrindExit, kLandVolume);
	}

	static void Leave(DeckGrind::Exit exit)
	{
		if (!s_state.grind.active) return;
		DeckGrind::Finish(s_state);
		Ended(exit);
	}

	static bool Eligible(float dt)
	{
		return s_driving && !s_aiDriving && s_cfg.deckPropulsion && HkActive()
			&& !s_cur->passiveMotion && !s_mountPhase && !s_cur->flightAuthority && !s_rollover && !s_hkRollover.active
			&& !s_impactBailoutPending && !s_balanceBailoutPending && s_hkRef && s_hkRef->parentCell && std::isfinite(dt) && dt > 0;
	}

	static void Hold(hkpRigidBody* body, const DeckGrind::Rail& rail, const DeckGrind::Probe& at, DeckGrind::Vec nose,
		DeckGrind::Vec left, DeckGrind::Vec up, float dt)
	{
		const DeckGrind::Grind& g = s_state.grind;
		DeckGrind::Vec velocity = DeckGrind::HoldVelocity(rail, g, at, dt);
		const hkVector4& angular = body->motion.angVelocity;
		DeckGrind::Vec spin = DeckGrind::HoldSpin(rail, g.kind, nose, left, up, {angular.x, angular.y, angular.z}, dt);
		float pub = kHavokPerGameVel * 70.0f * s_hkImpScale;
		hkVector4 linear(velocity.x * pub, velocity.y * pub, velocity.z * pub, 0);
		hkVector4 turn(spin.x, spin.y, spin.z, 0);
		body->motion.SetLinearVelocity(&linear);
		body->motion.SetAngularVelocity(&turn);
		//the written velocity is this frame's command, not a ground kick or free fall to measure
		s_fVertVel = velocity.z;
		s_hkPrevVzRaw = linear.z;
		s_hkPrevVzValid = true;
		s_hkImpulsedThisFrame = true;
		s_hkPrevCmdValid = false;
		if constexpr (Drivables::BuildMode::Developer) {
			s_trace += dt;
			if (s_trace >= 1.0f) {
				s_trace = 0;
				Log("deck grind: %s on %s at %.0f of %.0f units, %.2f m/s, %.1f units off the line, %+.1f over it, spin %.2f/%.2f/%.2f",
					DeckGrind::KindName(g.kind), rail.name, g.along, rail.length, g.speed, at.offset, at.height,
					spin.x, spin.y, spin.z);
			}
		}
	}

	bool Update(float dt)
	{
		using namespace DeckGrind;
		//other banks step through here between the player's frames
		if (s_cur != &s_playerSession) return false;
		if (!Eligible(dt)) {
			s_near = false;
			Leave(Exit::Interrupted);
			return false;
		}
		if (!s_loaded) Load();
		TESWorldSpace* worldspace = s_hkRef->parentCell->worldSpace;
		UInt32 world = worldspace ? worldspace->refID : 0;
		if (world != s_world) {
			Leave(Exit::Interrupted);
			s_state = State();
			s_world = world;
			s_set = -1;
			for (unsigned i = 0; i < s_sets.size(); i++)
				if (world && s_sets[i].world == world) s_set = (int)i;
		}
		if (s_set < 0) {
			s_near = false;
			return false;
		}
		const RailSet& rails = s_sets[s_set].set;
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		const auto& rotation = body->motion.motionState.transform.rotation;
		//columns are the nose, the left side and the deck's up
		Vec nose{rotation.cr[0][0], rotation.cr[0][1], rotation.cr[0][2]};
		Vec left{rotation.cr[1][0], rotation.cr[1][1], rotation.cr[1][2]};
		Vec up{rotation.cr[2][0], rotation.cr[2][1], rotation.cr[2][2]};
		//the hull's floor is its origin plane, the ride height stands it over where the wheels meet what they roll on
		float ride = std::isfinite(s_cur->roadSupport.rideRest) ? s_cur->roadSupport.rideRest : 0;
		Vec contact{s_hkRef->position.x, s_hkRef->position.y, s_hkRef->position.z - ride};
		Vec velocity{s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fVertVel};
		Frame(s_state, dt, DeckAir::Aloft());
		s_near = Near(rails, contact, kHintReach);
		s_clearance = ride;
		Grind& g = s_state.grind;
		if (!g.active) {
			if (!InReach(s_state) || s_cur->deckRide.flipTime > 0) return false;
			Entry entry = FindEntry(rails, s_state, contact, velocity, nose, up, ride, dt);
			if (!entry.ok) return false;
			Begin(s_state, entry);
			Hints::Used("deck.grind");
			s_trace = 0;
			PlayAttachedVehicleSound(s_cfg.sndGrindLand, kLandVolume);
			Log("deck grind: enter %s as a %s at %.1f m/s, %.0f deg to the rail, missed by %.1f units, %.0f of %.0f along, ride height %.1f, wheels %.2f under its top",
				rails.rails[entry.rail].name, KindName(entry.kind), entry.speed, entry.angle * 57.2958f, entry.miss, entry.along,
				rails.rails[entry.rail].length, ride, Sink(entry.kind, ride));
		} else {
			Probe at = Measure(rails.rails[g.rail], Seat(contact, up, g.kind, ride));
			if (!(at.offset <= kLostDistance) || !(std::fabs(at.height) <= kLostDistance)) {
				Leave(Exit::Lost);
				return false;
			}
			g.along = at.along;
			unsigned from = g.rail;
			Exit exit = Advance(rails, s_state, dt);
			if (exit != Exit::None) {
				Ended(exit);
				return false;
			}
			if (g.rail != from)
				Log("deck grind: onto %s from %s at %.1f m/s", rails.rails[g.rail].name, rails.rails[from].name, g.speed);
		}
		const Rail& rail = rails.rails[g.rail];
		s_across = Leading(rail, g, left);
		Hold(body, rail, Measure(rail, Seat(contact, up, g.kind, ride)), nose, left, up, dt);
		return true;
	}

	bool Active() { return s_state.grind.active && s_cur == &s_playerSession; }

	unsigned char Trick()
	{
		if (!s_state.grind.active) return DeckTricks::kTrickCount;
		return s_state.grind.kind == DeckGrind::Kind::Boardslide ? DeckTricks::kBoardslide : DeckTricks::kFiftyFifty;
	}

	float Speed() { return Active() ? std::fabs(s_state.grind.speed) : 0; }

	int Across() { return Active() ? s_across : 0; }

	bool RailsNear() { return s_near && s_driving && s_cur == &s_playerSession; }

	float DrawnSink(float dt)
	{
		if (s_cur != &s_playerSession) return 0;
		s_drawn = DeckGrind::SettleDrawn(s_drawn, s_state.grind.active ? DeckGrind::Drawn(s_state.grind.kind, s_clearance) : 0, dt);
		return s_drawn;
	}

	void Popped() { Leave(DeckGrind::Exit::Jump); }

	void Reset()
	{
		Leave(DeckGrind::Exit::Interrupted);
		s_state = DeckGrind::State();
		s_world = 0xFFFFFFFF;
		s_set = -1;
	}

	void Reload()
	{
		Reset();
		s_loaded = false;
	}
}
