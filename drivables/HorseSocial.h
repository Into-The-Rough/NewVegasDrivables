#pragma once

namespace Drivables::HorseSocial
{
	void Update(float dt, bool gameplay);
	void Whistle(unsigned horse);
	bool Busy(unsigned horse);
	void Reset();
}
