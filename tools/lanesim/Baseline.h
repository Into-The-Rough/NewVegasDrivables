#pragma once
#include "Vehicle.h"
#include "LaneDrive.h"
#include <cstdio>
#include <map>
#include <string>
#include <vector>

//a lone ride over the whole road with no statics, the unobstructed time to every point of its own along
namespace Sim {
	constexpr float kBaselineStep = 50.0f;

	class Baselines {
	public:
		explicit Baselines(const Lanes::Road& r) : road(r) {}

		//seconds from own along a to b, -1 when the lone ride never got that far
		float Time(const VehicleClass* cls, uint8_t direction, float cruise, float accel, float a, float b)
		{
			const std::vector<float>& t = Table(cls, direction, cruise, accel);
			auto at = [&](float own) {
				size_t i = size_t(std::max(0.0f, own) / kBaselineStep);
				return i < t.size() ? t[i] : -1.0f;
			};
			float ta = at(a), tb = at(b);
			return ta < 0 || tb < 0 ? -1.0f : tb - ta;
		}

	private:
		const Lanes::Road& road;
		std::map<std::string, std::vector<float>> tables;

		const std::vector<float>& Table(const VehicleClass* cls, uint8_t direction, float cruise, float accel)
		{
			char key[96];
			std::snprintf(key, sizeof key, "%s/%d/%.2f/%.2f", cls->name, direction, cruise, accel);
			auto found = tables.find(key);
			if (found != tables.end()) return found->second;
			std::vector<float>& t = tables[key];
			const float dt = 1.0f / 60;
			Body body;
			body.cls = cls;
			body.accel = accel;
			body.brake = cls->brake;
			body.climb = cls->climb;
			float along = Lanes::Forward(road, direction, 0);
			Lanes::Station st = Lanes::At(road, along);
			Lanes::Point p = Lanes::Place(road, along, Lanes::Lane(road, along, direction, cls->halfWidth));
			body.x = p.x;
			body.y = p.y;
			body.z = st.centre.z;
			body.heading = st.heading + (direction ? kPi : 0.0f);
			Lanes::Ride ride;
			ride.id = 1;
			ride.direction = direction;
			ride.halfWidth = cls->halfWidth;
			ride.front = cls->front;
			ride.rear = cls->rear;
			ride.accel = accel;
			ride.braking = cls->brake;
			ride.cruise = cruise;
			ride.livingMount = cls->livingMount;
			Lanes::State state;
			Lanes::DriveState drive;
			std::vector<Lanes::Plan> plans;
			float time = 0, limit = road.length / Lanes::kUnitsPerMetre / std::max(1.0f, cruise) * 3 + 120;
			t.push_back(0);
			for (; time < limit; time += dt) {
				Lanes::Point at{body.x, body.y, body.z};
				if (!Lanes::Locate(road, at, along, 600, st)) break;
				along = st.along;
				body.z = st.centre.z;
				float own = Lanes::Own(road, direction, along);
				while (t.size() * kBaselineStep <= own) t.push_back(time);
				float way = st.heading + (direction ? kPi : 0.0f);
				ride.along = along;
				ride.across = st.across;
				ride.speed = body.v * std::cos(body.heading - way);
				ride.onRoad = st.across <= st.right && st.across >= -st.left;
				Lanes::Input in;
				in.roads = &road;
				in.roadCount = 1;
				in.rides = &ride;
				in.rideCount = 1;
				in.dt = dt;
				Lanes::Step(state, in, plans);
				const Lanes::Plan* plan = Lanes::Find(plans, 1);
				if (!plan || plan->wait == Lanes::Wait::Arrived || plan->recovery == Lanes::Recovery::GiveUp) break;
				Lanes::Vehicle v;
				v.wheelbase = cls->wheelbase;
				v.steerLimit = SteerLimit(body.v, *cls);
				v.halfWidth = cls->halfWidth;
				v.front = cls->front;
				v.rear = cls->rear;
				v.braking = cls->brake;
				v.accel = accel;
				Lanes::Pose pose{{body.x, body.y, body.z}, body.heading};
				Lanes::Command c = Lanes::Drive(drive, road, direction, *plan, st, pose, body.v, v, Lanes::kFar, dt);
				float ahead = Lanes::At(road, along + 40).centre.z - Lanes::At(road, along - 40).centre.z;
				Advance(body, c, ahead / 80 * std::cos(body.heading - st.heading), dt);
			}
			return t;
		}
	};
}
