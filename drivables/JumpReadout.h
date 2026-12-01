#pragma once

#include "dynamics/JumpJudge.h"

namespace Drivables::JumpReadout
{
	//true with the verdict once a jump is judged
	bool Update(const JumpJudge::Frame& frame, bool imperial, JumpJudge::Result& verdict);
	//the judge is measuring the current ride's jumps
	bool Active();
	void Clear();
}
