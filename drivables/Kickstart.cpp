#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/Kickstart.h"
#include "drivables/Config.h"
#include "drivables/EngineDemand.h"
#include "drivables/Log.h"
#include "audio/CueApi.h"
#include "dynamics/KickstartPolicy.h"
#include <cmath>

namespace Drivables::Kickstart {
	constexpr const char* kLeverFolder = "Data\\Sound\\fx\\drivables\\motorcycle\\kickstart\\";
	constexpr const char* kCoughFolder = "Data\\Sound\\fx\\drivables\\motorcycle\\kickstart\\cough\\";

	//bikes kicked this game session, a world reset keeps them, the list outlives saves on purpose
	static UInt32 s_kicked[32];
	static unsigned s_cursor;
	struct Cue {
		UInt32 refID = 0;
		unsigned stroke = 0;
		bool lever = false, armed = false;
	};
	static Cue s_cue;
	static KickstartPolicy::Stall s_stall;

	static bool Kicked(UInt32 refID)
	{
		for (UInt32 id : s_kicked)
			if (id && id == refID) return true;
		return false;
	}

	static void MarkKicked(UInt32 refID)
	{
		if (!refID || Kicked(refID)) return;
		s_kicked[s_cursor] = refID;
		s_cursor = (s_cursor + 1) % 32;
	}

	bool Owns(const Config& config, bool ai) { return config.kickstart && !ai; }

	bool Due(const Config& config, bool ai, UInt32 refID) { return Owns(config, ai) && !Kicked(refID); }

	unsigned Kicks(const Config& config, bool ai, UInt32 refID) { return Due(config, ai, refID) ? 1 : 0; }

	void Update(UInt32 refID, const Config& config, const EngineDemand::State& engine, float dt)
	{
		unsigned index;
		float t;
		if (!Stroke(engine, index, t)) {
			if (s_cue.armed) Log("kickstart: %08X sequence done, engine %s", refID, engine.running ? "running" : "catching");
			s_cue = Cue();
			return;
		}
		if (!s_cue.armed || s_cue.refID != refID) {
			s_cue = Cue();
			s_cue.refID = refID;
			s_cue.armed = true;
			MarkKicked(refID);
			Log("kickstart: %08X first start this session, catch at %.2fs", refID, KickstartPolicy::CatchTime(engine.kicks));
		}
		if (index != s_cue.stroke) {
			s_cue.stroke = index;
			s_cue.lever = false;
		}
		if (!s_cue.lever && t >= KickstartPolicy::kEngage) {
			s_cue.lever = true;
			PlayRandomFromFolder(kLeverFolder, 0.9f, nullptr);
		}
	}

	bool Stroke(const EngineDemand::State& engine, unsigned& index, float& t)
	{
		return engine.kicks && !engine.running && KickstartPolicy::Stroke(engine.kickClock, engine.kicks, index, t);
	}

	bool Stalled(const Config& config, bool running, float throttle, float brake, float speed, float clutch, float dt)
	{
		bool stalled = KickstartPolicy::StallStep(s_stall, running, throttle, brake, speed, clutch, config.kickstartStall, dt);
		if (stalled) {
			Log("kickstart: stalled against the brake, throttle %.2f brake %.2f clutch %.2f", throttle, brake, clutch);
			PlayRandomFromFolder(kCoughFolder, 0.9f, nullptr);
		}
		return stalled;
	}

	void Reset()
	{
		s_cue = Cue();
		s_stall = {};
	}
}
