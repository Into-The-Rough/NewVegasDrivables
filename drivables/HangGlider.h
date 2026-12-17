#pragma once

#include "dynamics/FlightPlanner.h"

class TESObjectREFR;
struct ImDrawList;
struct ImVec2;
struct NVSEEventManagerInterface;

namespace Drivables {
	struct VehicleSessionState;
	struct Config;

	namespace HangGlider {
		constexpr UInt32 kVehicleBase = 0x000E70;
		constexpr UInt32 kPackItemBase = 0x000E75;

		//register native ondrop handler for deploying packed hang gliders from pip-boy
		void Register(NVSEEventManagerInterface* events);
		//per-frame player pass: inputs, thermal dust, streamer ribbon, audio, pack deployment
		void Update(float dt);
		//flight shadow pass: owns glider velocity and coordinated bank yaw rate
		void Command(VehicleSessionState& bank, const FlightPlanner::Snapshot& snap, FlightPlanner::Command& cmd, float dt);
		//abandoned airborne glider glides gently downward instead of dropping straight
		bool Coast(UInt32 hullID, const Config& config, bool airborne, float dt, float& vx, float& vy, float& vz);
		//visual pitch and bank roll for ChassisPresentation (positive pitch = nose down, positive roll = right wing down)
		bool Pose(UInt32 hullID, float& pitch, float& roll);
		UInt32 Piloted();
		bool GaugeVisible();
		void DrawGauge(ImDrawList* draw, const ImVec2& display);
		void Release();
		void Reset();
	}
}
