#pragma once
#include "CrowdTypes.h"

//what one spectator does this frame: idle or cheer by how close the racers are, bench sitters
//rise and sit back down, and a fast ride heading their way sends them running or ducking
namespace Drivables::CrowdBehaviour
{
	void Start(Spectator& s, bool bench);
	//true when the spectator was struck this frame
	bool Think(Spectator& s, CrowdScene& scene, float dt);
}
