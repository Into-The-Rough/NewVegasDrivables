#pragma once

#include <cmath>
#include <cstdlib>
#include <string>

//hot air balloon: the burner heats the envelope, heat over the load's float temperature
//is buoyancy, the envelope's drag caps the vertical speed. the basket follows the pilot's
//trim and the wind slowly, and holes in the envelope bleed heat and finally the lift
namespace BalloonDynamics {
	constexpr float kGravity = 9.8f;

	struct Params {
		float floatHeat = 70.0f; //degrees over ambient that float the pilot alone at ground level
		float passengerHeat = 9.0f; //more for each companion aboard
		float burnerRate = 2.4f; //degrees per second at full burner
		float coolingTime = 110.0f; //s, envelope heat loss time constant
		float ventTime = 9.0f; //s, the same with the crown vent held open
		float maxHeat = 125.0f; //fabric limit, the burner adds nothing past it
		float lift = 0.022f; //m/s2 per degree of heat over float
		float drag = 0.035f; //m/s2 per (m/s)2 of vertical speed
		float ceiling = 40000.0f; //units over ground where the thin air carries nothing
		float windDrift = 6.0f; //m/s of drift under the strongest weather wind
		float windHeight = 2500.0f; //units over ground where the wind reaches full drift
		float planarResponse = 0.35f; //1/s, how fast the basket follows trim and wind
		float creep = 2.5f; //m/s the pilot can push the basket through the air it hangs in
		float fuelPerSecond = 1.5f; //flamer fuel units per second of full burner
		float tornLeak = 25.0f; //s, heat loss time constant of a fully holed envelope
		float preheat = 0.92f; //share of float heat a cold balloon is boarded with
		float swingPivot = 900.0f; //units over the basket floor the basket hangs from
		float swingDamping = 0.18f; //share of critical damping of the basket's swing
		float swingMax = 0.07f; //rad, the furthest the basket swings out
		float swingGust = 0.06f; //m/s2 of gust push aloft in the strongest wind
		float tipGain = 0.3f; //rad/s the basket tips per m/s of drift at touchdown
		float touchdownDip = 4.0f; //units the floor gives per m/s of sink at touchdown
		float assistHeight = 4200.0f; //units over ground the pilot starts saving a fast descent, 0 never
		float assistSink = 1.2f; //m/s of sink the pilot aims to touch down at
		float breathe = 0.016f; //share the envelope swells from float to full heat
		float liftHeave = 10.0f; //units the basket sags on its cables per m/s2 of the envelope's pull
		float spin = 0.035f; //rad/s, how fast a free envelope turns in the moving air
	};

	struct State {
		float heat = 0;
		float vx = 0, vy = 0, vz = 0;
		float burner = 0;
		float vent = 0;
		float gap = 0;
		bool valid = false;
	};

	struct Input {
		float dt = 0;
		bool burner = false;
		bool vent = false;
		unsigned passengers = 0;
		float integrity = 1; //hull health fraction
		float gap = 0; //units over ground
		bool gapValid = false;
		bool grounded = false;
		float measuredX = 0, measuredY = 0, measuredZ = 0; //m/s
		float trimX = 0, trimY = 0; //m/s the pilot pushes through the air, never the ground speed
		float windX = 0, windY = 0; //m/s at full height
	};

	inline float Clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi
																				  : x; }

	inline float Approach(float x, float target, float rate)
	{
		return x < target ? (x + rate > target ? target : x + rate) : (x - rate < target ? target : x - rate);
	}

	inline float FloatHeat(const Params& p, unsigned passengers)
	{
		return p.floatHeat + p.passengerHeat * (float)passengers;
	}

	//below a quarter of hull health the envelope stops holding its shape
	inline float LiftShare(float integrity) { return Clamp(integrity * 4.0f, 0, 1); }

	inline float AirShare(const Params& p, float gap)
	{
		return p.ceiling > 0 ? Clamp(1.0f - gap / p.ceiling, 0, 1) : 1.0f;
	}

	inline float Acceleration(const Params& p, const State& s, unsigned passengers, float integrity, float gap)
	{
		float share = LiftShare(Clamp(integrity, 0, 1));
		return p.lift * (s.heat * AirShare(p, gap) * share - FloatHeat(p, passengers));
	}

	inline void Begin(State& s, const Params& p, unsigned passengers)
	{
		s = State();
		s.heat = FloatHeat(p, passengers) * p.preheat;
		s.valid = true;
	}

	inline void Step(State& s, const Params& p, const Input& in)
	{
		float dt = in.dt;
		if (!std::isfinite(dt) || dt <= 0) return;
		if (dt > 0.1f) dt = 0.1f;
		float integrity = Clamp(std::isfinite(in.integrity) ? in.integrity : 1.0f, 0, 1);
		s.burner = Approach(s.burner, in.burner ? 1.0f : 0, (in.burner ? 6.0f : 4.0f) * dt);
		s.vent = Approach(s.vent, in.vent ? 1.0f : 0, (in.vent ? 2.0f : 1.5f) * dt);
		float loss = s.heat / p.coolingTime + s.vent * s.heat / p.ventTime
			+ (1.0f - integrity) * s.heat / p.tornLeak;
		float gain = s.heat < p.maxHeat ? s.burner * p.burnerRate : 0;
		s.heat = Clamp(s.heat + (gain - loss) * dt, 0, p.maxHeat);
		if (in.gapValid && std::isfinite(in.gap)) s.gap = in.gap > 0 ? in.gap : 0;
		else s.gap += s.vz * dt * 70.0f;
		if (s.gap < 0) s.gap = 0;
		float accel = Acceleration(p, s, in.passengers, integrity, s.gap);
		float drag = p.drag * (0.3f + 0.7f * LiftShare(integrity));
		s.vz += (accel - drag * s.vz * std::fabs(s.vz)) * dt;
		//an obstacle the model cannot see holds the basket, the model never runs away from it
		if (std::isfinite(in.measuredZ)) s.vz = Clamp(s.vz, in.measuredZ - 1.5f, in.measuredZ + 1.5f);
		if (in.grounded && s.vz < 0) s.vz = 0;
		float windShare = p.windHeight > 0 ? Clamp(s.gap / p.windHeight, 0, 1) : 1.0f;
		windShare = windShare * windShare * (3.0f - 2.0f * windShare);
		float tx = in.trimX + in.windX * windShare;
		float ty = in.trimY + in.windY * windShare;
		float response = p.planarResponse;
		//a basket on the ground drags to a stop
		if (in.grounded && accel <= 0) {
			tx = ty = 0;
			response = 3.0f;
		}
		float k = 1.0f - std::exp(-dt * response);
		s.vx += (tx - s.vx) * k;
		s.vy += (ty - s.vy) * k;
		if (std::isfinite(in.measuredX)) s.vx = Clamp(s.vx, in.measuredX - 1.5f, in.measuredX + 1.5f);
		if (std::isfinite(in.measuredY)) s.vy = Clamp(s.vy, in.measuredY - 1.5f, in.measuredY + 1.5f);
	}

	//the speed a descent coasting on from here meets the ground at: it heads for the speed the
	//envelope's drag balances the missing lift at, and never sheds what it already carries
	inline float ArrivalSpeed(const Params& p, const State& s, unsigned passengers, float integrity)
	{
		float accel = Acceleration(p, s, passengers, integrity, s.gap);
		float sink = s.vz < 0 ? -s.vz : 0;
		float metres = s.gap / 70.0f;
		if (accel >= 0) return std::sqrt(sink * sink > 2 * accel * metres ? sink * sink - 2 * accel * metres : 0);
		float drag = p.drag * (0.3f + 0.7f * LiftShare(Clamp(integrity, 0, 1)));
		float terminal = std::sqrt(-accel / drag);
		float free = std::sqrt(sink * sink - 2 * accel * metres);
		float reach = terminal < free ? terminal : free;
		return sink > reach ? sink : reach;
	}

	//the pilot's hand on a fast descent. heat answers the burner slowly, so the burn starts once
	//a full burn from now would only just bring the basket down at assistSink, and stops once
	//the descent coasting on would arrive no faster. venting hands the descent back to the player
	inline bool AssistBurn(const Params& p, const State& s, unsigned passengers, float integrity, bool burning)
	{
		if (p.assistHeight <= 0 || s.gap > p.assistHeight || s.vent > 0.05f || s.vz >= 0) return false;
		float arrival = ArrivalSpeed(p, s, passengers, integrity);
		if (burning) return arrival > p.assistSink;
		float time = s.gap / 70.0f / ((-s.vz + arrival) * 0.5f + 0.1f);
		float jerk = p.lift * p.burnerRate * AirShare(p, s.gap) * LiftShare(Clamp(integrity, 0, 1));
		return arrival - 0.35f * jerk * time * time > p.assistSink + 0.6f;
	}

	inline bool ApplyKey(Params& p, const std::string& key, const std::string& val)
	{
		struct Entry {
			const char* key;
			float Params::* member;
		};

		static const Entry entries[] = {
			{"fBalloonFloatHeat", &Params::floatHeat},
			{"fBalloonPassengerHeat", &Params::passengerHeat},
			{"fBalloonBurnerRate", &Params::burnerRate},
			{"fBalloonCoolingTime", &Params::coolingTime},
			{"fBalloonVentTime", &Params::ventTime},
			{"fBalloonMaxHeat", &Params::maxHeat},
			{"fBalloonLift", &Params::lift},
			{"fBalloonDrag", &Params::drag},
			{"fBalloonCeiling", &Params::ceiling},
			{"fBalloonWindDrift", &Params::windDrift},
			{"fBalloonWindHeight", &Params::windHeight},
			{"fBalloonPlanarResponse", &Params::planarResponse},
			{"fBalloonCreep", &Params::creep},
			{"fBalloonFuelPerSecond", &Params::fuelPerSecond},
			{"fBalloonTornLeak", &Params::tornLeak},
			{"fBalloonPreheat", &Params::preheat},
			{"fBalloonSwingPivot", &Params::swingPivot},
			{"fBalloonSwingDamping", &Params::swingDamping},
			{"fBalloonSwingMax", &Params::swingMax},
			{"fBalloonSwingGust", &Params::swingGust},
			{"fBalloonTipGain", &Params::tipGain},
			{"fBalloonTouchdownDip", &Params::touchdownDip},
			{"fBalloonAssistHeight", &Params::assistHeight},
			{"fBalloonAssistSink", &Params::assistSink},
			{"fBalloonBreathe", &Params::breathe},
			{"fBalloonLiftHeave", &Params::liftHeave},
			{"fBalloonSpin", &Params::spin},
		};
		for (const Entry& e : entries) {
			if (key != e.key) continue;
			char* end = nullptr;
			float value = std::strtof(val.c_str(), &end);
			if (end == val.c_str() || !std::isfinite(value)) return false;
			p.*e.member = value;
			return true;
		}
		return false;
	}

	inline bool Valid(const Params& p)
	{
		return p.floatHeat > 0 && p.floatHeat < p.maxHeat && p.passengerHeat >= 0 && p.burnerRate > 0
			&& p.coolingTime >= 5 && p.ventTime >= 1 && p.maxHeat <= 200 && p.lift > 0 && p.drag > 0
			&& p.ceiling >= 0 && p.windDrift >= 0 && p.windDrift <= 30 && p.windHeight >= 0
			&& p.planarResponse > 0 && p.planarResponse <= 5 && p.creep >= 0 && p.creep <= 6 && p.fuelPerSecond >= 0 && p.tornLeak >= 1
			&& p.preheat >= 0 && p.preheat <= 1.2f && p.swingPivot >= 0 && p.swingPivot <= 3000
			&& p.swingDamping > 0 && p.swingDamping <= 1 && p.swingMax >= 0 && p.swingMax <= 0.25f
			&& p.swingGust >= 0 && p.swingGust <= 1 && p.tipGain >= 0 && p.tipGain <= 1
			&& p.touchdownDip >= 0 && p.touchdownDip <= 10 && p.assistHeight >= 0 && p.assistHeight <= 10000
			&& p.assistSink > 0.2f && p.assistSink <= 5 && p.breathe >= 0 && p.breathe <= 0.05f
			&& p.liftHeave >= 0 && p.liftHeave <= 40 && p.spin >= 0 && p.spin <= 0.5f;
	}
}
