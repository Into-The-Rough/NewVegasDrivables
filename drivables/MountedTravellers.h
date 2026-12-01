#pragma once

namespace Drivables::MountedTravellers
{
	void Init();
	void Reload();
	void ProcessSettings();
	void Update(float dt);
	void Reset();
	UInt32 ActiveCount();
	//mounted travellers whose leader stands in a cell attached around the player
	UInt32 LoadedCount();
	bool OwnsPair(UInt32 rider, UInt32 horse);
	//a horse an attached traveller rides, whoever is on it now
	bool OwnsHorse(UInt32 horse);
	void ClaimHorse(UInt32 horse);
}
