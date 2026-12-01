#pragma once

#include <cmath>

namespace RotorcraftAudio
{
	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	inline float Finite(float value, float fallback)
	{
		return std::isfinite(value) ? value : fallback;
	}

	inline float WeightDb(float weight, float trimDb)
	{
		if (weight <= 0.00001f) return -100.0f;
		float db = trimDb + 20.0f * std::log10(weight);
		return db < -100.0f ? -100.0f : db;
	}

	struct Input
	{
		float rpm = 0;
		float idleRPM = 0;
		float redlineRPM = 1;
		float throttle = 0;
		float torqueNorm = 0;
		float clutch = 1;
		float trimDb = 0;
	};

	struct Output
	{
		float speed = 0;
		float load = 0;
		float idleWeight = 1;
		float cruiseWeight = 0;
		float strainWeight = 0;
		float idleDb = 0;
		float cruiseDb = -100.0f;
		float strainDb = -100.0f;
	};

	inline Output Mix(const Input& raw)
	{
		float idleRPM = Finite(raw.idleRPM, 0);
		float redlineRPM = Finite(raw.redlineRPM, idleRPM + 1.0f);
		if (redlineRPM <= idleRPM) redlineRPM = idleRPM + 1.0f;
		float rpm = Finite(raw.rpm, idleRPM);
		float speed = Clamp((rpm - idleRPM) / (redlineRPM - idleRPM), 0, 1);
		float throttle = Clamp(std::fabs(Finite(raw.throttle, 0)), 0, 1);
		float torque = Clamp(Finite(raw.torqueNorm, 0), 0, 1);
		float clutch = Clamp(Finite(raw.clutch, 1), 0, 1);
		float load = Clamp(throttle * 0.6f + torque * clutch * 0.4f, 0, 1);
		float trimDb = Finite(raw.trimDb, 0);

		Output output;
		output.speed = speed;
		output.load = load;
		output.idleWeight = (1.0f - speed) * (1.0f - load);
		output.cruiseWeight = speed * (1.0f - load) + (1.0f - speed) * load;
		output.strainWeight = speed * load;
		output.idleDb = WeightDb(output.idleWeight, trimDb);
		output.cruiseDb = WeightDb(output.cruiseWeight, trimDb);
		output.strainDb = WeightDb(output.strainWeight, trimDb);
		return output;
	}

	inline Output MixShaft(const Input& raw)
	{
		Output output = Mix(raw);
		//supporting a hover still needs the rotor body; load adds strain over that bed
		float body = 1.0f - 0.25f * output.speed;
		float cabin = 0.45f * output.speed;
		float strain = output.speed * (0.35f + 0.65f * output.load);
		float power = std::sqrt(body * body + cabin * cabin + strain * strain);
		output.idleWeight = body / power;
		output.cruiseWeight = cabin / power;
		output.strainWeight = strain / power;
		float trim = Finite(raw.trimDb, 0);
		output.idleDb = WeightDb(output.idleWeight, trim);
		output.cruiseDb = WeightDb(output.cruiseWeight, trim);
		output.strainDb = WeightDb(output.strainWeight, trim);
		return output;
	}
}
