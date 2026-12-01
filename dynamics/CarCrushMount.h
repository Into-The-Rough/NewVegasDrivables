#pragma once
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

namespace CarCrushMount
{
	constexpr float kGravity=9.81f;
	constexpr float kRadians=.01745329251994329577f;
	constexpr unsigned kPoints=4;
	struct Limits {
		float verticalSpeed=1, responseTime=.25f, stoppingAcceleration=9.81f;
		float pitch=25*kRadians, roll=15*kRadians, angularRate=20*kRadians, forwardSpeed=3;
	};
	struct Point {
		bool valid=false;
		float rise=0, verticalSpeed=0, effectiveMass=0;
		//tyre climbs: impulse the face reacted from this tyre's drive, the most its grip can react this step, and the opposite axle bears load
		float drive=0, grip=0;
		//tyre climbs: which way its lift turns the body in pitch and roll
		float pitchTurn=0, rollTurn=0;
		bool anchored=false;
	};
	struct Frame {
		float mass=0, dt=0, throttle=0, brake=0, lift=2;
		//signed along the tank's forward axis; driveImpulse is applied propulsion, not requested torque
		float forwardSpeed=0, driveImpulse=0;
		float pitch=0, roll=0, angularSpeed=0, forwardBlend=0, pitchRate=0, rollRate=0, up=1;
		bool powered=false, freshContact=false, supported=false, rearSupport=false, paused=false;
		Point entry[kPoints]{};
	};
	struct Command {
		float budget=0, driveCredit=0, lift[kPoints]{}, goal[kPoints]{}, forward=0;
		//tyre climbs: impulse each face may react next step, the lift the body will take from it
		float accept[kPoints]{};
	};
	struct Vector { float x=0,y=0,z=0; };
	inline bool Valid(const Limits& limits)
	{
		for (float value:{limits.verticalSpeed,limits.responseTime,limits.stoppingAcceleration,
			limits.pitch,limits.roll,limits.angularRate,limits.forwardSpeed})
			if (!std::isfinite(value) || value<=0) return false;
		return true;
	}
	inline float EntryForwardBlend(float rise,const Limits& limits=Limits{})
	{
		if (!std::isfinite(rise) || !Valid(limits)) return 0;
		double range=double(limits.verticalSpeed)*limits.responseTime;
		return float((std::max)(0.,(std::min)(1.,1.-rise/range)));
	}
	//an axis the lift turns back towards level does not fade it
	inline float Stability(const Frame& frame,const Limits& limits,float pitchTurn=0,float rollTurn=0)
	{
		if (!std::isfinite(frame.up) || frame.up<=0) return 0;
		float pitch=pitchTurn*frame.pitch<0 ? 0
			: (std::max)(std::fabs(frame.pitch),std::fabs(frame.pitch+frame.pitchRate*limits.responseTime));
		float roll=rollTurn*frame.roll<0 ? 0
			: (std::max)(std::fabs(frame.roll),std::fabs(frame.roll+frame.rollRate*limits.responseTime));
		float ratio=(std::max)(pitch/limits.pitch,(std::max)(roll/limits.roll,frame.angularSpeed/limits.angularRate));
		//fade every added impulse before the limit, including propulsion through a contact pivot
		return (std::max)(0.f,(std::min)(1.f,(1-ratio)*4));
	}
	inline double EntryGoal(const Point& point,const Limits& limits)
	{
		return (std::min)(double(limits.verticalSpeed),(std::min)(double(point.rise)/limits.responseTime,
			std::sqrt(2.*limits.stoppingAcceleration*point.rise)));
	}
	inline Command Allocate(const Frame& frame,const Limits& limits=Limits{})
	{
		Command result;
		if (!Valid(limits) || frame.paused || !frame.powered || !frame.freshContact || !frame.supported) return result;
		for (float value:{frame.mass,frame.dt,frame.throttle,frame.brake,frame.lift,frame.forwardSpeed,
			frame.driveImpulse,frame.pitch,frame.roll,frame.angularSpeed,frame.forwardBlend,frame.pitchRate,frame.rollRate,frame.up})
			if (!std::isfinite(value)) return result;
		if (frame.mass<=0 || frame.dt<=0 || frame.throttle==0 || frame.brake>0 || frame.lift<=0
			|| frame.angularSpeed<0) return result;
		float direction=frame.throttle>0 ? 1.f : -1.f;
		float speed=frame.forwardSpeed*direction;
		//let the ordinary drivetrain stop motion against a changed travel intent
		if (speed<-.1f) return result;
		double dt=(std::min)(frame.dt,.05f);
		double budget=(std::min)(std::fabs(frame.throttle),1.f)*double(frame.mass)*kGravity*frame.lift*dt;
		if (!std::isfinite(budget) || budget>(std::numeric_limits<float>::max)()) return result;
		result.budget=float(budget);
		result.driveCredit=(std::min)(result.budget,(std::max)(0.f,frame.driveImpulse*direction));
		double remaining=(double(result.budget)-result.driveCredit)*Stability(frame,limits);
		double perPoint=remaining*.5;
		bool liftAllowed=frame.rearSupport && std::fabs(frame.pitch)<limits.pitch
			&& std::fabs(frame.roll)<limits.roll && frame.angularSpeed<limits.angularRate;
		for (unsigned i=0;i<2;++i) {
			const auto& point=frame.entry[i];
			if (!liftAllowed || !point.valid || !std::isfinite(point.rise) || point.rise<=0
				|| !std::isfinite(point.verticalSpeed) || point.verticalSpeed>=limits.verticalSpeed
				|| !std::isfinite(point.effectiveMass) || point.effectiveMass<=0) continue;
			double goal=EntryGoal(point,limits);
			result.goal[i]=float(goal);
			double requested=(std::max)(0.,(goal-point.verticalSpeed)*point.effectiveMass);
			result.lift[i]=float((std::min)(remaining,(std::min)(perPoint,requested)));
			remaining=(std::max)(0.,remaining-result.lift[i]);
		}
		double blend=(std::max)(0.f,(std::min)(1.f,frame.forwardBlend));
		double requested=(std::min)(result.budget*blend,(std::max)(0.,double(limits.forwardSpeed-speed)*frame.mass*(std::min)(1.,dt/limits.responseTime)));
		result.forward=direction*float((std::min)(remaining,(std::max)(0.,requested-result.driveCredit)));
		return result;
	}
	//a driven tyre rolls up the face it presses, its lift is the drive that face reacted
	//and the face only reacts what the climb will lift, the rest stays with the wheel
	inline Command AllocateTyres(const Frame& frame,const Limits& limits=Limits{})
	{
		Command result;
		if (!Valid(limits) || frame.paused || !frame.powered || !frame.freshContact) return result;
		for (float value:{frame.mass,frame.dt,frame.throttle,frame.brake,frame.forwardSpeed,
			frame.pitch,frame.roll,frame.angularSpeed,frame.pitchRate,frame.rollRate,frame.up})
			if (!std::isfinite(value)) return result;
		if (frame.mass<=0 || frame.dt<=0 || frame.throttle==0 || frame.brake>0 || frame.angularSpeed<0) return result;
		float direction=frame.throttle>0 ? 1.f : -1.f;
		if (frame.forwardSpeed*direction<-.1f) return result;
		for (unsigned i=0;i<kPoints;++i) {
			const auto& point=frame.entry[i];
			if (!point.valid) continue;
			double stability=Stability(frame,limits,point.pitchTurn,point.rollTurn);
			float drive=std::isfinite(point.drive) ? (std::max)(0.f,point.drive) : 0.f;
			result.budget+=drive;
			if (!point.anchored || !std::isfinite(point.rise) || point.rise<=0
				|| !std::isfinite(point.verticalSpeed) || point.verticalSpeed>=limits.verticalSpeed
				|| !std::isfinite(point.effectiveMass) || point.effectiveMass<=0) continue;
			double goal=EntryGoal(point,limits);
			result.goal[i]=float(goal);
			double requested=(std::max)(0.,(goal-point.verticalSpeed)*point.effectiveMass);
			result.lift[i]=float((std::min)(requested,double(drive)));
			if (std::isfinite(point.grip) && point.grip>0) result.accept[i]=float((std::min)(requested,double(point.grip))*stability);
		}
		return result;
	}
	inline float ScalePointVelocity(float current,float delta,float cap)
	{
		if (!std::isfinite(current) || !std::isfinite(delta) || !std::isfinite(cap) || cap<=0 || current>cap) return 0;
		if (delta<=0) return 1;
		return float((std::max)(0.,(std::min)(1.,(double(cap)-current)/delta)));
	}
	//past its limit an axis still takes the impulse that turns it back towards level
	inline float ScaleLevelling(float current,float delta,float cap)
	{
		if (!std::isfinite(current) || !std::isfinite(delta) || !std::isfinite(cap) || cap<=0) return 0;
		return delta<=0 ? 1 : ScalePointVelocity(current,delta,cap);
	}
	inline float ScaleCorrection(Vector current,Vector delta,float cap)
	{
		for (float value:{current.x,current.y,current.z,delta.x,delta.y,delta.z,cap})
			if (!std::isfinite(value)) return 0;
		if (cap<=0) return 0;
		double a=double(delta.x)*delta.x+double(delta.y)*delta.y+double(delta.z)*delta.z;
		double b=double(current.x)*delta.x+double(current.y)*delta.y+double(current.z)*delta.z;
		double c=double(current.x)*current.x+double(current.y)*current.y+double(current.z)*current.z-double(cap)*cap;
		if (c>=0) return 0;
		if (a==0 || a+2*b+c<=0) return 1;
		double root=std::sqrt(b*b-a*c);
		double scale=b>=0 ? -c/(root+b) : (root-b)/a;
		return float((std::max)(0.,(std::min)(1.,scale)));
	}
}
