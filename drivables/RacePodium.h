#pragma once

//the top three finishers' faces, photographed once as the race completes and held as textures while the results are up
namespace Drivables::RacePodium {
	//one call per racer, then Capture while every driver still has a body in the world
	void Offer(UInt32 driver, const char* name, bool player, bool finished, bool remote, float time);
	void Capture();
	void Release();
	bool Shown();
	//empty when nobody finished in that place
	const char* Name(unsigned place);
	//null draws as a placard
	void* Texture(unsigned place);
}
