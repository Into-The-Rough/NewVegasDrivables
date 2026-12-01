#pragma once

#include "dynamics/FlightPlanner.h"
#include "dynamics/BalloonSwing.h"

struct ImDrawList;
struct ImVec2;

namespace Drivables {
	struct VehicleSessionState;
	struct Config;

	namespace Balloon {
		//player pass: burner and vent input, flamer fuel, flame, crown vent, light, sound
		void Update(float dt);
		//flight shadow pass: the balloon model owns the shell's velocity
		void Command(VehicleSessionState& bank, const FlightPlanner::Snapshot& snap, FlightPlanner::Command& cmd, float dt);
		//an abandoned balloon cools and drifts, vx vy vz carry the measured velocity in and the command out, m/s
		bool Coast(UInt32 hullID, const Config& config, bool airborne, float dt,
			float& vx, float& vy, float& vz);
		//the basket's swing, tip and touchdown give for the hull's presentation, heading clockwise from world +y
		bool Pose(UInt32 hullID, float heading, BalloonSwing::Pose& pose);
		//the player's balloon for the courses: on the ground or not, and the last touchdown's sink in m/s
		bool Basket(bool& grounded, float& sink);
		//the weather wind this many units over the ground, m/s
		void StillAir(const BalloonDynamics::Params& p, float height, float& x, float& y);
		//the envelope heat the model last held for a hull, false for one it never flew
		bool Heat(UInt32 hullID, float& heat);
		//the hull the player flies, 0 when none
		UInt32 Piloted();
		bool GaugeVisible();
		void DrawGauge(ImDrawList* draw, const ImVec2& display);
		void Release();
		void Reset();
	}
}
