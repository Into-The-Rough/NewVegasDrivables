#include "dynamics/RaceMount.h"
#include "drivables/AiMountReins.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;

static LivingMount::Params params={708.75f,91.875f,183.75f,60,216.7685f,140,
	708.75f,620,336,260,84.375f,.8f,.5f,.55f,507.2f,420};
static Track track;
static Car Mount(float heading)
{
	Car car; car.id=7; car.cycle=car.mount=car.racing=car.present=true;
	car.distance=26000; car.p={26000,-159,0}; car.lateral=159; car.heading=heading;
	car.topSpeed=608.64f/kUnits; car.halfWidth=30; car.halfLength=80;
	car.wheelbase=120; car.steerLock=.42f; car.braking=params.acceleration*.85f/kUnits;
	car.canterSpeed=260/kUnits; car.gallopSpeed=420/kUnits;
	return car;
}
static void Step(Car& car, Driver& driver, LivingMount::State& state, float dt, const Car* traffic=nullptr)
{
	auto cmd=Drive(track,driver,car,traffic,dt,traffic?1:0);
	auto reins=RaceMount::SpeedReins(cmd,1,params.runAnimationSpeed,params.topSpeed);
	LivingMount::Input input=AiMountReins::Reins({reins.forward,cmd.reverse,reins.brake,cmd.steer,0,reins.boost});
	auto out=LivingMount::Step(state,params,input,91.875f,dt);
	car.p.x+=out.worldX*dt; car.p.y+=out.worldY*dt;
	car.speed=state.speed/kUnits; car.heading=state.heading;
	auto at=Project(track,car.p,car.distance); car.distance=at.distance; car.lateral=at.lateral;
}
int main()
{
	track.count=400;track.length=400000;track.halfWidth=420;
	for(unsigned i=0;i<100;++i) {
		track.points[i]={float(i*1000),0,0};track.points[100+i]={100000,float(i*1000),0};
		track.points[200+i]={float(100000-i*1000),100000,0};track.points[300+i]={0,float(100000-i*1000),0};
	}
	for(float dt:{1.f/30,1.f/60,1.f/144}) {
		for(float heading:{-kPi/2,kPi/2+.6f,kPi/2-.6f}) {
			Car car=Mount(heading); Driver driver; driver.personality={.82f,.1f,.69f,.23f};
			driver.backing=true;driver.backTravel=601;driver.backMinimum=120;
			driver.lane=driver.laneTarget=159;driver.lastPosition=car.p;driver.positionRead=true;
			LivingMount::State state={0,heading};
			for(float t=0;t<14;t+=dt) Step(car,driver,state,dt);
			std::printf("recovery %.4f heading %.2f: route %.0f speed %.2f backing %u\n",
				dt,heading,car.distance,car.speed,driver.backing);
			assert(!driver.backing && car.distance>27000 && car.speed>7);
			assert(std::fabs(Angle(car.heading-kPi/2))<.2f);
		}
		//reverse from a small heading error must converge with horse yaw, not bicycle yaw.
		for(float angle:{-.35f,.35f}) {
		Car car=Mount(kPi/2+angle); Driver driver;driver.backing=true;driver.backMinimum=120;
		driver.lane=driver.laneTarget=159;driver.lastPosition=car.p;driver.positionRead=true;
		driver.jump.fired=true;
		LivingMount::State state={0,car.heading};
		for(float t=0;t<7;t+=dt) Step(car,driver,state,dt);
		assert(!driver.backing && car.distance>26000 && std::fabs(Angle(car.heading-kPi/2))<.2f);
		}
		Car car; Driver driver; LivingMount::State state;
		car=Mount(kPi/2);driver={};driver.personality={1,1,1,1};driver.lane=driver.laneTarget=159;
		state={car.topSpeed*kUnits+.5f,car.heading};car.speed=state.speed/kUnits;
		float low=1000;
		for(float t=0;t<10;t+=dt){Step(car,driver,state,dt);low=(std::min)(low,car.speed);}
		assert(low>8.5f && car.speed<=car.topSpeed+.001f);
		track.halfWidth=100;
		car=Mount(kPi/2);car.p.y=car.lateral=0;driver={};driver.personality={1,1,1,1};
		state={608.64f,car.heading};car.speed=state.speed/kUnits;
		Car leader=car;leader.id=8;leader.distance=28000;leader.p.x=28000;leader.speed=0;leader.halfWidth=85;
		float acceleration=params.acceleration;params.acceleration*=.85f;
		for(float t=0;t<14;t+=dt) {
			Step(car,driver,state,dt,&leader);
			assert(BodyGap(car,leader)>0);
		}
		assert(car.distance<leader.distance && car.speed<.2f);
		params.acceleration=acceleration;track.halfWidth=420;
	}
	//every backing frame gives the horse the rein the mount-only race flip used to give it
	unsigned backingFrames=0;
	for(float speed:{-1.f,-.1f,0.f,.1f,1.f}) for(float error:{-.35f,.35f}) {
		Car car=Mount(kPi/2+error); car.speed=speed;
		Driver driver; driver.backing=true; driver.backMinimum=120;
		driver.lane=driver.laneTarget=159; driver.lastPosition=car.p; driver.positionRead=true;
		Command cmd;
		CyclePassCommand(track,driver,car,nullptr,0,-400,400,8,cmd,1.f/60);
		if (!driver.backing) continue;
		++backingFrames;
		auto at=At(track,car.distance);
		float backingSteer=Clamp(Angle(car.heading-std::atan2(at.forward.x,at.forward.y))*2/car.steerLock,-1,1);
		AiMountReins::Actions actions; actions.reverse=cmd.reverse; actions.brake=cmd.brake;
		actions.steer=cmd.steer;
		assert(AiMountReins::Rein(actions)==-backingSteer);
	}
	assert(backingFrames>=8);
	//a race bicycle keeps the car's backing wheel from the brake into the reverse, no lock to lock swap
	unsigned bicycleFrames=0;
	for(float speed:{-1.f,-.1f,0.f,.1f,1.f}) for(float error:{-.35f,.35f}) {
		Car car=Mount(kPi/2+error); car.mount=false; car.speed=speed;
		Driver driver; driver.backing=true; driver.backMinimum=120;
		driver.lane=driver.laneTarget=159; driver.lastPosition=car.p; driver.positionRead=true;
		Command cmd;
		CyclePassCommand(track,driver,car,nullptr,0,-400,400,8,cmd,1.f/60);
		if (!driver.backing) continue;
		++bicycleFrames;
		auto at=At(track,car.distance);
		float backingSteer=Clamp(Angle(car.heading-std::atan2(at.forward.x,at.forward.y))*2/car.steerLock,-1,1);
		assert(cmd.steer==backingSteer);
	}
	assert(bicycleFrames>=8);
	//a braked race horse rolling either way on no reverse rein is given one rein, frame to frame
	for(float error:{-.35f,.35f}) {
		float rein[2]={};
		for(int i=0;i<2;i++) {
			Car car=Mount(kPi/2+error); car.speed=i ? -.05f : .05f;
			Driver driver; driver.backing=true; driver.backMinimum=120;
			driver.lane=driver.laneTarget=159; driver.lastPosition=car.p; driver.positionRead=true;
			Command cmd;
			CyclePassCommand(track,driver,car,nullptr,0,-400,400,8,cmd,1.f/60);
			AiMountReins::Actions actions; actions.reverse=cmd.reverse; actions.brake=cmd.brake; actions.steer=cmd.steer;
			rein[i]=AiMountReins::Rein(actions);
		}
		assert(rein[0]==rein[1]);
	}
	Command cmd;cmd.pace=8.69f;cmd.brake=.01f;
	auto reins=RaceMount::SpeedReins(cmd,1,216.7685f,708.75f);
	assert(reins.boost && reins.brake==0 && reins.forward>.85f);
	cmd.pace=1;cmd.brake=1;
	reins=RaceMount::SpeedReins(cmd,1,216.7685f,708.75f);
	assert(!reins.boost && reins.forward<.33f && reins.brake==0);
	cmd.pace=0;
	reins=RaceMount::SpeedReins(cmd,1,216.7685f,708.75f);
	assert(!reins.boost && reins.forward==0 && reins.brake==1);
	cmd.reverse=.5f;
	reins=RaceMount::SpeedReins(cmd,1,216.7685f,708.75f);
	assert(reins.forward==0 && reins.brake==1);
	std::puts("horse race controls: reverse recovery, alignment, sustained pace and stops passed");
}
