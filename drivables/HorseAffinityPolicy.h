#pragma once
#include "HorseExperiencePolicy.h"
#include <algorithm>
#include <limits>

namespace HorseAffinityPolicy
{
	using Clock = std::uint64_t;
	constexpr Clock kSecond = 1000000, kCareCooldown = 300 * kSecond;
	constexpr Clock kRecoveryCooldown = 1200 * kSecond, kIncidentWindow = 30 * kSecond;
	constexpr Clock kMaximumClock = (std::numeric_limits<Clock>::max)() - kRecoveryCooldown;
	constexpr std::uint32_t kPoint = 1000000;
	enum Stage : std::uint8_t { Unfamiliar, Familiar, Trusted, Close };
	enum class Care : std::uint8_t { Pat, Feed, Nuzzle, Recovery, Brush };
	enum class Source : std::uint8_t { Unknown, Player, Ally, ExternalHostile };
	struct State {
		std::uint32_t progress = 0;
		Clock rewardAt = 0, recoveryAt = 0, incidentUntil = 0, lastIncident = 0;
		Clock waryUntil = 0, socialAt = 0;
		std::uint32_t rng = 1, incidentLoss = 0;
		std::uint8_t incidents = 0;
		Stage stage = Unfamiliar, announced = Unfamiliar;
		bool encounterConsumed = true;
	};
	struct Change { std::uint32_t before = 0, after = 0; bool milestone = false; Stage stage = Unfamiliar; };
	inline Stage StageAt(std::uint32_t bond)
	{
		return bond >= 8000 ? Close : bond >= 5000 ? Trusted : bond >= 1000 ? Familiar : Unfamiliar;
	}
	inline const char* Label(Stage stage)
	{
		const char* names[] = { "Unfamiliar", "Familiar", "Trusted", "Close" };
		return stage <= Close ? names[stage] : names[0];
	}
	inline Stage RetainedStage(Stage stage, std::uint32_t bond)
	{
		const std::uint32_t exits[] = { 0, 800, 4800, 7800 };
		if (stage > Close) return StageAt(bond);
		while (stage && bond < exits[stage]) stage = static_cast<Stage>(stage - 1);
		return (std::max)(stage, StageAt(bond));
	}
	inline Change Finish(HorseExperiencePolicy::State& horse, State& state, std::uint32_t before)
	{
		state.stage = RetainedStage(state.stage, horse.bond);
		bool milestone = state.stage > state.announced;
		if (milestone) state.announced = state.stage;
		return { before, horse.bond, milestone, state.stage };
	}
	inline State Migrate(HorseExperiencePolicy::State& horse, Clock now, std::uint32_t seed)
	{
		State result;
		result.progress = horse.rideMS * 1000;
		result.rewardAt = horse.careCooldownMS ? now + horse.careCooldownMS * Clock(1000) : 0;
		result.stage = result.announced = StageAt(horse.bond);
		result.rng = (seed & 0x00FFFFFF) | 1;
		horse.careCooldownMS = horse.rideMS = 0;
		return result;
	}
	inline bool DeadlineValid(Clock deadline, Clock now, Clock maximum)
	{
		return deadline <= now || deadline - now <= maximum;
	}
	inline bool Valid(const HorseExperiencePolicy::State& horse, const State& state, Clock now)
	{
		return now <= kMaximumClock && HorseExperiencePolicy::Valid(horse)
			&& !horse.careCooldownMS && !horse.rideMS && state.progress < kPoint
			&& state.stage <= Close && state.announced <= Close && state.announced >= state.stage
			&& RetainedStage(state.stage, horse.bond) == state.stage && state.rng
			&& state.incidents <= 3 && state.incidentLoss <= 300
			&& state.incidentLoss == (state.incidents < 2 ? 0u : state.incidents == 2 ? 100u : 300u)
			&& state.lastIncident <= now
			&& (state.incidents ? state.incidentUntil > state.lastIncident
				&& state.incidentUntil - state.lastIncident <= kIncidentWindow
				: !state.incidentUntil && !state.lastIncident)
			&& DeadlineValid(state.rewardAt, now, kCareCooldown)
			&& DeadlineValid(state.recoveryAt, now, kRecoveryCooldown)
			&& DeadlineValid(state.incidentUntil, now, kIncidentWindow)
			&& DeadlineValid(state.waryUntil, now, 120 * kSecond)
			&& DeadlineValid(state.socialAt, now, kCareCooldown);
	}
	inline Change Add(HorseExperiencePolicy::State& horse, State& state, Clock units)
	{
		auto before = horse.bond;
		Clock total = state.progress + (std::min)(units, Clock(HorseExperiencePolicy::kMaximumBond) * kPoint);
		horse.bond += static_cast<std::uint32_t>(total / kPoint);
		state.progress = static_cast<std::uint32_t>(total % kPoint);
		if (horse.bond >= HorseExperiencePolicy::kMaximumBond) {
			horse.bond = HorseExperiencePolicy::kMaximumBond;
			state.progress = 0;
		}
		return Finish(horse, state, before);
	}
	inline Change CommitCare(HorseExperiencePolicy::State& horse, State& state, Clock now,
		Care kind, bool completed, bool restored, std::uint32_t gain = 1000)
	{
		Change unchanged = { horse.bond, horse.bond, false, state.stage };
		if (kind > Care::Brush || !completed || ((kind == Care::Feed || kind == Care::Brush) && !restored) || now < state.rewardAt
			|| now < state.waryUntil || gain < 250 || gain > 2000
			|| horse.bond == HorseExperiencePolicy::kMaximumBond) return unchanged;
		if (kind == Care::Recovery && (now < state.recoveryAt || state.encounterConsumed)) return unchanged;
		state.rewardAt = now + kCareCooldown;
		if (kind == Care::Recovery) { state.recoveryAt = now + kRecoveryCooldown; state.encounterConsumed = true; }
		return Add(horse, state, Clock(kind == Care::Feed ? 150 : 100) * kPoint * gain / 1000);
	}
	inline Change Incident(HorseExperiencePolicy::State& horse, State& state, Clock now,
		Source source, bool combatKnown, bool externalCombat)
	{
		Change unchanged = { horse.bond, horse.bond, false, state.stage };
		if (source != Source::Player || !combatKnown || externalCombat) return unchanged;
		state.encounterConsumed = true;
		if (state.incidents && now < state.incidentUntil && now - state.lastIncident < kSecond) return unchanged;
		if (!state.incidents || now >= state.incidentUntil) {
			state.incidents = 0; state.incidentLoss = 0; state.incidentUntil = now + kIncidentWindow;
		}
		state.lastIncident = now;
		if (state.incidents < 3) ++state.incidents;
		std::uint32_t loss = state.incidents < 2 ? 0 : state.incidents == 2 ? 100 : 300;
		std::uint32_t delta = loss - state.incidentLoss;
		state.incidentLoss = loss;
		state.waryUntil = now + (state.incidents == 1 ? 60 : 120) * kSecond;
		auto before = horse.bond;
		horse.bond -= (std::min)(horse.bond, delta);
		return Finish(horse, state, before);
	}
	struct Episode {
		Clock observed = 0, quiet = 0, outOfCombat = 0, together = 0;
		bool active = false, contaminated = false;
	};
	inline void Threat(Episode& episode, State& state, Source source, bool withPlayer, float arousal, bool panic)
	{
		if (episode.active) { episode.quiet = episode.outOfCombat = episode.together = 0; }
		if (source == Source::Player || source == Source::Ally) {
			episode.contaminated = true; state.encounterConsumed = true; return;
		}
		if (!episode.active && source == Source::ExternalHostile && withPlayer
			&& ((std::isfinite(arousal) && arousal > .3f) || panic)) {
			episode = {}; episode.active = true; state.encounterConsumed = false;
		}
	}
	inline bool ResolveEpisode(Episode& episode, State& state, Clock elapsed, bool loaded,
		bool combat, bool nearby, float arousal, bool reassurance)
	{
		if (!loaded) { episode = {}; state.encounterConsumed = true; return false; }
		if (!episode.active || !elapsed || elapsed > kSecond) return false;
		episode.observed += elapsed;
		episode.quiet += elapsed;
		episode.outOfCombat = combat ? 0 : episode.outOfCombat + elapsed;
		episode.together = nearby && !combat && std::isfinite(arousal) && arousal < .2f
			? episode.together + elapsed : 0;
		bool ready = episode.observed <= 120 * kSecond && !episode.contaminated && episode.outOfCombat >= 8 * kSecond
			&& episode.quiet >= 10 * kSecond && std::isfinite(arousal) && arousal < .2f
			&& (reassurance || episode.together >= 20 * kSecond);
		if (episode.observed > 120 * kSecond || ready) {
			episode.active = false;
			if (!ready) state.encounterConsumed = true;
		}
		return ready;
	}
}
