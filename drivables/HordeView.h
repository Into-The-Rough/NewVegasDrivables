#pragma once

struct NiBound;

namespace Drivables::HordeView {
	void Capture();
	void Reset();
	bool Visible(const NiBound& bound, float margin = 0);
}
