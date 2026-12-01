#pragma once

//how wet the ground is where the player is and what that leaves of dry grip.
//header only so the host harnesses that build the steering and braking code can read it
namespace Drivables::RoadWetness {
	struct Tuning {
		//what a soaked surface keeps of its dry friction: soft, hard, metal, wood
		float grip[4] = {0.75f, 0.70f, 0.50f, 0.60f};
		//how much of the road's loss the steering cap gives up, the rest is left to the tyres
		float steeringShare = 1.0f;
		//how much of the wheelspin governor a soaked road lends a car that has none
		float tractionAid = 1.0f;
		//the grip use that governor holds a driven tyre at: 3 is all of it as thrust, 1 leaves three quarters for cornering
		float tractionSlip = 1.0f;
		float soakSeconds = 30.0f, drySeconds = 240.0f;
	};

	inline Tuning g_tuning;
	//0 dry to 1 soaked
	inline float g_amount = 0;

	inline float Blend(float soaked, float amount) { return 1.0f + (soaked - 1.0f) * amount; }

	inline float Grip(unsigned surface) { return Blend(g_tuning.grip[surface < 4 ? surface : 0], g_amount); }

	//ai riders plan their corners and stops against the road
	inline float PlanningGrip() { return Grip(1); }

	//a ride that does not steer through tyres gives nothing up to a wet road
	inline float SteeringGrip(bool tyres) { return tyres ? Blend(Blend(g_tuning.grip[1], g_tuning.steeringShare), g_amount) : 1.0f; }

	inline float TractionAid() { return g_tuning.tractionAid * g_amount; }

	inline float Advance(float amount, bool raining, float dt, const Tuning& tuning)
	{
		float seconds = raining ? tuning.soakSeconds : tuning.drySeconds;
		float step = seconds > 0 ? dt / seconds : 1.0f;
		amount += raining ? step : -step;
		return amount < 0 ? 0 : amount > 1 ? 1
										   : amount;
	}

	void LoadTuning();
	void Update(float dt);
	//rain is falling on the player, as last sampled
	bool Raining();
	void Reset();
}
