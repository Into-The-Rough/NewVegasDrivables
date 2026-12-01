#pragma once
#include "RoadCorridor.h"

//every ride projected onto every road it stands on as a body: its forward along span, its across span and its speed along
//the forward way. the overlay is what a ride reads to find what is ahead of it and what is coming at it
namespace Lanes {
	//a body stood still for a while: under kStaticSpeed for kStaticTime
	constexpr float kStaticSpeed = .5f, kStaticTime = 2.0f;

	struct Body {
		const Ride* ride = nullptr;
		RideState* state = nullptr;
		uint32_t road = 0;
		uint8_t direction = 0;
		float along = 0, across = 0, halfWidth = 0;
		//forward along span of the body
		float s0 = 0, s1 = 0;
		//m/s along the forward way
		float forwardSpeed = 0;
	};

	inline Body MakeBody(const Ride& ride, RideState* state, const Road& road, uint32_t roadIndex, uint8_t direction, float along, float across)
	{
		Body b;
		b.ride = &ride;
		b.state = state;
		b.road = roadIndex;
		b.direction = direction;
		b.along = along;
		b.across = across;
		//a stood body keeps the yaw it stopped with, its width is its footprint, a moving one tracks its way within kTrackingYaw
		b.halfWidth = StandingWidth(ride, road, std::fabs(ride.speed) < kStaticSpeed ? 0.0f : kTrackingYaw);
		b.s0 = direction ? along - ride.front : along - ride.rear;
		b.s1 = direction ? along + ride.rear : along + ride.front;
		b.forwardSpeed = direction ? -ride.speed : ride.speed;
		return b;
	}

	//bodies per road, a ride on a shared stretch standing on the other road too
	inline void ProjectRides(const Input& input, RideState* (*slot)(State&, uint32_t), State& state, std::vector<std::vector<Body>>& bodies)
	{
		bodies.assign(input.roadCount, {});
		for (uint32_t i = 0; i < input.rideCount; ++i) {
			const Ride& ride = input.rides[i];
			if (ride.road >= input.roadCount || !input.roads[ride.road].ready) continue;
			RideState* rs = slot(state, ride.id);
			if (!rs) continue;
			bodies[ride.road].push_back(MakeBody(ride, rs, input.roads[ride.road], ride.road, ride.direction, ride.along, ride.across));
			for (uint32_t k = 0; input.links && k < input.linkCount; ++k) {
				const Link& link = input.links[k];
				float along = 0, across = 0;
				bool mapped = false;
				uint32_t other = 0;
				if (link.secondary == ride.road) {
					mapped = ToPrimary(link, ride.along, ride.across, along, across);
					other = link.primary;
				} else if (link.primary == ride.road) {
					mapped = ToSecondary(link, ride.along, ride.across, along, across);
					other = link.secondary;
				}
				if (!mapped || other >= input.roadCount || !input.roads[other].ready) continue;
				bool already = false;
				for (const Body& o : bodies[other]) already |= o.ride == &ride;
				if (already) continue;
				uint8_t d = link.reversed ? uint8_t(1 - ride.direction) : ride.direction;
				bodies[other].push_back(MakeBody(ride, rs, input.roads[other], other, d, along, across));
			}
		}
	}

	constexpr float kQueueReach = 1050.0f; //a stopped body with another thing this close ahead of it is a queue, not a blocker

	inline bool Standing(const Body& b) { return std::fabs(b.ride->speed) < kStaticSpeed && b.state->parked >= kStaticTime; }

	//whether the across spans of two bodies overlap with a gap kept between them
	inline bool Beside(float a, float wa, float b, float wb, float gap) { return std::fabs(a - b) < wa + wb + gap; }
}
