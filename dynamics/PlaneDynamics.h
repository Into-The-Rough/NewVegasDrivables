#pragma once
#include <cmath>
#include <algorithm>
#include "PlaneSpec.h"

namespace PlaneDynamics
{
	using PlaneSpec::Aircraft;
	using PlaneSpec::kMaxEngines;
	constexpr float kPi = 3.14159265358979323846f;
	constexpr float kGearSeconds = 3.0f;
	constexpr float kPushbackSpeed = 1.5f;
	struct Vec { float x = 0, y = 0, z = 0; };
	inline Vec Add(Vec a, Vec b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
	inline Vec Scale(Vec a, float s) { return {a.x*s,a.y*s,a.z*s}; }
	inline float Dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
	inline Vec Cross(Vec a, Vec b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
	inline bool Finite(Vec v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); }
	inline float Clamp(float x,float lo,float hi) { return x<lo?lo:x>hi?hi:x; }
	inline float Approach(float x,float target,float rate,float dt) { return x+Clamp(target-x,-rate*dt,rate*dt); }
	struct State {
		float throttle = 0, spool = 0;
		float gear = 1, flaps = 0;
		float propAngle = 0, wheelAngle = 0;
		float airspeed = 0, alpha = 0, airBrake = 0;
		float compression[3] = {};
		bool gearDown = true, flapDown = false;
		bool grounded = true, stalled = false;
		bool pushback = false;
	};
	struct Input {
		Vec velocity;
		Vec omega;
		float pitch = 0, roll = 0, rudder = 0;
		float mass = 1800, power = 1;
		float airBrake = 0;
		float wing[2] = {1,1};
		float engine[kMaxEngines] = {1,1,1,1};
		float bank = 0, nose = 0;
		bool assisted = true, ceiling = false;
		//stick and mouse command rotation rates instead of a bank and nose attitude
		bool rate = false;
		bool crashed = false;
		bool powered = false, grounded = false;
	};
	struct Pilot {
		float pitch = 0, turn = 0;
	};
	//mouse radians to stick, a rate command needs a deliberate sweep to reach full rate
	constexpr float kMouseGain = 3.0f, kRateMouseGain = 1.0f;
	inline void Mouse(Pilot& pilot,float right,float up,bool looking,float dt,bool rate=false)
	{
		if (!std::isfinite(dt)||dt<=0||dt>.25f) return;
		float retain=std::exp(-dt/0.65f);
		pilot.turn*=retain;
		if (rate) pilot.pitch*=retain;
		if (looking) { pilot.turn=0; return; }
		if (std::isfinite(right)&&std::isfinite(up)) {
			float gain=rate?kRateMouseGain:kMouseGain;
			pilot.pitch=Clamp(pilot.pitch+up*gain,-1,1);
			pilot.turn=Clamp(pilot.turn+right*gain,-1,1);
		}
	}
	//rest below 0 is a lever that stays put, otherwise it eases back there with neither key held
	inline float Throttle(float current,float increase,float decrease,float dt,float rest=-1)
	{
		float push=Clamp(increase-decrease,-1,1);
		if (push==0&&rest>=0) return Approach(current,Clamp(rest,0,1),.4f,dt);
		return Clamp(current+push*.4f*dt,0,1);
	}
	inline float GroundBrake(bool grounded,float decrease) { return grounded?Clamp(decrease,0,1):0; }
	inline void Pushback(State& s,bool held,float forward)
	{
		if (!held||!s.grounded||!s.gearDown||s.gear<.99f||s.throttle>.001f
			||s.spool>.25f||!std::isfinite(forward)) s.pushback=false;
		else if (std::fabs(forward)<.15f) s.pushback=true;
	}
	inline float WheelDrive(float speed,float share,float load,float brake,bool pushback)
	{
		float drive=pushback?Clamp((-kPushbackSpeed-speed)*2,-1.5f,1.5f)
			:-speed*(.08f+brake*5);
		return Clamp(drive*share,-load*.7f,load*.7f);
	}
	//a steered wheel behind the centre of mass turns the other way to swing the nose the same way
	constexpr float kSteerAngle = .4f;
	inline float SteerAngle(const Aircraft& spec,float rudder)
	{
		return -rudder*kSteerAngle*(spec.wheel[0].x<spec.centreX?-1.0f:1.0f);
	}
	//a plane closing on the edge of its world is turned back: once the edge is nearer than its own level
	//turn at kEdgeBank would carry it, it banks round toward the middle until it heads back in past kEdgeDone
	constexpr float kEdgeBank = 1.15f, kEdgeStop = 40, kEdgeSpare = 30, kEdgeDone = -.35f;
	constexpr float kEdgePull = .7f, kEdgeNoseGain = 1.5f, kEdgeLevel = .1f;
	struct EdgeTurn { bool active = false, levelling = false; float roll = 0; int edge = -1; };
	//metres and metres per second, the world bounds from its worldspace
	inline bool TurnBack(EdgeTurn& t,Vec position,Vec velocity,float minX,float minY,float maxX,float maxY)
	{
		float speed=std::sqrt(velocity.x*velocity.x+velocity.y*velocity.y);
		if (!std::isfinite(minX+minY+maxX+maxY+position.x+position.y+speed)||maxX-minX<4*kEdgeStop||maxY-minY<4*kEdgeStop||speed<5) {
			t={};
			return false;
		}
		float radius=speed*speed/(9.81f*std::tan(kEdgeBank));
		const float edges[4][3]={{position.x-minX,-1,0},{maxX-position.x,1,0},{position.y-minY,0,-1},{maxY-position.y,0,1}};
		float closing[4];
		int worst=-1;float worstSpare=0;
		for (int i=0;i<4;i++) {
			closing[i]=(velocity.x*edges[i][1]+velocity.y*edges[i][2])/speed;
			if (closing[i]<=0) continue;
			float room=radius*(1-std::sqrt((std::max)(1-closing[i]*closing[i],0.0f)));
			float spare=edges[i][0]-kEdgeStop-room-kEdgeSpare;
			if (spare<0&&(worst<0||spare<worstSpare)) { worst=i;worstSpare=spare; }
		}
		if (t.active&&closing[t.edge]<kEdgeDone) { t.active=false;t.levelling=true; }
		if (!t.active&&worst>=0) {
			float toX=(minX+maxX)*.5f-position.x,toY=(minY+maxY)*.5f-position.y;
			//positive roll banks right, the middle is to the right when heading x middle points down
			t={true,false,velocity.x*toY-velocity.y*toX<0?1.0f:-1.0f,worst};
		}
		return t.active||t.levelling;
	}
	//rate law stick while turning back: pull while banked into the turn, banking further while the nose is
	//high and less while it is low so the turn stays level. heading back in, the wings and nose come level
	//before the stick is handed back
	inline void EdgeSteer(EdgeTurn& t,bool rate,float bank,float nose,float& pitch,float& roll)
	{
		//the attitude law holds a bank for a stick position and levels itself when let go
		if (!rate) {
			roll=t.levelling?0:t.roll;
			pitch=0;
			if (t.levelling&&std::fabs(bank)<kEdgeLevel) t={};
			return;
		}
		if (t.levelling) {
			roll=Clamp(-bank*2.5f,-1,1);
			pitch=Clamp(-nose*2.5f,-1,1)*Clamp(1-std::fabs(bank),0,1);
			if (std::fabs(bank)<kEdgeLevel&&std::fabs(nose)<kEdgeLevel) t={};
			return;
		}
		float target=kEdgeBank+Clamp(nose*kEdgeNoseGain,-.35f,.5f);
		roll=Clamp((t.roll*target-bank)*2.5f,-1,1);
		pitch=kEdgePull*Clamp(bank*t.roll/kEdgeBank,0,1);
	}
	struct Output { Vec acceleration, angularAcceleration; float speed = 0, alpha = 0; bool stalled = false; };
	//angle of attack the rate law will not pull past, lift starts to break away at 0.27, and
	//the nose-up rate it allows per radian of margin left, so the rotation slows before the edge
	constexpr float kStallGuard = .22f, kStallGuardRate = 10.0f;
	//how hard the rate law chases the commanded roll rate, so a fast roll still stops crisply
	constexpr float kRollTrack = 8.0f;
	//airspeed the rate law reaches its full roll and pitch rates at, and the share it keeps when slow
	constexpr float kRateFullSpeed = 50.0f, kRateSlowShare = .35f;
	//most acceleration the path following may add, m/s^2, and the airspeeds it starts and reaches
	//full strength at. below the start the wings alone carry the plane, so a pull near takeoff speed
	//trades speed for climb instead of zooming
	constexpr float kPathFollowLimit = 49.05f, kPathFollowStart = 30.0f, kPathFollowSpeed = 50.0f;
	inline float LiftCoefficient(float alpha,float flaps)
	{
		float attached = Clamp(0.28f+4.4f*alpha+0.45f*flaps,-1.15f,1.65f);
		float separated = 0.75f*std::sin(2*alpha);
		float stall = Clamp((std::fabs(alpha)-0.27f)/0.16f,0,1);
		return attached+(separated-attached)*stall;
	}
	inline void Advance(const Aircraft& spec,State& s,bool powered,float dt)
	{
		if (!std::isfinite(dt)||dt<=0||dt>0.25f) return;
		s.throttle=Clamp(s.throttle,0,1);
		s.spool=Approach(s.spool,powered?0.18f+0.82f*s.throttle:0,powered?0.32f:0.20f,dt);
		if (spec.fixedGear) s.gearDown=true;
		s.gear=Approach(s.gear,s.gearDown?1.0f:0.0f,1/spec.gearSeconds,dt);
		if (!s.gearDown||s.airspeed>spec.flapRetract) s.flapDown=false;
		else if (s.airspeed<spec.flapExtend) s.flapDown=true;
		s.flaps=Approach(s.flaps,s.flapDown?1.0f:0.0f,0.5f,dt);
		s.propAngle=std::fmod(s.propAngle+(s.spool*spec.propRate+Clamp(s.airspeed,0,80)*0.08f)*dt,2*kPi);
	}
	inline Output Evaluate(const Aircraft& spec,const State& s,const Input& in)
	{
		Output out;
		if (!Finite(in.velocity)||!Finite(in.omega)||!std::isfinite(in.mass)||in.mass<=0
			||!std::isfinite(in.pitch)||!std::isfinite(in.roll)||!std::isfinite(in.rudder)
			||!std::isfinite(in.power)||!std::isfinite(in.bank)||!std::isfinite(in.nose)||!std::isfinite(in.airBrake)
			||!std::isfinite(in.wing[0])||!std::isfinite(in.wing[1])
			||!spec.engines||spec.engines>kMaxEngines||spec.inertia[2]<=0
			||!std::isfinite(s.spool)||!std::isfinite(s.gear)||!std::isfinite(s.flaps)) return out;
		for (unsigned i=0;i<spec.engines;++i) if (!std::isfinite(in.engine[i])) return out;
		out.speed=std::sqrt(Dot(in.velocity,in.velocity));
		if (out.speed>200) return out;
		float forward=in.velocity.x;
		out.alpha=std::atan2(-in.velocity.z,std::fabs(forward)+0.01f);
		float cl=LiftCoefficient(out.alpha,s.flaps);
		float pressure=0.5f*1.225f*out.speed*out.speed;
		float area=spec.wingArea;
		float leftWing=Clamp(in.wing[0],0,1),rightWing=Clamp(in.wing[1],0,1);
		float intact=(leftWing+rightWing)*.5f;
		float cd=spec.dragBase+0.08f*cl*cl+0.035f*s.gear+0.065f*s.flaps+.12f*(1-intact);
		float level=s.spool*s.spool*Clamp(in.power,0,1);
		float thrust=in.powered?spec.thrust*level:0;
		//a propeller cannot hold static thrust once the aircraft outruns its disc loading
		if (thrust>0&&spec.shaftPower>0)
			thrust=(std::min)(thrust,spec.shaftPower*level/(std::max)(out.speed,1.0f));
		float running=0,yawMoment=0;
		for (unsigned i=0;i<spec.engines;++i) {
			float engine=Clamp(in.engine[i],0,1);
			running+=engine;
			yawMoment-=engine*spec.engineY[i];
		}
		out.acceleration.x=thrust*running/(spec.engines*in.mass);
		if (out.speed>0.01f) {
			out.acceleration=Add(out.acceleration,Scale(in.velocity,-pressure*area*cd/(in.mass*out.speed)));
			float planar=std::sqrt(forward*forward+in.velocity.z*in.velocity.z);
			if (forward>0.1f&&planar>0.1f) {
				Vec normal={-in.velocity.z/planar,0,forward/planar};
				out.acceleration=Add(out.acceleration,Scale(normal,pressure*area*cl*intact/in.mass));
			}
			out.acceleration.y-=in.velocity.y*Clamp(out.speed*0.025f,0,2);
			if (!in.grounded) out.acceleration=Add(out.acceleration,Scale(in.velocity,
				-Clamp(in.airBrake,0,1)*Clamp((out.speed-10)*.20f,0,8)/out.speed));
		}
		float authority=Clamp(forward*forward/(30*30),0,2);
		float agile=Clamp(spec.agility,.05f,4.0f),damp=std::sqrt(agile);
		float pitch=Clamp(in.pitch,-1,1), roll=Clamp(in.roll,-1,1), yaw=Clamp(in.rudder,-1,1);
		if (in.crashed) pitch=roll=yaw=0;
		float beta=std::atan2(in.velocity.y,std::fabs(forward)+1);
		out.angularAcceleration={
			authority*((in.grounded?0:roll*1.5f*agile)-in.omega.x*2.4f*damp),
			authority*(-pitch*1.2f*agile+1.8f*(out.alpha-0.04f)*damp-in.omega.y*2.5f*damp),
			authority*(-yaw*0.7f*agile+beta*2.4f*damp-in.omega.z*1.4f*damp)};
		if (in.assisted&&!in.crashed&&in.rate&&spec.rollRate>0) {
			//let go and the bank holds while the nose follows the airflow, so an inverted
			//plane slowly drops its nose. a nose-up demand fades out before the wing stalls,
			//so a held pull climbs at the best angle instead of over-rotating
			float pace=Clamp(forward/kRateFullSpeed,kRateSlowShare,1);
			float pitchRate=-pitch*spec.pitchRate*pace;
			if (pitch>0) pitchRate=(std::max)(pitchRate,-(std::max)(kStallGuard-out.alpha,0.0f)*kStallGuardRate);
			float rollRate=in.grounded?0:roll*spec.rollRate*pace;
			out.angularAcceleration={
				authority*(rollRate-in.omega.x)*kRollTrack*damp,
				authority*((pitchRate-in.omega.y)*2.5f*damp+1.8f*(out.alpha-0.04f)*damp),
				authority*(-yaw*0.7f*agile+beta*2.4f*damp-in.omega.z*1.4f*damp)};
			//the flight path swings toward the nose without gaining speed, so a roll or a stretch
			//upside down keeps its height the way an arcade plane does. it fades out toward the stall
			if (spec.pathFollow>0&&!in.grounded&&forward>0.1f&&out.speed>1) {
				Vec toward={out.speed-in.velocity.x,-in.velocity.y,-in.velocity.z};
				toward=Add(toward,Scale(in.velocity,-Dot(toward,in.velocity)/(out.speed*out.speed)));
				float strength=spec.pathFollow*Clamp((forward-kPathFollowStart)/(kPathFollowSpeed-kPathFollowStart),0,1)*intact;
				Vec pull=Scale(toward,strength);
				float size=std::sqrt(Dot(pull,pull));
				if (size>kPathFollowLimit) pull=Scale(pull,kPathFollowLimit/size);
				out.acceleration=Add(out.acceleration,pull);
			}
		}
		else if (in.assisted&&!in.crashed) {
			float targetBank=in.grounded?0:roll*.90f;
			float targetNose=(in.powered?.07f:-.08f)+pitch*.45f;
			if (in.ceiling) targetNose=(std::min)(targetNose,-.08f);
			if (out.alpha>.30f) targetNose=(std::min)(targetNose,in.nose-.12f);
			float turn=-9.81f*std::tan(Clamp(in.bank,-.9f,.9f))/(std::max)(forward,15.0f);
			out.angularAcceleration={
				authority*((targetBank-in.bank)*4.8f*agile-in.omega.x*3.1f*damp),
				authority*((in.nose-targetNose)*3.0f*agile-in.omega.y*2.8f*damp),
				authority*((turn-in.omega.z)*1.8f*agile-yaw*.45f*agile+beta*2.4f*damp)};
		}
		//the assist cannot replace a missing wing's lift or hold it level against the imbalance
		out.angularAcceleration.x*=.3f+.7f*(std::min)(leftWing,rightWing);
		if (!in.grounded) out.angularAcceleration.x+=authority*4.5f*agile*(leftWing-rightWing);
		out.angularAcceleration.z+=thrust*yawMoment/(spec.engines*70*spec.inertia[2]);
		out.stalled=!in.grounded&&forward>8&&std::fabs(out.alpha)>0.30f;
		return out;
	}
	constexpr float kWheelContactGap = 14;

	inline bool WheelContact(float gap, float bite = 45)
	{
		return std::isfinite(gap) && std::isfinite(bite) && bite > 0 && gap <= kWheelContactGap && gap >= -bite;
	}

	//bite is how deep the ground may be under a wheel and still push it up, so an airframe
	//sitting on its belly can jack itself back onto the gear when it is run down again
	inline float WheelLoad(float gap,float normalSpeed,float share,float bite=45)
	{
		if (!WheelContact(gap, bite) || !std::isfinite(normalSpeed)) return 0;
		return share*Clamp(9.81f-gap*(200.0f/70)-normalSpeed*12,0,49.05f);
	}
	inline float ImpactDamage(float speed)
	{
		return std::isfinite(speed)&&speed>8?Clamp((speed-8)*(speed-8)*.0025f,0,1):0;
	}
	inline bool MayRetract(bool grounded,float gap)
	{
		return !grounded&&std::isfinite(gap)&&gap>140;
	}
}
