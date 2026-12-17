#pragma once
#include "WanderSteer.h"
#include "ReinLaw.h"
#include "src/RoadLaneGeometry.h"
#include <algorithm>
#include <vector>

namespace RoadSectionFollow
{
	constexpr unsigned kMaxPoints = 4096;
	constexpr float kHurriedSpeedScale = 2.0f;
	constexpr float kMinLeg = 10, kMaxLeg = 500, kArrivalRadius = 45;
	//a parking spot is a place, not a point: the loop's last chord can leave the bike this far beside it
	constexpr float kParkingSlack = 120, kArrivalCreep = .5f;
	//seconds a person in the lane is given to walk on before the ride goes round them
	constexpr float kPersonPatience = 3;
	//seconds a ride ordered on stands under this pace before its lane counts as blocked by what no cast sees
	constexpr float kSnagPatience = 3, kSnagSpeed = .25f, kSnagPush = .5f;
	//seconds driving without headway along its road before the road counts as blocked
	constexpr float kStallLimit = 30;
	//a ride stopped this far inside the room it needs to swing out rolls straight back at this pace while this much lies clear behind
	constexpr float kBackSlack = 30, kBackPace = .8f, kBackClear = 60;
	//a ride pinned where its lane reads clear rolls back this many seconds, and takes no lane straight on until it is this far past where it was held
	constexpr float kBackOff = 1.5f, kPinnedSpan = 150;
	//a ride stops this far behind another, room for the one ahead to roll back off a snag and still have its clear room behind
	constexpr float kBackRoom = kBackClear + kBackOff * kBackPace * WanderSteer::kUnitsPerMetre;
	//seconds held until a ride takes any side with this much more room than the centre, the share of them after which it creeps through
	constexpr float kFrustration = 10, kFrustratedMargin = 40, kCreepThrough = .5f;
	//seconds held until the sides are tried across the road's whole width, a step of it further out each frame
	constexpr float kSearchAfter = 3;
	//seconds held until the sides are tried beyond the road's edge too, how far out its room runs, the m/s ridden out there
	constexpr float kLeaveAfter = 6, kBeyondReach = 320, kBeyondPace = 2.0f;
	//how far along the road a course beyond its edge is swept and its ground read
	constexpr float kBeyondLook = 350;
	//the furthest a ride backs away from a thing for the room to swing out onto a way round it
	constexpr float kSwingBack = 300;
	//m/s a ride out of patience creeps past a person who has not moved
	constexpr float kSqueezePace = .7f;
	//a course this far off the ride's heading starts to slow it, at twice that it rides the pace of a tight bend
	constexpr float kTurnSlow = .6f;
	constexpr unsigned kSearchSteps = 4, kBeyondSteps = 4;
	constexpr float kLaneApproach = 400, kLaneMargin = 15, kLaneGap = 30;
	constexpr float kLaneOffset = 100, kLanePassShift = 20;
	//full steering lock per second the follower may wind on
	constexpr float kSteerRate = 2.5f;
	constexpr float kPaceRise = 3.0f; //m/s a second the pace climbs toward what the road allows
	//throttle learnt a second for each m/s short of the pace while within the band of it, a ride this far over coasts
	constexpr float kHoldGain = .15f, kHoldBand = 1.0f, kCoast = .25f;
	constexpr float kRejoinPace = 4.0f; //m/s back onto the road from beside it
	//a ride knocked this far beyond the strip's edge is still steered back onto it
	constexpr float kRejoinReach = 800;
	constexpr float kWholeChord = 1.0e9f;
	struct Point { float x = 0, y = 0, z = 0; };
	struct Node
	{
		Point point;
		float halfWidth = 0, heightTolerance = 0, speedLimit = 0;
		bool passing = false;
	};
	struct Route
	{
		std::vector<Node> nodes;
		std::vector<float> distance;
		bool ready = false;
		bool keepRight = false;
	};
	struct Pose { Point point; float heading = 0; };
	enum class Phase { Driving, Arrived, Blocked, Invalid };
	//the far half of a lane's sweep between refreshes, where along the road it was blocked or a person stood
	struct Distant {
		float age = 1.0e9f, progress = 0, reach = 0, solidAt = 0, personAt = 0;
		float offset = 0, midOffset = 0;
		int side = 0;
		//what the far half struck, a kept result still names it
		unsigned hit = 0;
		bool complete = false, solid = false, person = false;
	};
	struct State
	{
		float progress = 0, progressAnchor = 0, stalled = 0;
		float passUntil = 0, passTime = 0, centreClearTime = 0, personWait = 0, snagged = 0;
		float steer = 0, pace = 0, hold = 0;
		//seconds stood behind what blocks its lane since it last made headway, where that headway was counted from
		float held = 0, heldAnchor = 0;
		//seconds stood in the side lane it took
		float stood = 0;
		//seconds left of rolling back off what pinned it, and the progress it goes round to
		float backOff = 0, pinnedUntil = 0;
		//the side course a search found, kept as it was swept while the ride goes round on it
		float shift = 0;
		//how far beyond the road's edge that course runs
		float beyond = 0;
		//units rolled back for the room to swing out onto it
		float backed = 0;
		unsigned search = 0;
		bool searched = false;
		int side = 0;
		Phase phase = Phase::Driving;
		bool parkedPass = false, backing = false;
		//creeping past a person its patience ran out on, until they are behind it
		bool squeezing = false;
		//its stop is taken, it keeps to the road's edge to park beside what has it
		bool beside = false;
		//what stands in the lane is a thing, no ride or person: the way round it needs no passing stretch
		bool solidAhead = false;
		Distant distant[3];
	};
	struct Input
	{
		Pose pose;
		float speed = 0, cruise = 4, dt = 0;
		//a ride whose pace is not the one the road's limits were written for takes the same share of its own
		float limitScale = 1;
		float brakeDecel = 3, halfWidth = 35, wheelbase = 86, steerLimit = .418879f;
		//a living mount turns at its rein's rate whatever its pace
		ReinLaw::Turn turn;
		float centreBegin = 0, centreEnd = 0;
		bool mayBorrow = true;
		//meeting an oncoming ride where the road is single file, keep as far right as the road allows
		bool squeeze = false;
		bool held = false;
		bool hurried = false;
	};
	struct Course
	{
		Point target, probeTarget;
		Point probeMid; //halfway to the probe target along the road, so a sweep bends with it
		float heading = 0, range = 0;
		float offset = 0, midOffset = 0;
		//how far aside of the ride's own line it runs
		float shift = 0;
		//how far beyond the road's edge it runs, over ground the road does not vouch for
		float beyond = 0;
		bool allowed = false;
	};
	struct Frame
	{
		Course courses[3];
		Course parkedCourse;
		float progress = 0, remaining = 0, endDistance = 0;
		float speedLimit = 0, range = 0, roadLimit = 0;
		float nearestGap = 0, heightError = 0;
		//how far ahead the steering aims
		float look = 0;
		const char* rejection = "invalid input";
		bool valid = false, rejoining = false;
		//the road's end lies inside the ride's own turning circle, no steering brings it nearer
		bool endInsideTurn = false;
		//the side courses are this frame's step of a search across the road
		bool searching = false;
		//the road leaves room to pass a parked ride in the lane aside, borrowing it or not
		bool parkedRoom = false;
	};
	struct Clearance
	{
		bool complete = false, supported = false;
		float solid = 0, person = 0;
		//what bounds the solid room first is another ride
		bool ride = false;
	};
	struct Probes {
		Clearance lanes[3];
		//a parked ride blocks the centre, the gap from its near side to the pass course's flank
		bool parked = false;
		float parkedGap = 0;
		//the same gap from each side course's flank to what stands in the centre, none where its body was not measured
		float sideGap[3] = {};
		//clear room straight behind the ride, read while something stands ahead of it
		float behind = 0;
		//what blocks the centre stands there, whoever else is about
		bool stands = false;
		//the person first in the centre lane is one of traffic's own on foot, who is not about to walk on
		bool afoot = false;
	};
	struct Command
	{
		float throttle = 0, brake = 1, steer = 0, pace = 0, reverse = 0;
		const char* reason = "";
		//what the pace was held to, the road's own limit, that after bends and rough ground, and the clear room ahead
		float roadLimit = 0, bentLimit = 0, roomLimit = 0;
	};

	inline bool Finite(Point p)
	{
		return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)
			&& std::fabs(p.x) <= 1.0e7f && std::fabs(p.y) <= 1.0e7f && std::fabs(p.z) <= 1.0e6f;
	}
	inline float Distance(Point a, Point b)
	{
		return std::hypot(a.x - b.x, a.y - b.y);
	}
	inline Point Lerp(Point a, Point b, float t)
	{
		return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
			a.z + (b.z - a.z) * t };
	}
	inline float Project(Point p, Point a, Point b)
	{
		float dx = b.x - a.x, dy = b.y - a.y;
		return WanderSteer::Clamp(((p.x - a.x) * dx + (p.y - a.y) * dy)
			/ (dx * dx + dy * dy), 0, 1);
	}

	inline const char* Prepare(Route& route)
	{
		route.ready = false;
		route.distance.clear();
		if (route.nodes.size() < 2 || route.nodes.size() > kMaxPoints) return "point count";
		float total = 0;
		for (unsigned i = 0; i < route.nodes.size(); ++i) {
			const Node& n = route.nodes[i];
			if (!Finite(n.point) || !std::isfinite(n.halfWidth) || n.halfWidth < 40 || n.halfWidth > 1000
				|| !std::isfinite(n.heightTolerance) || n.heightTolerance < 5 || n.heightTolerance > 150
				|| !std::isfinite(n.speedLimit) || n.speedLimit <= 0 || n.speedLimit > 50)
				return "invalid road point";
			if (i) {
				float leg = Distance(n.point, route.nodes[i - 1].point);
				if (!std::isfinite(leg) || leg < kMinLeg || leg > kMaxLeg) return "point spacing";
				total += leg;
			}
			route.distance.push_back(total);
		}
		route.ready = true;
		return nullptr;
	}

	inline unsigned Segment(const Route& route, float progress)
	{
		auto it = std::upper_bound(route.distance.begin(), route.distance.end(), progress);
		unsigned next = (unsigned)(it - route.distance.begin());
		return next < 1 ? 0 : (std::min)(next - 1, (unsigned)route.nodes.size() - 2);
	}
	inline Point At(const Route& route, float progress, float offset = 0)
	{
		if (route.keepRight) return RoadLaneGeometry::At(route, progress, offset, true);
		unsigned i = Segment(route, progress);
		float t = WanderSteer::Clamp((progress - route.distance[i])
			/ (route.distance[i + 1] - route.distance[i]), 0, 1);
		Point point = Lerp(route.nodes[i].point, route.nodes[i + 1].point, t);
		if (offset) {
			Point a = route.nodes[i].point, b = route.nodes[i + 1].point;
			float tangent = std::atan2(b.x - a.x, b.y - a.y);
			point.x += std::cos(tangent) * offset;
			point.y -= std::sin(tangent) * offset;
		}
		return point;
	}
	//rise is height allowed over the road's own tolerance, what a chord back from a bank still stands at part of the way down
	inline bool InStrip(const Route& route, unsigned segment, Point p, float radius, float rise = 0)
	{
		const Node& a = route.nodes[segment];
		const Node& b = route.nodes[segment + 1];
		Point nearest = Lerp(a.point, b.point, Project(p, a.point, b.point));
		float edge = (std::min)(a.halfWidth, b.halfWidth), gap = Distance(p, nearest);
		//beside the strip the ground may stand off the road's level by as much as it lies out
		return edge - radius > 0 && gap <= edge - radius
			&& std::fabs(p.z - nearest.z) <= (std::min)(a.heightTolerance, b.heightTolerance) + (std::max)(0.0f, gap - edge) + rise;
	}
	//how far a point stands off the road's level beyond the tolerance of the nearest of these segments
	inline float Rise(const Route& route, unsigned begin, unsigned end, Point p)
	{
		float rise = 0, best = 1.0e9f;
		for (unsigned i = begin; i <= end; ++i) {
			const Node& a = route.nodes[i];
			const Node& b = route.nodes[i + 1];
			Point nearest = Lerp(a.point, b.point, Project(p, a.point, b.point));
			float gap = Distance(p, nearest);
			if (gap >= best) continue;
			best = gap;
			rise = (std::max)(0.0f, std::fabs(p.z - nearest.z) - (std::min)(a.heightTolerance, b.heightTolerance));
		}
		return rise;
	}
	inline bool ChordInside(const Route& route, unsigned begin, unsigned end,
		Point from, Point to, float radius, float fromRadius = kWholeChord)
	{
		//keep work bounded at closely spaced points; shorten lookahead instead of skipping a corner
		if (end > begin + 12) return false;
		//a chord from a bank beside the road comes down to its level as it runs, as its clearance closes on the strip
		const float rise = fromRadius >= radius ? 0 : Rise(route, begin, end, from);
		for (unsigned sample = 0; sample <= 16; ++sample) {
			Point p = Lerp(from, to, sample / 16.0f);
			//a chord from beyond the edge has a negative radius there and closes on the strip as it runs
			float clearance = fromRadius >= radius ? radius : fromRadius + (radius - fromRadius) * (sample / 16.0f);
			bool inside = false;
			for (unsigned i = begin; i <= end; ++i)
				if (InStrip(route, i, p, clearance, rise * (1 - sample / 16.0f))) {
					inside = true;
					break;
				}
			if (!inside) return false;
		}
		return true;
	}
	inline bool Valid(const Input& in)
	{
		return Finite(in.pose.point) && std::isfinite(in.pose.heading)
			&& std::isfinite(in.speed) && std::fabs(in.speed) <= 100
			&& std::isfinite(in.cruise) && in.cruise > 0 && in.cruise <= 50
			&& std::isfinite(in.limitScale) && in.limitScale > 0 && in.limitScale <= 10
			&& std::isfinite(in.dt) && in.dt > 0 && in.dt <= .2f
			&& std::isfinite(in.brakeDecel) && in.brakeDecel > 0 && in.brakeDecel <= 30
			&& std::isfinite(in.halfWidth) && in.halfWidth > 0 && in.halfWidth <= 300
			&& std::isfinite(in.wheelbase) && in.wheelbase > 0 && in.wheelbase <= 1000
			&& std::isfinite(in.steerLimit) && in.steerLimit > 0 && in.steerLimit <= 1.5f
			&& ReinLaw::Valid(in.turn);
	}
	inline bool Valid(const State& state)
	{
		return state.side >= -1 && state.side <= 1 && state.phase <= Phase::Invalid
			&& std::isfinite(state.progress) && state.progress >= 0
			&& std::isfinite(state.progressAnchor) && state.progressAnchor >= 0
			&& std::isfinite(state.stalled) && state.stalled >= 0
			&& std::isfinite(state.passUntil) && state.passUntil >= 0
			&& std::isfinite(state.passTime) && state.passTime >= 0
			&& std::isfinite(state.centreClearTime) && state.centreClearTime >= 0
			&& std::isfinite(state.snagged) && state.snagged >= 0
			&& std::isfinite(state.backOff) && state.backOff >= 0 && std::isfinite(state.pinnedUntil)
			&& std::isfinite(state.held) && state.held >= 0 && std::isfinite(state.heldAnchor) && std::isfinite(state.stood) && state.stood >= 0 && std::isfinite(state.shift)
			&& std::isfinite(state.beyond) && state.beyond >= 0 && state.beyond <= kBeyondReach && std::isfinite(state.backed) && state.backed >= 0
			&& std::isfinite(state.steer) && std::fabs(state.steer) <= 1
			&& std::isfinite(state.pace) && state.pace >= 0;
	}

	inline Frame Plan(const Route& route, const State& state, const Input& in)
	{
		Frame frame;
		if (!route.ready || !Valid(in) || !Valid(state)
			|| state.progress < 0 || state.progress > route.distance.back()) return frame;
		unsigned start = Segment(route, state.progress), segment = start;
		float best = 1.0e9f, progress = state.progress;
		//a nearby hairpin or crossing cannot become a shortcut to a later leg
		float advance = (std::max)(40.0f, std::fabs(in.speed) * 70 * in.dt * 2);
		float cornerRoom = (std::max)(0.0f, (std::min)(route.nodes[start].halfWidth,
			route.nodes[start + 1].halfWidth) - in.halfWidth);
		float maxAdvance = advance + 2 * cornerRoom;
		unsigned end = (std::min)(start + 2, (unsigned)route.nodes.size() - 2);
		frame.rejection = "outside road strip";
		frame.nearestGap = 1.0e9f;
		//the segment just left still holds a ride standing past its end where the next one narrows
		auto locate = [&](float radius) {
			for (unsigned i = start ? start - 1 : 0; i <= end; ++i) {
				if (i > start && state.progress + advance + cornerRoom < route.distance[i]) break;
				Point a = route.nodes[i].point, b = route.nodes[i + 1].point;
				float t = Project(in.pose.point, a, b);
				float along = route.distance[i] + t * (route.distance[i + 1] - route.distance[i]);
				Point nearest = Lerp(a, b, t);
				float gap = Distance(in.pose.point, nearest);
				if (gap < frame.nearestGap) {
					frame.nearestGap = gap;
					frame.heightError = in.pose.point.z - nearest.z;
				}
				//beyond the edge a ride is placed by where it stands along the road, never drawn back to a leg it has passed the end of
				float reached = radius < 0 ? route.distance[i] + ((in.pose.point.x - a.x) * (b.x - a.x) + (in.pose.point.y - a.y) * (b.y - a.y)) / Distance(a, b) : along;
				if (reached > state.progress + maxAdvance || !InStrip(route, i, in.pose.point, radius)) continue;
				if (gap < best) {
					best = gap;
					progress = (std::max)(state.progress, along);
					segment = i;
				}
			}
		};
		locate(0);
		if (best == 1.0e9f) locate(-kRejoinReach);
		if (best == 1.0e9f) return frame;
		//an overshoot of the margin or a shove off the strip steers back, its chord closing on the road as it runs
		float fromRadius = (std::min)(in.halfWidth,
			(std::min)(route.nodes[segment].halfWidth, route.nodes[segment + 1].halfWidth) - best - .1f);
		frame.rejoining = fromRadius < in.halfWidth;
		frame.progress = progress;
		frame.remaining = route.distance.back() - progress;
		frame.endDistance = Distance(in.pose.point, route.nodes.back().point);
		{
			Point end = route.nodes.back().point;
			float dx = end.x - in.pose.point.x, dy = end.y - in.pose.point.y;
			float ahead = dx * std::sin(in.pose.heading) + dy * std::cos(in.pose.heading);
			float beside = std::fabs(dx * std::cos(in.pose.heading) - dy * std::sin(in.pose.heading));
			float radius = in.wheelbase / std::tan(in.steerLimit);
			frame.endInsideTurn = std::hypot(ahead, beside - radius) < radius;
		}
		frame.speedLimit = (std::min)(in.cruise, route.nodes[segment].speedLimit * in.limitScale * (in.hurried ? kHurriedSpeedScale : 1.0f));
		frame.range = WanderSteer::FeelerRange((std::max)(std::fabs(in.speed), in.cruise), in.brakeDecel);
		float bend = 0;
		unsigned foresight = Segment(route, (std::min)(route.distance.back(), progress + frame.range));
		float previousHeading = in.pose.heading;
		for (unsigned i = segment; i <= foresight; ++i) {
			Point a = route.nodes[i].point, b = route.nodes[i + 1].point;
			float h = std::atan2(b.x - a.x, b.y - a.y);
			bend = (std::max)(bend, std::fabs(std::remainder(h - previousHeading, 6.28318530718f)));
			frame.speedLimit = (std::min)(frame.speedLimit, route.nodes[i + 1].speedLimit * in.limitScale * (in.hurried ? kHurriedSpeedScale : 1.0f));
			previousHeading = h;
		}
		//a short sight line chases each change of lane width before the previous turn settles
		constexpr float kReinedLookaheadWheelbases = 0.75f;
		float shortest = (std::max)(110.0f, (ReinLaw::Reined(in.turn) ? kReinedLookaheadWheelbases : 2.0f) * in.wheelbase);
		const float feeler = frame.range, limit = frame.speedLimit;
		//a ride keeps to its own side where the road has the room for its line, and closes on the centre where it has not.
		//where no chord of its width lies in the strip it rides to the next point of its road, the one chord that always does
		const float keeps[] = {1.0f, .5f, 0.0f, 0.0f};
		for (int pass = 0; pass < 4; ++pass) {
			const float keep = keeps[pass];
			const bool pointwise = pass == 3;
			frame.speedLimit = limit;
			float look = WanderSteer::Clamp(std::fabs(in.speed) * 70 * .8f, shortest, (std::max)(500.0f, shortest));
			unsigned next = segment + 1;
			if (pointwise) {
				if (route.distance[next] - progress < 1 && next + 1 < route.nodes.size()) ++next;
				look = route.distance[next] - progress;
			}
			float right = 0, room = 0, opposite = 0;
			const bool edgeward = in.squeeze || state.beside;
			if (route.keepRight) {
				room = RoadLaneGeometry::Room(route, segment, segment, in.halfWidth, kLaneMargin);
				right = keep * (edgeward ? room : RoadLaneGeometry::Offset(route, segment, segment, in.halfWidth, kLaneMargin, kLaneOffset, kLaneGap));
				opposite = right;
			}
			auto laneOffset = [&](float along, float offset, bool centre = true) {
				if (!route.keepRight) return offset;
				unsigned local = Segment(route, along);
				offset = (right > 0 ? offset / right : 1) * keep * (edgeward ? RoadLaneGeometry::Room(route, local, local, in.halfWidth, kLaneMargin) : RoadLaneGeometry::Offset(route, local, local, in.halfWidth, kLaneMargin, kLaneOffset, kLaneGap));
				//the lanes close on the stop at the road's end, a ride whose stop is taken stays out at the edge
				float scale = state.beside ? 1 : WanderSteer::Clamp((route.distance.back() - along) / kLaneApproach, 0, 1);
				if (centre && in.centreEnd > in.centreBegin && along > in.centreBegin && along < in.centreEnd) {
					float blend = (std::min)(200.0f, (in.centreEnd - in.centreBegin) * .25f);
					scale *= WanderSteer::Clamp((std::max)(1 - (along - in.centreBegin) / blend,
													1 - (in.centreEnd - along) / blend),
						0, 1);
				}
				return offset * scale;
			};
			const float openLook = look;
			float reach = (std::min)(route.distance.back(), progress + look);
			unsigned targetSegment = Segment(route, reach);
			Point target = pointwise ? route.nodes[next].point : At(route, reach, laneOffset(reach, right));
			for (unsigned retry = 0; retry < 5; ++retry) {
				if (pointwise || ChordInside(route, segment, targetSegment, in.pose.point, target, in.halfWidth, fromRadius)) break;
				look *= .5f;
				reach = (std::min)(route.distance.back(), progress + look);
				targetSegment = Segment(route, reach);
				target = At(route, reach, laneOffset(reach, right));
			}
			float offset = kLaneOffset;
			float probeLook = pointwise ? look : feeler;
			unsigned probeSegment = Segment(route, (std::min)(route.distance.back(), progress + probeLook));
			Point probeTarget = pointwise ? target : At(route, progress + probeLook, laneOffset(progress + probeLook, right));
			for (unsigned retry = 0; retry < 5; ++retry) {
				if (pointwise || ChordInside(route, segment, probeSegment, in.pose.point, probeTarget, in.halfWidth, fromRadius)) break;
				probeLook *= .5f;
				probeSegment = Segment(route, (std::min)(route.distance.back(), progress + probeLook));
				probeTarget = At(route, progress + probeLook, laneOffset(progress + probeLook, right));
			}
			frame.range = Distance(in.pose.point, probeTarget);
			float midAlong = (std::min)(route.distance.back(), progress + probeLook * .5f);
			const bool underWay = frame.remaining > kLaneApproach && !frame.rejoining;
			bool passing = underWay;
			float edge = 1.0e9f;
			for (unsigned i = segment; i <= (std::max)(targetSegment, probeSegment) + 1; ++i) {
				frame.speedLimit = (std::min)(frame.speedLimit, route.nodes[i].speedLimit * in.limitScale * (in.hurried ? kHurriedSpeedScale : 1.0f));
				offset = (std::min)(offset, route.nodes[i].halfWidth - in.halfWidth - kLaneMargin);
				edge = (std::min)(edge, route.nodes[i].halfWidth - in.halfWidth - kLaneMargin);
				passing = passing && route.nodes[i].passing;
			}
			frame.searching = underWay && !state.side && state.held >= kSearchAfter;
			auto planCourse = [&](Course& course, int side, bool parkedPass) {
				float shift = offset * side;
				if (route.keepRight) {
					float left = (std::max)(0.0f, right - in.halfWidth - kLaneMargin);
					shift = parkedPass ? -right - opposite : side < 0 ? -(std::min)(kLaneOffset, left)
																	  : side * (std::min)(kLaneOffset, room - right);
				}
				//a search steps each side out to the road's edge, the course it finds is ridden as it was swept
				const bool found = side && state.side == side && state.searched;
				const bool search = side && !parkedPass && (found || frame.searching);
				float beyond = 0;
				if (found) {
					shift = state.shift;
					beyond = state.beyond;
				} else if (search) {
					float span = route.keepRight ? side < 0 ? right + room : room - right : edge;
					//the road's own width is stepped through first, a ride held on tries past its edge as well
					unsigned step = state.search % (kSearchSteps + (state.held >= kLeaveAfter ? kBeyondSteps : 0));
					if (step < kSearchSteps) shift = side * (std::max)(0.0f, span) * float(step + 1) / kSearchSteps;
					else beyond = kBeyondReach * float(step - kSearchSteps + 1) / kBeyondSteps;
				}
				//a course beyond the edge keeps its distance from the edge where it runs, whatever the lanes do
				auto outside = [&](float along) {
					unsigned local = Segment(route, (std::min)(along, route.distance.back()));
					return side * (RoadLaneGeometry::Room(route, local, local, in.halfWidth, kLaneMargin) + beyond);
				};
				float laneMid = parkedPass ? (std::min)(midAlong, reach) : midAlong;
				if (beyond > 0) {
					//out there a ride is slow and looks no further than it needs to come round what blocks the road
					const float sweep = (std::max)(kBeyondLook, WanderSteer::FeelerRange(kBeyondPace, in.brakeDecel));
					//a ride backed off its place aims from where it stands, not from the place it backed off
					Point a = route.nodes[segment].point, b = route.nodes[segment + 1].point;
					const float own = (std::min)(progress, route.distance[segment] + ((in.pose.point.x - a.x) * (b.x - a.x) + (in.pose.point.y - a.y) * (b.y - a.y)) / Distance(a, b));
					const float aim = (std::min)(route.distance.back(), (std::max)(0.0f, own) + openLook);
					course.shift = outside(progress) - right;
					course.target = At(route, aim, outside(aim));
					course.offset = outside(progress + sweep);
					course.midOffset = outside(progress + sweep * .5f);
					course.probeTarget = At(route, progress + sweep, course.offset);
					course.probeMid = At(route, progress + sweep * .5f, course.midOffset);
				} else if (pointwise && !side) {
					course.shift = 0;
					course.target = course.probeTarget = target;
					course.offset = course.midOffset = 0;
					course.probeMid = Lerp(in.pose.point, target, .5f);
				} else {
					course.shift = shift;
					course.target = At(route, reach, laneOffset(reach, right + shift, !parkedPass && !search));
					course.offset = laneOffset(progress + probeLook, right + shift, !parkedPass && !search);
					course.midOffset = laneOffset(laneMid, right + shift, !parkedPass && !search);
					course.probeTarget = At(route, progress + probeLook, course.offset);
					course.probeMid = At(route, laneMid, course.midOffset);
				}
				course.beyond = beyond;
				course.range = Distance(in.pose.point, course.probeTarget);
				course.heading = Distance(in.pose.point, course.target) > .1f
					? std::atan2(course.target.x - in.pose.point.x, course.target.y - in.pose.point.y)
					: in.pose.heading;
				//ground beyond the edge is no part of the strip, what is swept and probed there decides it
				course.allowed = beyond > 0
					|| ((!side || (search && std::fabs(shift) >= kLanePassShift) || ((passing || (parkedPass && underWay && state.solidAhead)) && (route.keepRight ? std::fabs(shift) >= kLanePassShift : offset >= 80)))
						&& (!parkedPass || (opposite >= in.halfWidth + kLaneMargin && ChordInside(route, Segment(route, laneMid), probeSegment, course.probeMid, course.probeTarget, in.halfWidth)))
						&& ChordInside(route, segment, targetSegment, in.pose.point, course.target, in.halfWidth, fromRadius)
						&& ChordInside(route, segment, probeSegment, in.pose.point, course.probeTarget, in.halfWidth, fromRadius));
			};
			if (route.keepRight) {
				planCourse(frame.parkedCourse, -1, true);
				frame.parkedRoom = frame.parkedCourse.allowed;
				frame.parkedCourse.allowed = frame.parkedRoom && in.mayBorrow;
			}
			for (int lane = 0; lane < 3; ++lane) {
				if (lane == 0 && route.keepRight && state.parkedPass && !state.searched && !frame.searching) frame.courses[lane] = frame.parkedCourse;
				else planCourse(frame.courses[lane], lane - 1, false);
			}
			frame.look = look;
			frame.roadLimit = frame.speedLimit;
			//a bend slows a ride against its own pace, the road's limit already carries what the road asks there
			frame.speedLimit = (std::min)(frame.speedLimit, in.cruise * (1.0f - .75f * WanderSteer::Clamp(bend / 1.2f, 0, 1)));
			if (frame.rejoining) frame.speedLimit = (std::min)(frame.speedLimit, kRejoinPace);
			//a ride out beyond the edge rides its course there whether or not a chord back to the road is open yet
			frame.valid = frame.courses[1].allowed || (state.side && state.searched && state.beyond > 0);
			//off its own side a ride has no side lane on the road to take either
			if (keep < 1) {
				for (int lane : {0, 2}) frame.courses[lane].allowed = frame.courses[lane].allowed && frame.courses[lane].beyond > 0;
				frame.parkedCourse.allowed = frame.parkedRoom = false;
			}
			if (frame.valid) break;
			if (!route.keepRight) pass = 2;
		}
		frame.rejection = frame.valid ? "" : "road chord leaves strip";
		return frame;
	}

	inline bool Clear(const Clearance& p)
	{
		return p.complete && p.supported && std::isfinite(p.solid) && p.solid >= 0
			&& std::isfinite(p.person) && p.person >= 0;
	}
	//travel along the road over which the follower's own steering, setting off straight, carries it from
	//shift to within gap of a lane to its left, infinite where it never gets there.
	//its aim on that lane stands ahead of it by that much until the ride has come within look of it
	inline float PullOut(const Input& in, float look, float shift, float gap, float ahead = 0)
	{
		if (!(gap > 0) || !(look > 0) || !std::isfinite(look) || !std::isfinite(shift) || !std::isfinite(ahead)
			|| !(in.wheelbase > 0) || !std::isfinite(in.wheelbase) || !(in.steerLimit > 0) || !std::isfinite(in.steerLimit))
			return INFINITY;
		const float limit = 8 * look + (std::max)(0.0f, ahead);
		const float steerLimit = (std::min)(in.steerLimit, 1.56f);
		const float step = (std::max)({look / 32, limit / 2048, 0.05f});
		//at a standstill the lock is wound on before the ride moves
		const float wind = std::isfinite(in.speed) && std::fabs(in.speed) > .1f ? kSteerRate * step / (std::fabs(in.speed) * 70) : 2;
		float across = shift, heading = 0, steer = 0, along = 0;
		for (unsigned iter = 0; across > gap && iter < 4096; ++iter) {
			if (along > limit) return INFINITY;
			float reach = (std::max)(look, ahead - along);
			float error = std::atan2(-across, reach) - heading;
			float rack = std::atan2(2 * in.wheelbase * std::sin(error), std::hypot(reach, across));
			steer += WanderSteer::Clamp(WanderSteer::Clamp(rack / steerLimit, -1, 1) - steer, -wind, wind);
			heading += std::tan(steer * steerLimit) / in.wheelbase * step;
			across += std::sin(heading) * step;
			along += std::cos(heading) * step;
		}
		return across > gap ? INFINITY : along;
	}
	inline Command Step(State& state, const Frame& frame, const Input& in, const Probes& probes)
	{
		Command out;
		if (!Valid(in) || !Valid(state)) { out.reason = "road or pose unavailable"; return out; }
		//the parked course offered in the left lane is taken below or not at all, a stopped follower keeps no pass
		const bool parkedLane = state.parkedPass;
		const float snag = state.snagged;
		state.snagged = 0;
		if (state.side != -1) state.parkedPass = false;
		if (!frame.valid) {
			if (!in.held && state.phase == Phase::Driving) {
				state.stalled += in.dt;
				if (state.stalled >= kStallLimit) state.phase = Phase::Blocked;
			}
			out.reason = "road or pose unavailable";
			return out;
		}
		if (state.phase != Phase::Driving) { out.reason = "road stopped"; return out; }
		if (in.held) { out.reason = "ride held"; return out; }
		state.progress = frame.progress;
		//only headway along the road eases a ride's frustration, changing its mind where it stands does not
		if (state.progress - state.heldAnchor >= 35 || state.progress < state.heldAnchor) {
			state.heldAnchor = state.progress;
			state.held = 0;
		}
		if (frame.remaining <= kArrivalRadius && (frame.endDistance <= kParkingSlack || frame.endInsideTurn)) {
			if (std::fabs(in.speed) < .3f) state.phase = Phase::Arrived;
			out.reason = "parking approach complete";
			return out;
		}
		float clear[3] = {};
		for (unsigned i = 0; i < 3; ++i)
			if (frame.courses[i].allowed && Clear(probes.lanes[i]))
				clear[i] = (std::min)(probes.lanes[i].solid, probes.lanes[i].person);
		bool person = Clear(probes.lanes[1]) && probes.lanes[1].person < frame.range;
		bool personFirst = person && probes.lanes[1].person <= probes.lanes[1].solid;
		state.personWait = personFirst ? state.personWait + in.dt : 0;
		//what stands in the lane inside the approach to the stop, a person there too, has the stop: a ride goes round nothing there, it rides up along the road's edge and parks beside what has it or as near behind as its room lets it
		const bool taken = (probes.stands || personFirst) && clear[1] < frame.remaining && frame.remaining - clear[1] <= kLaneApproach;
		state.beside = state.beside || taken;
		state.passTime = (std::max)(0.0f, state.passTime - in.dt);
		bool obstructed = clear[1] < frame.range;
		//held behind what blocks its lane a ride's frustration grows and widens what it takes
		const bool stuck = clear[state.side + 1] < (std::min)(frame.range, frame.courses[state.side + 1].range) && std::fabs(in.speed) < kArrivalCreep;
		if (stuck) state.held += in.dt;
		state.stood = state.side && stuck ? state.stood + in.dt : 0;
		const float standoff = in.hurried ? WanderSteer::kHurriedStandoff : WanderSteer::kObstacleStandoff;
		//behind a parked ride, the room its steering needs to come out clear of the ride's flank before reaching it
		const float pullOut = probes.parked ? PullOut(in, frame.look, frame.courses[1].midOffset - frame.parkedCourse.midOffset, probes.parkedGap) + standoff : 0;
		if (state.side) {
			state.centreClearTime = obstructed ? 0 : state.centreClearTime + in.dt;
			bool mustRejoin = !frame.courses[state.side + 1].allowed;
			bool canRejoin = Clear(probes.lanes[1]) && clear[1] > WanderSteer::kObstacleStandoff;
			//a pass is taken for the room it gives, a side lane with less than the centre has none
			bool pointless = clear[state.side + 1] + 100 < clear[1];
			if ((!state.passTime && state.progress >= state.passUntil && state.centreClearTime >= 1)
				|| ((mustRejoin || pointless) && canRejoin)) {
				state.side = 0;
				state.searched = false;
			}
			//stood in a side lane behind what blocks it a ride keeps no pass, it chooses again from where it stands
			if (state.side && state.stood >= kSearchAfter) {
				state.side = 0;
				state.searched = false;
				state.stood = 0;
			}
		}
		const bool snagged = snag >= kSnagPatience;
		//pinned where its lane reads clear, a ride rolls back off what holds its wheel and takes a line further out
		if (snagged && state.backOff <= 0 && probes.behind >= kBackClear) {
			state.backOff = kBackOff;
			state.pinnedUntil = state.progress + kPinnedSpan;
			state.side = 0;
			state.searched = false;
			state.stood = 0;
			state.held = (std::max)(state.held, kSearchAfter);
			++state.search;
		}
		if (state.backOff > 0) {
			state.backOff = probes.behind >= kBackClear ? (std::max)(0.0f, state.backOff - in.dt) : 0;
			if (state.backOff > 0) {
				state.steer += WanderSteer::Clamp(-state.steer, -kSteerRate * in.dt, kSteerRate * in.dt);
				state.pace = 0;
				out.steer = state.steer;
				out.brake = 0;
				out.reverse = WanderSteer::Clamp((kBackPace - std::fabs(in.speed)) * 2, 0, 1);
				out.reason = "backing off a snag";
				if ((state.stalled += in.dt) >= kStallLimit) {
					state.phase = Phase::Blocked;
					out = {};
					out.reason = "road blocked";
				}
				return out;
			}
		}
		const bool pinned = state.progress < state.pinnedUntil;
		bool stepped = false;
		const float fed = taken ? 0 : WanderSteer::Clamp(state.held / kFrustration, 0, 1);
		//a person who has stood through the whole of a ride's patience is crept past, what lies beyond them is met when the sweep finds it
		state.squeezing = personFirst && !taken && !state.side && (state.squeezing || fed >= 1);
		if (state.squeezing) {
			clear[1] = frame.courses[1].range;
			obstructed = person = false;
		}
		//travel over which a ride backed that much further off swings onto a side course clear of the thing in the centre by the lane margin, none where the thing was not measured against that course
		auto swing = [&](int lane, float back) {
			const Course& way = frame.courses[lane];
			float length = Distance(way.probeMid, way.probeTarget);
			if (!probes.sideGap[lane] || length <= 1) return 0.0f;
			float ux = (way.probeTarget.x - way.probeMid.x) / length, uy = (way.probeTarget.y - way.probeMid.y) / length;
			float across = std::fabs((in.pose.point.x - way.probeMid.x) * uy - (in.pose.point.y - way.probeMid.y) * ux);
			float ahead = (way.target.x - in.pose.point.x) * ux + (way.target.y - in.pose.point.y) * uy;
			//a course beyond the edge is aimed from where the ride stands, one on the road from the place it backed off
			return PullOut(in, frame.look, across, probes.sideGap[lane] - kLaneMargin, ahead + (way.beyond > 0 ? 0 : back));
		};
		//a way round is clear to its own horizon or well past what blocks the centre, frustration settles for less and for no room to swing out.
		//one a search finds round a thing is one the ride can swing onto from as far back as it will back
		auto open = [&](int lane) {
			if (!frame.courses[lane].allowed || !Clear(probes.lanes[lane])) return false;
			float needed = frame.courses[lane].range;
			if (obstructed) {
				needed = (std::min)(needed, (std::max)(220.0f, clear[1] + 100));
				needed = (std::min)(needed, needed + fed * (clear[1] + kFrustratedMargin - needed));
			}
			if (lane != 1 && frame.searching && state.solidAhead && obstructed && swing(lane, kSwingBack) > clear[1] + kSwingBack) return false;
			return clear[lane] >= needed - 1 && (fed >= kCreepThrough || !(lane == 0 && parkedLane && probes.parked && clear[1] < pullOut));
		};
		//a lane with no ground under it is left like a blocked one, for a side lane that has
		if (!taken && !state.side && (obstructed || snagged || pinned) && (Clear(probes.lanes[1]) || !probes.lanes[1].supported) && (!personFirst || probes.afoot || state.personWait >= kPersonPatience)) {
			bool left = open(0), right = open(2);
			int lane = left && (!right || clear[0] >= clear[2]) ? 0 : 2;
			if (left || right) {
				state.side = lane - 1;
				state.parkedPass = lane == 0 && parkedLane && !frame.searching;
				state.passTime = 4;
				state.passUntil = state.progress + (std::min)((obstructed ? clear[1] : 0) + 250, 700.0f);
				state.centreClearTime = 0;
				state.stood = 0;
				state.searched = frame.searching;
				state.shift = frame.courses[lane].shift;
				state.beyond = frame.courses[lane].beyond;
				state.backed = 0;
				stepped = true;
			}
		}
		if (state.side != -1) state.parkedPass = false;
		if (frame.searching && !stepped) ++state.search;
		int lane = state.side + 1;
		if (!frame.courses[lane].allowed || !Clear(probes.lanes[lane])) {
			state.stalled += in.dt;
			if (state.stalled >= kStallLimit) state.phase = Phase::Blocked;
			out.reason = !frame.courses[lane].allowed ? "lane course leaves the road" : "clearance unavailable";
			return out;
		}
		//stopped too near what stands ahead to swing out round it, a ride backs away for the room
		bool tight = !taken && fed < kCreepThrough && !state.side && probes.parked && frame.parkedRoom && std::isfinite(pullOut)
			&& clear[1] < pullOut - (state.backing ? 0 : kBackSlack) && (state.backing || std::fabs(in.speed) < kArrivalCreep);
		//setting out on a way round that a search found, short of the room to swing onto it a ride backs away from the thing ahead too
		if (state.side && state.searched && state.solidAhead && obstructed && Clear(probes.lanes[1]) && frame.courses[1].allowed && (state.backing || state.passTime > 0)) {
			float need = swing(lane, 0);
			tight = need > 0 && std::isfinite(need) && state.backed < kSwingBack && clear[1] < need - (state.backing ? 0 : kBackSlack) && (state.backing || std::fabs(in.speed) < kArrivalCreep);
		}
		state.backing = tight && probes.behind >= kBackClear;
		if (state.backing) {
			state.backed += std::fabs(in.speed) * WanderSteer::kUnitsPerMetre * in.dt;
			state.steer += WanderSteer::Clamp(-state.steer, -kSteerRate * in.dt, kSteerRate * in.dt);
			state.pace = 0;
			out.steer = state.steer;
			out.brake = 0;
			out.reverse = WanderSteer::Clamp((kBackPace - std::fabs(in.speed)) * 2, 0, 1);
			out.reason = "backing for room to go round";
			if (!person && (state.stalled += in.dt) >= kStallLimit) {
				state.phase = Phase::Blocked;
				out = {};
				out.reason = "road blocked";
			}
			return out;
		}
		float error = std::remainder(frame.courses[lane].heading - in.pose.heading, 6.28318530718f);
		float reach = (std::max)(1.0f, Distance(in.pose.point, frame.courses[lane].target));
		float rack = std::atan2(2 * in.wheelbase * std::sin(error), reach);
		float desiredSteer = WanderSteer::Clamp(rack / in.steerLimit, -1, 1);
		const bool reined = ReinLaw::Reined(in.turn);
		if (reined) desiredSteer = ReinLaw::Steer(in.turn, error, ReinLaw::Arc(in.speed * WanderSteer::kUnitsPerMetre, error, reach));
		//a course behind the ride is turned onto at full lock, the way it is already winding while the course lies near dead astern
		if (std::fabs(error) > 1.5707963f) {
			bool winding = std::fabs(error) > 2.6f && std::fabs(state.steer) > .1f;
			desiredSteer = (winding ? state.steer : error) < 0 ? -1.0f : 1.0f;
		}
		//the mount winds its own turn on and off, a wheel is wound by the follower
		if (reined) state.steer = desiredSteer;
		else state.steer += WanderSteer::Clamp(desiredSteer - state.steer, -kSteerRate * in.dt, kSteerRate * in.dt);
		out.steer = state.steer;
		//an unobstructed query ends at the known road horizon, not at a wall requiring standoff
		float stoppingRoom = clear[lane] >= frame.courses[lane].range
			? frame.courses[lane].range + standoff
			: clear[lane];
		if (probes.lanes[lane].ride && clear[lane] < frame.courses[lane].range)
			stoppingRoom = (std::min)(stoppingRoom, clear[lane] + standoff - kBackRoom);
		//behind a parked ride the road would take it past, it waits where it can still pull out
		if (!taken && fed < kCreepThrough && !state.side && probes.parked && frame.parkedRoom && std::isfinite(pullOut))
			stoppingRoom = (std::min)(stoppingRoom, clear[1] - pullOut + standoff);
		float room = WanderSteer::StoppableSpeed(stoppingRoom, in.brakeDecel, in.hurried);
		//a horizon swept clear is ridden toward however short it is, it runs on ahead of the ride
		if (clear[lane] >= frame.courses[lane].range) room = (std::max)(room, kArrivalCreep);
		//a ride holds no pace under its creep, short of that room it stands
		if (room < kArrivalCreep) room = 0;
		if (taken && !state.side && !room) {
			if (std::fabs(in.speed) < .3f) state.phase = Phase::Arrived;
			out = {};
			out.reason = "parking behind what stands at the stop";
			return out;
		}
		out.roadLimit = frame.roadLimit;
		out.bentLimit = frame.speedLimit;
		out.roomLimit = room;
		float wanted = (std::min)(frame.speedLimit, room);
		//a course well off the ride's heading is turned onto slowly, where its lock is widest
		wanted = (std::min)(wanted, in.cruise * (1.0f - .75f * WanderSteer::Clamp((std::fabs(error) - kTurnSlow) / kTurnSlow, 0, 1)));
		if (state.squeezing) wanted = (std::min)(wanted, kSqueezePace);
		const bool outside = state.side && state.searched && state.beyond > 0;
		if (outside) wanted = (std::min)(wanted, kBeyondPace);
		//parking uses actual remaining path length; the obstacle standoff must not stop it short
		float arrival = WanderSteer::StoppableSpeed(
			frame.remaining + WanderSteer::kObstacleStandoff - 20, in.brakeDecel);
		//the approach may slow to a walk but never to a standstill short of the spot
		wanted = (std::min)(wanted, (std::max)(arrival, kArrivalCreep));
		state.pace = (std::min)(wanted, state.pace + kPaceRise * (in.hurried ? kHurriedSpeedScale : 1.0f) * in.dt);
		out.pace = state.pace;
		out.brake = wanted <= .05f ? 1 : WanderSteer::Clamp((in.speed - state.pace - kCoast) * .8f, 0, 1);
		//a push in proportion to the shortfall settles short of the pace, the throttle that holds it is learnt near it
		float shortfall = state.pace - in.speed;
		if (wanted <= .05f) state.hold = 0;
		else if (std::fabs(shortfall) < kHoldBand) state.hold = WanderSteer::Clamp(state.hold + shortfall * kHoldGain * in.dt, 0, 1);
		if (out.brake == 0) out.throttle = WanderSteer::Clamp(shortfall * .6f + state.hold, 0, 1);
		//held where it stands while it means to move or pushes hard to: a crawl the throttle has wound up behind is a pin too.
		//a ride that stepped aside for the snag itself gets its time in the new lane, one searching past what blocks it is still counted
		if ((wanted >= kArrivalCreep || out.throttle >= kSnagPush) && std::fabs(in.speed) < kSnagSpeed) state.snagged = stepped && snagged ? 0 : snag + in.dt;
		if (state.progress - state.progressAnchor >= 35) {
			state.progressAnchor = state.progress;
			state.stalled = 0;
		}
		else if (!person) state.stalled += in.dt;
		if (state.stalled >= kStallLimit) {
			state.phase = Phase::Blocked;
			out = {};
			out.reason = "road blocked";
		} else if (state.stalled >= 10) out.reason = "road progress stalled";
		else if (person && wanted <= .05f) out.reason = "waiting for person";
		else if (state.snagged >= kSnagPatience) out.reason = "no headway in a clear lane";
		else if (state.squeezing) out.reason = "squeezing past a person";
		else if (outside) out.reason = "going round beside the road";
		else if (frame.rejoining) out.reason = "returning to road centre";
		else if (state.parkedPass) out.reason = "passing parked vehicle";
		return out;
	}
}
