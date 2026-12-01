#pragma once
#include "drivables/BodyDeformation.h"

namespace Drivables::BodyDeformation
{
	inline Shot capturedShot;
	inline unsigned queuedShots=0,appliedFuelCaps=0;
	Shot CaptureShot(Projectile*,TESObjectREFR*,const NiVector3&) { return capturedShot; }
	void QueueShot(const Shot&) { ++queuedShots; }
}

static void ApplyFuelCapShot(const Drivables::BodyDeformation::Shot&) { ++Drivables::BodyDeformation::appliedFuelCaps; }
