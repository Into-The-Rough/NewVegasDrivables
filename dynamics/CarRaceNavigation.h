#pragma once
#include "RaceCore.h"
#include "RaceRoadSurface.h"
#include "RaceContactPolicy.h"

namespace CarRaceNavigation
{
	using namespace RaceCore;
	using RaceCore::Clamp;
	using RaceCore::kPi;
	constexpr unsigned kSegments=20;
	constexpr float kRefresh=.18f, kExpiry=.55f, kMargin=60, kCreep=2;
	constexpr float kCornerSpan=700;
	constexpr float kRailTrackingMargin=90;
	constexpr float kDirectionChangeSpeed=1;
	//slowest speed the sweep assumes for its own arrival, so a crawling car still credits
	//a moving one with the ground it will cover
	constexpr float kEtaSpeed=3;
	//how far a reverse plan backs, and the clearance two back-outs need beside each other
	constexpr float kReversePlan = 600, kBackOutMargin = 90;
	enum class Mode { Racing, Passing, Reversing, Shoving, Waiting };
	struct Path {
		Car poses[kSegments+1];
		float distances[kSegments+1]{};
		unsigned count=0;
		float length=0, lane=0, steering=0;
		bool reverse=false;
	};
	struct Hit {
		float room=0;
		unsigned id=0;
		PathStop stop=PathStop::Unknown;
		bool complete=false;
		float worldRoom = -1;
	};
	struct Obstacle {
		unsigned id=0;
		Point p;
		float mass=0, resistance=0, speed=0;
		bool movable=false;
	};
	struct Access {
		void* context=nullptr;
		Hit (*query)(void*,const Path&,unsigned)=nullptr;
		bool (*obstacle)(void*,unsigned,Point,Obstacle&)=nullptr;
		bool (*pushRoom)(void*,const Obstacle&,Point,float)=nullptr;
		//drivable surface height under a point, engine sampled. the route only knows
		//the racing line's height, which is not the height the hull has to clear
		bool (*ground)(void*,Point,float&)=nullptr;
		float time=0, mass=0, driveForce=0;
		bool ready=false, plan=false, priority=true;
		bool yieldBack=false;
		//the car this one hounds: followed on its bumper and tapped on the rear quarter into
		//corners, as far as the driver's aggression goes
		unsigned hounded=0;
	};
	struct Failure { unsigned id=0; Point p; };
	struct State {
		Path path;
		Hit hit;
		Mode mode=Mode::Waiting;
		Point anchor, previous, pushAnchor;
		float nextPlan=0, checkedAt=-100, stuck=0, reverseTravel=0;
		float holdLane=0, holdUntil=0, pushSpeed=0, pushStill=0, pushTravel=0;
		float room=0, requested=0, deviation=0, pace=0, lead=0;
		//how high the hull rides over the route's own surface height, learned while driving
		float ride=0;
		bool rideKnown=false;
		//0 nothing, 1 on the hounded car's bumper, 2 pressing its rear quarter into a corner
		unsigned hound=0;
		//the speed asked of the throttle and the curvature cap that bounded it, for the log
		float target=0, corner=0;
		unsigned pushID=0, passID=0, failedNext=0, choices=0, plans=0;
		float passSide=0, passUntil=0;
		Failure failures[4];
		bool observed=false, valid=false;
	};
	//the ground a straight back-out covers, the hull now through a full reverse plan behind it
	inline Car BackOutSweep(Car car)
	{
		car.p = car.p - Point{std::sin(car.heading), std::cos(car.heading), 0} * (kReversePlan * .5f);
		car.halfLength += kReversePlan * .5f;
		return car;
	}
	inline bool BackOutConflict(const Car& a, const Car& b)
	{
		return BodyGap(BackOutSweep(a), BackOutSweep(b)) < kBackOutMargin;
	}
	//stuck cars share a lease only with those whose back-outs could meet, the rest back out at once
	inline void LocalLease(EscapeLease& lease,const Car& car,const Car* cars,
		const EscapeCandidate* candidates,unsigned count,float time)
	{
		EscapeCandidate nearby[kRacers]; count=(std::min)(count,kRacers);
		for (unsigned i=0;i<count;++i) {
			nearby[i] = candidates[i];
			nearby[i].eligible = nearby[i].eligible && (cars[i].id == car.id || BackOutConflict(car, cars[i]));
		}
		unsigned previous=lease.owner;
		UpdateEscapeLease(lease,nearby,count,time);
		if (lease.owner!=previous) lease.until=time+8;
	}
	//in the way of the owner backing out. measured in the owner's frame, ours says nothing
	//once we have turned in a jam
	inline bool YieldBack(const Car& car,const Car& owner,float distance=850)
	{
		Point forward{std::sin(owner.heading),std::cos(owner.heading),0};
		Point delta=car.p-owner.p, side{forward.y,-forward.x,0};
		return owner.id != car.id && Dot(delta, forward) < 0 && Distance(car.p, owner.p) < distance
			&& std::fabs(Dot(delta, side)) < car.halfWidth + owner.halfWidth + kBackOutMargin;
	}
	inline bool NeedsRoom(const State& state)
	{
		return state.mode==Mode::Reversing || (state.stuck>1.2f && !state.pushID);
	}
	//forward speed of a named car in the traffic set, along our own heading
	inline float LeadSpeed(const Car* traffic, unsigned count, unsigned id, const Car& car)
	{
		if (!traffic || !id) return 0;
		Point forward{std::sin(car.heading),std::cos(car.heading),0};
		for (unsigned i=0;i<(std::min)(count,kTraffic);++i) {
			const Car& other=traffic[i];
			if (!other.present || other.id!=id) continue;
			Point theirs{std::sin(other.heading),std::cos(other.heading),0};
			return other.speed*Dot(theirs,forward);
		}
		return 0;
	}
	//gap from our nose to a named car's tail along our heading, negative once it is beside or
	//behind us
	inline float LeadGap(const Car* traffic, unsigned count, unsigned id, const Car& car)
	{
		if (!traffic || !id) return 0;
		Point f{std::sin(car.heading),std::cos(car.heading),0};
		for (unsigned i=0;i<(std::min)(count,kTraffic);++i) {
			const Car& other=traffic[i];
			if (!other.present || other.id!=id) continue;
			Point of{std::sin(other.heading),std::cos(other.heading),0}, os{of.y,-of.x,0};
			float extent=other.halfLength*std::fabs(Dot(of,f))+other.halfWidth*std::fabs(Dot(os,f));
			return Dot(other.p-car.p,f)-car.halfLength-extent;
		}
		return 0;
	}
	inline bool Following(const Car* traffic, unsigned count, unsigned id, const Car& car)
	{
		Point forward{std::sin(car.heading),std::cos(car.heading),0};
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
			const Car& other=traffic[i];
			if (!other.present || other.id!=id) continue;
			return Dot(other.p-car.p,forward)>0
				&& std::cos(Angle(other.heading-car.heading))>.7f
				&& (!car.racing || !other.racing || other.distance>=car.distance);
		}
		return false;
	}
	//where a moving car will be after a time. on the road it follows the track, anywhere
	//else it holds its heading. the offset from its projected sample is kept so a
	//prediction of zero time is the car itself
	inline Car Predict(const Track& track, const Car& other, float time)
	{
		if (!(time>0) || std::fabs(other.speed)<.5f) return other;
		Car at=other;
		Point forward{std::sin(other.heading),std::cos(other.heading),0};
		auto here=At(track,other.distance);
		float along=Dot(forward,here.forward);
		if (std::fabs(other.lateral)<track.halfWidth+150 && along>.7f) {
			at.distance=other.distance+other.speed*along*kUnits*time;
			auto there=At(track,at.distance);
			Point now=here.p+Point{here.forward.y,-here.forward.x,0}*other.lateral;
			Point then=there.p+Point{there.forward.y,-there.forward.x,0}*other.lateral;
			at.p=other.p+then-now; at.p.z=other.p.z+there.p.z-here.p.z;
			at.heading=Angle(other.heading+Angle(std::atan2(there.forward.x,there.forward.y)
				-std::atan2(here.forward.x,here.forward.y)));
		} else at.p=other.p+forward*(other.speed*kUnits*time);
		return at;
	}
	//steepest lane change whose swept body still fits the corridor beside the lane. a lane
	//near the edge only has room for a shallow approach, one in the middle has room for any
	inline float LaneSlope(const Track& track, const Car& car, float lane)
	{
		float room=track.halfWidth-std::fabs(lane);
		float reach=std::sqrt(car.halfWidth*car.halfWidth+car.halfLength*car.halfLength);
		if (room>=reach) return 4;
		if (room<=car.halfWidth) return 0;
		float yaw=std::atan2(car.halfLength,car.halfWidth)-std::acos(room/reach);
		return std::tan((std::max)(0.0f,yaw)*.9f);
	}
	//the aim point slides toward the lane instead of jumping to it, so a change toward the
	//edge is driven at the slope the corridor has room for
	inline float LaneAim(const Track& track, const Car& car, float lane, float look)
	{
		//limit the lane change's lateral acceleration, in both the sweep and the live steering.
		float speed=(std::max)(2.0f,std::fabs(car.speed));
		float change=car.cornerAcceleration*.75f*look/(2*speed*speed*kUnits);
		//close-quarters passes still need the full steering range at low speed.
		change=(std::max)(change,(10-speed)*.5f);
		float reach=look*(std::min)(LaneSlope(track,car,lane),(std::max)(.08f,change));
		float limit=(std::max)(0.0f,track.halfWidth-std::hypot(car.halfWidth,car.halfLength)-kRailTrackingMargin);
		//recovering lost rail clearance is a tracking correction unless the chosen lane is out there too
		float origin = Clamp(car.lateral, (std::min)(-limit, lane), (std::max)(limit, lane));
		return origin+Clamp(lane-origin,-reach,reach);
	}
	//margin scales the standing gap and the closing-speed buffer, a hounding driver keeps less
	inline float StopSpeed(float room, float braking, float speed=0, float margin=1)
	{
		return std::sqrt(2*(std::max)(.1f,braking)*(std::max)(0.0f,room-(kMargin+speed*kUnits*.4f)*margin)/kUnits);
	}
	//alongside the hounded car's rear quarter at a similar speed with a corner coming: the moment a
	//rival leans on the car ahead instead of lifting for it
	inline bool TapMoment(const Track& track, const Car& car, const Car* traffic, unsigned count, unsigned hounded)
	{
		if (!traffic || !hounded) return false;
		Point f{std::sin(car.heading),std::cos(car.heading),0}, r{f.y,-f.x,0};
		for (unsigned i=0;i<(std::min)(count,kTraffic);++i) {
			const Car& other=traffic[i];
			if (!other.present || other.id!=hounded) continue;
			Point delta=other.p-car.p;
			float along=Dot(delta,f), side=std::fabs(Dot(delta,r));
			if (along<=0 || along>=car.halfLength+other.halfLength || side>=car.halfWidth+other.halfWidth+60) return false;
			float closing=car.speed-LeadSpeed(traffic,count,hounded,car);
			if (closing<-1 || closing>3) return false;
			auto close=At(track,car.distance+100), ahead=At(track,car.distance+500);
			return std::fabs(Angle(std::atan2(ahead.forward.x,ahead.forward.y)-std::atan2(close.forward.x,close.forward.y)))>.1f;
		}
		return false;
	}
	//ride is the hull's height over the route surface. a route built from the road's own
	//meshes is the surface the car drives on, the terrain under a road that floats above it
	//is not, so a known ride seats the poses on the route and the terrain is only asked
	//when the route's height is not trusted
	inline Path Build(const Track& track, Car car, float lane, float length,
		bool reverse=false, float reverseRack=0, const Access* access=nullptr,
		float ride=std::numeric_limits<float>::quiet_NaN())
	{
		Path path; path.lane=lane; path.reverse=reverse; path.poses[0]=car;
		float base=car.p.z, baseGround=0;
		bool routed=std::isfinite(ride);
		bool seated=!routed && access && access->ground && access->ground(access->context,car.p,baseGround);
		float look=Clamp(std::fabs(car.speed)*kUnits*.55f,300,1300);
		float spacing=Clamp(length/kSegments,45,400);
		for (unsigned i=1;i<=kSegments && path.length<length;++i) {
			float rack=reverse ? reverseRack : LaneRack(track,car,LaneAim(track,car,lane,look),look);
			if (i==1) path.steering=rack;
			float curvature=std::tan(rack)/(std::max)(1.0f,car.wheelbase);
			float step=(std::min)(spacing,length-path.length);
			if (std::fabs(curvature)>.00001f) step=(std::min)(step,.16f/std::fabs(curvature));
			float elapsed=step/((std::max)(2.0f,std::fabs(car.speed))*kUnits);
			float nextRack=car.rack+Clamp(rack-car.rack,-.75f*elapsed,.75f*elapsed);
			Car next=ArcStep(car,(car.rack+nextRack)*.5f,reverse?-step:step);
			next.rack=nextRack;
			if (!reverse && std::fabs(car.slip)>.001f) {
				float middle=car.heading+Angle(next.heading-car.heading)*.5f+car.slip*std::exp(-elapsed);
				next.p=car.p+Point{std::sin(middle),std::cos(middle),0}*step;
				next.slip=car.slip*std::exp(-2*elapsed);
			}
			auto sample=Project(track,next.p,car.distance);
			float surface;
			if (routed) next.p.z=RaceRoadSurface::Height(track,sample)+ride;
			else if (seated && access->ground(access->context,next.p,surface)) next.p.z=base+surface-baseGround;
			else next.p.z+=sample.p.z-At(track,car.distance).p.z;
			next.distance=sample.distance; next.lateral=sample.lateral;
			path.length+=step; path.distances[i]=path.length;
			path.poses[i]=next; path.count=i; car=next;
		}
		return path;
	}
	inline float Along(const Path& path, const Car& car, float& error)
	{
		float best=1e30f, along=0;
		for (unsigned i=1;i<=path.count;++i) {
			Point a=path.poses[i-1].p, d=path.poses[i].p-a;
			float t=Clamp(Dot(car.p-a,d)/(std::max)(.01f,Dot(d,d)),0,1);
			float gap=Distance(car.p,a+d*t);
			if (gap<best) { best=gap; along=path.distances[i-1]+t*(path.distances[i]-path.distances[i-1]); }
		}
		error=best; return along;
	}
	//speed is the pace the car will cover the path at, the poses' own when negative. press is
	//a car this path may lean on by 40 units, whether or not they touch yet
	inline Hit TrafficRoom(const Track& track, const Path& path, const Car* traffic,
		unsigned count, unsigned ignore=0, float from=0, float speed=-1, unsigned press=0)
	{
		Hit hit{path.length,0,PathStop::Clear,true};
		const Car& car=path.poses[0];
		float eta=(std::max)(std::fabs(speed<0 ? car.speed : speed),kEtaSpeed)*kUnits;
		auto start=At(track,car.distance);
		float startAngle=Angle(car.heading-std::atan2(start.forward.x,start.forward.y));
		float startWidth=std::fabs(car.lateral)+car.halfWidth*std::fabs(std::cos(startAngle))
			+car.halfLength*std::fabs(std::sin(startAngle));
		float boundary=track.halfWidth+((path.reverse || std::fabs(car.speed)<2)?70:0);
		bool returning=startWidth>boundary;
		//contact at the start is the reference for what counts as pushing in later
		float initial[kTraffic];
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) initial[i]=BodyGap(car,traffic[i]);
		//a car behind us driving the route's way brakes for us, braking cannot resolve its approach.
		//it stays ours to avoid while backing or when our line crosses or moves into its lane
		unsigned now = 0;
		while (now < path.count && path.distances[now + 1] <= from) ++now;
		Car here = path.poses[now];
		if (now < path.count) {
			const Car& next = path.poses[now + 1];
			float t = Clamp((from - path.distances[now]) / (std::max)(.01f, path.distances[now + 1] - path.distances[now]), 0, 1);
			here.p = here.p + (next.p - here.p) * t;
			here.distance += (next.distance - here.distance) * t;
			here.lateral += (next.lateral - here.lateral) * t;
			here.heading = Angle(here.heading + Angle(next.heading - here.heading) * t);
		}
		Point ours = At(track, here.distance).forward, nose{std::sin(here.heading), std::cos(here.heading), 0};
		bool rear[kTraffic];
		for (unsigned i = 0; traffic && i < (std::min)(count, kTraffic); ++i) {
			const Car& other = traffic[i];
			auto theirs = At(track, other.distance);
			float aligned = std::cos(Angle(other.heading - std::atan2(theirs.forward.x, theirs.forward.y)));
			float gap = std::fabs(path.lane - other.lateral);
			bool across = (path.lane - other.lateral) * (here.lateral - other.lateral) < 0
				|| (gap < TrafficWidth(here, other, kTrafficFollowingMargin) && gap + 5 < std::fabs(here.lateral - other.lateral));
			Point delta = other.p - here.p;
			rear[i] = !path.reverse && !across && other.distance < here.distance && Dot(delta, ours) < 0
				&& Dot(delta, nose) < here.halfLength && aligned > .5f && other.speed * aligned > .5f;
		}
		for (unsigned n=1;n<=path.count;++n) {
			const Car& before=path.poses[n-1]; const Car& next=path.poses[n];
			if (path.distances[n]<from) continue;
			auto at=At(track,next.distance);
			float angle=Angle(next.heading-std::atan2(at.forward.x,at.forward.y));
			float width=next.halfWidth*std::fabs(std::cos(angle))+next.halfLength*std::fabs(std::sin(angle));
			float outside=std::fabs(next.lateral)+width;
			if (outside>boundary) {
				//a car already outside gets the room it needs to turn back in, as long as the
				//path never wanders much further out than where it started
				if (!returning || outside>startWidth+40)
					return {path.distances[n-1],0,PathStop::Road,true};
			} else returning=false;
			float tBefore=(std::max)(0.0f,path.distances[n-1]-from)/eta, tNext=(std::max)(0.0f,path.distances[n]-from)/eta;
			for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
				const Car& other=traffic[i];
				if (!other.present || other.id == ignore || rear[i]) continue;
				Car was=Predict(track,other,tBefore), will=Predict(track,other,tNext);
				if (std::fabs(will.p.z-next.p.z)>200) continue;
				float contact=0;
				if (!RouteSweepClear(next,will,before,was,15,&contact)) {
					bool pressing=other.id==press && press;
					if (initial[i]<=15 || pressing) {
						//already touching. one behind our centre is left behind by driving on, one
						//ahead may be grazed or pulled away from but not pressed into
						Point heading{std::sin(before.heading),std::cos(before.heading),0};
						float along=Dot(was.p-before.p,heading);
						if (path.reverse ? along>0 : along<0) continue;
						if (BodyGap(next,will)>=initial[i]-(pressing ? 40.0f : 8.0f)) continue;
					}
					return {path.distances[n-1]+contact*(path.distances[n]-path.distances[n-1]),other.id,PathStop::Vehicle,true};
				}
			}
			for (unsigned i=0;i<track.hazardCount;++i) {
				const auto& h=track.hazards[i]; if (!h.enabled) continue;
				auto p=At(track,h.distance); Car other;
				other.p=p.p+Point{p.forward.y,-p.forward.x,0}*h.lateral;
				other.heading=std::atan2(p.forward.x,p.forward.y);
				other.halfWidth=h.halfWidth; other.halfLength=h.halfLength;
				float contact=0;
				if (!RouteSweepClear(next,other,before,other,15,&contact)
					&& BodyGap(next,other)<=BodyGap(before,other)+.1f)
					return {path.distances[n-1]+contact*(path.distances[n]-path.distances[n-1]),0,PathStop::Hazard,true};
			}
		}
		return hit;
	}
	inline Hit Check(const Track& track, const Path& path, const Car* traffic,
		unsigned count, const Access& access, unsigned ignore=0, unsigned press=0)
	{
		Hit trafficHit=TrafficRoom(track,path,traffic,count,ignore,0,-1,press);
		Path prefix=path;
		//the native sweep covers the segment the envelope stops in as well, so a touching
		//object at zero is still identified and a clear sweep reaches past the stop
		while (prefix.count>1 && prefix.distances[prefix.count-1]>trafficHit.room+1) --prefix.count;
		prefix.length=prefix.distances[prefix.count];
		Hit world=access.query ? access.query(access.context,prefix,ignore) : Hit{};
		if (!std::isfinite(world.room) || world.room<0 || world.room>prefix.length+1) return {};
		//keep the envelope on a tie or the limiting blocker's identity is lost
		if (trafficHit.room <= world.room) {
			if (trafficHit.stop == PathStop::Vehicle && world.complete && world.stop == PathStop::World && world.id)
				trafficHit.worldRoom = world.room;
			return trafficHit;
		}
		return world;
	}
	inline bool Failed(const State& state, const Obstacle& obstacle)
	{
		for (const auto& failed:state.failures)
			if (failed.id==obstacle.id && Distance(failed.p,obstacle.p)<140) return true;
		return false;
	}
	inline float ShoveSpeed(const Access& access, const Obstacle& obstacle, float displacement)
	{
		if (!obstacle.movable || !obstacle.id || !Finite(obstacle.p)
			|| !std::isfinite(obstacle.mass) || obstacle.mass<=0 || !std::isfinite(access.mass) || access.mass<=0
			|| !std::isfinite(access.driveForce) || access.driveForce<=0
			|| !std::isfinite(obstacle.resistance) || obstacle.resistance<0
			|| !std::isfinite(obstacle.speed) || obstacle.speed<-.5f) return 0;
		float total=access.mass+obstacle.mass;
		float resistance=(std::max)(0.0f,obstacle.resistance-access.driveForce*.7f);
		float after=std::sqrt(2*resistance/total*displacement/kUnits+1.5f*1.5f);
		float impact=(after*total-obstacle.mass*obstacle.speed)/access.mass;
		if (impact>8.5f || obstacle.mass>access.mass*2.5f) return 0;
		return (std::max)(3.0f,impact);
	}
	inline void FailPush(State& state, const Obstacle& obstacle)
	{
		state.failures[state.failedNext++%4]={obstacle.id,obstacle.p};
		state.pushID=0; state.pushStill=state.pushTravel=0;
		state.valid=false; state.nextPlan=0; state.stuck=2;
	}
	inline Command Drive(const Track& track, State& state, Driver& driver, const Car& car,
		const Car* traffic, unsigned count, float dt, const Access& access)
	{
		Command cmd; cmd.brake=1;
		if (!(dt>0) || !std::isfinite(dt) || !Finite(car.p) || !std::isfinite(car.speed)
			|| !std::isfinite(car.heading)) return cmd;
		dt=(std::min)(dt,.1f);
		if (!state.observed || Distance(car.p,state.previous)>600) {
			state={}; state.observed=true; state.anchor=state.previous=car.p;
		}
		float moved=Distance(car.p,state.previous); state.previous=car.p;
		if (state.mode==Mode::Reversing) state.reverseTravel+=moved;
		//a forward crawl is as stuck as a standstill, two cars nudging each other never move the
		//anchor far. backing out is the recovery itself, however slowly it goes
		if (Distance(car.p,state.anchor)>35 && (std::fabs(car.speed)>1.2f || state.mode==Mode::Reversing)) {
			state.anchor=car.p; state.stuck=0;
		} else state.stuck+=dt;
		driver.stuck=state.stuck;
		if (!access.ready) { state.valid=false; state.mode=Mode::Waiting; return cmd; }
		//this controller bypasses RaceCore::Drive, which normally advances the pass lease.
		driver.passTime=(std::max)(0.0f,driver.passTime-dt);
		//a hull far from the route's height is on a route whose heights mean nothing
		auto surface=At(track,car.distance); surface.lateral=car.lateral;
		float over=car.p.z-RaceRoadSurface::Height(track,surface);
		if (std::fabs(over)<150) {
			state.ride=state.rideKnown ? state.ride+(over-state.ride)*Clamp(dt*3,0,1) : over;
			state.rideKnown=true;
		}
		float ride=state.rideKnown ? state.ride : std::numeric_limits<float>::quiet_NaN();
		float aggression=Clamp(driver.personality.aggression,0,1);
		unsigned hounded=aggression>=.8f ? RaceContactPolicy::Target(car,traffic,count) : access.hounded;
		bool tap=aggression>.5f && TapMoment(track,car,traffic,count,hounded);
		unsigned press=tap ? hounded : 0;
		state.hound=tap ? 2 : 0;
		float houndedLateral=0; bool houndedNear=false;
		for (unsigned i=0;hounded && i<(std::min)(count,kTraffic);++i)
			if (traffic[i].present && traffic[i].id==hounded) { houndedLateral=traffic[i].lateral; houndedNear=true; }
		//leave room for the nose and tail to swing through a corner beside the rail
		float limit=(std::max)(0.0f,track.halfWidth-std::hypot(car.halfWidth,car.halfLength)-kRailTrackingMargin);
		float pace=Pace(track,car.distance,car,driver.personality,driver.catchup);
		float preferred=Clamp(LineOffset(track,car.distance+500),-limit,limit);
		PlanPass(driver,car,traffic,count,-limit,limit,preferred,pace,dt);
		preferred=Clamp(driver.laneTarget,-limit,limit);
		if (car.distance<state.holdUntil) preferred=Clamp(state.holdLane,-limit,limit);
		float speed=(std::max)(0.0f,car.speed);
		//look as far as the intended pace has to stop from. asking only for the current
		//crawl's stopping distance means a clear sweep can never license going faster,
		//so the car stays at whatever speed it happened to start the corner at
		float reach=(std::max)(speed,pace);
		state.requested=Clamp((reach*reach/(2*(std::max)(1.0f,car.braking))+reach*.5f+5)*kUnits,850,8500);
		float gone=state.valid ? Along(state.path,car,state.deviation) : 0;
		if (state.valid && (state.deviation>25 || access.time-state.checkedAt>kExpiry
			|| std::fabs(Angle(car.heading-state.path.poses[0].heading))>.55f)) state.valid=false;
		if (state.pushID && access.obstacle) {
			Obstacle obstacle; Point forward{std::sin(car.heading),std::cos(car.heading),0};
			if (!access.obstacle(access.context,state.pushID,forward,obstacle) || !obstacle.movable) {
				obstacle.id=state.pushID; obstacle.p=state.pushAnchor; FailPush(state,obstacle);
			} else {
				float progress=Dot(obstacle.p-state.pushAnchor,forward);
				if (progress>state.pushTravel+12) { state.pushTravel=progress; state.pushStill=0; }
				else if (state.hit.room-gone<100 || state.stuck>.7f) state.pushStill+=dt;
				if (state.pushStill>1.1f || Failed(state,obstacle)) FailPush(state,obstacle);
				else if (progress>180) { state.pushID=0; state.valid=false; state.nextPlan=0; }
			}
		}
		bool backing=state.mode==Mode::Reversing && state.reverseTravel<480 && state.stuck<1.5f;
		if ((!state.valid || access.time>=state.nextPlan) && access.plan) {
			++state.plans; state.choices=0;
			if (state.pushID) {
				Obstacle obstacle; Point forward{std::sin(car.heading),std::cos(car.heading),0};
				obstacle.p=state.pushAnchor;
				bool found=access.obstacle && access.obstacle(access.context,state.pushID,forward,obstacle);
				float required=found ? ShoveSpeed(access,obstacle,140) : 0;
				if (required<=0 || required>state.pushSpeed+.5f || !access.pushRoom
					|| !access.pushRoom(access.context,obstacle,forward,200)) {
					obstacle.id=state.pushID; if (!Finite(obstacle.p)) obstacle.p=state.pushAnchor;
					FailPush(state,obstacle);
				}
			}
			//the side chosen to get past a blocker belongs to that blocker, not to this frame.
			//re-deciding every 0.18s leaves the car aimed at neither side when it arrives
			if (state.passID && (car.distance>state.passUntil
				|| (state.hit.id && state.hit.id!=state.passID))) state.passID=0;
			unsigned avoiding=state.hit.id;
			Path best; Hit bestHit; float bestScore=-1e30f;
			//priority holds unless another stuck car's back-out could meet ours, then the lease takes turns
			bool reverseOnly=backing || access.yieldBack
				|| (state.stuck>1.2f && std::fabs(car.speed)<1 && access.priority && !state.pushID);
			//half lanes let a blocker be passed without a trip to the edge, they are tried before
			//the edges so an exhausted budget costs the least useful candidates
			//the last is the present line out to the road edge, so a car beside the rail can hold it
			float edge = (std::max)(limit, track.halfWidth - car.halfWidth);
			constexpr unsigned leftEdge = 3, rightEdge = 4;
			float lanes[7] = {preferred, -limit * .5f, limit * .5f, -limit, limit, 0, Clamp(car.lateral, -edge, edge)};
			for (unsigned n=0;n<(reverseOnly?0u:7u);++n) {
				float lane=lanes[n];
				bool duplicate=false;
				for (unsigned j=0;j<n;++j) if (std::fabs(lane-lanes[j])<25) duplicate=true;
				if (duplicate) continue;
				Path path=Build(track,car,lane,state.requested,false,0,&access,ride);
				Hit hit=Check(track,path,traffic,count,access,state.pushID,press); ++state.choices;
				if ((n == leftEdge || n == rightEdge) && std::fabs(lane) > limit
					&& (!hit.complete || hit.stop != PathStop::Clear || hit.room < path.length)) continue;
				//a sweep that ran out of budget is not evidence of room, discount what it claimed
				float score=hit.room-std::fabs(lane-preferred)*.25f-(hit.complete?0:path.length);
				if (state.passID && lane*state.passSide>0) score+=state.requested*.25f;
				//the tap is aimed: the hounded car's own line through the corner
				if (tap && houndedNear && std::fabs(lane-houndedLateral)<80) score+=state.requested*.25f;
				if (score>bestScore) { best=path; bestHit=hit; bestScore=score; }
				if (n==0 && hit.complete && hit.room>=path.length-1) break;
				//on narrow roads the swept path can prove room that the full diagonal rules out
				if (!n && limit < car.halfWidth && hit.complete && hit.id && hit.stop == PathStop::World) {
					float reach = (std::max)(limit, edge - kRailTrackingMargin);
					lanes[leftEdge] = -reach;
					lanes[rightEdge] = reach;
				}
			}
			//evaluate displacement and the target's exit before permitting physical contact.
			if (!reverseOnly && !state.pushID && bestHit.id && bestHit.room<400
				&& access.priority && access.obstacle && access.pushRoom) {
				Obstacle obstacle; Point forward{std::sin(car.heading),std::cos(car.heading),0};
				if (access.obstacle(access.context,bestHit.id,forward,obstacle) && !Failed(state,obstacle)) {
					float approach=ShoveSpeed(access,obstacle,140);
					float acceleration=access.driveForce/(std::max)(1.0f,access.mass);
					float available=std::sqrt(speed*speed+2*acceleration*bestHit.room/kUnits);
					Point delta=obstacle.p-car.p;
					float alignment=Dot(delta,forward)/(std::max)(1.0f,Distance(car.p,obstacle.p));
					if (approach>0 && available>=approach && alignment>.92f
						&& access.pushRoom(access.context,obstacle,forward,200)) {
						Path shove=Build(track,car,car.lateral,(std::max)(850.0f,bestHit.room+300),false,0,&access,ride);
						Hit hit=Check(track,shove,traffic,count,access,obstacle.id);
						if (hit.complete && hit.room>bestHit.room+200) {
							state.pushID=obstacle.id; state.pushAnchor=obstacle.p;
							state.pushTravel=state.pushStill=0; state.pushSpeed=approach;
							best=shove; bestHit=hit; bestScore=hit.room;
						}
					}
				}
			}
			bool reverse=reverseOnly || (bestHit.room<180 && state.stuck>1.2f);
			if (reverse && (std::fabs(car.speed)<1 || backing) && (access.priority || access.yieldBack)) {
				float racks[3]={0,-car.steerLock,car.steerLock};
				if (backing) racks[0]=driver.lastSteer*car.steerLock;
				for (unsigned n=0;n<3;++n) {
					Path path = Build(track, car, preferred, kReversePlan, true, racks[n], &access, ride);
					Hit hit=Check(track,path,traffic,count,access); ++state.choices;
					unsigned end=path.count; while (end && path.distances[end]>hit.room) --end;
					auto at=At(track,path.poses[end].distance);
					float alignment=std::fabs(Angle(path.poses[end].heading-std::atan2(at.forward.x,at.forward.y)));
					float score=hit.room-std::fabs(racks[n])*40-alignment*250
						-std::fabs(path.poses[end].lateral)*.4f-(hit.complete?0:path.length);
					if (reverseOnly || bestHit.room<180) {
						//an unproven rear is still the recovery direction, refusing it parks the car
						if ((hit.room>120 || !hit.complete) && (!best.reverse || score>bestScore))
							{ best=path; bestHit=hit; bestScore=score; }
					}
				}
			}
			if (reverseOnly && !best.reverse && !access.yieldBack) {
				for (float lane:lanes) {
					Path path=Build(track,car,lane,state.requested,false,0,&access,ride);
					Hit hit=Check(track,path,traffic,count,access); ++state.choices;
					float score=hit.room-std::fabs(lane-preferred)*.25f-(hit.complete?0:path.length);
					if (score>bestScore) { best=path; bestHit=hit; bestScore=score; }
					if (hit.complete && hit.room>=path.length-1) break;
				}
			}
			if (best.count) {
				if (best.reverse && state.mode!=Mode::Reversing) {
					state.reverseTravel=0;
					if (!access.yieldBack) {
						state.holdLane=car.lateral>=0?-limit:limit;
						state.holdUntil=car.distance+1200;
					}
				}
				//commit only to a side we actually moved to in order to clear that blocker,
				//never to the lane we are already stuck in
				if (!best.reverse && avoiding && state.passID!=avoiding
					&& std::fabs(best.lane-car.lateral)>25 && best.lane!=0) {
					//the side is committed, not the exact lane, so the planner can still pick
					//the part of that side that works instead of hugging the road edge
					state.passID=avoiding; state.passSide=best.lane>0?1.0f:-1.0f;
					state.passUntil=car.distance+state.requested+car.halfLength;
				}
				state.path=best; state.hit=bestHit; state.valid=true; state.checkedAt=access.time;
				state.mode=best.reverse ? Mode::Reversing : state.pushID ? Mode::Shoving
					: std::fabs(best.lane-preferred)>25 ? Mode::Passing : Mode::Racing;
				if (!best.reverse && std::fabs(best.lane-preferred)>25) {
					state.holdLane=best.lane; state.holdUntil=car.distance+state.requested+car.halfLength;
				}
				gone=0; state.deviation=0;
			} else state.valid=false;
			state.nextPlan=access.time+kRefresh;
		}
		if (!state.valid) { state.room=0; return cmd; }
		Hit live=TrafficRoom(track,state.path,traffic,count,state.pushID,gone,std::fabs(car.speed),press);
		const Hit& limiter=live.room<state.hit.room ? live : state.hit;
		state.room=(std::max)(0.0f,(std::min)(state.hit.room,live.room)-gone);
		driver.pathRoom=state.room; driver.pathStop=limiter.stop; driver.pathBlocker=limiter.id;
		driver.backing=state.path.reverse;
		//pace comes from the track. the sweep exists to brake for what the route does not
		//already know about, so only a real obstacle touches the throttle. the ground the car
		//drives on is not one, and neither is the end of what the sweep happened to look at
		bool obstacle=limiter.stop==PathStop::Vehicle || limiter.stop==PathStop::Hazard
			|| limiter.stop==PathStop::Road || (limiter.stop==PathStop::World && limiter.id);
		float target=pace;
		state.pace=pace; state.lead=0;
		bool following=limiter.stop==PathStop::Vehicle && !state.path.reverse
			&& Following(traffic,count,limiter.id,car);
		bool houndedAhead=hounded && following && limiter.id==hounded;
		//contact retains closing speed, but still sheds a dangerous approach speed
		if (obstacle) {
			//a car ahead that is moving too is followed, not braked for as though it were a
			//wall. only the speed we are closing at has to be shed before the gap runs out
			float lead=following
				? Clamp(LeadSpeed(traffic,count,limiter.id,car),0,car.topSpeed) : 0;
			state.lead=lead;
			float closing=(std::max)(0.0f,std::fabs(car.speed)-lead);
			float gap=state.room;
			//the sweep met a moving car where both will be by then. what has to absorb the
			//closing speed is the gap from our nose to its tail as it stands now
			if (following) gap=(std::max)(0.0f,LeadGap(traffic,count,limiter.id,car));
			//the hounded is hounded on its bumper, the margin shrinks with the driver's aggression
			float margin=houndedAhead ? 1-aggression*.75f : 1;
			if (houndedAhead && !state.hound) state.hound=1;
			float approach=StopSpeed(gap,car.braking,closing,margin);
			if (houndedAhead && aggression>=.8f && !state.path.reverse)
				approach=(std::max)(approach,RaceContactPolicy::ClosingSpeed(aggression));
			target=(std::min)(target,lead+approach);
		}
		//the arc already under the car is history, braking for it only calls for more lock at
		//the lower speed. read a ten-metre arc so short steering corrections do not read as hairpins
		float corner=1e9f;
		for (unsigned n=1;n<=state.path.count;++n) {
			if (state.path.distances[n-1]<gone+120) continue;
			unsigned m=n;
			while (m<state.path.count && state.path.distances[m]-state.path.distances[n-1]<kCornerSpan) ++m;
			float yaw=std::fabs(Angle(state.path.poses[m].heading-state.path.poses[n-1].heading));
			if (yaw<.001f) continue;
			float radius=(state.path.distances[m]-state.path.distances[n-1])/(yaw*kUnits);
			float ahead=(std::max)(0.0f,state.path.distances[n-1]-gone)/kUnits;
			corner=(std::min)(corner,std::sqrt(car.cornerAcceleration*radius+2*car.braking*ahead));
		}
		state.corner=corner; target=(std::min)(target,corner);
		//a standstill needs a real blocker within a body length. the corridor edge slows the
		//car back toward the road, it must never park one that has run wide of it
		bool parkable=obstacle && limiter.complete && limiter.stop!=PathStop::Road;
		if (!parkable || state.room>car.halfLength) target=(std::max)(target,kCreep);
		if (following) {
			//a moving lead car cannot give us stopping room through scenery
			float worldRoom = state.hit.stop == PathStop::World && state.hit.complete && state.hit.id
				? state.hit.room : state.hit.worldRoom;
			if (worldRoom >= 0) target = (std::min)(target, StopSpeed(worldRoom - gone, car.braking, std::fabs(car.speed)));
		}
		if (state.path.reverse) target=(std::min)(target,1.5f);
		if (state.pushID) target=(std::min)(target,state.pushSpeed);
		float look=Clamp(std::fabs(car.speed)*kUnits*.55f,300,1300);
		float rack=state.path.reverse ? state.path.steering : LaneRack(track,car,LaneAim(track,car,state.path.lane,look),look);
		cmd.steer=Clamp(rack/(std::max)(.03f,car.steerLock),-1,1);
		driver.lastSteer=cmd.steer; driver.lane=driver.laneTarget=state.path.lane;
		float velocity=car.speed*(state.path.reverse?-1:1);
		state.target=target;
		//the drivetrain accepts reversals below 1.25 m/s; waiting for zero can trap a rolling car on the brake
		if (velocity<-kDirectionChangeSpeed || target<.2f) return cmd;
		cmd.brake=Clamp((velocity-target)*.8f,0,1);
		float throttle=Clamp((target-velocity)*.9f,0,1);
		if (state.path.reverse) cmd.reverse=throttle;
		else cmd.throttle=throttle;
		//flat out with nothing in the way is what the boost is for
		cmd.boost=!state.path.reverse && !state.pushID && cmd.throttle>.95f && (!obstacle || state.room>1500);
		return cmd;
	}
}
