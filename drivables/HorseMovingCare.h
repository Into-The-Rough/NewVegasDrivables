#pragma once
#include "HorseMotion.h"

namespace Drivables::HorseMovingCare
{
	struct Frame {
		HorseMotion::ActorPose horse, rider;
		unsigned gait;
		bool eligible;
		bool layersReady = true;
		bool poseReady = true;
	};
	enum class Result { None, Completed, Cancelled, Unavailable };
	bool Supported(unsigned gait);
	bool Request(unsigned horseID, unsigned riderID);
	void Update(const Frame& frame);
	bool OwnsPose(unsigned horseID, unsigned riderID);
	bool ContactReached(unsigned horseID, unsigned riderID);
	Result TakeResult(unsigned horseID, unsigned riderID);
	void Cancel(unsigned horseID, bool immediate);
	void Reset();
}
