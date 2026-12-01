#pragma once
#include "RaceCore.h"

namespace RaceDynamite
{
	using namespace RaceCore;
	using RaceCore::Clamp;
	constexpr unsigned kPickups=8, kFlights=16;
	constexpr float kRespawn=4, kCooldown=8, kIgnition=.25f, kRelease=.30f, kReturn=.25f;
	constexpr float kPickupRadius=70;
	enum Phase { Empty, Armed, Preparing, Lit, Throwing, Returning };
	struct Hand {
		Phase phase=Empty;
		float age=0, fuse=0, cooldown=0;
		int direction=1;
		bool released=false, posed=false, stocked=false;
	};
	struct Release { bool fire=false, drop=false; float fuse=0; int direction=1; };
	inline bool Occupied(const Hand& h) { return h.stocked || (h.phase>=Armed && h.phase<=Throwing); }
	inline bool Busy(const Hand& h) { return h.phase>=Preparing; }
	inline bool Begin(Hand& h, int direction)
	{
		if (h.phase!=Armed || h.cooldown>0 || (direction!=1 && direction!=-1)) return false;
		h.phase=Preparing; h.age=0; h.direction=direction; h.released=h.posed=false;
		return true;
	}
	inline Release Step(Hand& h, float dt, bool mounted, bool held, bool poseReady, float nativeFuse)
	{
		Release out;
		if (!std::isfinite(dt) || dt<=0 || dt>.1001f) return out;
		h.cooldown=(std::max)(0.0f,h.cooldown-dt);
		if (!Busy(h)) return out;
		h.age+=dt; h.released|=!held; h.posed|=poseReady;
		if (h.phase==Returning) {
			if (h.age>=kReturn) { h.phase=h.stocked ? Armed : Empty; h.stocked=false; h.age=0; }
			return out;
		}
		if (h.phase==Preparing) {
			if (!mounted || h.age>1.5f) { h.phase=Armed; h.age=0; return out; }
			if (h.age<kIgnition || !poseReady || !std::isfinite(nativeFuse) || nativeFuse<=0) return out;
			h.phase=Lit; h.age=0; h.fuse=nativeFuse;
			return out;
		}
		h.fuse=(std::max)(0.0f,h.fuse-dt);
		bool drop=!mounted || !poseReady || h.fuse<=0;
		if (!drop && h.phase==Lit && h.released) { h.phase=Throwing; h.age=0; }
		if (drop || (h.phase==Throwing && h.age>=kRelease)) {
			out={true,drop,h.fuse,h.direction};
			h.phase=Returning; h.age=0; h.cooldown=kCooldown;
		}
		return out;
	}
	//left-hand offsets from the shoulder in the riding frame; the existing arm ik
	//solves these while the cycling clip and right grip keep their normal ownership.
	inline Point Arm(const Hand& h)
	{
		Point hold={22,3,23}, back={22,-23,10}, front={15,27,10};
		Point end=h.direction>0 ? front : back;
		if (h.phase==Preparing) return hold*Clamp(h.age/kIgnition,0,1);
		if (h.phase==Throwing) {
			float t=Clamp(h.age/kRelease,0,1); t=t*t*(3-2*t);
			return hold*(1-t)+end*t;
		}
		if (h.phase==Returning) return end;
		return hold;
	}
	inline float ArmWeight(const Hand& h)
	{
		if (!Busy(h)) return 0;
		return h.phase==Preparing ? Clamp(h.age/kIgnition,0,1)
			: h.phase==Returning ? 1-Clamp(h.age/kReturn,0,1) : 1;
	}
	struct Pickup {
		Point p, forward;
		float distance=0, lateral=0, readyAt=0;
		int passage[kRacers];
		Pickup() { for (auto& p:passage) p=-1; }
	};
	struct Rider {
		Car car;
		Point previous, velocity;
		unsigned actor=0, lap=0, slot=0;
		bool eligible=false, continuous=false;
	};
	inline unsigned Place(const Track& track, Pickup* out)
	{
		if (track.count<4 || track.length<8000 || track.halfWidth<300) return 0;
		unsigned count=0; float last=-10000;
		float spacing=(std::max)(1800.0f,track.length/12);
		for (float d=2200; d<track.length-1400 && count<kPickups; d+=200) {
			if (d-last<spacing) continue;
			auto here=At(track,d), a=At(track,d-800), b=At(track,d+800);
			if (Dot(a.forward,b.forward)<.998f || std::fabs(b.p.z-a.p.z)>100) continue;
			float lane=(count%2 ? 1 : -1)*(std::min)(140.0f,track.halfWidth-250);
			bool blocked=false;
			for (unsigned i=0;i<track.hazardCount;++i) {
				const auto& h=track.hazards[i];
				if (h.enabled && std::fabs(h.distance-d)<h.halfLength+1000) blocked=true;
			}
			if (blocked) continue;
			out[count]=Pickup();
			out[count].p=here.p+Point{here.forward.y,-here.forward.x,0}*lane;
			out[count].forward=here.forward; out[count].distance=d; out[count].lateral=lane;
			last=d; ++count;
		}
		return count;
	}
	inline bool Crossing(const Pickup& p, const Rider& r, float dt, float& fraction)
	{
		if (!r.eligible || !r.continuous || !Finite(r.previous) || !Finite(r.car.p) || r.car.speed<.5f
			|| Dot({std::sin(r.car.heading),std::cos(r.car.heading),0},p.forward)<.5f
			|| Distance(r.previous,r.car.p)>80+(std::max)(r.car.speed,1.0f)*kUnits*dt*1.5f) return false;
		float before=Dot(r.previous-p.p,p.forward), after=Dot(r.car.p-p.p,p.forward);
		if (!(before<0 && after>=0)) return false;
		fraction=-before/(after-before);
		Point at=r.previous+(r.car.p-r.previous)*fraction;
		return Distance(at,p.p)<=kPickupRadius && std::fabs(at.z-p.p.z)<120;
	}
	inline int Collect(Pickup& p, const Rider* riders, Hand* hands, unsigned count, float now, float dt)
	{
		int winner=-1; float earliest=2;
		for (unsigned i=0;i<count && i<kRacers;++i) {
			float fraction=0;
			if (!Crossing(p,riders[i],dt,fraction) || p.passage[i]>=(int)riders[i].lap) continue;
			//a crossing counts even when the pickup is absent or this rider is full.
			p.passage[i]=(int)riders[i].lap;
			if (Occupied(hands[i]) || now-dt+dt*fraction<p.readyAt) continue;
			if (fraction<earliest || (fraction==earliest && (winner<0 || riders[i].car.id<riders[winner].car.id))) {
				winner=(int)i; earliest=fraction;
			}
		}
		if (winner>=0) {
			if (hands[winner].phase==Returning) hands[winner].stocked=true;
			else hands[winner].phase=Armed;
			p.readyAt=now-dt+dt*earliest+kRespawn;
		}
		return winner;
	}
	struct Threat {
		Point p, velocity;
		float fuse=0, radius=0;
		bool active=false;
		float gravity=686, ground=0;
		unsigned holder=0;
	};
	inline Point BlastPoint(const Threat& h)
	{
		if (h.holder) return h.p+h.velocity*h.fuse;
		float gravity=(std::max)(1.0f,h.gravity);
		float height=(std::max)(0.0f,h.p.z-h.ground);
		float air=(h.velocity.z+std::sqrt(h.velocity.z*h.velocity.z+2*gravity*height))/gravity;
		float fly=(std::min)(h.fuse,air);
		//native bounces are re-observed each frame. after the first predicted road
		//contact use a short rolling estimate instead of extending flight forever.
		float travel=fly+(std::min)((std::max)(0.0f,h.fuse-fly)*.25f,.35f);
		return h.p+h.velocity*travel;
	}
	inline Point Forecast(const Track& track, const Car& car, float seconds, float lane)
	{
		auto at=At(track,car.distance+(std::max)(0.0f,car.speed)*kUnits*seconds);
		return at.p+Point{at.forward.y,-at.forward.x,0}*lane;
	}
	inline float Danger(const Track& track, const Car& car, float lane, const Threat* threats, unsigned count)
	{
		float danger=0;
		for (unsigned i=0;i<count && i<kFlights+kRacers;++i) {
			const auto& h=threats[i]; if (!h.active || h.fuse<0 || h.fuse>3 || (h.holder && h.holder==car.id)) continue;
			Point blast=BlastPoint(h);
			Point future=Forecast(track,car,h.fuse,lane);
			float reach=h.radius+car.halfLength+80;
			danger+=(std::max)(0.0f,1-Distance(future,blast)/reach);
		}
		return danger;
	}
	inline bool Lane(const Track& track, const Rider& rider, const Hand& hand,
		const Pickup* pickups, unsigned pickupCount, const Threat* threats, unsigned threatCount,
		const Car* traffic, unsigned trafficCount, float now, float& target)
	{
		const Car& car=rider.car;
		if (!rider.eligible || !car.cycle || car.speed<2) return false;
		float baseline=Danger(track,car,car.lateral,threats,threatCount);
		float limit=(std::max)(0.0f,track.halfWidth-std::hypot(car.halfWidth,car.halfLength)-kCycleAvoidanceMargin);
		float best=baseline, wanted=car.lateral;
		bool chosen=false;
		for (int n=-2;n<=2;++n) {
			float lane=limit*n*.5f;
			float value=Danger(track,car,lane,threats,threatCount);
			if (value>=best-.10f || !ClearLane(car,traffic,trafficCount,lane,60)) continue;
			float travel=Clamp(car.speed*kUnits*1.5f,600,1500);
			if (CyclePathRoom(track,car,traffic,trafficCount,lane,car.speed,travel)<travel-1) continue;
			best=value; wanted=lane; chosen=true;
		}
		if (chosen) { target=wanted; return true; }
		if (baseline>.05f || Occupied(hand)) return false;
		float nearest=1400;
		for (unsigned i=0;i<pickupCount && i<kPickups;++i) {
			const auto& p=pickups[i]; float d=Wrap(p.distance-car.distance,track.length);
			if (d<180 || d>=nearest || p.readyAt>now || rider.slot>=kRacers || p.passage[rider.slot]>=(int)rider.lap
				|| !ClearLane(car,traffic,trafficCount,p.lateral,60)) continue;
			if (CyclePathRoom(track,car,traffic,trafficCount,p.lateral,car.speed,d+100)<d+99) continue;
			nearest=d; target=p.lateral; chosen=true;
		}
		return chosen;
	}
	inline bool Escape(const Track& track, const Car& car, const Car* traffic, unsigned count, float time)
	{
		float travel=car.speed*kUnits*time;
		return car.speed>3 && travel>0 && travel<=2400
			&& CyclePathRoom(track,car,traffic,count,car.lateral,car.speed,travel)>=travel-1;
	}
	inline bool Aim(const Track& track, const Rider& source, const Rider& target, Point origin,
		float fuse, float speed, float gravity, float radius, int direction, Point& velocity)
	{
		if (!target.eligible || !source.eligible || fuse<.35f || fuse>2.1f) return false;
		float along=Wrap(target.car.distance-source.car.distance+track.length*.5f,track.length)-track.length*.5f;
		if (along*direction<100 || std::fabs(along)>2400) return false;
		Point destination=Forecast(track,target.car,fuse,target.car.lateral);
		if (Distance(Forecast(track,source.car,fuse,source.car.lateral),destination)<radius+200) return false;
		velocity=(destination-origin)*(1/fuse);
		velocity.z=(destination.z-origin.z)/fuse+.5f*gravity*fuse;
		Point relative=velocity-source.velocity;
		float required=std::sqrt(Dot(relative,relative)+relative.z*relative.z);
		return Finite(velocity) && required<=speed && velocity.z>=80 && velocity.z<=speed*.85f;
	}
}
