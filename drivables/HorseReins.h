#pragma once

class Actor;
struct AnimData;

namespace HorseReins
{
	struct Frame
	{
		Actor* horse;
		Actor* rider;
		AnimData* horseAnimation;
		AnimData* riderAnimation;
		bool enabled, visible, held;
	};
	void Update(unsigned slot, const Frame& frame);
	void Clear(unsigned slot);
}
