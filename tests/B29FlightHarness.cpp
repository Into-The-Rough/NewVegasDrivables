#include "PlaneFlightSim.h"
#include <cstring>

static const Aircraft& kHeavy = PlaneSpec::kB29;
//the Nellis strip is ten 3072-unit slabs; the aircraft starts on the first one
constexpr float kRunwayMetres = 33785 / 70.0f;

static float LevelSpeed(const Aircraft& spec)
{
	Sim sim;sim.spec=&spec;sim.position.z=600;sim.velocity={spec.rotate,0,0};
	sim.s.grounded=false;sim.s.gearDown=false;sim.s.gear=0;sim.s.spool=1;sim.s.throttle=1;
	for(int i=0;i<12000;++i) sim.Step(1.0f/60,i/60.0f,0,0,true);
	return sim.s.airspeed;
}

static float StallSpeed(const Aircraft& spec,float flaps)
{
	State s;s.flaps=flaps;s.gear=flaps>0?1.0f:0;
	Input in;in.mass=spec.mass;in.grounded=false;
	//the lift coefficient peaks just before the stall break at alpha 0.27
	in.velocity={1,0,-std::tan(.26f)};
	float speed=10;
	for(int i=0;i<200;++i) {
		in.velocity={speed,0,-speed*std::tan(.26f)};
		auto out=Evaluate(spec,s,in);
		float lift=out.acceleration.z;
		if(lift>=9.81f) break;
		speed+=.5f;
	}
	return speed;
}

int main()
{
	//the authored aerodynamics must land a real B-29 in the right envelope
	float clean=StallSpeed(kHeavy,0),landing=StallSpeed(kHeavy,1);
	float top=LevelSpeed(kHeavy);
	std::printf("stall clean %.1f m/s, flaps %.1f m/s, level top %.1f m/s (%.0f km/h)\n",
		clean,landing,top,top*3.6f);
	assert(clean>40&&clean<55);
	assert(landing<clean);
	std::fflush(stdout);
	assert(top>115&&top<150);
	assert(kHeavy.approach>landing&&kHeavy.rotate>landing);

	//a full-power roll must leave the runway with room to spare at every step rate
	float prior=0;
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		Sim sim;sim.spec=&kHeavy;
		Pilot pilot;
		float rotated=-1,liftoff=-1;
		int frames=int(60/dt);
		for(int i=0;i<frames;++i) {
			//hold the nose down until the aircraft is fast enough to fly, then ease back
			float up=sim.s.airspeed>kHeavy.rotate&&rotated<0?.20f:0;
			if(up>0) rotated=sim.position.x;
			Mouse(pilot,0,up,false,dt);
			sim.Step(dt,i*dt,pilot.pitch,pilot.turn,true);
			if(sim.takeoff>0&&liftoff<0) liftoff=sim.position.x;
			if(sim.takeoff>0&&sim.position.z>60) break;
		}
		std::printf("takeoff dt %.4f: rotate at %.0f m, unstick at %.0f m of a %.0f m strip, airborne %.2f s, 60 m at %.0f m, speed %.0f m/s\n",
			dt,rotated,liftoff,kRunwayMetres,sim.takeoff,sim.position.x,sim.s.airspeed);
		std::fflush(stdout);
		assert(sim.takeoff>10&&sim.takeoff<40);
		assert(liftoff>0&&liftoff<kRunwayMetres*.9f);
		assert(sim.position.z>60);
		if(prior) assert(std::fabs(prior-liftoff)<25);
		prior=liftoff;
	}

	//the estimate the takeoff readout prints must agree with the simulated roll
	float estimate=PlaneNavigation::TakeoffRun(kHeavy,0,0,kHeavy.mass,1);
	std::printf("takeoff estimate %.0f m against a %.0f m strip\n",estimate,kRunwayMetres);
	assert(estimate>150&&estimate<kRunwayMetres*.85f);
	assert(PlaneNavigation::TakeoffRun(kHeavy,0,0,kHeavy.mass,.3f)<0);

	//a bomber must roll into a turn far more slowly than the light twin
	auto bankTime=[](const Aircraft& spec) {
		Sim sim;sim.spec=&spec;sim.position.z=600;sim.velocity={spec.approach*1.4f,0,0};
		sim.s.grounded=false;sim.s.gearDown=false;sim.s.gear=0;sim.s.spool=1;sim.s.throttle=1;
		for(int i=0;i<1800;++i) {
			sim.Step(1.0f/60,i/60.0f,0,1,true);
			if(std::fabs(std::atan2(sim.l.z,sim.u.z))>.5f) return i/60.0f;
		}
		return 99.0f;
	};
	float heavyBank=bankTime(kHeavy),lightBank=bankTime(PlaneSpec::kSmallPlane);
	std::printf("time to 30 degrees of bank: heavy %.2f s, light %.2f s\n",heavyBank,lightBank);
	std::fflush(stdout);
	assert(heavyBank>lightBank*1.8f&&heavyBank<12);

	//losing an outboard engine must yaw the aircraft, and the far side must yaw the other way
	auto yaw=[](unsigned dead) {
		State s;s.spool=1;s.grounded=false;
		Input in;in.mass=kHeavy.mass;in.velocity={90,0,0};in.powered=true;in.assisted=false;
		in.engine[dead]=0;
		return Evaluate(kHeavy,s,in).angularAcceleration.z;
	};
	std::printf("yaw with number one out %.5f, number four out %.5f\n",yaw(0),yaw(3));
	assert(yaw(0)*yaw(3)<0&&std::fabs(yaw(0))>1e-4f);
	assert(std::fabs(yaw(0))>std::fabs(yaw(1)));

	//cruise hold needs bomber speeds, and refuses below them
	State state;state.grounded=false;state.throttle=1;
	Input in;in.mass=kHeavy.mass;in.velocity={100,0,0};in.powered=true;
	PlaneNavigation::Flight flight{300,0,0,300,false};
	assert(PlaneNavigation::Available(kHeavy,state,in,flight));
	in.velocity.x=40;
	assert(!PlaneNavigation::Available(kHeavy,state,in,flight));
	in.velocity.x=100;in.engine[2]=0;
	assert(!PlaneNavigation::Available(kHeavy,state,in,flight));

	//the landing assist must engage at bomber approach speeds instead of shouting TOO FAST
	PlaneArcade::Ground ground;
	for(int i=0;i<3;++i) ground.Add(300,0,1);
	State approach;approach.grounded=false;approach.flaps=1;
	Input arrival;arrival.mass=kHeavy.mass;arrival.grounded=false;arrival.powered=true;
	arrival.velocity={kHeavy.approach-4,0,-3};
	auto help=PlaneArcade::Landing(kHeavy,approach,arrival,ground,-3);
	std::printf("approach at %.0f m/s: steady %.2f cue %d\n",arrival.velocity.x,help.steady,(int)help.cue);
	assert(help.steady>0&&help.cue!=PlaneArcade::kFast);
	arrival.velocity.x=kHeavy.approach+12;
	assert(PlaneArcade::Landing(kHeavy,approach,arrival,ground,-3).cue==PlaneArcade::kFast);

	//an unpowered arrival must settle on its wheels without bouncing
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		Sim land;land.spec=&kHeavy;land.arcade=true;
		land.position.z=14;land.velocity={kHeavy.approach-6,0,-3};
		land.s.grounded=false;land.takeoff=.01f;land.s.flaps=1;
		for(int i=0;i<int(40/dt);++i) land.Step(dt,i*dt,0,0,false,land.s.grounded?1.0f:0,0);
		std::printf("arrival %.0f Hz: sink %.2f settled %u height %.2f speed %.2f\n",
			1/dt,land.touchdownSink,land.s.grounded,land.position.z,land.velocity.x);
		assert(land.s.grounded&&land.touchdownSink>0&&land.touchdownSink<6);
		assert(std::fabs(land.velocity.z)<.1f);
	}

	//retracted gear must end up inside the airframe, not poking through the nose or a nacelle
	//MatrixFromEuler at 0xA59540 builds Rx(-x)Ry(-y)Rz(-z); NiMatrix33 applies M.v, m_ij row i col j
	auto retract=[](const Aircraft& spec,unsigned leg) {
		const auto& w=spec.wheel[leg];
		const float* pivot=w.pivot;
		float local[3]={w.x-pivot[0],w.y-pivot[1],w.z-pivot[2]};
		float a=-kPi*.5f*w.fold[0],b=-kPi*.5f*w.fold[1];
		float cx=std::cos(a),sx=std::sin(a),cy=std::cos(b),sy=std::sin(b);
		float m[3][3]={{cy,0,-sy},{sx*sy,cx,sx*cy},{cx*sy,-sx,cx*cy}};
		Vec out;
		float* p=&out.x;
		for(unsigned r=0;r<3;++r) {
			p[r]=pivot[r];
			for(unsigned c=0;c<3;++c) p[r]+=m[r][c]*local[c];
		}
		return out;
	};
	Vec nose=retract(kHeavy,0),main=retract(kHeavy,1);
	std::printf("gear up: nose (%.0f,%.0f,%.0f) main (%.0f,%.0f,%.0f)\n",
		nose.x,nose.y,nose.z,main.x,main.y,main.z);
	std::fflush(stdout);
	//forward fuselage runs x -305..866, z 105..346; the inboard nacelle x -335..332, z 127..312
	assert(nose.x<820&&nose.x>-305&&nose.z>105&&nose.z<346);
	assert(main.x<332&&main.x>-335&&main.z-58.58f>127&&main.z<312);
	//the retracted wheels must also clear the ground line they sat on
	assert(nose.z-35.61f>60&&main.z-58.58f>60);

	//an airframe resting on its belly must be able to jack itself back up when the gear runs down
	{
		const auto& main=kHeavy.wheel[1];
		//the belly sits 105 units above the wheel datum, so the contact patch is that far underground
		float belly=-105;
		assert(WheelLoad(belly,0,.445f,kHeavy.gearBite)>0);
		assert(WheelLoad(belly,0,.445f,PlaneSpec::kSmallPlane.gearBite)==0);
		//the lift is still bounded, so the gear pushes it up rather than throwing it
		assert(WheelLoad(belly,0,.445f,kHeavy.gearBite)<=.445f*49.06f);
		//nothing changes for an airframe already on its wheels
		assert(WheelLoad(0,0,.445f,kHeavy.gearBite)==WheelLoad(0,0,.445f));
		assert(WheelLoad(20,0,.445f,kHeavy.gearBite)==0);
		assert(main.radius>0);
	}

	//the light twin's legs must still tuck inside its own hull, which spans x -386..380 z 0..255
	for(unsigned leg=0;leg<PlaneSpec::kWheels;++leg) {
		Vec up=retract(PlaneSpec::kSmallPlane,leg);
		assert(up.x>-386&&up.x<380&&up.z>0&&up.z<255&&std::fabs(up.y)<520);
	}

	//the light twin must be untouched by the spec rework
	assert(PlaneSpec::kSmallPlane.rotate==29&&PlaneSpec::kSmallPlane.engines==2);
	assert(PlaneSpec::kSmallPlane.shaftPower==0&&PlaneSpec::kSmallPlane.agility==1);
	assert(PlaneSpec::Find(PlaneSpec::kSmallPlane.profile)==&PlaneSpec::kSmallPlane);
	assert(PlaneSpec::Find(PlaneSpec::kB29.profile)==&PlaneSpec::kB29);
	assert(!PlaneSpec::Find(0));
	std::puts("PASS B-29: stall and top speed envelope, runway takeoff at 30/60/120 Hz, roll response, "
		"asymmetric thrust, cruise gating, approach assist and settled landings");
	return 0;
}
