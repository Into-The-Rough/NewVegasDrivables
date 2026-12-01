#pragma once
#include "dynamics/CarCrushField.h"

class TESObjectREFR;
namespace DrivingDynamics { struct State; }
namespace Drivables { struct Config; struct SuspensionContactFrame; }

namespace Drivables::CarCrushContact
{
	void Capture(TESObjectREFR* vehicle,const Config& config,const SuspensionContactFrame& contacts,
		const DrivingDynamics::State& dynamics,float dt);
	unsigned Take(CarCrushField::Belt* out,unsigned capacity);
	void CaptureContact(const CarCrushField::Belt& belt);
	void Reset();
}
