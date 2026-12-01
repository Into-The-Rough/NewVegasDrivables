#include "drivables/EncounterRefusals.h"
#include <algorithm>
#include <cstdio>

namespace Drivables::EncounterRefusals {
	const char* KindName(Kind kind)
	{
		switch (kind) {
			case kTransient: return "for now";
			case kCapacity: return "full";
			case kPlace: return "here";
			case kSession: return "this session";
			default: return "none";
		}
	}

	void Note(Hold& hold, const Refusal& refusal, const Where& where)
	{
		if (refusal.kind == kNone || refusal.kind == kCapacity) return;
		hold.kind = refusal.kind;
		snprintf(hold.why, sizeof(hold.why), "%s", refusal.why ? refusal.why : "unknown");
		hold.at = where;
		if (refusal.kind != kTransient) return;
		hold.backOff = hold.backOff > 0 ? (std::min)(hold.backOff * 2, kBackOffCap) : kBackOffFirst;
		hold.wait = hold.backOff;
	}

	void Succeeded(Hold& hold)
	{
		hold = Hold();
	}

	void Tick(Hold& hold, float dt)
	{
		if (hold.wait > 0) hold.wait = (std::max)(0.0f, hold.wait - dt);
	}

	bool Held(Hold& hold, const Where& where, const char** why)
	{
		bool held = false;
		switch (hold.kind) {
			case kTransient: held = hold.wait > 0; break;
			case kSession: held = true; break;
			case kPlace: {
				float dx = where.x - hold.at.x, dy = where.y - hold.at.y;
				held = where.world == hold.at.world && dx * dx + dy * dy < kPlaceMove * kPlaceMove;
				break;
			}
			default: break;
		}
		if (!held && hold.kind != kTransient) hold.kind = kNone;
		if (held && why) *why = hold.why;
		return held;
	}

	float NextAttempt(float interval, bool anyEligible, float cooldownLeft, const Hold* rolledRefused)
	{
		if (!anyEligible) return (std::min)(interval, cooldownLeft);
		if (rolledRefused && rolledRefused->kind == kTransient && rolledRefused->wait > 0)
			return (std::min)(interval, rolledRefused->wait);
		return interval;
	}
}
