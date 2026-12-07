#pragma once

namespace Drivables::HullStrikes {
	void Limit();
	void Sample();

	//limits what the solver did before any of the frame's own forces, then samples the hulls once they are in
	struct Frame {
		Frame() { Limit(); }

		~Frame() { Sample(); }
	};
}
