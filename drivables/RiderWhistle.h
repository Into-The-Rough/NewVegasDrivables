#pragma once

//a traffic rider on foot whistles its own horse over: the horse comes at a run while the rider keeps walking to it
namespace Drivables::RiderWhistle {
	//asked each time the rider is sent on toward its horse, it calls once the horse is out of arm's reach and within earshot
	void Call(unsigned riderID, unsigned horseID);
	void Update(float dt);
	void Reset();
}
