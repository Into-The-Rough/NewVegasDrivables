#pragma once
#include <cmath>
#include <cstdint>

namespace PlaneFeedback
{
	struct Cooldown {
		std::uint32_t last=0;
		bool used=false;
		bool Allow(std::uint32_t now,std::uint32_t interval) {
			if (used&&now-last<interval) return false;
			used=true;last=now;return true;
		}
	};
	struct Stall {
		float clear=0;
		bool active=false;
		bool Update(bool stalled,bool grounded,float alpha,float dt) {
			if (!std::isfinite(dt)||dt<=0||dt>.25f||!std::isfinite(alpha)) return false;
			if (active) {
				clear=grounded||(!stalled&&std::fabs(alpha)<.26f)?clear+dt:0;
				if (clear>=.75f) { active=false;clear=0; }
				return false;
			}
			if (stalled&&!grounded) { active=true;clear=0;return true; }
			return false;
		}
	};
}
