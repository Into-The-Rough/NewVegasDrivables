#pragma once

class Actor;

//what an actor's arms play: every active sequence on its controller manager that keys an arm or the gun, developer builds only
namespace Drivables::ArmSequenceTrace {
	void Log(Actor* actor, const char* when);
}
