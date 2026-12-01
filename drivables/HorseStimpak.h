#pragma once

class Actor;

namespace Drivables::HorseStimpak
{
	struct Status
	{
		bool needed = false;
		SInt32 count = 0;
	};
	//count includes the player's stimpaks and any in the horse's saddlebags
	Status Read(Actor* horse);
	bool Use(Actor* horse);
}
