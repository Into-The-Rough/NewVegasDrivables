#pragma once

#include <cmath>

namespace BicycleAudio
{
	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	inline float Map(float value, float low, float high, float outLow, float outHigh)
	{
		float t = high > low ? (value - low) / (high - low) : 0;
		return outLow + (outHigh - outLow) * Clamp(t, 0, 1);
	}

	inline float SlewDb(float current, float target, float dt)
	{
		float rate = target > current ? 260.0f : 70.0f;
		float step = rate * dt;
		if (current < target) return current + step < target ? current + step : target;
		return current - step > target ? current - step : target;
	}

	//m/s along a rail the grind loop is quietest and loudest at
	constexpr float kGrindQuietSpeed = 1.0f;
	constexpr float kGrindLoudSpeed = 9.0f;

	struct State
	{
		bool startLatched = false;
		bool motionArmed = false;
		float rollDb = -100.0f;
		float pedalDb = -100.0f;
		float freewheelDb = -100.0f;
		float brakeDb = -100.0f;
		float hardSkidDb = -100.0f;
		float softSkidDb = -100.0f;
		float grindDb = -100.0f;
	};

	struct Input
	{
		float dt = 0;
		float speed = 0;
		float throttle = 0;
		float brake = 0;
		float cadenceRPM = 0;
		float hardSlipKW = 0;
		float softSlipKW = 0;
		bool airborne = false;
		//m/s along the rail a board grinds, 0 off a rail
		float grindSpeed = 0;
	};

	struct Output
	{
		bool start = false;
		bool stop = false;
		float rollDb = -100.0f;
		float pedalDb = -100.0f;
		float freewheelDb = -100.0f;
		float brakeDb = -100.0f;
		float hardSkidDb = -100.0f;
		float softSkidDb = -100.0f;
		float grindDb = -100.0f;
		float rollPitch = 0;
		float pedalPitch = 0;
		float freewheelPitch = 0;
		float skidPitch = 0;
		float grindPitch = 0;
	};

	inline Output Step(State& state, const Input& raw)
	{
		Input input = raw;
		if (!std::isfinite(input.dt) || input.dt <= 0) input.dt = 0;
		else if (input.dt > 0.1f) input.dt = 0.1f;
		if (!std::isfinite(input.speed)) input.speed = 0;
		if (!std::isfinite(input.throttle)) input.throttle = 0;
		if (!std::isfinite(input.brake)) input.brake = 0;
		if (!std::isfinite(input.cadenceRPM)) input.cadenceRPM = 0;
		if (!std::isfinite(input.hardSlipKW) || input.hardSlipKW < 0) input.hardSlipKW = 0;
		if (!std::isfinite(input.softSlipKW) || input.softSlipKW < 0) input.softSlipKW = 0;
		if (!std::isfinite(input.grindSpeed)) input.grindSpeed = 0;

		float speed = std::fabs(input.speed);
		float throttle = Clamp(std::fabs(input.throttle), 0, 1);
		float brake = Clamp(input.brake, 0, 1);
		bool pedalling = throttle > 0.05f;
		float grind = std::fabs(input.grindSpeed);
		//a board on a rail slides on its trucks or its deck, its wheels turn on nothing
		bool grounded = !input.airborne && grind == 0;
		Output output;

		if (!state.startLatched && pedalling && speed < 0.75f) {
			state.startLatched = true;
			output.start = true;
		}
		if (speed > 0.75f) state.motionArmed = true;
		if (state.motionArmed && speed < 0.18f && !pedalling) {
			state.motionArmed = false;
			state.startLatched = false;
			output.stop = true;
		}

		float rollTarget = grounded && speed > 0.15f
			? Map(speed, 0.15f, 9.0f, -38.0f, -8.0f) : -100.0f;
		float pedalTarget = grounded && pedalling
			? Map(throttle, 0.05f, 1.0f, -24.0f, -8.0f) : -100.0f;
		float freewheelTarget = grounded && !pedalling && speed > 0.6f
			? Map(speed, 0.6f, 9.0f, -22.0f, -8.0f) : -100.0f;
		float brakeTarget = grounded && brake > 0.05f && speed > 0.25f
			? Map(brake, 0.05f, 1.0f, -24.0f, -7.0f) : -100.0f;
		float hardSkidTarget = grounded && input.hardSlipKW > 0.03f
			? Map(input.hardSlipKW, 0.03f, 4.0f, -34.0f, -7.0f) : -100.0f;
		float softSkidTarget = grounded && input.softSlipKW > 0.03f
			? Map(input.softSlipKW, 0.03f, 4.0f, -32.0f, -6.0f) : -100.0f;
		float grindTarget = grind > 0 ? Map(grind, kGrindQuietSpeed, kGrindLoudSpeed, -18.0f, -6.0f) : -100.0f;

		state.rollDb = SlewDb(state.rollDb, rollTarget, input.dt);
		state.pedalDb = SlewDb(state.pedalDb, pedalTarget, input.dt);
		state.freewheelDb = SlewDb(state.freewheelDb, freewheelTarget, input.dt);
		state.brakeDb = SlewDb(state.brakeDb, brakeTarget, input.dt);
		state.hardSkidDb = SlewDb(state.hardSkidDb, hardSkidTarget, input.dt);
		state.softSkidDb = SlewDb(state.softSkidDb, softSkidTarget, input.dt);
		//a scrape starts with the contact
		state.grindDb = grindTarget > state.grindDb ? grindTarget : SlewDb(state.grindDb, grindTarget, input.dt);

		output.rollDb = state.rollDb;
		output.pedalDb = state.pedalDb;
		output.freewheelDb = state.freewheelDb;
		output.brakeDb = state.brakeDb;
		output.hardSkidDb = state.hardSkidDb;
		output.softSkidDb = state.softSkidDb;
		output.grindDb = state.grindDb;
		output.rollPitch = Map(speed, 0.2f, 9.0f, -18.0f, 16.0f);
		output.pedalPitch = Map(input.cadenceRPM, 15.0f, 120.0f, -18.0f, 18.0f);
		output.freewheelPitch = Map(speed, 0.6f, 9.0f, -22.0f, 22.0f);
		output.skidPitch = Map(input.hardSlipKW + input.softSlipKW, 0.03f, 4.0f, -12.0f, 12.0f);
		output.grindPitch = Map(grind, kGrindQuietSpeed, kGrindLoudSpeed, -10.0f, 12.0f);
		return output;
	}
}
