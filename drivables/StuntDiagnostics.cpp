#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "StuntDiagnostics.h"
#include "MotorcycleTumbleTrace.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>
#include <vector>

namespace Drivables::StuntDiagnostics
{
	constexpr unsigned kTakeoffFrames = 18;
	constexpr float kWatchRange = 300.0f * 70.0f;
	constexpr float kHeartbeat = 2.0f;

	static TakeoffSample s_samples[kTakeoffFrames];
	static unsigned s_head = 0, s_count = 0;
	static float s_clock = 0;

	struct Watched { UInt32 refID; bool loaded; bool culled; float beat; };
	static std::vector<Watched> s_ramps;

	void Sample(const TakeoffSample& sample)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		s_samples[s_head] = sample;
		s_samples[s_head].time = s_clock;
		s_head = (s_head + 1) % kTakeoffFrames;
		if (s_count < kTakeoffFrames) s_count++;
	}

	void Takeoff()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		Log("takeoff trace: %u frames, oldest first (t, pitch deg nose up +, pitch rate nose up + / roll rate deg/s, support FL FR RL RR, spring kN FL FR RL RR)", s_count);
		for (unsigned i = 0; i < s_count; i++) {
			const TakeoffSample& s = s_samples[(s_head + kTakeoffFrames - s_count + i) % kTakeoffFrames];
			Log("takeoff trace: %+.3f pitch %6.1f rate %+6.1f/%+6.1f support %.2f %.2f %.2f %.2f spring %.1f %.1f %.1f %.1f",
				s.time - s_clock, s.pitch, s.pitchRate, s.rollRate, s.support[0], s.support[1], s.support[2], s.support[3],
				s.spring[0] * 0.001f, s.spring[1] * 0.001f, s.spring[2] * 0.001f, s.spring[3] * 0.001f);
		}
		s_count = 0;
	}

	void TrackRamp(UInt32 refID)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		for (const Watched& w : s_ramps) if (w.refID == refID) return;
		s_ramps.push_back({ refID, false, false, 0 });
	}

	static UInt8* RampNode(TESObjectREFR* ref)
	{
		UInt8* renderState = *(UInt8**)((UInt8*)ref + 0x64);
		return renderState ? *(UInt8**)(renderState + 0x14) : nullptr;
	}

	void Update(float dt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		MotorcycleTumbleTrace::Update(dt);
		if (!(dt > 0) || dt > 1.0f) return;
		s_clock += dt;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || s_ramps.empty()) return;
		for (Watched& w : s_ramps) {
			TESForm* form = LookupForm(w.refID);
			if (!form || form->typeID != kFormType_TESObjectREFR) continue;
			TESObjectREFR* ref = (TESObjectREFR*)form;
			float dx = pc->position.x - ref->position.x, dy = pc->position.y - ref->position.y;
			float distance = sqrtf(dx * dx + dy * dy);
			UInt8* node = RampNode(ref);
			bool loaded = node != nullptr;
			//NiAVObject flags +0x30, bit 0 is the app-culled flag
			bool culled = node && (*(UInt32*)(node + 0x30) & 1);
			TESObjectCELL* cell = ref->parentCell;
			TESObjectCELL* playerCell = pc->parentCell;
			w.beat += dt;
			bool changed = loaded != w.loaded || culled != w.culled;
			if (!changed && (distance > kWatchRange || w.beat < kHeartbeat)) continue;
			w.beat = 0;
			w.loaded = loaded;
			w.culled = culled;
			//cell state is the byte at +0x26, the detach path treats 5 and 6 as attached
			Log("ramp watch: %08X %s 3d %u culled %u flags %08X distance %.1f m cell %08X state %u player cell %08X",
				w.refID, changed ? "CHANGE" : "beat", loaded ? 1u : 0u, culled ? 1u : 0u,
				node ? *(UInt32*)(node + 0x30) : 0, distance / 70.0f, cell ? cell->refID : 0,
				cell ? (unsigned)*((UInt8*)cell + 0x26) : 0, playerCell ? playerCell->refID : 0);
		}
	}
}
