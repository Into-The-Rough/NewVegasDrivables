#pragma once

//the textures a course's placed actors draw with, made before they are met and kept for the stay
namespace Drivables::RaceActorPreload {
	void Hold(const unsigned* bases, unsigned count);
	void Release();
}
