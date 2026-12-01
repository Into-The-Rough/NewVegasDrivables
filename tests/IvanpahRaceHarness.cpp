#include "dynamics/RaceCore.h"
#include "dynamics/DynamicsCore.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace RaceCore;
static Track track;

static void Circuit(float dt)
{
	Car cars[4]; Driver drivers[4]; Progress progress[4]; float racks[4]{};
	for (unsigned i=0;i<4;++i) {
		unsigned slot=(i+3)%4;
		float distance=-650.0f-650.0f*(slot/2), lane=slot%2?150.0f:-150.0f;
		auto sample=At(track,distance);
		auto& car=cars[i];
		car.id=i+1;car.present=true;
		car.p=sample.p+Point{sample.forward.y,-sample.forward.x,0}*lane;
		car.heading=std::atan2(sample.forward.x,sample.forward.y);
		car.distance=progress[i].distance=distance;car.lateral=lane;
		//configured buggy wheelbase and an envelope around the visible body.
		car.halfWidth=93;car.halfLength=190;car.wheelbase=207.75f;car.topSpeed=2313.0f/70;
		car.cornerAcceleration=.66f*9.81f*.75f;
		drivers[i].personality={.3f+i*.15f,.65f,.8f,.7f};
		drivers[i].lane=drivers[i].laneTarget=lane;
	}
	unsigned finished=0;float time=0,maxError=0,minFinishClearance=1e30f;
	while (time<240 && finished<4) {
		Car snapshot[4];for(unsigned i=0;i<4;++i)snapshot[i]=cars[i];
		time+=dt;
		for(unsigned i=0;i<4;++i) {
			if(progress[i].finished)continue;
			auto& car=cars[i];Car traffic[3];unsigned count=0;
			for(unsigned j=0;j<4;++j)if(j!=i && !progress[j].finished) {
				auto other=snapshot[j];
				other.distance=car.distance+Wrap(other.distance-car.distance+track.length*.5f,track.length)-track.length*.5f;
				traffic[count++]=other;
			}
			auto envelope=DrivingDynamics::ResolveSteeringEnvelope(car.speed,.66f,.78f,8,25,.16f);
			car.steerLock=DrivingDynamics::SpeedSensitiveSteeringLimit(car.speed,car.wheelbase/kUnits,envelope.lateralG,24,1.5f)*kPi/180;
			auto command=Drive(track,drivers[i],car,traffic,dt,count);
			assert(std::isfinite(command.steer) && !command.recover);
			Point before=car.p;
			car.speed=Clamp(car.speed+(command.throttle*3.1f-command.brake*7-.02f*car.speed)*dt,0,car.topSpeed);
			racks[i]+=(command.steer*car.steerLock-racks[i])*(std::min)(1.0f,dt*6);
			car.heading=Angle(car.heading+car.speed*kUnits*std::tan(racks[i])/car.wheelbase*dt);
			car.p=car.p+Point{std::sin(car.heading),std::cos(car.heading),0}*(car.speed*kUnits*dt);
			auto sample=Project(track,car.p,car.distance);car.p.z=sample.p.z;
			car.distance=progress[i].distance=sample.distance;car.lateral=sample.lateral;
			maxError=(std::max)(maxError,sample.error);
			float fraction;
			const auto& finish=track.gates[0];
			if(Crossed(finish,before,car.p,fraction)) {
				auto hit=before+(car.p-before)*fraction;
				float side=Dot(hit-finish.p,{finish.forward.y,-finish.forward.x,0});
				float angle=Angle(car.heading-std::atan2(finish.forward.x,finish.forward.y));
				//buggy mesh bounds and the scaled banner's inner posts; scoring width is separate.
				float body=84.36f*std::fabs(std::cos(angle))+190*std::fabs(std::sin(angle));
				minFinishClearance=(std::min)(minFinishClearance,309.3f-std::fabs(side)-body);
			}
			if(Advance(track,progress[i],before,car.p,3,time,dt) && progress[i].finished)++finished;
		}
	}
	std::printf("four-buggy controller model dt %.2f: %u/4 finished three laps in %.1fs; max lateral %.1f\n",dt,finished,time,maxError);
	if(finished<4)for(unsigned i=0;i<4;++i)
		std::printf("car %u station %.1f speed %.2f lap %u next %u lane %.1f blocker %u reason %u\n",i,
			cars[i].distance,cars[i].speed,progress[i].laps,progress[i].next,drivers[i].lane,drivers[i].pathBlocker,(unsigned)drivers[i].pathStop);
	std::printf("minimum modelled buggy clearance inside banner opening %.1f\n",minFinishClearance);
	std::fflush(stdout);
	assert(finished==4 && maxError<track.halfWidth && minFinishClearance>0);
}

int main(int argc,char** argv)
{
	assert(argc==2);FILE* file=std::fopen(argv[1],"r");assert(file);
	char line[512];unsigned count=0;
	while(std::fgets(line,sizeof line,file)) {
		if(std::sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3)continue;
		if(!std::strncmp(line,"point ",6)) {
			assert(track.count<kMaxPoints);auto& p=track.points[track.count++];
			assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);
		}
		if(!std::strncmp(line,"gate ",5)) {
			assert(track.gateCount<kMaxGates);auto& gate=track.gates[track.gateCount++];
			assert(std::sscanf(line+5,"%f %f %f %f %f %f %f",&gate.distance,&gate.p.x,&gate.p.y,&gate.p.z,
				&gate.forward.x,&gate.forward.y,&gate.halfWidth)==7);
		}
	}
	std::fclose(file);assert(count==track.count && track.gateCount==12);
	BuildLine(track);
	Progress progress;auto previous=At(track,-100).p;
	for(float distance=0;distance<track.length*3+128;distance+=64) {
		auto sample=At(track,distance);progress.distance=distance;
		Advance(track,progress,previous,sample.p,3,distance/700,.1f);previous=sample.p;
		if(distance<track.length*3)assert(!progress.finished);
	}
	assert(progress.finished && progress.laps==3);
	Circuit(.02f);Circuit(.1f);
	std::puts("PASS actual Ivanpah route, ordered checkpoints, three-lap finish and four-car controller model");
}
