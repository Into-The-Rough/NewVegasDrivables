#pragma once

#include "LivingMount.h"

//ai drive actions onto a living mount's reins. every ai controller steers like a car
//for the way its reins ask the ride to travel, where the wheel turns the nose the other
//way while backing, and a horse turns with the rein the same way in either direction
namespace AiMountReins
{
	struct Actions
	{
		float throttle = 0, reverse = 0, brake = 0, steer = 0;
		float cruise = 0;	//m/s the throttle rein is capped at, zero leaves the sprint flag to pick
		bool sprint = false;
		//m/s a controller's governor holds the ride to. a living mount approaches its
		//rein's speed itself, so the rein asks for the pace outright whenever the
		//governor asks for no brake, a governor brake always reaches the mount
		float pace = 0;
	};

	//the reverse rein is the backing intent, at a standstill too so the pivot turns the
	//way the backing ride will. a roll backwards with no reverse rein steers forwards
	inline bool Backing(const Actions& a)
	{
		return a.reverse > 0;
	}

	inline float Rein(const Actions& a)
	{
		return Backing(a) ? -a.steer : a.steer;
	}

	inline LivingMount::Input Reins(const Actions& a)
	{
		LivingMount::Input in = { a.throttle, a.reverse, a.brake, Rein(a), a.sprint, false };
		if (a.pace > 0 && !(a.reverse > 0) && !(a.brake > 0)) {
			in.forward = 1.0f;
			in.cap = a.pace * 70.0f;
		}
		else if (a.cruise > 0.5f) in.cap = a.cruise * 70.0f;
		return in;
	}
}
