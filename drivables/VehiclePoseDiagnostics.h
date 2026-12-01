#pragma once

class TESObjectREFR;
namespace HoverDynamics { struct State; }

namespace Drivables::VehiclePoseDiagnostics
{
	struct HoverPublicationState
	{
		bool publicationValid = false;
		bool publicationMissingLogged = false;
		bool publicationComplete = false;
		unsigned publicationFrames = 0;
		float publicationHover = 0;
		float publicationBaseLocalZ = 0;
		float publicationBaseWorldZ = 0;
		float publicationNodeWorldZ = 0;
		float publicationBodyZ = 0;
		float publicationNext = 8.0f;
	};
	void Observe(float dt, float rollDegrees, float preRailZ);
	void BeginMount();
	float PeakRoll();
	void ClearPeakRoll();
	void Trace(HoverPublicationState& state, TESObjectREFR* vehicle,
		bool hoverBike, const HoverDynamics::State& motion);
}
