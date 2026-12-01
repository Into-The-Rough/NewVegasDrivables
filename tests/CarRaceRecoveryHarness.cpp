#define main FleetMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace RaceCore;
static Track track;
static Parameters parameters;

static void Incident(float dt, bool reverseOrder, float halfLength, bool physical)
{
	Car cars[3]; Driver drivers[3]; EscapeLease lease; float racks[3]{}; State states[3];
	const float distance[]={14559,15034,14824}, lateral[]={108.4f,-338.2f,-122.9f}, heading[]={4.961f,5.087f,5.219f};
	const Point positions[]={{-51704.2f,-87418.7f,5174.4f},{-52316.1f,-87709.7f,5237.2f},{-52007.5f,-87590.1f,5197.1f}};
	const Personality people[]={{.87f,.47f,.05f,.82f},{.42f,.20f,0,.33f},{.35f,.65f,.52f,.69f}};
	for (unsigned i=0;i<3;++i) {
		auto& c=cars[i]; c.id=i+1; c.present=true; c.p=positions[i]; c.heading=heading[i];
		c.distance=distance[i]; c.lateral=lateral[i]; c.halfWidth=93; c.halfLength=halfLength;
		c.wheelbase=207.75f; c.topSpeed=33.04f; c.steerLock=24*RaceCore::kPi/180; c.cornerAcceleration=4.85f;
		drivers[i].personality=people[i];
		Reset(states[i],parameters); states[i].heading=RaceCore::kPi/2-c.heading;
		states[i].positionX=c.p.x/70; states[i].positionY=c.p.y/70;
	}
	drivers[0].tactic=drivers[2].tactic=Tactic::Pass;
	drivers[0].rival=3; drivers[2].rival=2; drivers[0].passSide=drivers[2].passSide=1;
	drivers[0].lane=drivers[0].laneTarget=139.4f;
	drivers[1].lane=drivers[1].laneTarget=-207;
	drivers[2].lane=drivers[2].laneTarget=-122.9f;
	float time=0, minGap=1e30f; bool done=false;
	for (;time<60 && !done;time+=dt) {
		Car before[3]; Command commands[3]; EscapeCandidate candidates[3];
		for (unsigned i=0;i<3;++i) {
			before[i]=cars[i]; candidates[i]={cars[i].id,drivers[i].stuck>=2 || drivers[i].carEscape.active};
		}
		UpdateEscapeLease(lease,candidates,3,time);
		for (unsigned slot=0;slot<3;++slot) {
			unsigned i=reverseOrder?2-slot:slot;
			Car traffic[2]; unsigned count=0;
			for (unsigned j=0;j<3;++j) if (i!=j) traffic[count++]=before[j];
			EscapeAccess access; access.permitted=lease.owner==cars[i].id;
			commands[i]=Drive(track,drivers[i],before[i],traffic,dt,count,access);
		}
		for (unsigned i=0;i<3;++i) {
			auto cmd=commands[i]; auto& car=cars[i];
			assert(!cmd.recover && !(cmd.throttle>0 && cmd.reverse>0));
			if (physical) {
				FrameInput input; input.dt=dt; input.integrate=true; input.drivetrain=true; input.engineOn=true;
				SetSupport(input,parameters,1.1f);
				racks[i]+=(-cmd.steer*car.steerLock-racks[i])*std::min(1.0f,12*dt);
				input.steering=racks[i]; input.throttle=cmd.throttle+cmd.reverse;
				input.driveDirection=cmd.reverse>0?-1:cmd.throttle>0?1:0;
				input.positivePowerAllowed=input.throttle>0; input.brake=cmd.brake;
				auto& state=states[i]; input.loadTargetLong=state.contactAccelerationLong; input.loadTargetLat=state.contactAccelerationLat;
				assert(StepFrame(state,parameters,input));
				car.p={state.positionX*70,state.positionY*70,car.p.z};
				car.heading=RaceCore::Angle(RaceCore::kPi/2-state.heading); car.speed=state.forward;
			}
			else {
				float drive=(cmd.throttle-cmd.reverse)*3.1f-.02f*car.speed;
				car.speed+=drive*dt;
				car.speed+=(car.speed>0?-1.0f:1.0f)*(std::min)(std::fabs(car.speed),cmd.brake*7*dt);
				racks[i]+=(cmd.steer*car.steerLock-racks[i])*(std::min)(1.0f,dt*6);
				car=ArcStep(car,racks[i],car.speed*kUnits*dt);
			}
			auto at=Project(track,car.p,car.distance); car.distance=at.distance; car.lateral=at.lateral;
		}
		for (unsigned i=0;i<3;++i) for (unsigned j=i+1;j<3;++j) {
			float gap=BodyGap(cars[i],cars[j]); minGap=(std::min)(minGap,gap);
			if (gap<-.5f && gap<BodyGap(before[i],before[j])-.5f) {
				std::printf("collision t %.2f %u/%u gap %.1f previous %.1f\n",time,i,j,gap,BodyGap(before[i],before[j]));
				std::fflush(stdout); assert(false);
			}
		}
		done=true;
		for (unsigned i=0;i<3;++i) if (cars[i].distance-distance[i]<1000) done=false;
	}
	std::printf("incident dynamics %u dt %.2f order %u body %.0f: cleared %u in %.1fs min gap %.1f\n",physical,dt,reverseOrder,halfLength,done,time,minGap);
	if (!done) for (unsigned i=0;i<3;++i) std::printf("car %u progress %.1f lateral %.1f speed %.2f active %u reverse %u room %.1f rack %.2f stuck %.1f\n",i,
		cars[i].distance-distance[i],cars[i].lateral,cars[i].speed,drivers[i].carEscape.active,drivers[i].carEscape.reverse,drivers[i].pathRoom,drivers[i].carEscape.rack,drivers[i].stuck);
	std::fflush(stdout); assert(done);
}

static void Contracts()
{
	EscapeLease lease; EscapeCandidate candidates[]={{9,true},{4,true},{7,true}};
	UpdateEscapeLease(lease,candidates,3,0); assert(lease.owner==4);
	UpdateEscapeLease(lease,candidates,3,3.9f); assert(lease.owner==4);
	UpdateEscapeLease(lease,candidates,3,4.1f); assert(lease.owner==7);
	candidates[2].eligible=false;
	UpdateEscapeLease(lease,candidates,3,4.2f); assert(lease.owner==9);
	for (auto& c:candidates) c.eligible=false;
	UpdateEscapeLease(lease,candidates,3,4.3f); assert(!lease.owner);
	Car car; car.p=At(track,1000).p; car.distance=1000;
	car.heading=std::atan2(At(track,1000).forward.x,At(track,1000).forward.y);
	car.halfLength=190; car.halfWidth=93; car.present=true;
	Driver driver; EscapeAccess access;
	access.query=[](void*,const Car&,float,float){return std::numeric_limits<float>::quiet_NaN();};
	car.speed=1.5f;
	for (unsigned i=0;i<100;++i) {
		auto cmd=Drive(track,driver,car,nullptr,.1f,0,access);
		if (i>30) assert(cmd.brake==1 && cmd.throttle==0 && cmd.reverse==0);
	}
	assert(driver.stuck>9 && driver.carEscape.active && driver.carEscape.travelled==0);
	access.query=nullptr; access.permitted=false;
	auto cmd=Drive(track,driver,car,nullptr,.1f,0,access);
	assert(cmd.brake==1 && !cmd.throttle && !cmd.reverse);
	car.p=At(track,2000).p; car.distance=2000;
	Drive(track,driver,car,nullptr,.1f,0,access);
	assert(!driver.carEscape.active && driver.stuck<.2f);
	car.speed=0; driver={}; driver.stuck=3; driver.carEscape.observed=true;
	driver.carEscape.anchor=driver.carEscape.previous=car.p;
	access.permitted=true;
	access.query=[](void*,const Car&,float,float travel){return travel<0?-travel:0;};
	cmd=Drive(track,driver,car,nullptr,.1f,0,access);
	assert(cmd.reverse>0 && cmd.throttle==0 && driver.backing);
	car.speed=1;
	cmd=Drive(track,driver,car,nullptr,.1f,0,access);
	assert(cmd.brake==1 && cmd.reverse==0);
	car.speed=0; driver.carEscape.wait=0;
	Car rear=car; rear.id=42; rear.halfWidth=1000;
	rear.p=car.p-Point{std::sin(car.heading),std::cos(car.heading),0}*(car.halfLength+rear.halfLength+10);
	rear.distance=car.distance-car.halfLength-rear.halfLength-10;
	cmd=Drive(track,driver,car,&rear,.1f,1,access);
	assert(cmd.brake==1 && !cmd.reverse && !cmd.throttle);
	std::puts("PASS scenery forces a reverse, forward motion brakes before reverse, and blocked rear vetoes reversing");
	std::puts("PASS fair lease, removed owner, stationary wheel speed, unknown scenery, lost permission and reseat reset");
}

int main(int argc,char** argv)
{
	assert(argc==3); bool found=false;
	for (const auto& profile:ReadProfiles(argv[2])) if (profile.section=="Vehicle1") { parameters=BuildParameters(profile); found=true; }
	assert(found);
	FILE* file=std::fopen(argv[1],"r"); assert(file); char line[512]; unsigned count=0;
	while (std::fgets(line,sizeof line,file)) {
		if (std::sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3) continue;
		if (!std::strncmp(line,"point ",6)) {
			assert(track.count<kMaxPoints); auto& p=track.points[track.count++];
			assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);
		}
	}
	std::fclose(file); assert(count==track.count); BuildLine(track);
	Contracts();
	for (bool physical:{false,true}) for (float length:{150.0f,190.0f}) for (float dt:{.02f,.1f})
		for (bool order:{false,true}) Incident(dt,order,length,physical);
}
