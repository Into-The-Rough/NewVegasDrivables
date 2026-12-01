#include "nvse/GameAPI.h"
#include "WheelSurfaceRuntime.h"
#include "ContactSampling.h"
#include "MaterialApi.h"
#include "Log.h"
#include "CarCrush.h"
#include "RoadWetness.h"
#include "../dynamics/CarCrushSupport.h"
#include "../audio/BankLoopRuntime.h"

namespace Drivables
{
	extern Config s_cfgGlobal;
	UInt8 SurfaceClass(int material)
	{
		switch (material) {
			case kHavokStone:
			case kHavokGlass:
			case kHavokHeavyStone:
			case kHavokBrokenConcrete:
			case kHavokBottle:
			case kHavokTile:
				return 1; //hard
			case kHavokMetal:
			case kHavokHeavyMetal:
			case kHavokChain:
			case kHavokBottlecap:
			case kHavokElevator:
			case kHavokHollowMetal:
			case kHavokSheetMetal:
			case kHavokVehicleBody:
			case kHavokVehiclePartSolid:
			case kHavokVehiclePartHollow:
			case kHavokBarrel:
			case kHavokSodaCan:
			case kHavokPistol:
			case kHavokRifle:
			case kHavokShoppingCart:
			case kHavokLunchbox:
			case kHavokChainlink:
				return 2; //metal
			case kHavokWood:
			case kHavokHeavyWood:
				return 3; //wood
			default: return 0; //soft
		}
	}
}

namespace Drivables::WheelSurfaceRuntime
{
	float Friction(const Config& config, UInt8 surface)
	{
		float friction;
		switch (surface) {
			case 1: friction = config.gripHard; break;
			case 2: friction = config.gripMetal; break;
			case 3: friction = config.gripWood; break;
			default: friction = config.gripSoft; break;
		}
		friction *= RoadWetness::Grip(surface);
		if (friction < 0.05f) friction = 0.05f;
		else if (friction > 2.0f) friction = 2.0f;
		return friction;
	}

	void Advance(State& state, SessionAudio::State& audio, const Config& config,
		const DrivingDynamics::State& dynamics, const SuspensionContactFrame& frame, float dt)
	{
		float surfaceWeight[4] = {};
		for (int w = 0; w < 4; w++) {
			UInt8 observed = frame.material[w] >= 0 ? SurfaceClass(frame.material[w]) : state.wheelSurface[w];
			if (DrivingDynamics::AdvanceSurface(state.surfaceMemory[w], observed,
				frame.hit[w] && frame.material[w] >= 0, dt, 0.12f))
				Log("sim: surface w%d -> %u (material %d)", w, state.surfaceMemory[w].stable, frame.material[w]);
			state.wheelSurface[w] = state.surfaceMemory[w].stable;
			state.wheelMaterial[w] = frame.material[w];
			state.wheelMu[w] = Friction(config, state.wheelSurface[w]);
			if (config.tracked && frame.hit[w] && frame.groundTrace[w].valid)
				state.wheelMu[w]=CarCrushSupport::Grip(state.wheelMu[w],config.tracked,config.mass,
					s_cfgGlobal.carCrushMinMass,s_cfgGlobal.carCrushGripMult,CarCrush::IsBound(frame.groundTrace[w].ownerRefID));
			float load = dynamics.patch[w].normalLoad;
			if (load > 0) surfaceWeight[state.wheelSurface[w]] += load;
		}
		UInt8 dominant = state.surface;
		for (UInt8 cls = 0; cls < 4; cls++)
			if (surfaceWeight[cls] > surfaceWeight[dominant]) dominant = cls;
		if (DrivingDynamics::AdvanceSurface(state.aggregateSurfaceMemory, dominant,
			true, dt, 0.18f)) {
			state.surface = state.aggregateSurfaceMemory.stable;
			SessionAudio::SetRoadLoopSurface(audio, config, state.surface);
			Log("sim: surface aggregate -> %u", state.surface);
		}
	}
}
