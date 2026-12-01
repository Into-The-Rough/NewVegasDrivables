#include "PlaneFlightSim.h"

static const Aircraft& kStunt = PlaneSpec::kBiplane;
static const Aircraft& kTwin = PlaneSpec::kSmallPlane;

static float Bank(const Sim& sim) { return std::atan2(sim.l.z, sim.u.z); }
static float Nose(const Sim& sim) { return std::asin(Clamp(sim.f.z, -1, 1)); }

static Sim Airborne(const Aircraft& spec, float speed)
{
	Sim sim;sim.spec=&spec;sim.position.z=600;sim.velocity={speed,0,0};
	sim.s.grounded = false;
	sim.s.spool = 1;
	sim.s.throttle = 1;
	sim.rate = spec.ManualRate();
	if(!spec.fixedGear) { sim.s.gearDown=false;sim.s.gear=0; }
	return sim;
}

static Sim Parked(const Aircraft& spec)
{
	Sim sim;
	sim.spec = &spec;
	sim.rate = spec.ManualRate();
	for(int i=0;i<240;++i) sim.Step(1.0f/60,i/60.0f,0,0,false);
	sim.takeoff=-1;
	return sim;
}

static float StallSpeed(const Aircraft& spec)
{
	State s;s.gear=1;
	Input in;in.mass=spec.mass;in.grounded=false;
	float speed=10;
	for(int i=0;i<200;++i) {
		in.velocity={speed,0,-speed*std::tan(.26f)};
		if(Evaluate(spec,s,in).acceleration.z>=9.81f) break;
		speed+=.5f;
	}
	return speed;
}

static float LevelSpeed(const Aircraft& spec)
{
	Sim sim=Airborne(spec,spec.rotate*1.5f);sim.rate=false;
	for(int i=0;i<12000;++i) sim.Step(1.0f/60,i/60.0f,0,0,true);
	return sim.s.airspeed;
}

static float RollTime(const Aircraft& spec,float speed)
{
	constexpr float dt=1.0f/60;
	Sim sim=Airborne(spec,speed);
	float turned=0,last=Bank(sim);
	for(int i=0;i<900;++i) {
		sim.Step(dt,i*dt,0,1,true);
		float bank=Bank(sim);
		turned+=std::remainder(bank-last,2*kPi);last=bank;
		if(std::fabs(turned)>=2*kPi) return i*dt;
	}
	return -1;
}

int main()
{
	std::setvbuf(stdout,nullptr,_IONBF,0);
	constexpr float dt=1.0f/60;
	assert(kStunt.fixedGear&&kStunt.engines==1&&!kStunt.wingLoss);

	//a light fabric biplane: slow stall, modest top speed
	float stall=StallSpeed(kStunt),top=LevelSpeed(kStunt);
	std::printf("stall %.1f m/s (%.0f kt), level top %.1f m/s (%.0f kt)\n",stall,stall*1.944f,top,top*1.944f);
	assert(stall>18&&stall<26&&stall<StallSpeed(kTwin));
	assert(top>60&&top<85);
	assert(kStunt.rotate>stall&&kStunt.approach>stall&&kStunt.cruiseMin>=stall-2);

	//parked it sits on the tail wheel, nose up
	Sim parked=Parked(kStunt);
	float rest=Nose(parked);
	std::printf("parked nose %.1f deg, on wheels %d\n",rest*180/kPi,parked.s.grounded);
	//the authored rig rests 6.15 degrees nose up on its three wheels
	float authored=std::atan2((kStunt.wheel[0].z-kStunt.wheel[0].radius)-(kStunt.wheel[1].z-kStunt.wheel[1].radius),
		kStunt.wheel[1].x-kStunt.wheel[0].x);
	assert(parked.s.grounded&&std::fabs(rest-authored)<.02f);

	//the gear never retracts
	parked.s.gearDown=false;
	for(int i=0;i<300;++i) parked.Step(dt,i*dt,0,0,false);
	assert(parked.s.gearDown&&parked.s.gear>.99f);

	//full power, the tail comes up on the roll, half back stick at the rotate speed lifts it off
	for(float step:{1.0f/30,1.0f/60,1.0f/120}) {
		Sim sim=Parked(kStunt);
		float tailUp=-1,liftoff=-1;
		for(int i=0;i<int(40/step);++i) {
			sim.Step(step,i*step,sim.s.airspeed>kStunt.rotate?.5f:0,0,true);
			if(tailUp<0&&Nose(sim)<rest*.5f) tailUp=sim.position.x;
			if(sim.takeoff>0&&liftoff<0) liftoff=sim.position.x;
			if(sim.takeoff>0&&sim.position.z>30) break;
		}
		std::printf("takeoff dt %.4f: tail up at %.0f m, unstick at %.0f m, %.2f s, 30 m at %.0f m, %.0f m/s\n",
			step,tailUp,liftoff,sim.takeoff,sim.position.x,sim.s.airspeed);
		assert(liftoff>20&&liftoff<150&&sim.position.x<400&&sim.position.z>30);
	}

	//rudder right on the ground swings the nose right on the tail wheel, as on the twin's nose wheel
	for(const Aircraft* spec:{&kStunt,&kTwin}) {
		Sim sim=Parked(*spec);
		sim.velocity={6,0,0};
		float heading=std::atan2(sim.f.y,sim.f.x);
		for(int i=0;i<120;++i) sim.Step(dt,i*dt,0,0,false,0,0,1);
		float turned=std::remainder(std::atan2(sim.f.y,sim.f.x)-heading,2*kPi);
		std::printf("%s rudder right on the ground: heading %+.1f deg\n",spec==&kStunt?"biplane":"twin",turned*180/kPi);
		assert(turned<-.05f);
	}

	//only the biplane rolls all the way around
	float roll=RollTime(kStunt,50),twinRoll=RollTime(kTwin,50);
	std::printf("full roll at 50 m/s %.2f s (twin %.2f s)\n",roll,twinRoll);
	assert(roll > .9f && roll < 2 && twinRoll < 0);

	//full back stick from a shallow dive goes over the top and comes round
	{
		Sim sim=Airborne(kStunt,60);
		float pitched=0,slowest=1e9f;bool inverted=false;
		int i=0;
		for(;i<1200&&pitched<2*kPi;++i) {
			sim.Step(dt,i*dt,1,0,true);
			pitched+=-sim.omega.y*dt;
			if(sim.u.z<-.7f) { inverted=true;slowest=(std::min)(slowest,sim.s.airspeed); }
		}
		std::printf("loop from 60 m/s: %.2f s, slowest over the top %.1f m/s, height change %+.0f m\n",
			i*dt,slowest,sim.position.z-600);
		assert(pitched>=2*kPi&&inverted&&slowest>stall*.8f);
	}
	{
		//flown at the edge of a 936 m world square on and at a slant, the plane is banked round, levelled and handed back
		for(float slant:{0.0f,.7f,1.4f}) for(const Aircraft* spec:{&kStunt,&kTwin}) for(float speed:{40.0f,60.0f}) {
			Sim sim=Airborne(*spec,speed);
			sim.position={468,468,300};
			sim.velocity={speed*std::cos(slant),speed*std::sin(slant),0};
			sim.f={std::cos(slant),std::sin(slant),0};sim.l={-std::sin(slant),std::cos(slant),0};
			PlaneDynamics::EdgeTurn turn;
			float furthest=0,lowest=1e9f,highest=0;int turning=0;bool handed=false;
			for(int i=0;i<60*25;++i) {
				bool back=PlaneDynamics::TurnBack(turn,sim.position,sim.velocity,0,0,936,936);
				float pitch=0,roll=0;
				sim.rate = back ? spec->rollRate > 0 : spec->ManualRate();
				if (back) PlaneDynamics::EdgeSteer(turn, sim.rate, Bank(sim), Nose(sim), pitch, roll);
				if(turning&&!back&&!handed) { handed=true;assert(std::fabs(Bank(sim))<.15f&&std::fabs(Nose(sim))<.15f); }
				turning+=back;
				sim.Step(dt,i*dt,pitch,roll,true);
				furthest=(std::max)({furthest,sim.position.x,sim.position.y,936-sim.position.x,936-sim.position.y});
				if(turning&&!handed) { lowest=(std::min)(lowest,sim.position.z);highest=(std::max)(highest,sim.position.z); }
			}
			std::printf("%s at %.0f m/s, slant %.1f: furthest %.0f m of 936, height in the turn %.0f..%.0f m\n",
				spec==&kStunt?"biplane":"twin",speed,slant,furthest,lowest,highest);
			assert(handed&&furthest<(spec==&kStunt?936:980)&&lowest>270&&highest<460);
		}
	}
	std::printf("biplane flight ok\n");
}
