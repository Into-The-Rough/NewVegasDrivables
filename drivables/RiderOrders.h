#pragma once

class Actor;
class TESForm;

//a census rider keeps the placement's identity and runs the road's orders, not its home schedule
namespace Drivables::RiderOrders {
	//[Census] sOrders in DrivablesTraffic.ini, the npc base whose ai packages census riders run
	void ReadSettings(const char* path);
	//null when unset or not an actor base
	TESForm* Orders();
	//the rider's own created base takes the packages of orders, false leaves a shared base alone
	bool Take(Actor* rider, TESForm* orders);
}
