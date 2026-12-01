#pragma once
#include "dynamics/OccupantSway.h"

class NiNode;
class NiAVObject;
namespace Drivables { struct Config; }

namespace Drivables::OccupantSway
{
	constexpr unsigned kBones = 7;
	enum class Result : unsigned { NotRun, InvalidFrame, Negligible, InvalidBone, InvalidRotation, ArmSolve, HandReach, BendReversal, Applied };
	struct Diagnostics
	{
		Result result = Result::NotRun;
		unsigned attempts = 0;
		float gain = 0, miss = 0;
		bool captured = false;
	};
	struct Bone
	{
		UInt32 identity = 0;
		NiMatrix33 before, after;
	};
	struct State
	{
		OccupantMotion::State motion;
		Bone bones[kBones];
		UInt32 root = 0;
		bool applied = false, logged = false;
		Diagnostics diagnostic;
	};

	void Restore(State& state, NiNode* root);
	bool Eligible(const Config& config);
	bool Apply(State& state, NiNode* root, NiAVObject* vehicleFrame, bool driver, bool forwardY = false);
}
