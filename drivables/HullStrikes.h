#pragma once

namespace Drivables {
	struct Config;
}

namespace Drivables::HullStrikes {
	//rides that balance, float or fly answer to their own models
	bool Eligible(const Config& c);
	void Limit();
	void Sample();

	//limits what the solver did before any of the frame's own forces, then samples the hulls once they are in
	struct Frame {
		Frame() { Limit(); }

		~Frame() { Sample(); }
	};
}
