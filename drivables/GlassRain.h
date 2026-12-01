#pragma once

//rain on the glass a driver looks out through, painted over the finished frame in first person
namespace Drivables::GlassRain {
	void LoadTuning();
	//once a frame: whether the player sits in a ride that has glass round them, and its speed in metres a second
	void Update(bool glazed, float speed, float dt);
	//takes the drops off the screen and keeps the glass as wet as it was, for frames the update is not run on
	void Hide();
	void Reset();
}
