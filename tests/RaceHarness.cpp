#include "dynamics/RaceCore.h"
#include "dynamics/DynamicsCore.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace RaceCore;
static Track track;

static void ClearHazards(const Car& car)
{
	for (unsigned i=0;i<track.hazardCount;++i) {
		const Hazard& h=track.hazards[i];
		float along=Wrap(h.distance-car.distance+track.length*.5f,track.length)-track.length*.5f;
		if (std::fabs(along)>h.halfLength+car.halfLength+50) continue;
		float error=Angle(car.heading-std::atan2(At(track,car.distance).forward.x,At(track,car.distance).forward.y));
		float width=car.halfWidth*std::fabs(std::cos(error))+car.halfLength*std::fabs(std::sin(error));
		if (std::fabs(car.lateral-h.lateral)<=h.halfWidth+width)
			std::fprintf(stderr,"hazard contact car %u distance %.1f lateral %.1f speed %.2f heading %.2f hull %.1f obstacle %.1f/%.1f width %.1f\n",car.id,car.distance,car.lateral,car.speed,error,width,h.distance,h.lateral,h.halfWidth);
		assert(std::fabs(car.lateral-h.lateral)>h.halfWidth+width);
	}
}

static void Gates()
{
	Gate g{{100,200,0},{0,1,0},0,900}; float t=0;
	assert(Crossed(g,{100,0,12},{100,450,12},t));
	assert(std::fabs(t-200.0f/450)<.001f);
	assert(!Crossed(g,{100,450,12},{100,0,12},t));
	assert(!Crossed(g,{1100,0,12},{1100,450,12},t));
	assert(!Crossed(g,{100,0,800},{100,450,800},t));
	assert(!Crossed(g,{100,-3000,12},{100,450,12},t));
	assert(!Crossed(g,{100,std::numeric_limits<float>::quiet_NaN(),0},{100,450,0},t));
	assert(!Crossed(g,{100,200,12},{100,300,12},t));
}

static void Laps()
{
	Progress p;
	for (unsigned lap=0;lap<3;++lap) {
		for (unsigned gate=0;gate<track.gateCount;++gate) {
			if (lap==2 && gate) break;
			const Gate& g=track.gates[gate];
			if (gate==0 && lap==0) {
				const Gate& wrong=track.gates[2];
				assert(!Advance(track,p,wrong.p-wrong.forward*100,wrong.p+wrong.forward*100,2,1,.1f));
			}
			assert(Advance(track,p,g.p-g.forward*100,g.p+g.forward*100,2,lap*100+gate+1,.1f));
			assert(p.laps==lap);
			assert(p.finished==(lap==2));
		}
	}
	assert(p.finishTime>200 && p.finishTime<201);
	Progress ahead, behind;
	ahead.started=behind.started=true;
	ahead.laps=1; ahead.next=1; ahead.distance=10;
	behind.next=0; behind.distance=track.length-1;
	assert(Score(track,ahead)>Score(track,behind));
	//being physically beside the finish cannot skip ordered checkpoints.
	behind.next=2;
	assert(Score(track,behind)<=track.gates[2].distance);
	behind.finished=true; behind.finishTime=200;
	assert(Score(track,behind)>Score(track,ahead));
	ahead.finished=true; ahead.finishTime=200.01f;
	assert(Score(track,behind)>Score(track,ahead));
}

static void Personalities()
{
	Car car;
	Sample start=At(track,2000);
	car.p=start.p; car.heading=std::atan2(start.forward.x,start.forward.y); car.speed=16; car.distance=2000;
	Car rival=car;
	rival.lateral=230; rival.p=car.p+Point{start.forward.y,-start.forward.x,0}*230;
	Driver aggressive, calm;
	aggressive.personality={.95f,.9f,.8f,.2f}; calm.personality={.1f,.6f,.8f,.9f};
	float aggression=0, caution=0;
	for (unsigned i=0;i<20;++i) {
		aggression=Drive(track,aggressive,car,&rival,.02f).steer;
		caution=Drive(track,calm,car,&rival,.02f).steer;
	}
	assert(aggression>caution+.03f);
	assert(aggressive.hitCooldown>2);
	for (unsigned i=0;i<60;++i) Drive(track,aggressive,car,&rival,.02f);
	assert(aggressive.hitTime==0 && aggressive.hitCooldown>0);
	std::uint32_t random=123;
	float low=1, high=0;
	for (unsigned i=0;i<100;++i) { auto p=Roll(random); low=(std::min)(low,p.aggression); high=(std::max)(high,p.aggression); }
	assert(low<.1f && high>.9f);
}

static Progress AtProgress(float distance)
{
	Progress p; p.started=true; p.distance=distance;
	p.laps=(unsigned)std::floor(distance/track.length);
	float within=Wrap(distance,track.length);
	for (unsigned i=1;i<track.gateCount;++i) if (track.gates[i].distance>within) { p.next=i; break; }
	return p;
}

static void PaceChecks()
{
	Car car; Personality cautious{.1f,0,0,.9f}, skilled{.9f,1,1,.1f};
	Sample start=At(track,10000);
	car.p=start.p;car.heading=std::atan2(start.forward.x,start.forward.y);car.distance=10000;
	float target=Pace(track,car.distance,car,cautious);
	assert(target>=car.topSpeed*.95f && target<=car.topSpeed);
	car.speed=target-1.5f;
	Driver driver;driver.personality=cautious;
	Command cmd=Drive(track,driver,car,nullptr,.02f);
	assert(cmd.throttle==1 && cmd.brake==0);
	car.speed=target+3;
	cmd=Drive(track,driver,car,nullptr,.02f);
	assert(cmd.throttle==0 && cmd.brake>.8f);
	static Track circle;
	circle.count=kMaxPoints;circle.length=2*kPi*100*kUnits;
	for (unsigned i=0;i<circle.count;++i) {
		float angle=2*kPi*i/circle.count;
		circle.points[i]={100*kUnits*std::sin(angle),100*kUnits*std::cos(angle),0};
	}
	float slow=Pace(circle,0,car,cautious), fast=Pace(circle,0,car,skilled);
	assert(slow>=24 && fast>slow && fast<=30);
	assert(Pace(circle,0,car,skilled,kCatchupMax)==fast);
	std::puts("pace contracts passed: competitive straight target, full acceleration, overspeed braking, corner limits");
}

static void TrafficChecks()
{
	Car car;auto start=At(track,3000);
	car.p=start.p;car.distance=3000;car.speed=18;car.heading=std::atan2(start.forward.x,start.forward.y);
	Car traffic[kRacers-1];
	for (auto& other:traffic) { other=car;other.distance+=20000; }
	traffic[0]=car;traffic[0].distance+=850;traffic[0].speed=12;
	traffic[1]=car;traffic[1].lateral=-320;
	traffic[2]=car;traffic[2].distance-=600;
	Driver driver;driver.personality={.1f,.8f,.8f,.9f};
	for (unsigned i=0;i<25;++i) Drive(track,driver,car,traffic,.02f,kRacers-1);
	assert(driver.laneTarget>250 && driver.lane>0);
	Command cmd=Drive(track,driver,car,traffic,.02f,kRacers-1);
	assert(cmd.brake>0 && cmd.steer>0);
	//a faster car approaching the passing lane from behind must be seen too.
	traffic[1].distance=car.distance-650;traffic[1].speed=30;
	driver={};driver.personality={.1f,.8f,.8f,.9f};
	Drive(track,driver,car,traffic,.02f,kRacers-1);
	assert(driver.laneTarget>250);
	//once the pass has lateral clearance the driver can accelerate again.
	car.lateral=400;car.p=car.p+Point{start.forward.y,-start.forward.x,0}*400;
	driver.lane=driver.laneTarget=400;driver.passTime=2;
	cmd=Drive(track,driver,car,traffic,.02f,kRacers-1);
	assert(cmd.throttle==1 && cmd.brake==0);
	car.lateral=0;car.p=start.p;car.slip=.15f;
	driver={};auto right=Drive(track,driver,car,nullptr,.02f);
	car.slip=-.15f;driver={};auto left=Drive(track,driver,car,nullptr,.02f);
	assert(right.steer>0 && left.steer<0);
	car.slip=0;
	for (auto& other:traffic) { other=car;other.distance+=20000; }
	traffic[kRacers-2]=car;traffic[kRacers-2].distance+=500;traffic[kRacers-2].speed=0;
	driver={};auto missingLast=Drive(track,driver,car,traffic,.02f,kRacers-2);
	driver={};auto fullField=Drive(track,driver,car,traffic,.02f,kRacers-1);
	assert(missingLast.brake==0 && fullField.brake>0);
	std::puts("traffic contracts passed: all rivals considered, blocked/closing lanes avoided, acceleration after passing, slide correction");
}

static void CatchupChecks()
{
	Progress opponent=AtProgress(10000), player=AtProgress(10000+50*kUnits);
	assert(Catchup(track,opponent,player,0,.1f)==0);
	player=AtProgress(10000+250*kUnits);
	float amount=0;
	for (unsigned i=0;i<80;++i) {
		float next=Catchup(track,opponent,player,amount,.1f);
		assert(next>=amount && next-amount<=kCatchupMax*.125f*.1f+.000001f);
		amount=next;
	}
	assert(std::fabs(amount-kCatchupMax)<.000001f);
	float fine=0;
	for (unsigned i=0;i<400;++i) fine=Catchup(track,opponent,player,fine,.02f);
	assert(std::fabs(fine-amount)<.000001f);
	player=AtProgress(10000+155*kUnits);
	float middle=0;
	for (unsigned i=0;i<100;++i) middle=Catchup(track,opponent,player,middle,.1f);
	assert(std::fabs(middle-kCatchupMax*.5f)<.000001f);
	player=AtProgress(9000);
	for (unsigned i=0;i<20;++i) amount=Catchup(track,opponent,player,amount,.1f);
	assert(amount<.000001f);
	assert(Catchup(track,opponent,player,0,.1f)==0);
	opponent=AtProgress(track.length-2000);player=AtProgress(track.length+6000);
	assert(Catchup(track,opponent,player,0,.1f)>0);
	assert(Catchup(track,player,opponent,0,.1f)==0);
	player.next=1;player.laps=0;
	assert(Catchup(track,opponent,player,0,.1f)==0);
	player=AtProgress(track.length+20000);
	player.finished=true;assert(Catchup(track,opponent,player,.06f,.1f)==0);player.finished=false;
	player.dnf=true;assert(Catchup(track,opponent,player,.06f,.1f)==0);player.dnf=false;
	opponent.finished=true;assert(Catchup(track,opponent,player,.06f,.1f)==0);opponent.finished=false;
	opponent.dnf=true;assert(Catchup(track,opponent,player,.06f,.1f)==0);opponent.dnf=false;
	player.started=false;assert(Catchup(track,opponent,player,.06f,.1f)==0);player.started=true;
	opponent.started=false;assert(Catchup(track,opponent,player,.06f,.1f)==0);opponent.started=true;
	assert(Catchup(track,opponent,player,.03f,0)==.03f);
	assert(Catchup(track,opponent,player,.03f,-1)==.03f);
	float nan=std::numeric_limits<float>::quiet_NaN();
	assert(Catchup(track,opponent,player,.03f,nan)==.03f);
	player.distance=nan;assert(Catchup(track,opponent,player,.06f,.1f)==0);

	Car car;Personality p{.1f,.6f,.5f,.8f};
	float normal=Pace(track,10000,car,p), assisted=Pace(track,10000,car,p,kCatchupMax);
	assert(assisted>normal && assisted<=normal*1.060001f && assisted<=car.topSpeed);
	assert(Pace(track,10000,car,p,100)==assisted);
	assert(Pace(track,10000,car,p,-1)==normal);
	p.skill=1;assert(Pace(track,10000,car,p,kCatchupMax)==car.topSpeed);
	p.skill=.5f;
	float straight=Pace(track,10000,car,p);
	unsigned corners=0;
	for (unsigned i=0;i<track.count;++i) {
		float distance=track.length*i/track.count;
		normal=Pace(track,distance,car,p);
		assisted=Pace(track,distance,car,p,kCatchupMax);
		assert(assisted>=normal && assisted<=normal*1.060001f && assisted<=car.topSpeed);
		if (normal<straight-.001f) { assert(assisted==normal);++corners; }
	}
	assert(corners>0);
	Sample start=At(track,10000);car.p=start.p;car.heading=std::atan2(start.forward.x,start.forward.y);
	car.distance=10000;car.speed=15;car.lateral=track.halfWidth+100;
	Driver a,b;a.personality=b.personality=p;b.catchup=kCatchupMax;
	Command ca=Drive(track,a,car,nullptr,.02f),cb=Drive(track,b,car,nullptr,.02f);
	assert(ca.throttle==cb.throttle && ca.brake==cb.brake && ca.brake>0);
	car.lateral=0;car.heading=Angle(car.heading+kPi);
	a={};b={};a.personality=b.personality=p;b.catchup=kCatchupMax;
	ca=Drive(track,a,car,nullptr,.02f);cb=Drive(track,b,car,nullptr,.02f);
	assert(ca.throttle==cb.throttle && ca.brake==cb.brake && ca.brake>0);
	car.heading=std::atan2(start.forward.x,start.forward.y);
	Car lead=car;lead.distance+=450;lead.speed=10;
	a={};b={};a.personality=b.personality=p;b.catchup=kCatchupMax;
	ca=Drive(track,a,car,&lead,.02f);cb=Drive(track,b,car,&lead,.02f);
	assert(ca.throttle==cb.throttle && ca.brake==cb.brake && ca.brake>0);
	std::printf("catch-up contracts passed: smooth 0-6%%, lap-aware gap, speed cap, %u corner samples and safety braking\n",corners);
}

static void Circuit(unsigned seed, float dt, float catchup=0)
{
	Driver driver; std::uint32_t random=seed; driver.personality=Roll(random);
	driver.catchup=catchup;
	Car car; car.distance=-1800;
	Sample grid=At(track,car.distance); car.p=grid.p; car.heading=std::atan2(grid.forward.x,grid.forward.y);
	Progress progress; progress.distance=car.distance;
	float time=0, maxError=0, rack=0;
	unsigned gates=0;
	while (!progress.finished && time<1000) {
		Point previous=car.p;
		auto envelope=DrivingDynamics::ResolveSteeringEnvelope(car.speed,.72f,.85f,8,25,.22f);
		car.steerLock=DrivingDynamics::SpeedSensitiveSteeringLimit(car.speed,car.wheelbase/kUnits,
			envelope.lateralG,24,1.5f)*kPi/180;
		Command cmd=Drive(track,driver,car,nullptr,dt);
		assert(std::isfinite(cmd.steer) && cmd.throttle>=0 && cmd.throttle<=1);
		assert(cmd.brake>=0 && cmd.brake<=1 && !cmd.recover);
		car.speed=Clamp(car.speed+(cmd.throttle*4-cmd.brake*7-.02f*car.speed)*dt,0,50);
		rack+=(cmd.steer*car.steerLock-rack)*(std::min)(1.0f,dt*6);
		car.heading=Angle(car.heading+car.speed*kUnits*std::tan(rack)/car.wheelbase*dt);
		car.p=car.p+Point{std::sin(car.heading),std::cos(car.heading),0}*(car.speed*kUnits*dt);
		Sample sample=Project(track,car.p,car.distance);
		car.distance=progress.distance=sample.distance; car.lateral=sample.lateral;
		ClearHazards(car);
		maxError=(std::max)(maxError,sample.error); time+=dt;
		if (Advance(track,progress,previous,car.p,2,time,dt)) ++gates;
	}
	std::printf("seed %u dt %.3f catchup %.2f: %.1fs, %u gates, max lateral %.1fu\n",seed,dt,catchup,time,gates,maxError);
	assert(progress.finished);
	assert(gates==track.gateCount*2+1);
	assert(maxError<track.halfWidth-100);
}

static void PackCircuit(float dt)
{
	Car cars[kRacers];Driver drivers[kRacers];Progress progress[kRacers];float racks[kRacers]={};
	std::uint32_t random=901;
	for (unsigned i=0;i<kRacers;++i) {
		Car& car=cars[i];unsigned slot=(i+kRacers-1)%kRacers;
		car.id=i+1;
		car.distance=-1800-1200.0f*(slot/2);car.lateral=slot%2?360:-360;
		auto grid=At(track,car.distance);car.p=grid.p+Point{grid.forward.y,-grid.forward.x,0}*car.lateral;
		car.heading=std::atan2(grid.forward.x,grid.forward.y);car.topSpeed=28+i*.7f;
		progress[i].distance=car.distance;drivers[i].personality=Roll(random);
	}
	float time=0,maxError=0;
	unsigned finished=0;
	while (finished<kRacers && time<1000) {
		Car snapshot[kRacers];std::copy(cars,cars+kRacers,snapshot);
		time+=dt;
		for (unsigned i=0;i<kRacers;++i) {
			if (progress[i].finished) continue;
			Car& car=cars[i];Car traffic[kRacers-1];unsigned count=0;
			for (unsigned j=0;j<kRacers;++j) if (j!=i && !progress[j].finished) {
				Car other=snapshot[j];
				other.distance=car.distance+Wrap(other.distance-car.distance+track.length*.5f,track.length)-track.length*.5f;
				traffic[count++]=other;
			}
			auto envelope=DrivingDynamics::ResolveSteeringEnvelope(car.speed,.72f,.85f,8,25,.22f);
			car.steerLock=DrivingDynamics::SpeedSensitiveSteeringLimit(car.speed,car.wheelbase/kUnits,envelope.lateralG,24,1.5f)*kPi/180;
			Command cmd=Drive(track,drivers[i],car,traffic,dt,count);
			assert(!cmd.recover && std::isfinite(cmd.steer));
			Point before=car.p;
			car.speed=Clamp(car.speed+(cmd.throttle*(3.1f+i*.15f)-cmd.brake*7-.02f*car.speed)*dt,0,50);
			racks[i]+=(cmd.steer*car.steerLock-racks[i])*(std::min)(1.0f,dt*6);
			car.heading=Angle(car.heading+car.speed*kUnits*std::tan(racks[i])/car.wheelbase*dt);
			car.p=car.p+Point{std::sin(car.heading),std::cos(car.heading),0}*(car.speed*kUnits*dt);
			auto sample=Project(track,car.p,car.distance);
			car.distance=progress[i].distance=sample.distance;car.lateral=sample.lateral;
			ClearHazards(car);
			maxError=(std::max)(maxError,sample.error);
			if (Advance(track,progress[i],before,car.p,2,time,dt) && progress[i].finished) ++finished;
		}
	}
	std::printf("pack dt %.2f: %u/%u finished, %.1fs, max lateral %.1fu\n",dt,finished,kRacers,time,maxError);
	if (finished<kRacers || maxError>=track.halfWidth-100) for (unsigned i=0;i<kRacers;++i)
		std::printf("car %u done %u distance %.1f lateral %.1f speed %.2f lane %.1f target %.1f tactic %u rival %u\n",
			i,progress[i].finished,cars[i].distance,cars[i].lateral,cars[i].speed,drivers[i].lane,drivers[i].laneTarget,(unsigned)drivers[i].tactic,drivers[i].rival);
	std::fflush(stdout);
	assert(finished==kRacers && maxError<track.halfWidth-100);
}

int main(int argc,char** argv)
{
	assert(argc==2);
	FILE* f=std::fopen(argv[1],"r"); assert(f);
	char line[512]; unsigned count;
	while (std::fgets(line,sizeof line,f)) {
		if (std::sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3) continue;
		if (!std::strncmp(line,"point ",6)) {
			auto& p=track.points[track.count++]; assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);
		}
		if (!std::strncmp(line,"gate ",5)) {
			auto& g=track.gates[track.gateCount++];
			assert(std::sscanf(line+5,"%f %f %f %f %f %f %f",&g.distance,&g.p.x,&g.p.y,&g.p.z,&g.forward.x,&g.forward.y,&g.halfWidth)==7);
		}
		if (!std::strncmp(line,"hazard ",7)) {
			assert(track.hazardCount<kMaxHazards);
			auto& h=track.hazards[track.hazardCount++];
			assert(std::sscanf(line+7,"%f %f %f %f",&h.distance,&h.lateral,&h.halfWidth,&h.halfLength)==4);
			assert(ValidHazard(track,h));
		}
	}
	std::fclose(f); assert(count==track.count);
	BuildLine(track);
	for(unsigned i=0;i<track.count;++i) assert(std::isfinite(track.line[i]) && std::fabs(track.line[i])<=track.halfWidth-360);
	Gates(); Laps(); Personalities(); PaceChecks(); TrafficChecks(); CatchupChecks();
	for (unsigned i=1;i<=8;++i) {
		Circuit(i,.02f); Circuit(i,.1f);
		Circuit(i,.02f,kCatchupMax); Circuit(i,.1f,kCatchupMax);
	}
	PackCircuit(.02f);PackCircuit(.1f);
	std::puts("race contract checks passed");
}
