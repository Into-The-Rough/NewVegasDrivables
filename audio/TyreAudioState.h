#pragma once

#include <cmath>

namespace TyreAudio
{
	enum Bank : unsigned char
	{
		kNone,
		kPassengerA,
		kPassengerB,
		kTruck,
		kMotorcycle,
		kTracked
	};

	constexpr float kLevelAttackRate = 15.0f;
	constexpr float kLevelReleaseRate = 4.5f;
	constexpr float kSurfaceFadeSeconds = 0.15f;

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	inline float Map(float value, float low, float high, float outLow, float outHigh)
	{
		float t = high > low ? (value - low) / (high - low) : 0;
		return outLow + (outHigh - outLow) * Clamp(t, 0, 1);
	}

	inline float Approach(float current, float target, float rate, float dt)
	{
		float t = Clamp(rate * dt, 0, 1);
		return current + (target - current) * t;
	}

	inline unsigned NextRandom(unsigned& state)
	{
		state = state ? state : 1u;
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		return state ? state : (state = 1u);
	}

	inline Bank SelectBank(bool motorcycle, bool tracked, float mass, unsigned entropy, Bank previousPassenger)
	{
		if (tracked) return kTracked;
		if (motorcycle) return kMotorcycle;
		if (std::isfinite(mass) && mass >= 3000.0f) return kTruck;
		Bank selected = (entropy & 1u) ? kPassengerA : kPassengerB;
		if (selected == previousPassenger)
			selected = selected == kPassengerA ? kPassengerB : kPassengerA;
		return selected;
	}

	inline const char* BankName(Bank bank)
	{
		switch (bank) {
		case kPassengerA: return "passenger-a";
		case kPassengerB: return "passenger-b";
		case kTruck: return "truck";
		case kMotorcycle: return "motorcycle";
		case kTracked: return "tracked";
		default: return "none";
		}
	}

	struct State
	{
		Bank bank = kNone;
		unsigned hardNext = 0;
		unsigned softNext = 0;
		bool hardEpisode = false;
		bool softEpisode = false;
		float hardQuiet = 0;
		float softQuiet = 0;
		float hardDb = -100.0f;
		float softDb = -100.0f;
		float rollDb = -100.0f;
		float surfaceBlend = 1.0f;			//weight of the incoming surface loops while they cross over
		bool surfaceFading = false;
		bool outgoingSilent = false;
	};

	//the rolling level and a crossfade in flight belong to the loops, not the bank
	inline void Begin(State& state, Bank bank, unsigned entropy)
	{
		State fresh;
		fresh.rollDb = state.rollDb;
		fresh.surfaceBlend = state.surfaceBlend;
		fresh.surfaceFading = state.surfaceFading;
		fresh.outgoingSilent = state.outgoingSilent;
		state = fresh;
		state.bank = bank;
		unsigned random = entropy ? entropy : 1u;
		state.hardNext = NextRandom(random) & 1u;
		state.softNext = NextRandom(random) & 1u;
	}

	struct Input
	{
		float dt = 0;
		float speed = 0;
		float roadDb = -100.0f;
		float hardSlipKW = 0;
		float softSlipKW = 0;
		float skidBaseDb = 0;
		bool active = false;
	};

	struct Output
	{
		float slowDb = -100.0f;
		float fastDb = -100.0f;
		float detailDb = -100.0f;
		float slowOutDb = -100.0f;
		float fastOutDb = -100.0f;
		float detailOutDb = -100.0f;
		float hardSkidDb = -100.0f;
		float softSkidDb = -100.0f;
		unsigned hardTake = 0;
		unsigned softTake = 0;
		bool startHard = false;
		bool stopHard = false;
		bool startSoft = false;
		bool stopSoft = false;
		bool retireOutgoing = false;		//the outgoing surface loops were sent silence last frame
	};

	inline float BlendDb(float weight)
	{
		return weight > 0.0001f ? 10.0f * std::log10(weight) : -100.0f;
	}

	inline float Weighted(float db, float weight)
	{
		float offset = BlendDb(weight);
		return db <= -60.0f || offset <= -60.0f ? -100.0f : db + offset;
	}

	//the current loops become the outgoing ones, a swap back to the outgoing files reverses the fade
	inline void BeginSurfaceSwap(State& state, bool reverse)
	{
		state.surfaceBlend = reverse && state.surfaceFading ? 1.0f - state.surfaceBlend : 0;
		state.surfaceFading = true;
		state.outgoingSilent = false;
	}

	inline void StepEpisode(bool active, float power, float target, float dt,
		bool& episode, float& quiet, float& current, unsigned& next,
		bool& start, bool& stop, unsigned& take)
	{
		//leaving contact fades the episode out like a slip that ends, it never cuts it
		if (!active) {
			power = 0;
			target = -100.0f;
		}
		if (!episode && active && power > 0.05f) {
			episode = true;
			start = true;
			take = next;
			next ^= 1u;
			quiet = 0;
		}
		if (!episode) {
			current = -100.0f;
			return;
		}
		if (power > 0.02f) quiet = 0;
		else quiet += dt;
		//checked before the level moves, so the frame before the stop already sent silence
		if (quiet >= 0.25f && current <= -60.0f) {
			episode = false;
			quiet = 0;
			current = -100.0f;
			stop = true;
			return;
		}
		current = Approach(current, target, target > current ? kLevelAttackRate : kLevelReleaseRate, dt);
	}

	inline Output Step(State& state, const Input& raw)
	{
		Input input = raw;
		if (!std::isfinite(input.dt) || input.dt <= 0) input.dt = 0;
		else if (input.dt > 0.1f) input.dt = 0.1f;
		if (!std::isfinite(input.speed) || input.speed < 0) input.speed = 0;
		if (!std::isfinite(input.roadDb)) input.roadDb = -100.0f;
		if (!std::isfinite(input.hardSlipKW) || input.hardSlipKW < 0) input.hardSlipKW = 0;
		if (!std::isfinite(input.softSlipKW) || input.softSlipKW < 0) input.softSlipKW = 0;
		if (!std::isfinite(input.skidBaseDb)) input.skidBaseDb = 0;
		Output output;
		float rollTarget = input.active && input.speed >= 0.1f && input.roadDb > -60.0f
			? input.roadDb : -100.0f;
		state.rollDb = Approach(state.rollDb, rollTarget,
			rollTarget > state.rollDb ? kLevelAttackRate : kLevelReleaseRate, input.dt);
		float slowDb = -100.0f, fastDb = -100.0f, detailDb = -100.0f;
		if (state.rollDb > -60.0f) {
			float t = Clamp((input.speed - 4.0f) / 14.0f, 0, 1);
			t = t * t * (3.0f - 2.0f * t);
			slowDb = Weighted(state.rollDb, 1.0f - t);
			fastDb = Weighted(state.rollDb, t);
			detailDb = state.rollDb - 3.0f;
		}
		if (state.surfaceFading && state.outgoingSilent) {
			state.surfaceFading = false;
			state.surfaceBlend = 1.0f;
			output.retireOutgoing = true;
		}
		float incoming = 1.0f;
		if (state.surfaceFading) {
			//emitted before it advances, so the incoming loops start silent and the outgoing end silent
			incoming = state.surfaceBlend;
			output.slowOutDb = Weighted(slowDb, 1.0f - incoming);
			output.fastOutDb = Weighted(fastDb, 1.0f - incoming);
			output.detailOutDb = Weighted(detailDb, 1.0f - incoming);
			state.outgoingSilent = incoming >= 1.0f;
			state.surfaceBlend = fminf(1.0f, incoming + input.dt / kSurfaceFadeSeconds);
		}
		output.slowDb = Weighted(slowDb, incoming);
		output.fastDb = Weighted(fastDb, incoming);
		output.detailDb = Weighted(detailDb, incoming);
		float hardTarget = input.active && input.hardSlipKW > 0.05f
			? Map(std::log10(input.hardSlipKW), -0.1f, 1.48f, -50.0f, -6.0f)
				+ input.skidBaseDb : -100.0f;
		float softTarget = input.active && input.softSlipKW > 0.05f
			? Map(std::log10(input.softSlipKW), -0.1f, 1.7f, -50.0f, -2.0f)
				+ input.skidBaseDb : -100.0f;
		StepEpisode(input.active, input.hardSlipKW, hardTarget, input.dt,
			state.hardEpisode, state.hardQuiet, state.hardDb, state.hardNext,
			output.startHard, output.stopHard, output.hardTake);
		StepEpisode(input.active, input.softSlipKW, softTarget, input.dt,
			state.softEpisode, state.softQuiet, state.softDb, state.softNext,
			output.startSoft, output.stopSoft, output.softTake);
		output.hardSkidDb = state.hardDb;
		output.softSkidDb = state.softDb;
		return output;
	}
}
