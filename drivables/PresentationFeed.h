#pragma once

class InterfaceManager;

namespace Drivables::PresentationFeed
{
	//per frame: reads the player's ride and feeds hints, stingers and records
	void Update(float dt, InterfaceManager* ui);
}
