#pragma once

namespace Drivables { struct Config; }

namespace Drivables::FlatTyreFeel
{
	struct Frame
	{
		const float* deflate;	//six wheels, 0 inflated to 1 flat
		float speed;			//forward, metres per second, signed
		float limitG;			//the steering limit full lock asks for
		bool airborne;
		bool aiDriving;
		bool playerRide; //the ride the player is on, the only one the flap loop belongs to
	};
	bool Flat(const float* deflate);
	//steer share the flats pull the wheels toward their side with, right positive
	float Pull(const Config& c, const Frame& frame);
	//scale on the rolling resistance for the flats being dragged along
	float RollingMultiplier(const Config& c, const float* deflate);
	//flap loop for the worst flat, in-car feel for the player's own ride
	void Update(const Config& c, const Frame& frame);
	void Release();
}
