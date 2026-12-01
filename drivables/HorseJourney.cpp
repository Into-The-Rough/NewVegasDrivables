#include "HorseJourney.h"

namespace Drivables::HorseJourney
{
	static View s_state;
	static HorseAffinityTravel::State s_travel;

	void Reset()
	{
		s_state = {};
		s_travel = {};
	}
	void Pause()
	{
		s_travel = {};
		if (!s_state.riding) { Reset(); return; }
		s_state.paused = true;
	}
	static void Begin(unsigned horse)
	{
		Reset();
		s_state.horse = horse;
		s_state.riding = true;
	}
	void Travel(const HorseAffinityTravel::Sample& sample, Clock elapsed)
	{
		if (!HorseJourneyPolicy::ValidElapsed(elapsed)) { Pause(); return; }
		if (sample.horse && (sample.horse != s_state.horse || (!s_state.riding && !s_state.paused)))
			Begin(sample.horse);
		if (!std::isfinite(sample.speed) || !std::isfinite(sample.walkCap) || sample.walkCap <= 0
			|| !std::isfinite(sample.topSpeed) || sample.topSpeed <= 0) {
			s_travel = {};
			return;
		}
		//an absent travel sample also occurs during jumps and dismount clips.
		auto units = HorseAffinityTravel::Observe(s_travel, sample, elapsed);
		if (!s_state.riding || s_state.paused || !sample.horse) return;
		s_state.travelled = (std::min)(HorseJourneyPolicy::kTravel, s_state.travelled + units);
	}
	bool Pending(unsigned horse)
	{
		return horse && horse == s_state.horse && !s_state.paused
			&& (s_state.pending || (s_state.riding && s_state.travelled >= HorseJourneyPolicy::kTravel));
	}
	bool Observe(const Arrival& arrival, Clock elapsed)
	{
		if (!HorseJourneyPolicy::ValidElapsed(elapsed)) { Pause(); return false; }
		if (!arrival.horse || (arrival.mounted && arrival.dismounted)) { Reset(); return false; }
		if (arrival.horse != s_state.horse) {
			Reset();
			if (arrival.mounted) Begin(arrival.horse);
			return false;
		}
		if (arrival.mounted) {
			if (!s_state.riding) Begin(arrival.horse);
			s_state.paused = false;
			return false;
		}
		if (!arrival.dismounted) {
			if (s_state.pending) Reset();
			return false;
		}
		if (s_state.paused || !arrival.safe || !arrival.nearby || !arrival.eligible) {
			Reset();
			return false;
		}
		if (s_state.riding) {
			bool qualified = s_state.travelled >= HorseJourneyPolicy::kTravel;
			s_state.riding = false;
			s_travel = {};
			if (!qualified) { Reset(); return false; }
			s_state.pending = true;
			s_state.age = s_state.settled = 0;
			return false;
		}
		if (!s_state.pending) return false;
		s_state.age += elapsed;
		if (s_state.age >= HorseJourneyPolicy::kExpiry) { Reset(); return false; }
		s_state.settled = arrival.settled ? s_state.settled + elapsed : 0;
		if (s_state.settled < HorseJourneyPolicy::kSettle) return false;
		Reset();
		return true;
	}
	View Get(unsigned horse)
	{
		return horse && horse == s_state.horse ? s_state : View{};
	}
}
