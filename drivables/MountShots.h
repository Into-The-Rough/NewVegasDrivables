#pragma once

//a rider's own rounds pass the living mount under them, blasts still reach it
//a round that strikes the player or the horse under the player makes no pass-by sound
namespace Drivables::MountShots {
	//after HullShots::InitHooks, the ray site chains whatever sits there
	void InitHooks();
	void Refresh();
	void Reset();
}
