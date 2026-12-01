#pragma once
#include "Geometry.h"
#include "LaneDrive.h"
#include "Metrics.h"
#include "Vehicle.h"

//one simulated ride: its physics body, what the lanes see of it and what it has done
namespace Sim {
	struct Car {
		uint32_t id = 0, road = 0;
		const VehicleClass* cls = nullptr;
		Body body;
		Lanes::Ride ride;
		Lanes::Station station;
		Lanes::DriveState drive;
		Lanes::Command command;
		Lanes::Plan plan;
		bool hasPlan = false;
		bool active = false, done = false, suspended = false, stalled = false, seen = false;
		float delay = 0, goalOwn = 0, kinematicSpeed = 0, parkedFor = 0;
		uint8_t direction = 0;
		Lanes::Wait lastWait = Lanes::Wait::None;
		Lanes::Recovery lastRecovery = Lanes::Recovery::None;
		bool inSection = false, swung = false;
		//the static its sweep last met while it stood held, and for how long, the engine learns it after kLearnAfter
		int32_t hitStatic = -1, heldBy = -1;
		float hitFor = 0, swept = Lanes::kFar, lastHitTime = -1;
		int32_t lastHit = -1, contact = -1;
		float contactTime = -10;
		//when its sweep first met the static it holds: how far, how fast, how far off its lane and how the far chord went
		uint8_t lastFar = 0, detectFar = 0;
		float detectDistance = 0, detectSpeed = 0, detectOff = 0;
		RideMetrics m;

		//the line the body was held to last frame and when it last jumped, for the tracking split
		float lastLine = 0, relaidAt = -1.0e9f;
		bool hadLine = false;
		//the path's foretold across at the next three profile steps, taken when the plan changes, judged as the body passes each
		struct Foretold {
			float ownS = 0, across = 0;
			uint8_t horizon = 0;
			bool live = false;
		} foretold[12];
		float lastLateral1 = 1.0e9f;
		Box Shape() const { return MakeBox(body.x, body.y, body.heading, cls->front, cls->rear, cls->halfWidth); }
	};
}
