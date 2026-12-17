#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <limits>

namespace RaceCore
{
	constexpr float kJumpApexSeconds=.46f;
	constexpr float kCycleRoadMargin=230;
	constexpr float kCycleAvoidanceMargin=80;
	constexpr unsigned kMaxPoints = 2048, kMaxGates = 96, kRacers = 8, kMaxHazards = 16, kMaxJumps = 16, kMaxStands = 8, kMaxPosts = 48;
	constexpr unsigned kForeignVehicles = 16, kTraffic = kRacers-1+kForeignVehicles;
	constexpr float kUnits = 70.0f, kPi = 3.14159265359f;
	inline float Clamp(float v, float a, float b) { return (std::max)(a, (std::min)(v, b)); }
	inline float Wrap(float v, float period) { return v - std::floor(v / period) * period; }
	inline float Angle(float v) { return Wrap(v + kPi, 2 * kPi) - kPi; }
	struct Point { float x = 0, y = 0, z = 0; };
	inline Point operator+(Point a, Point b) { return {a.x+b.x, a.y+b.y, a.z+b.z}; }
	inline Point operator-(Point a, Point b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
	inline Point operator*(Point a, float b) { return {a.x*b, a.y*b, a.z*b}; }
	inline float Dot(Point a, Point b) { return a.x*b.x + a.y*b.y; }
	inline float Distance(Point a, Point b) { Point d = a-b; return std::sqrt(Dot(d,d)); }
	inline bool Finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
	struct Gate { Point p, forward; float distance = 0, halfWidth = 900; };
	struct Hazard { float distance=0, lateral=0, halfWidth=0, halfLength=0; unsigned tier=1; bool enabled=true; };
	//a terrace the crowd fills: a line from x0 to x1 at y, standing at z, facing the given heading
	struct Stand { float x0=0, x1=0, y=0, z=0, facing=0; };
	//a rail across the road that a mount clears in the air, never an obstacle to the sweeps
	struct Jump { float distance=0, lateral=0, halfWidth=0, height=0; };
	//a raider post and the road edge in front of it, the crowd leaves the ground between them clear
	struct Post { float x = 0, y = 0, edgeX = 0, edgeY = 0; };
	inline bool ClearOfPost(const Post& post, float x, float y, float keepOut)
	{
		float lx = post.edgeX - post.x, ly = post.edgeY - post.y, span = lx * lx + ly * ly;
		float t = span > 0 ? ((x - post.x) * lx + (y - post.y) * ly) / span : 0;
		t = t < 0 ? 0 : t > 1 ? 1
							  : t;
		float dx = x - (post.x + lx * t), dy = y - (post.y + ly * t);
		return dx * dx + dy * dy >= keepOut * keepOut;
	}
	struct Track {
		Point points[kMaxPoints];
		float line[kMaxPoints]{};
		float bank[kMaxPoints]{};
		unsigned bankCount=0;
		Gate gates[kMaxGates];
		Hazard hazards[kMaxHazards];
		Stand stands[kMaxStands];
		Jump jumps[kMaxJumps];
		Post posts[kMaxPosts];
		unsigned hazardCount = 0, jumpCount = 0, standCount = 0, postCount = 0;
		unsigned count = 0, gateCount = 0;
		float length = 0, halfWidth = 768;
	};
	inline bool ValidHazard(const Track& track, const Hazard& h)
	{
		return std::isfinite(h.distance) && std::isfinite(h.lateral)
			&& std::isfinite(h.halfWidth) && std::isfinite(h.halfLength)
			&& h.distance>=0 && h.distance<track.length && h.halfWidth>0 && h.halfLength>0
			&& h.halfWidth<=400 && h.halfLength<=600
			&& std::fabs(h.lateral)+h.halfWidth<=track.halfWidth
			&& std::fabs(h.lateral)-h.halfWidth>=300;
	}
	inline bool ValidJump(const Track& track, const Jump& j)
	{
		return std::isfinite(j.distance) && std::isfinite(j.lateral) && std::isfinite(j.halfWidth) && std::isfinite(j.height)
			&& j.distance>=0 && j.distance<track.length && j.halfWidth>0;
	}
	struct Sample { Point p, forward; float distance = 0, lateral = 0, error = 0; };
	inline Sample At(const Track& track, float distance)
	{
		float f = Wrap(distance, track.length) * track.count / track.length;
		unsigned i = (unsigned)f;
		Point a = track.points[i % track.count], b = track.points[(i+1) % track.count];
		Point dir = b-a;
		float n = Distance(a,b);
		return {a + dir * (f-i), n > .001f ? dir * (1/n) : Point{0,1,0}, distance};
	}
	inline Sample Project(const Track& track, Point p, float hint)
	{
		float step = track.length / track.count, best = 1e30f;
		int center = (int)std::floor(hint / step);
		Sample result;
		for (int i = center-24; i <= center+24; ++i) {
			int index = i % (int)track.count;
			if (index < 0) index += track.count;
			Point a = track.points[index], b = track.points[(index+1) % track.count];
			Point d = b-a;
			float len2 = Dot(d,d);
			if (len2 < .01f) continue;
			float t = Clamp(Dot(p-a,d)/len2,0,1);
			Point q = a+d*t;
			float e = Dot(p-q,p-q);
			if (e < best) {
				best = e;
				Point f = d * (1/std::sqrt(len2));
				result = {q,f,(i+t)*step,Dot(p-q,{f.y,-f.x,0}),std::sqrt(e)};
			}
		}
		return result;
	}
	inline float LineOffset(const Track& track, float distance)
	{
		float f=Wrap(distance,track.length)*track.count/track.length;
		unsigned i=(unsigned)f;
		return track.line[i%track.count]*(1-(f-i))+track.line[(i+1)%track.count]*(f-i);
	}
	inline Sample RacingAt(const Track& track, float distance)
	{
		Sample sample=At(track,distance);
		sample.lateral=LineOffset(track,distance);
		sample.p=sample.p+Point{sample.forward.y,-sample.forward.x,0}*sample.lateral;
		return sample;
	}
	inline void BuildLine(Track& track)
	{
		//optimize a coarse closed line, then interpolate offsets inside the road corridor.
		constexpr unsigned capacity=256;
		unsigned count=(std::min)(capacity,track.count);
		if (count<4 || !(track.length>0)) return;
		Point center[capacity], normal[capacity], point[capacity];
		float offset[capacity]{};
		float limit=(std::max)(0.0f,track.halfWidth-360);
		for (unsigned i=0;i<count;++i) {
			Sample sample=At(track,track.length*i/count);
			center[i]=point[i]=sample.p;
			normal[i]={sample.forward.y,-sample.forward.x,0};
		}
		auto energy=[&](unsigned i) {
			Point a=point[(i+count-1)%count], b=point[i], c=point[(i+1)%count];
			float ab=Distance(a,b)/kUnits, bc=Distance(b,c)/kUnits, ac=Distance(a,c)/kUnits;
			float cross=((b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x))/(kUnits*kUnits);
			float curvature=2*cross/(std::max)(.001f,ab*bc*ac);
			return (curvature*curvature+1e-7f)*(ab+bc)*.5f;
		};
		for (unsigned pass=0;pass<180;++pass) {
			float step=pass<60?40.0f:pass<120?15.0f:5.0f;
			for (unsigned n=0;n<count;++n) {
				unsigned i=pass%2?n:count-1-n, before=(i+count-1)%count, after=(i+1)%count;
				float old=offset[i], best=old, cost=energy(before)+energy(i)+energy(after);
				for (int direction=-1;direction<=1;direction+=2) {
					float candidate=Clamp(old+direction*step,-limit,limit);
					point[i]=center[i]+normal[i]*candidate;
					float value=energy(before)+energy(i)+energy(after);
					if (value<cost) { cost=value;best=candidate; }
				}
				offset[i]=best;point[i]=center[i]+normal[i]*best;
			}
		}
		for (unsigned i=0;i<track.count;++i) {
			float f=(float)i*count/track.count; unsigned j=(unsigned)f;
			track.line[i]=offset[j]*(1-(f-j))+offset[(j+1)%count]*(f-j);
		}
	}
	inline bool Crossed(const Gate& gate, Point before, Point after, float& fraction)
	{
		if (!Finite(before) || !Finite(after) || Distance(before,after) > 2400) return false;
		float a = Dot(before-gate.p,gate.forward), b = Dot(after-gate.p,gate.forward);
		if (!(a < 0 && b >= 0)) return false;
		fraction = -a/(b-a);
		Point hit = before+(after-before)*fraction;
		Point across = {gate.forward.y,-gate.forward.x,0};
		return std::fabs(Dot(hit-gate.p,across)) <= gate.halfWidth
			&& hit.z >= gate.p.z-160 && hit.z <= gate.p.z+650;
	}
	struct Progress {
		unsigned next = 0, laps = 0;
		bool started = false, finished = false, dnf = false;
		float distance = -2000, finishTime = 0;
	};
	inline bool Advance(const Track& track, Progress& p, Point before, Point after,
		unsigned laps, float time, float dt)
	{
		if (p.finished || p.dnf) return false;
		float t;
		if (!Crossed(track.gates[p.next],before,after,t)) return false;
		if (p.next == 0) {
			if (p.started) ++p.laps;
			p.started = true;
			if (p.laps >= laps) { p.finished = true; p.finishTime = time-dt+dt*t; }
		}
		p.next = (p.next+1) % track.gateCount;
		return true;
	}
	inline double Score(const Track& track, const Progress& p)
	{
		if (p.dnf) return -1e20f;
		if (p.finished) return 1e12-p.finishTime;
		if (!p.started) return Clamp(p.distance,-6000,0);
		unsigned prev = (p.next+track.gateCount-1)%track.gateCount;
		float lo = track.gates[prev].distance;
		float hi = p.next ? track.gates[p.next].distance : track.length;
		float d = Wrap(p.distance,track.length);
		if (!p.next && d < lo) d = track.length;
		return p.laps*track.length+Clamp(d,lo,hi);
	}
	constexpr float kCatchupMax = .06f;
	constexpr float kCatchupStartGapM = 60, kCatchupFullGapM = 250;
	constexpr float kCycleCatchupStartGapM = 15, kCycleCatchupFullGapM = 60;
	constexpr float kCatchupBuildSeconds = 8, kCatchupReleaseSeconds = 2, kCatchupDelaySeconds = 10;
	inline float Catchup(const Track& track, const Progress& opponent, const Progress& player,
		float amount, float dt, bool cycle=false)
	{
		if (!opponent.started || !player.started || opponent.finished || player.finished
			|| opponent.dnf || player.dnf || !std::isfinite(opponent.distance)
			|| !std::isfinite(player.distance)) return 0;
		amount=std::isfinite(amount) ? Clamp(amount,0,kCatchupMax) : 0;
		if (!std::isfinite(dt) || dt<=0) return amount;
		float gap=(float)(Score(track,player)-Score(track,opponent))/kUnits;
		float start=cycle ? kCycleCatchupStartGapM : kCatchupStartGapM;
		float full=cycle ? kCycleCatchupFullGapM : kCatchupFullGapM;
		float blend=Clamp((gap-start)/(full-start),0,1);
		float target=kCatchupMax*blend*blend*(3-2*blend);
		return amount+Clamp(target-amount,-kCatchupMax/kCatchupReleaseSeconds*dt,
			kCatchupMax/kCatchupBuildSeconds*dt);
	}
	inline std::uint32_t Next(std::uint32_t& state) { state ^= state<<13; state ^= state>>17; state ^= state<<5; return state; }
	inline float Random(std::uint32_t& state) { return (Next(state)&0xffffff)/16777216.0f; }
	struct Personality { float aggression=.5f, bravery=.5f, skill=.5f, composure=.5f; };
	inline Personality Roll(std::uint32_t& state) { return {Random(state),Random(state),Random(state),Random(state)}; }
	struct Car {
		Point p; float heading=0, speed=0, distance=0, lateral=0, slip=0;
		float topSpeed=38, wheelbase=210, steerLock=.42f, halfWidth=85, halfLength=200;
		bool present=false, racing=true;
		float draft=0;
		std::uint32_t id=0;
		bool allowDraft=true, cycle=false, allowContact=true;
		float braking=5, cornerAcceleration=8;
		//what the road leaves of dry grip
		float grip = 1;
		float rack=0;
		bool mount=false;
		//gait thresholds in m/s, the paired takeoff clip is chosen by the gait the mount is in
		float canterSpeed=0, gallopSpeed=0;
		float jumpApexSeconds=kJumpApexSeconds;
		bool refuse=false;
	};
	constexpr float kDraftDragReduction=.25f, kDraftPaceGain=.06f;
	inline float DraftStrength(const Car& follower, const Car& leader, float length)
	{
		if (!follower.allowDraft || !leader.allowDraft || follower.cycle || leader.cycle
			|| !follower.present || !leader.present || !follower.racing || !leader.racing
			|| !Finite(follower.p) || !Finite(leader.p) || !std::isfinite(length) || length<=0
			|| !std::isfinite(follower.heading) || !std::isfinite(leader.heading)
			|| !std::isfinite(follower.speed) || !std::isfinite(leader.speed)
			|| !std::isfinite(follower.distance) || !std::isfinite(leader.distance)
			|| !std::isfinite(follower.slip) || !std::isfinite(leader.slip)
			|| !std::isfinite(follower.halfLength) || !std::isfinite(leader.halfLength)
			|| !std::isfinite(leader.halfWidth) || follower.halfLength<=0 || leader.halfLength<=0 || leader.halfWidth<=0
			|| follower.speed<12 || leader.speed<12 || std::fabs(follower.slip)>.3f
			|| std::fabs(leader.slip)>.3f || std::fabs(follower.p.z-leader.p.z)>160
			|| std::cos(follower.heading-leader.heading)<.94f) return 0;
		Point delta=leader.p-follower.p;
		Point forward={std::sin(leader.heading),std::cos(leader.heading),0};
		float along=Dot(delta,forward);
		float gap=along-follower.halfLength-leader.halfLength;
		float route=Wrap(leader.distance-follower.distance+length*.5f,length)-length*.5f;
		if (gap<100 || gap>2100 || route<=0 || std::fabs(route-along)>400) return 0;
		float width=leader.halfWidth+70+gap*.08f;
		float side=std::fabs(Dot(delta,{forward.y,-forward.x,0}));
		return Clamp((2100-gap)/1400,0,1)*Clamp(1-side/width,0,1)
			*Clamp(((std::min)(follower.speed,leader.speed)-12)/8,0,1);
	}
	inline float DraftAmount(float amount, float wanted, float dt)
	{
		amount=std::isfinite(amount) ? Clamp(amount,0,1) : 0;
		wanted=std::isfinite(wanted) ? Clamp(wanted,0,1) : 0;
		if (!std::isfinite(dt) || dt<=0) return amount;
		dt=(std::min)(dt,.1f);
		return amount+Clamp(wanted-amount,-dt/.6f,dt/.9f);
	}
	inline float DraftTopSpeed(const Car& car)
	{
		if (!car.allowDraft || car.cycle) return car.topSpeed;
		float extra=(std::max)(0.0f,(std::min)(48.0f,car.topSpeed*(1+kDraftPaceGain))-car.topSpeed);
		return car.topSpeed+extra*Clamp(car.draft,0,1);
	}
	enum class Tactic { Line, Draft, Pass };
	enum class PathStop { Clear, Road, Vehicle, Hazard, World, Unknown };
	struct CarEscape {
		Point anchor, previous;
		bool observed=false, active=false, reverse=false;
		float travelled=0, wait=0, rack=0, room=0, checkedHeading=0;
	};
	struct EscapeCandidate { std::uint32_t id=0; bool eligible=false; };
	struct EscapeLease {
		std::uint32_t owner=0, previous=0;
		float until=0;
	};
	inline void UpdateEscapeLease(EscapeLease& lease, const EscapeCandidate* candidates, unsigned count, float time)
	{
		count=(std::min)(count,kRacers);
		bool present=false;
		for (unsigned i=0;i<count;++i) if (candidates[i].id==lease.owner && candidates[i].eligible) present=true;
		if (present && time<lease.until) return;
		if (lease.owner) lease.previous=lease.owner;
		lease.owner=0;
		std::uint32_t first=0, next=0;
		for (unsigned i=0;i<count;++i) if (candidates[i].eligible && candidates[i].id) {
			auto id=candidates[i].id;
			if (!first || id<first) first=id;
			if (id>lease.previous && (!next || id<next)) next=id;
		}
		lease.owner=next ? next : first;
		lease.until=time+4;
	}
	//one fence at a time. armed holds the lane and the rolled timing error through the
	//approach, fired holds off a second takeoff until the mount has passed or backed off
	struct JumpState {
		unsigned index=~0u;
		bool armed=false, fired=false, refusing=false, approach=false, commit=false;
		float lane=0, error=0, ahead=0, lead=0, launchTime=0, fireAhead=0;
		std::uint32_t rng=0;
	};
	struct Driver {
		Personality personality;
		float lane=0, laneTarget=0, passTime=0, hitTime=0, hitCooldown=0;
		float anger=0, stuck=0, reversing=0, lastSteer=0, catchup=0;
		unsigned recoveries=0;
		std::uint32_t rival=0;
		Tactic tactic=Tactic::Line;
		float tacticTime=0, passSide=0;
		bool tightPass=false;
		bool backing=false, mountAligning=false;
		float pathRoom=0, backStart=0, backTravel=0;
		float backMinimum=0, escapeLane=0, escapeUntil=0;
		float pedal=0, pedalTarget=0;
		float planWait=0;
		float itemLane=0;
		bool itemLine=false;
		std::uint32_t planBlocker=0;
		Point lastPosition;
		bool positionRead=false;
		PathStop pathStop=PathStop::Clear;
		unsigned pathBlocker=0;
		CarEscape carEscape;
		JumpState jump;
	};
	//pace is the speed the pedals are regulating toward, zero for a stop, a backing move or an escape
	struct Command { float throttle=0, brake=0, reverse=0, steer=0; bool recover=false, boost=false; float pace=0; bool jump=false; };
	inline float CycleEffort(const Personality& p)
	{
		return .96f+.04f*Clamp(p.skill,0,1)+.04f*Clamp(p.aggression,0,1);
	}
	inline float CycleThrottle(Driver& driver, float speed, float target, float dt, bool clear=true)
	{
		//retain the effort needed to hold pace against drag; blocked routes keep the stopping controller.
		if (!clear || target<.2f || target<driver.pedalTarget-.1f || speed<0) driver.pedal=0;
		else driver.pedal=Clamp(driver.pedal+(target-speed)*dt,0,1);
		driver.pedalTarget=target;
		return speed>=target || target<.2f ? 0 : Clamp((target-speed)*.9f+driver.pedal,0,1);
	}
	inline float CycleLineOffset(const Track& track, float distance, const Car& car)
	{
		Point before=At(track,distance-700).forward, after=At(track,distance+700).forward;
		float turn=before.x*after.y-before.y*after.x;
		float limit=(std::max)(0.0f,track.halfWidth-car.halfWidth-kCycleRoadMargin);
		return -limit*.8f*Clamp(turn*4,-1,1);
	}

	inline float Pace(const Track& track, float distance, const Car& car, const Personality& p,
		float catchup=0)
	{
		float top=DraftTopSpeed(car);
		float speed = (std::min)(top,
			top*(car.cycle ? .88f+.12f*p.skill : .96f+.04f*p.skill)*(1+Clamp(catchup,0,kCatchupMax)));
		float lateral = car.cycle ? (2.4f + .4f * p.bravery + .3f * p.skill) * car.grip : car.cornerAcceleration * (.9f + .05f * p.bravery + .05f * p.skill);
		float braking = car.cycle ? car.braking : (5.5f + 1.0f * p.skill) * car.grip;
		for (unsigned i=0;i<12;++i) {
			float ahead=i*700.0f;
			auto line=[&](float d) {
				Sample sample=car.cycle ? At(track,d) : RacingAt(track,d);
				if (car.cycle) sample.p=sample.p+Point{sample.forward.y,-sample.forward.x,0}*CycleLineOffset(track,d,car);
				return sample.p;
			};
			Point center=line(distance+ahead);
			Point a=line(distance+ahead-700)-center, b=line(distance+ahead+700)-center;
			float cross=std::fabs(a.x*b.y-a.y*b.x);
			if (cross>1) {
				//the circumcircle avoids speed dips at individual polyline vertices.
				float radius=std::sqrt(Dot(a,a)*Dot(b,b)*Dot(a-b,a-b))/(2*cross*kUnits);
				float corner=std::sqrt(lateral*radius);
				speed=(std::min)(speed,std::sqrt(corner*corner+2*braking*ahead/kUnits));
			}
		}
		return speed;
	}
	constexpr float kTrafficFollowingMargin=60, kCycleTrafficMargin=20, kCyclePassAimMargin=10;
	inline float TrafficWidth(const Car& car, const Car& other, float margin)
	{
		return car.halfWidth+other.halfWidth+(car.cycle && other.cycle ? kCycleTrafficMargin : margin);
	}
	inline float TrafficPace(const Car& car, const Car* traffic, unsigned count, float lane, float pace)
	{
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
			const Car& other=traffic[i];
			float along=other.distance-car.distance, side=other.lateral-car.lateral;
			float length=car.halfLength+other.halfLength, width=TrafficWidth(car,other,kTrafficFollowingMargin);
			float predicted=along+(other.speed-car.speed)*kUnits*.8f;
			float edgeLow=(std::min)(car.lateral,lane)-width, edgeHigh=(std::max)(car.lateral,lane)+width;
			bool crosses=car.cycle && other.cycle ? other.lateral>edgeLow && other.lateral<edgeHigh
				: other.lateral>=edgeLow && other.lateral<=edgeHigh;
			bool priority=car.cycle && (along<0 || (along==0 && car.id<other.id));
			if (!priority && std::fabs(side)>=width && crosses
				&& (std::min)(along,predicted)<length+100 && (std::max)(along,predicted)>-length-100)
				return 0;
			if (along<=0 || along>4000 || std::fabs(lane-other.lateral)>=width) continue;
			float room=(std::max)(0.0f,along-length-(car.cycle ? 60 : 120))/kUnits;
			float speed=(std::max)(0.0f,other.speed);
			float safe = std::sqrt(speed * speed + (car.cycle ? 2 * car.braking : 12 * car.grip) * room);
			if (car.cycle && other.cycle) {
				//release braking through the side buffer once the bodies are clear.
				float clearance=Clamp((std::fabs(lane-other.lateral)-car.halfWidth-other.halfWidth)/kCycleTrafficMargin,0,1);
				safe+=(pace-safe)*clearance;
			}
			pace=(std::min)(pace,safe);
		}
		return pace;
	}
	inline float HazardCorridor(const Track& track, const Car& car, float& low, float& high, float pace)
	{
		float stoppingMargin=(std::max)(400.0f,car.wheelbase*6);
		if (!track.hazardCount) return pace;
		Point forward=At(track,car.distance).forward;
		float angle=Angle(car.heading-std::atan2(forward.x,forward.y));
		float bodyWidth=car.halfWidth*std::fabs(std::cos(angle))+car.halfLength*std::fabs(std::sin(angle));
		for (unsigned i=0;i<track.hazardCount;++i) {
			const Hazard& h=track.hazards[i];
			if (!h.enabled) continue;
			float along=Wrap(h.distance-car.distance+track.length*.5f,track.length)-track.length*.5f;
			float length=h.halfLength+car.halfLength+stoppingMargin;
			if (along < -length || along>9000) continue;
			float width=h.halfWidth+car.halfWidth+120;
			if (h.lateral>0) high=(std::min)(high,h.lateral-width);
			else low=(std::max)(low,h.lateral+width);
			//the wider steering corridor must not hold a car stopped after its hull is clear.
			if (along>=0 && std::fabs(car.lateral-h.lateral)<h.halfWidth+bodyWidth+40)
				pace=(std::min)(pace,std::sqrt(12*(std::max)(0.0f,along-length)/kUnits));
		}
		return pace;
	}
	inline bool ClearLane(const Car& car, const Car* traffic, unsigned count, float lane, float margin)
	{
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
			const Car& other=traffic[i];
			float width=TrafficWidth(car,other,margin);
			if (other.lateral<=(std::min)(car.lateral,lane)-width
				|| other.lateral>=(std::max)(car.lateral,lane)+width) continue;
			//moving out of a queue is allowed while the existing following brake controls closure.
			if (std::fabs(other.lateral-car.lateral)<width && std::fabs(other.lateral-lane)>=width) continue;
			float along=other.distance-car.distance;
			float predicted=along+(other.speed-car.speed)*kUnits*.9f;
			float length=car.halfLength+other.halfLength+140;
			if ((std::min)(along,predicted)<length && (std::max)(along,predicted)>-length) return false;
		}
		return true;
	}
	inline bool PassLane(const Car& car, const Car& rival, const Car* traffic, unsigned count,
		float side, float low, float high, float margin, float& lane, bool& tight)
	{
		tight=false;
		float width=TrafficWidth(car,rival,margin);
		lane=rival.lateral+side*(width+(car.cycle && rival.cycle ? kCyclePassAimMargin : 0));
		if (!car.cycle || !rival.cycle) return true;
		lane=Clamp(lane,low,high);
		Car passing=car;passing.distance=rival.distance;passing.speed=rival.speed;
		//aim beyond minimum clearance where possible, but accept a smaller gap.
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
			const Car& other=traffic[i];
			if (ClearLane(passing,&other,1,lane,margin)) continue;
			float edge=other.lateral-side*TrafficWidth(car,other,margin);
			if (side*(edge-rival.lateral)>=width && side*(lane-edge)>0) { lane=edge; tight=true; }
		}
		return std::fabs(lane-rival.lateral)>=width && ClearLane(passing,traffic,count,lane,margin);
	}
	constexpr float kCarPassApproachGap=700, kCarPassApproachSeconds=2;
	inline void PlanPass(Driver& driver, const Car& car, const Car* traffic, unsigned count,
		float low, float high, float preferred, float pace, float dt)
	{
		driver.tightPass=false;
		const Car* rival=nullptr;
		if (driver.tactic!=Tactic::Line) {
			for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i)
				if (traffic[i].id==driver.rival) { rival=traffic+i; break; }
			if (!rival) { driver.tactic=Tactic::Line; driver.rival=0; driver.passTime=0; }
		}
		float margin=65+85*(1-driver.personality.aggression);
		//use a closer pass when the full preferred gap will not fit inside the rail allowance
		if (!car.cycle) margin=(std::min)(margin,(std::max)(20.0f,(high-low)*.5f-2*car.halfWidth));
		if (car.cycle && rival && driver.tactic==Tactic::Pass
			&& (rival->distance<car.distance || rival->distance-car.distance>car.halfLength+rival->halfLength+180)) {
			//a committed rival may pull away while a different rider stops across our path.
			for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
				const Car& other=traffic[i];
				float along=other.distance-car.distance;
				float width=TrafficWidth(car,other,margin);
				if (along<=0 || (rival->distance>car.distance && along>=rival->distance-car.distance)
					|| along>3500 || other.speed>=1.5f) continue;
				if (std::fabs(other.lateral-car.lateral)>=width
					&& std::fabs(other.lateral-driver.laneTarget)>=width) continue;
				rival=&other;
				driver.tactic=Tactic::Line; driver.rival=0; driver.passTime=0; driver.backing=false;
			}
		}
		if (driver.tactic==Tactic::Pass) {
			float along=rival->distance-car.distance, length=car.halfLength+rival->halfLength;
			bool complete=along<-length-180;
			bool expired=!car.cycle && driver.passTime<=0 && std::fabs(along)>length+180;
			if ((complete || expired) && ClearLane(car,traffic,count,preferred,margin)) {
				driver.tactic=Tactic::Line; driver.rival=0; driver.passTime=0;
				driver.laneTarget=preferred;
				return;
			}
			//hold the chosen side until both bumpers clear; a third car can delay the merge.
			float lane;
			bool tight;
			bool available=PassLane(car,*rival,traffic,count,driver.passSide,low,high,margin,lane,tight);
			lane=Clamp(lane,low,high);
			driver.tightPass=available && tight;
			driver.laneTarget=available && ClearLane(car,traffic,count,lane,margin) ? lane : Clamp(car.lateral,low,high);
			return;
		}
		if (!rival) {
			float closest=3500;
			for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
				float along=traffic[i].distance-car.distance;
				if (along>0 && along<closest && ((car.cycle && std::fabs(traffic[i].speed)<1.5f)
					|| std::fabs(Angle(traffic[i].heading-car.heading))<.6f)) {
					closest=along; rival=traffic+i;
				}
			}
		}
		if (rival) {
			float gap=rival->distance-car.distance-car.halfLength-rival->halfLength;
			float closing=car.speed-rival->speed;
			bool follow=car.allowDraft && rival->allowDraft && !car.cycle && !rival->cycle && rival->racing && car.speed>12 && rival->speed>12
				&& pace<rival->speed+4 && gap>450 && gap<2200 && closing<2.2f
				&& rival->lateral>=low && rival->lateral<=high;
			if (driver.tactic==Tactic::Draft) {
				if (std::fabs(car.lateral-rival->lateral)<180) driver.tacticTime+=dt;
				follow=follow && driver.tacticTime<.8f+1.4f*driver.personality.composure
					&& gap>550+(std::max)(0.0f,closing)*kUnits;
			}
			if (follow && ClearLane(car,traffic,count,rival->lateral,margin)) {
				if (driver.tactic!=Tactic::Draft) driver.tacticTime=0;
				driver.tactic=Tactic::Draft; driver.rival=rival->id;
				driver.laneTarget=rival->lateral;
				return;
			}
			float best=-1e20f, passLane=0, passSide=0;
			bool passTight=false;
			float approach=kCarPassApproachGap+(std::max)(0.0f,closing)*kUnits*kCarPassApproachSeconds;
			bool approaching=car.cycle || driver.tactic==Tactic::Draft || gap<approach;
			if (gap>-140 && approaching && rival->speed<pace+.5f) for (float side:{-1.0f,1.0f}) {
				float lane;
				bool tight;
				if (!PassLane(car,*rival,traffic,count,side,low,high,margin,lane,tight)
					|| lane<low || lane>high || !ClearLane(car,traffic,count,lane,margin)) continue;
				float score=TrafficPace(car,traffic,count,lane,pace)
					-std::fabs(lane-preferred)*.002f-std::fabs(lane-car.lateral)*.001f;
				if (score>best) { best=score; passLane=lane; passSide=side; passTight=tight; }
			}
			if (passSide) {
				driver.tactic=Tactic::Pass; driver.rival=rival->id;
				driver.passSide=passSide; driver.passTime=8+4*driver.personality.composure;
				driver.laneTarget=passLane;
				driver.tightPass=passTight;
				return;
			}
		}
		driver.tactic=Tactic::Line; driver.rival=0;
		float lane=Clamp(driver.laneTarget,low,high);
		float best=TrafficPace(car,traffic,count,lane,pace)-std::fabs(lane-preferred)*.004f;
		for (unsigned i=0;i<5;++i) {
			float candidate=low+(high-low)*i*.25f;
			if (!ClearLane(car,traffic,count,candidate,margin)) continue;
			float score=TrafficPace(car,traffic,count,candidate,pace)
				-std::fabs(candidate-preferred)*.004f-std::fabs(candidate-driver.laneTarget)*.0015f;
			if (score>best+.2f) { best=score; lane=candidate; }
		}
		driver.laneTarget=lane;
		if (ClearLane(car,traffic,count,preferred,margin)
			&& TrafficPace(car,traffic,count,preferred,pace)>=pace-.1f) driver.laneTarget=preferred;
	}
	inline float CycleLook(float speed)
	{
		//allow for steering response while retaining the short crawl target for stopped queues.
		return Clamp(std::fabs(speed)*kUnits*.75f,140,650);
	}
	constexpr float kCyclePathStep=15, kCycleReverseSpeed=.9f;
	constexpr unsigned kCyclePathSteps=120;
	inline float LaneRack(const Track& track, const Car& car, float lane, float look)
	{
		Sample aim=At(track,car.distance+look);
		aim.p=aim.p+Point{aim.forward.y,-aim.forward.x,0}*lane;
		float error=Angle(std::atan2(aim.p.x-car.p.x,aim.p.y-car.p.y)-car.heading);
		return Clamp(std::atan2(2*car.wheelbase*std::sin(error),
			(std::max)(80.0f,Distance(aim.p,car.p))),-car.steerLock,car.steerLock);
	}
	//contact reports the fraction of the sweep at which the envelopes first meet
	inline bool RouteSweepClear(const Car& a, const Car& b, const Car& beforeA, const Car& beforeB, float padding,
		float* contact=nullptr)
	{
		//sweep plugin race envelopes between samples; havok still owns actual contacts.
		Point af{std::sin(a.heading),std::cos(a.heading),0}, ar{af.y,-af.x,0};
		Point bf{std::sin(b.heading),std::cos(b.heading),0}, br{bf.y,-bf.x,0};
		Point oldAF{std::sin(beforeA.heading),std::cos(beforeA.heading),0}, oldAR{oldAF.y,-oldAF.x,0};
		Point oldBF{std::sin(beforeB.heading),std::cos(beforeB.heading),0}, oldBR{oldBF.y,-oldBF.x,0};
		Point delta=b.p-a.p, before=beforeB.p-beforeA.p;
		float enter=0, leave=1;
		for (Point axis:{af,ar,bf,br}) {
			float extent=(std::max)(a.halfLength*std::fabs(Dot(af,axis))+a.halfWidth*std::fabs(Dot(ar,axis)),
				a.halfLength*std::fabs(Dot(oldAF,axis))+a.halfWidth*std::fabs(Dot(oldAR,axis)))
				+(std::max)(b.halfLength*std::fabs(Dot(bf,axis))+b.halfWidth*std::fabs(Dot(br,axis)),
				b.halfLength*std::fabs(Dot(oldBF,axis))+b.halfWidth*std::fabs(Dot(oldBR,axis)))+padding;
			float start=Dot(before,axis), change=Dot(delta-before,axis);
			if (std::fabs(change)<.0001f) { if (std::fabs(start)>extent) return true; continue; }
			float first=(-extent-start)/change, last=(extent-start)/change;
			enter=(std::max)(enter,(std::min)(first,last));
			leave=(std::min)(leave,(std::max)(first,last));
			if (enter>leave) return true;
		}
		if (contact) *contact=enter;
		return false;
	}
	inline float BodyGap(const Car& a, const Car& b)
	{
		Point af{std::sin(a.heading),std::cos(a.heading),0}, ar{af.y,-af.x,0};
		Point bf{std::sin(b.heading),std::cos(b.heading),0}, br{bf.y,-bf.x,0};
		float gap=-1e30f;
		for (Point axis:{af,ar,bf,br}) {
			float extent=a.halfLength*std::fabs(Dot(af,axis))+a.halfWidth*std::fabs(Dot(ar,axis))
				+b.halfLength*std::fabs(Dot(bf,axis))+b.halfWidth*std::fabs(Dot(br,axis));
			gap=(std::max)(gap,std::fabs(Dot(b.p-a.p,axis))-extent);
		}
		return gap;
	}
	inline Car ArcStep(Car car, float rack, float distance)
	{
		float yaw=distance*std::tan(rack)/(std::max)(1.0f,car.wheelbase);
		car.p=car.p+Point{std::sin(car.heading+yaw*.5f),std::cos(car.heading+yaw*.5f),0}*distance;
		car.heading=Angle(car.heading+yaw);
		return car;
	}
	inline float CyclePathRoom(const Track& track, const Car& car, const Car* traffic, unsigned count,
		float lane, float speed, float travel, bool reverse=false, Driver* report=nullptr,
		float fixedRack=std::numeric_limits<float>::quiet_NaN())
	{
		if (report) { report->pathStop=PathStop::Clear; report->pathBlocker=0; }
		auto blocked=[&](float room,PathStop why,unsigned id=0) {
			if (report) { report->pathStop=why; report->pathBlocker=id; }
			return room;
		};
		Car probe=car;
		Car previous[kTraffic];
		bool buffered[kTraffic]{};
		bool touching[kTraffic]{};
		count=traffic ? (std::min)(count,kTraffic) : 0;
		for (unsigned i=0;i<count;++i) {
			previous[i]=traffic[i];
			buffered[i]=RouteSweepClear(car,traffic[i],car,traffic[i],10);
			touching[i]=!buffered[i] && BodyGap(car,traffic[i])<=0;
		}
		float time=0, step=kCyclePathStep;
		auto start=At(track,car.distance);
		float startAngle=Angle(car.heading-std::atan2(start.forward.x,start.forward.y));
		float startWidth=car.halfWidth*std::fabs(std::cos(startAngle))+car.halfLength*std::fabs(std::sin(startAngle));
		//a crawling car can use a metre of shoulder; the native hull cast still vetoes scenery.
		constexpr float kCarEscapeShoulder=70;
		float roadMargin=car.cycle?15.0f:-kCarEscapeShoulder;
		bool outside=std::fabs(car.lateral)+startWidth+roadMargin>track.halfWidth;
		for (float moved=step;moved<=travel; moved+=step) {
			Car before=probe;
			float rack=std::isfinite(fixedRack) ? fixedRack : reverse ? Clamp(Angle(probe.heading-std::atan2(At(track,probe.distance).forward.x,
				At(track,probe.distance).forward.y))*2,-car.steerLock,car.steerLock)
				: LaneRack(track,probe,lane,CycleLook(speed));
			float distance=reverse ? -step : step;
			probe=ArcStep(probe,rack,distance);
			Sample sample=Project(track,probe.p,probe.distance);
			probe.distance=sample.distance; probe.lateral=sample.lateral;
			float angle=Angle(probe.heading-std::atan2(sample.forward.x,sample.forward.y));
			float width=car.halfWidth*std::fabs(std::cos(angle))+car.halfLength*std::fabs(std::sin(angle));
			if (std::fabs(sample.lateral)+width+roadMargin>track.halfWidth) {
				//allow the arc's half-step yaw on the first sample of an off-road car's turn
				float allowance = .01f;
				if (!car.cycle && moved == step && std::isfinite(fixedRack))
					allowance += step * .5f * std::fabs(Angle(probe.heading - before.heading));
				if (!outside || std::fabs(sample.lateral) > std::fabs(before.lateral) + allowance)
					return blocked(moved-step,PathStop::Road);
			}
			else outside=false;
			time+=step/((std::max)(.5f,std::fabs(speed))*kUnits);
			for (unsigned i=0;i<count;++i) {
				Car other=traffic[i];
				if (std::fabs(other.distance-car.distance)>travel+2000) continue;
				auto here=At(track,other.distance);
				float heading=Angle(other.heading-std::atan2(here.forward.x,here.forward.y));
				//a following rider must brake for us; braking cannot resolve a rear approach.
				//keep the collision check when our chosen line moves into the overtaker's lane.
				if (!reverse && std::cos(startAngle)>.5f && other.distance<car.distance
					&& other.speed>0 && std::cos(heading)>.5f
					&& (lane-other.lateral)*(car.lateral-other.lateral)>=0
					&& std::fabs(lane-other.lateral)+5>=std::fabs(car.lateral-other.lateral)) continue;
				float advance=other.speed*time;
				//forecast a leader's emergency stop before committing to the passing arc.
				if (other.distance>car.distance && std::cos(heading)>.5f && other.speed>0) {
					float brakingTime=(std::min)(time,other.speed/(std::max)(.1f,other.braking));
					advance=other.speed*brakingTime-.5f*other.braking*brakingTime*brakingTime;
				}
				if (std::fabs(advance)>.0001f) {
					auto future=At(track,other.distance+std::cos(heading)*advance*kUnits);
					other.p=future.p+Point{future.forward.y,-future.forward.x,0}
						*(other.lateral+std::sin(heading)*advance*kUnits);
					other.heading=std::atan2(future.forward.x,future.forward.y)+heading;
				}
				if (!RouteSweepClear(probe,other,before,previous[i],buffered[i]?10.0f:0.0f)) {
					//an existing contact may separate; never deepen it or create a new overlap.
					if (!touching[i] || BodyGap(probe,other)<=BodyGap(before,previous[i])+.01f)
						return blocked(moved-step,PathStop::Vehicle,other.id);
				}
				touching[i]=touching[i] && BodyGap(probe,other)<=0;
				buffered[i]=buffered[i] || RouteSweepClear(probe,other,probe,other,10);
				previous[i]=other;
			}
			for (unsigned i=0;i<track.hazardCount;++i) {
				const auto& h=track.hazards[i]; if (!h.enabled) continue;
				auto at=At(track,h.distance);
				Car obstacle; obstacle.p=at.p+Point{at.forward.y,-at.forward.x,0}*h.lateral;
				obstacle.heading=std::atan2(at.forward.x,at.forward.y);
				obstacle.halfWidth=h.halfWidth; obstacle.halfLength=h.halfLength;
				if (!RouteSweepClear(probe,obstacle,before,obstacle,15)) return blocked(moved-step,PathStop::Hazard);
			}
		}
		return travel;
	}
	inline bool CyclePassCommand(const Track& track, Driver& driver, const Car& car,
		const Car* traffic, unsigned count, float low, float high, float pace, Command& cmd, float dt=.02f)
	{
		if (!car.cycle || !car.racing) {
			driver.backing=false; driver.pathStop=PathStop::Clear; driver.pathBlocker=0; driver.pathRoom=0; return false;
		}
		const Car* rival=nullptr;
		float movement=driver.positionRead ? Distance(car.p,driver.lastPosition)/(kUnits*dt) : std::fabs(car.speed);
		if (driver.backing && driver.positionRead && car.speed<0) {
			//a turned-around bicycle can reverse forwards along the route; measure actual backing travel.
			Point forward{std::sin(car.heading),std::cos(car.heading),0};
			driver.backTravel+=(std::max)(0.0f,-Dot(car.p-driver.lastPosition,forward));
		}
		driver.lastPosition=car.p; driver.positionRead=true;
		if (car.mount) {
			auto at=At(track,car.distance);
			float error=Angle(std::atan2(at.forward.x,at.forward.y)-car.heading);
			if (std::fabs(error)>1.2f) driver.mountAligning=true;
			else if (std::fabs(error)<.12f) driver.mountAligning=false;
			if (driver.mountAligning) {
				//a horse pivots with the same reins in either direction; bicycle reverse steering turns it away.
				driver.backing=false; driver.stuck=driver.backTravel=driver.escapeUntil=0;
				cmd={}; cmd.brake=1;
				cmd.steer=Clamp(error*2,-1,1);
				driver.lastSteer=cmd.steer;
				return true;
			}
		}
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i)
			if (traffic[i].id==driver.rival) rival=traffic+i;
		float speed=(std::max)(2.5f,car.speed);
		float travel=rival ? Clamp((rival->distance-car.distance)+car.halfLength+rival->halfLength+240,
			600,kCyclePathStep*kCyclePathSteps) : kCyclePathStep*kCyclePathSteps;
		if (driver.escapeUntil && car.distance>=driver.escapeUntil) driver.escapeUntil=0;
		if (driver.escapeUntil) driver.laneTarget=Clamp(driver.escapeLane,low,high);
		driver.pathRoom=CyclePathRoom(track,car,traffic,count,driver.laneTarget,speed,travel,false,&driver);
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
			const auto& other=traffic[i];
			if (driver.pathBlocker!=other.id || other.distance>=car.distance || other.speed<=0
				|| std::cos(other.heading-car.heading)<.5f) continue;
			//hold our line while an overtaker passes instead of stopping in its path.
			float hold=Clamp(car.lateral,low,high);
			Driver held;
			float room=CyclePathRoom(track,car,traffic,count,hold,speed,travel,false,&held);
			if (room>driver.pathRoom) {
				//keep useful forward room even when traffic blocks the far end of the route.
				driver.laneTarget=hold;
				driver.escapeUntil=0;
				driver.pathRoom=room; driver.pathStop=held.pathStop; driver.pathBlocker=held.pathBlocker;
			}
			break;
		}
		bool clear=driver.pathRoom>=travel;
		bool stalled=driver.stuck>1.25f;
		driver.planWait=(std::max)(0.0f,driver.planWait-dt);
		const Car* blocker=nullptr;
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i)
			if (traffic[i].id==driver.pathBlocker) blocker=traffic+i;
		if (driver.pathBlocker!=driver.planBlocker) driver.planWait=0;
		driver.planBlocker=driver.pathBlocker;
		if (!clear && driver.planWait<=0) {
			driver.planWait=.1f;
			if (blocker) rival=blocker;
			float across=rival ? rival->lateral : car.lateral;
			float width=rival ? TrafficWidth(car,*rival,60)+10 : 100;
			float best=1e30f, room=driver.pathRoom, chosen=driver.laneTarget;
			Driver chosenPath=driver;
			for (float lane:{Clamp(across-width,low,high),Clamp(across+width,low,high),
				Clamp(across-width-70,low,high),Clamp(across+width+70,low,high),
				Clamp(across-width-140,low,high),Clamp(across+width+140,low,high),low,high}) {
				float cost=std::fabs(lane-car.lateral);
				if (room>=travel && cost>=best) continue;
				if (std::fabs(car.speed)>.4f && !ClearLane(car,traffic,count,lane,kCycleTrafficMargin)) continue;
				Driver candidate;
				float available=CyclePathRoom(track,car,traffic,count,lane,speed,travel,false,&candidate);
				if (available>room || (available==room && available>driver.pathRoom && cost<best)) {
					best=cost; chosen=lane; room=available; chosenPath=candidate;
				}
			}
			if (room>driver.pathRoom) {
				driver.laneTarget=chosen; driver.passSide=chosen<across?-1.0f:1.0f;
				driver.escapeLane=chosen; driver.escapeUntil=car.distance+room;
				driver.pathRoom=room; driver.pathStop=chosenPath.pathStop; driver.pathBlocker=chosenPath.pathBlocker;
				clear=room>=travel;
			}
		}
		bool backed=driver.backTravel>=driver.backMinimum;
		//a receding queue can be followed before the whole passing route is clear.
		bool forwardRoom=clear;
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic) && !forwardRoom;++i) {
			const auto& other=traffic[i];
			if (driver.pathRoom>=180 && other.id==driver.pathBlocker && other.distance>car.distance
				&& other.speed>.4f && std::cos(other.heading-car.heading)>.5f) forwardRoom=true;
		}
		if (((forwardRoom && backed) || (car.mount && driver.backTravel>=600)) && car.speed>-.15f) {
			if (car.mount && driver.backing) driver.jump.fired=false;
			driver.backing=false;
		}
		if ((driver.pathRoom<80 || stalled) && !driver.backing && std::fabs(car.speed)<.4f) {
			driver.backing=true; driver.backStart=car.distance; driver.backTravel=0; driver.backMinimum=stalled?120.0f:0;
			if (stalled) {
				driver.escapeLane=car.lateral>0?low:high; driver.escapeUntil=car.distance+400;
			}
			driver.stuck=0; backed=false;
		}
		cmd={};
		if (driver.backing) {
			driver.pedal=0;
			float room=CyclePathRoom(track,car,traffic,count,car.lateral,-kCycleReverseSpeed,450,true);
			float reverse=(std::min)(kCycleReverseSpeed,std::sqrt(2*car.braking*(std::max)(0.0f,room-25)/kUnits));
			if ((forwardRoom && backed) || driver.backTravel>=600) reverse=0;
			auto at=At(track,car.distance);
			cmd.steer=Clamp(Angle(car.heading-std::atan2(at.forward.x,at.forward.y))*2/car.steerLock,-1,1);
			if (car.speed>.15f || reverse<.1f) cmd.brake=1;
			else { cmd.reverse=Clamp((reverse+car.speed)*1.2f,0,1); cmd.brake=Clamp((-car.speed-reverse)*.8f,0,1); }
			//a mount braking before the reverse rein takes the horse rein the adapter gives a backing one
			if (car.mount && !(cmd.reverse>0)) cmd.steer=-cmd.steer;
		}
		else {
			float target=clear ? pace : (std::min)(pace,std::sqrt(2*car.braking*(std::max)(0.0f,driver.pathRoom-40)/kUnits));
			cmd.steer=LaneRack(track,car,driver.laneTarget,CycleLook(speed))/car.steerLock;
			cmd.throttle=CycleThrottle(driver,car.speed,target,dt,clear);
			cmd.brake=target<.2f ? 1 : Clamp((car.speed-target)*.8f,0,1);
			cmd.pace=target<.2f ? 0 : target;
			if (cmd.throttle>.4f && std::fabs(car.speed)<.2f && movement<.2f) driver.stuck+=dt;
			else driver.stuck=0;
		}
		driver.reversing=0; driver.lastSteer=cmd.steer;
		return true;
	}
	struct EscapeAccess {
		bool permitted=true;
		void* context=nullptr;
		float (*query)(void*,const Car&,float,float)=nullptr;
	};
	inline void ObserveCarProgress(Driver& driver, const Car& car, float dt)
	{
		if (car.cycle) return;
		auto& escape=driver.carEscape;
		if (!escape.observed || Distance(escape.previous,car.p)>600) {
			escape={}; escape.observed=true; escape.anchor=escape.previous=car.p; driver.stuck=0;
		}
		float moved=Distance(escape.previous,car.p);
		escape.previous=car.p;
		escape.travelled+=moved; escape.room=(std::max)(0.0f,escape.room-moved);
		if (Distance(escape.anchor,car.p)>35) { escape.anchor=car.p; driver.stuck=0; }
		else driver.stuck=(std::min)(30.0f,driver.stuck+dt);
	}
	inline void CarEscapeCommand(const Track& track, Driver& driver, const Car& car,
		const Car* traffic, unsigned count, Command& cmd, float dt, const EscapeAccess& access)
	{
		if (car.cycle || !car.racing) return;
		auto& escape=driver.carEscape;
		if (!escape.active && driver.stuck<2) return;
		if (!escape.active) { escape.active=true; escape.travelled=0; escape.wait=0; }
		if (escape.travelled>280 && !escape.reverse && cmd.throttle>.1f && car.speed>.5f) {
			escape.active=false; driver.backing=false; driver.pathRoom=0;
			driver.pathStop=PathStop::Clear; driver.pathBlocker=0; return;
		}
		cmd={}; cmd.brake=1;
		if (!access.permitted) { escape.wait=0; driver.backing=false; return; }
		//a direction change starts from rest, including after losing the escape lease.
		if (std::fabs(car.speed)>2.2f) return;
		escape.wait-=dt;
		if (escape.wait>0 && std::fabs(Angle(car.heading-escape.checkedHeading))>.1f) {
			escape.room=0; driver.pathRoom=0; return;
		}
		if (escape.wait<=0) {
			escape.wait=.25f;
			escape.checkedHeading=car.heading;
			float desired=LaneRack(track,car,Clamp(driver.laneTarget,-track.halfWidth+car.halfWidth+30,
				track.halfWidth-car.halfWidth-30),420);
			struct Choice { float rack=0, room=0, score=-1e30f; bool reverse=false; } choices[9];
			float racks[9]={desired,0,-car.steerLock,car.steerLock,desired*.25f,desired*.125f,0,-car.steerLock,car.steerLock};
			float mostRoom=-1; PathStop stopped=PathStop::Road; unsigned blocker=0;
			for (unsigned i=0;i<9;++i) {
				auto& choice=choices[i]; choice.rack=racks[i]; choice.reverse=i>=6;
				choice.room=CyclePathRoom(track,car,traffic,count,car.lateral,1.2f,300,choice.reverse,&driver,choice.rack);
				if (choice.room>mostRoom) { mostRoom=choice.room; stopped=driver.pathStop; blocker=driver.pathBlocker; }
				if (choice.room<90) continue;
				auto end=ArcStep(car,choice.rack,(choice.reverse?-1.0f:1.0f)*choice.room);
				auto sample=Project(track,end.p,car.distance);
				float error=std::fabs(Angle(end.heading-std::atan2(sample.forward.x,sample.forward.y)));
				choice.score=choice.room-120*error-std::fabs(sample.lateral-driver.laneTarget)
					-(choice.reverse?180.0f:0.0f);
				if (escape.reverse && escape.travelled<180 && choice.reverse) choice.score+=220;
			}
			std::sort(choices,choices+9,[](const Choice& a,const Choice& b){return a.score>b.score;});
			bool selected=false;
			for (const auto& choice:choices) {
				if (choice.room<90) continue;
				float room=choice.room;
				if (access.query) {
					driver.pathStop=PathStop::Unknown; driver.pathBlocker=0;
					float checked=access.query(access.context,car,choice.rack,(choice.reverse?-1.0f:1.0f)*(std::min)(room,120.0f));
					room=std::isfinite(checked) ? (std::min)(room,checked) : 0;
					if (room<75) { stopped=driver.pathStop; blocker=driver.pathBlocker; }
				}
				if (room<75) continue;
				if (escape.reverse!=choice.reverse) escape.travelled=0;
				escape.reverse=choice.reverse; escape.rack=choice.rack; escape.room=room;
				selected=true; break;
			}
			if (!selected) { escape.room=0; driver.pathRoom=0; driver.pathStop=stopped; driver.pathBlocker=blocker; return; }
		}
		if (escape.room<=0) return;
		float room=CyclePathRoom(track,car,traffic,count,car.lateral,1.2f,120,escape.reverse,&driver,escape.rack);
		room=(std::min)(room,escape.room); driver.pathRoom=room; driver.backing=escape.reverse;
		float target=(std::min)(escape.reverse?.9f:1.6f,std::sqrt(2*car.braking*(std::max)(0.0f,room-40)/kUnits));
		cmd.steer=Clamp(escape.rack/(std::max)(.03f,car.steerLock),-1,1);
		float speed=car.speed*(escape.reverse?-1.0f:1.0f);
		if (speed<-.15f || target<.2f) return;
		cmd.brake=Clamp((speed-target)*.8f,0,1);
		float throttle=Clamp((target-speed)*.7f,0,.65f);
		if (escape.reverse) cmd.reverse=throttle;
		else cmd.throttle=throttle;
		driver.lastSteer=cmd.steer;
	}
	constexpr float kJumpCanterLaunch=.567f, kJumpGallopLaunch=.4f;
	//the takeoff command leads the rail by the paired clip's launch delay plus the rise to
	//the apex, so the mount is highest over the beam. below the canter the takeoff is an
	//immediate movement-slot hop. a refusing mount walks up and hops from the rail instead
	inline void PlanJump(const Track& track, Driver& driver, const Car& car)
	{
		JumpState& j=driver.jump;
		j.approach=j.commit=false;
		if (!car.mount || !track.jumpCount) { j.index=~0u; j.armed=j.fired=j.refusing=false; return; }
		unsigned index=0; float ahead=1e30f;
		for (unsigned i=0;i<track.jumpCount;++i) {
			float along=Wrap(track.jumps[i].distance-car.distance,track.length);
			if (along<ahead) { ahead=along; index=i; }
		}
		if (index!=j.index) { j.index=index; j.armed=j.fired=j.refusing=false; }
		if (j.fired && ahead>j.fireAhead+300) j.fired=false;
		if (car.refuse!=j.refusing) { j.refusing=car.refuse; j.fired=false; }
		float speed=(std::max)(car.speed,2.0f)*kUnits;
		j.ahead=ahead;
		j.launchTime=car.speed>=car.gallopSpeed ? kJumpGallopLaunch : car.speed>=car.canterSpeed ? kJumpCanterLaunch : 0;
		j.lead=speed*(j.launchTime+car.jumpApexSeconds);
		j.approach=ahead<(car.refuse ? speed : (std::max)(1200.0f,speed*2.5f));
		if (!j.approach) { j.armed=false; return; }
		if (!j.armed) {
			j.armed=true;
			if (!j.rng) j.rng=car.id*2654435761u+index+1;
			if (!j.rng) j.rng=1;
			j.error=(1-Clamp(driver.personality.skill,0,1))*.15f*(2*Random(j.rng)-1);
			const Jump& jump=track.jumps[index];
			j.lane=Clamp(car.lateral,jump.lateral-jump.halfWidth+car.halfWidth+20,jump.lateral+jump.halfWidth-car.halfWidth-20);
		}
		j.commit=!car.refuse && ahead<speed*.6f;
	}
	inline Command JumpCommand(Driver& driver, const Car& car, Command cmd)
	{
		JumpState& j=driver.jump;
		if (j.index==~0u || !j.approach || driver.backing || driver.mountAligning) return cmd;
		if (j.commit && driver.pathStop!=PathStop::Vehicle) cmd.brake=0;
		if (j.fired) return cmd;
		//the hop has no clip delay, it leaves so the apex sits over the beam plus the capsule
		float fireAt=car.refuse ? (std::max)(car.speed,2.0f)*kUnits*car.jumpApexSeconds+20 : j.lead+j.error*(std::max)(car.speed,2.0f)*kUnits;
		if (j.ahead<=fireAt) { cmd.jump=true; j.fired=true; j.fireAhead=j.ahead; }
		return cmd;
	}
	inline Command Drive(const Track& track, Driver& driver, const Car& car,
		const Car* traffic, float dt, unsigned trafficCount=1, const EscapeAccess& escapeAccess=EscapeAccess())
	{
		Command cmd;
		if (!(dt>0) || !Finite(car.p) || !std::isfinite(car.heading) || !std::isfinite(car.speed)) { cmd.brake=1; return cmd; }
		dt=(std::min)(dt,.1f);
		ObserveCarProgress(driver,car,dt);
		const auto& p=driver.personality;
		driver.hitCooldown=(std::max)(0.0f,driver.hitCooldown-dt);
		driver.hitTime=(std::max)(0.0f,driver.hitTime-dt);
		driver.passTime=(std::max)(0.0f,driver.passTime-dt);
		driver.anger=(std::max)(0.0f,driver.anger-dt*(.08f+.22f*p.composure));
		//leave room for the whole bicycle to rotate while changing lines near the edge.
		float edgeBody=car.cycle ? std::sqrt(car.halfWidth*car.halfWidth+car.halfLength*car.halfLength) : car.halfWidth;
		float laneLimit=(std::max)(0.0f,track.halfWidth-edgeBody-(car.cycle ? kCycleAvoidanceMargin : 100));
		float targetSpeed=Pace(track,car.distance,car,p,driver.catchup);
		PlanJump(track,driver,car);
		const JumpState& jump=driver.jump;
		//the approach holds a gait the paired clip can take off from, traffic braking still applies
		if (jump.approach) targetSpeed=car.refuse ? (std::min)(targetSpeed,car.topSpeed*.25f) : (std::max)(targetSpeed,car.topSpeed*.6f);
		float low=-laneLimit, high=laneLimit;
		float hazardSpeed=HazardCorridor(track,car,low,high,targetSpeed);
		if (low>high) { cmd.brake=1; CarEscapeCommand(track,driver,car,traffic,trafficCount,cmd,dt,escapeAccess); return cmd; }
		const Car* nearest=nullptr; float nearestDistance=1e30f;
		for (unsigned i=0;traffic && i<(std::min)(trafficCount,kTraffic);++i) {
			float along=traffic[i].distance-car.distance, side=traffic[i].lateral-car.lateral;
			float distance=along*along+side*side;
			if (distance<nearestDistance) { nearestDistance=distance;nearest=traffic+i; }
		}
		float look=Clamp(car.speed*kUnits*.85f,420,2000);
		float preferred=Clamp(car.cycle ? CycleLineOffset(track,car.distance+look,car)
			: LineOffset(track,car.distance+look),low,high);
		if (jump.approach) {
			driver.tactic=Tactic::Line; driver.rival=0; driver.passTime=0; driver.tightPass=false;
			driver.laneTarget=jump.lane;
		}
		else if (car.racing) PlanPass(driver,car,traffic,trafficCount,low,high,preferred,targetSpeed,dt);
		if (car.cycle && !jump.approach && driver.itemLine && !driver.backing && driver.escapeUntil<=0
			&& ClearLane(car,traffic,trafficCount,Clamp(driver.itemLane,low,high),60))
			driver.laneTarget=Clamp(driver.itemLane,low,high);
		Sample ahead=At(track,car.distance+look+1200), here=At(track,car.distance);
		bool corner=Dot(ahead.forward,here.forward)<.99f;
		if (nearest) {
			float along=nearest->distance-car.distance;
			float side=nearest->lateral-car.lateral;
			float length=car.halfLength+nearest->halfLength;
			float width=car.halfWidth+nearest->halfWidth;
			if (std::fabs(along)<length && std::fabs(side)<width+30)
				driver.anger=Clamp(driver.anger+dt*.4f,0,1);
			float aggression=Clamp(p.aggression+driver.anger*.25f,0,1);
			bool sideBySide=std::fabs(along)<length*.8f && std::fabs(side)<width+260;
			if (car.allowContact && nearest->allowContact && sideBySide && !corner && aggression>.62f && driver.hitCooldown<=0
				&& car.speed>6 && std::fabs(Angle(car.heading-nearest->heading))<.45f) {
				driver.hitTime=.45f+.3f*p.bravery;
				driver.hitCooldown=3.5f+5*p.composure;
			}
			if (car.allowContact && nearest->allowContact && driver.hitTime>0 && sideBySide && !corner)
				driver.laneTarget=Clamp(nearest->lateral+(side>0?65.0f:-65.0f),-laneLimit,laneLimit);
		}
		//reserve room through the turn for every overlapping car, including one on either side.
		if (corner && !(car.cycle && driver.tactic==Tactic::Pass)) {
			float roomLow=low, roomHigh=high;
			for (unsigned i=0;traffic && i<(std::min)(trafficCount,kTraffic);++i) {
				const Car& other=traffic[i];
				float along=other.distance-car.distance;
				if (car.cycle && (along<0 || (along==0 && car.id<other.id))) continue;
				if (std::fabs(along)>car.halfLength+other.halfLength+(car.cycle ? 50 : 180)) continue;
				float width=TrafficWidth(car,other,65);
				if (other.lateral>car.lateral) roomHigh=(std::min)(roomHigh,other.lateral-width);
				else roomLow=(std::max)(roomLow,other.lateral+width);
			}
			if (roomLow<=roomHigh) driver.laneTarget=Clamp(driver.laneTarget,roomLow,roomHigh);
			else {
				driver.laneTarget=Clamp(car.lateral,low,high);
				targetSpeed=(std::min)(targetSpeed,(std::max)(0.0f,car.speed-2));
			}
		}
		float wanted=Clamp(driver.laneTarget,low,high);
		if ((car.lateral<low || car.lateral>high) && !ClearLane(car,traffic,trafficCount,wanted,60)) {
			//yield behind the adjacent car before merging away from the obstacle.
			driver.laneTarget=Clamp(car.lateral,-laneLimit,laneLimit);
			bool giveWay=false;
			for (unsigned i=0;traffic && i<(std::min)(trafficCount,kTraffic);++i) {
				const Car& other=traffic[i];
				float along=other.distance-car.distance;
				if (std::fabs(along)>car.halfLength+other.halfLength+300) continue;
				//a strict priority prevents two stopped cars from yielding to each other forever.
				if (along>0 || (along==0 && (other.id<car.id
					|| (other.id==car.id && other.lateral<car.lateral)))) giveWay=true;
			}
			if (giveWay) targetSpeed=(std::min)(targetSpeed,(std::max)(0.0f,car.speed-3));
		}
		else driver.laneTarget=wanted;
		targetSpeed=(std::min)(targetSpeed,hazardSpeed);
		float pathPace=targetSpeed;
		targetSpeed=TrafficPace(car,traffic,trafficCount,car.lateral,targetSpeed);
		if (hazardSpeed<.2f && car.speed<2 && std::fabs(driver.laneTarget-car.lateral)>20
			&& ClearLane(car,traffic,trafficCount,driver.laneTarget,60)) {
			//ackermann steering needs rolling room after a queue clears; never creep up to the debris.
			bool room=true;
			for (unsigned i=0;i<track.hazardCount;++i) {
				const auto& h=track.hazards[i];
				float along=Wrap(h.distance-car.distance+track.length*.5f,track.length)-track.length*.5f;
				if (h.enabled && along>=0 && along<h.halfLength+car.halfLength+car.halfWidth+80) room=false;
			}
			if (room) targetSpeed=(std::max)(targetSpeed,1.5f);
		}
		driver.lane+=Clamp(driver.laneTarget-driver.lane,-400*dt,400*dt);
		if (car.cycle && driver.tactic==Tactic::Pass && driver.tightPass) look=Clamp(car.speed*kUnits*.5f,220,1200);
		Sample aim=At(track,car.distance+look);
		aim.p=aim.p+Point{aim.forward.y,-aim.forward.x,0}*driver.lane;
		float error=Angle(std::atan2(aim.p.x-car.p.x,aim.p.y-car.p.y)-car.heading);
		float rack=std::atan2(2*car.wheelbase*std::sin(error),(std::max)(160.0f,Distance(aim.p,car.p)));
		rack+=Clamp(car.slip*.7f,-.25f,.25f);
		cmd.steer=Clamp(rack/(std::max)(.03f,car.steerLock),-1,1);
		if (std::fabs(error)>.65f) { targetSpeed=(std::min)(targetSpeed,7.0f); pathPace=(std::min)(pathPace,7.0f); }
		if (std::fabs(car.lateral)>track.halfWidth) { targetSpeed=(std::min)(targetSpeed,9.0f); pathPace=(std::min)(pathPace,9.0f); }
		if (car.cycle && CyclePassCommand(track,driver,car,traffic,trafficCount,low,high,pathPace,cmd,dt)) return JumpCommand(driver,car,cmd);
		driver.lastSteer=cmd.steer;
		cmd.throttle=Clamp((targetSpeed-car.speed)*.9f,0,1);
		cmd.brake=targetSpeed<.2f ? 1 : Clamp((car.speed-targetSpeed-.6f)*.35f,0,1);
		cmd.pace=targetSpeed<.2f ? 0 : targetSpeed;
		CarEscapeCommand(track,driver,car,traffic,trafficCount,cmd,dt,escapeAccess);
		return JumpCommand(driver,car,cmd);
	}
}
