#pragma once
class Actor;
struct Sound;
namespace Drivables::SoundPlayback {
	struct Source;
}
namespace Drivables::MountSwimming
{
	struct State
	{
		bool livingMountSwimming = false;	//the controller is in its swimming state
		bool entered = false;
		UInt8 livingMountSwimClip = 0xFF;	//swim loop playing over the held idle
		float livingMountSwimSwitch = 0;
		float livingMountSwimEnter = 0;	//seconds of the splash clip left
		float livingMountSplashPending = 0;	//the splash waits for the slot to settle at idle
		bool loopOn = false;
		bool left = false;
		float loopLevel = 0; //linear loop gain, chases the water it sits in
	};
	bool Observe(State& state, Actor* mount);
	void Update(State& state, Actor* mount, UInt8& solo, bool& soundAirborne,
		UInt8 currentGroup, float speed, float steer, float dt, float normalSpeed,
		bool impactAudio, const SoundPlayback::Source& source, Sound& loop, float loopGain, float depth);
	void Stop(State& state, Sound& loop, bool tracePlayer);
}
