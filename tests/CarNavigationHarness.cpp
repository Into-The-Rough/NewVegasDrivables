#include "dynamics/CarRaceNavigation.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;
namespace Nav=CarRaceNavigation;
static Track track;
struct World {
	Car objects[4]; unsigned count=0, queries=0, casts=0, budget=10000;
	bool unavailable=false, movable=false, exitClear=true;
	const Car* traffic=nullptr; unsigned trafficCount=0;
	float mass=1200, resistance=6000;
	bool hasGround=false; float groundSlope=0;
};
static Nav::Hit Query(void* context,const Nav::Path& path,unsigned ignore)
{
	auto& world=*(World*)context; ++world.queries;
	if (world.unavailable) return {};
	for (unsigned n=1;n<=path.count;++n) {
		if (world.casts+2>world.budget) return {path.distances[n-1],0,PathStop::Unknown,false};
		world.casts+=2;
		auto before=path.poses[n-1]; auto next=path.poses[n];
		auto paddedBefore=before, paddedNext=next;
		paddedBefore.halfWidth+=45; paddedBefore.halfLength+=45; paddedNext.halfWidth+=45; paddedNext.halfLength+=45;
		//racers are excluded from the production cast, the traffic sweep owns them
		for (unsigned i=0;i<world.count;++i) {
			const Car& object=world.objects[i];
			if (object.id==ignore || object.id==path.poses[0].id || !object.present) continue;
			if (RouteSweepClear(paddedNext,object,paddedBefore,object,0)) continue;
			//production refines a padded hit with the exact hull, a padding-only hit clears
			float contact=0;
			if (RouteSweepClear(next,object,before,object,0,&contact)) continue;
			//backing off something touched is separation, the native cast ignores a separating contact
			if (BodyGap(before,object)<=15 && BodyGap(next,object)>BodyGap(before,object)+.01f) continue;
			return {path.distances[n-1]+contact*(path.distances[n]-path.distances[n-1]),object.id,PathStop::World,true};
		}
	}
	return {path.length,0,PathStop::Clear,true};
}
static bool Obstacle(void* context,unsigned id,Point,Nav::Obstacle& out)
{
	auto& world=*(World*)context;
	for (unsigned i=0;i<world.count;++i) if (world.objects[i].id==id) {
		out={id,world.objects[i].p,world.mass,world.resistance,0,world.movable}; return true;
	}
	return false;
}
static bool PushRoom(void* context,const Nav::Obstacle&,Point,float) { return ((World*)context)->exitClear; }
static bool Ground(void* context,Point p,float& out)
{
	auto& world=*(World*)context;
	if (!world.hasGround) return false;
	out=world.groundSlope*p.y; return true;
}
static Car Place(float distance,float lane=0,unsigned id=1)
{
	Car car; auto at=At(track,distance);
	car.p=at.p+Point{at.forward.y,-at.forward.x,0}*lane; car.distance=distance; car.lateral=lane;
	car.heading=std::atan2(at.forward.x,at.forward.y); car.present=true; car.id=id;
	car.halfWidth=93; car.halfLength=190; car.wheelbase=208; car.topSpeed=22; car.cornerAcceleration=4.85f;
	return car;
}
static void Step(Car& car,Command cmd,float dt,float& rack)
{
	float wanted=cmd.steer*car.steerLock;
	rack+=RaceCore::Clamp(wanted-rack,-.75f*dt,.75f*dt);
	car.speed+=(cmd.throttle-cmd.reverse)*3*dt;
	car.speed+=(car.speed>0?-1:1)*(std::min)(std::fabs(car.speed),cmd.brake*6*dt);
	car=ArcStep(car,rack,car.speed*kUnits*dt);
	car.rack=rack;
	auto p=Project(track,car.p,car.distance); car.distance=p.distance; car.lateral=p.lateral;
}
static Nav::Access Access(World& world)
{
	Nav::Access access; access.context=&world; access.query=Query; access.obstacle=Obstacle;
	access.pushRoom=PushRoom; access.ground=Ground; access.ready=access.plan=access.priority=true;
	access.mass=1200; access.driveForce=3600; return access;
}
static void PassScenery(float dt,bool following,bool touching)
{
	World world; world.count=1; world.objects[0]=Place(4000,80,99);
	world.objects[0].halfWidth=100; world.objects[0].halfLength=100;
	Car cars[2]={Place(touching?3715.0f:1800.0f,80),Place(touching?3200.0f:1200.0f,80,2)};
	Nav::State states[2]; Driver drivers[2]; float racks[2]{};
	unsigned count=following?2:1; float time=0;
	for (;time<90;time+=dt) {
		Car before[2]={cars[0],cars[1]}; Command commands[2];
		world.traffic=before;world.trafficCount=count;
		for (unsigned i=0;i<count;++i) {
			world.casts=0; world.budget=96; auto access=Access(world); access.time=time;
			commands[i]=Nav::Drive(track,states[i],drivers[i],cars[i],count==2?&before[1-i]:nullptr,count-1,dt,access);
			assert(world.casts<=world.budget);
		}
		for (unsigned i=0;i<count;++i) {
			Step(cars[i],commands[i],dt,racks[i]);
			float gap=BodyGap(cars[i],world.objects[0]);
			if (gap<-8 && gap<BodyGap(before[i],world.objects[0])-.5f) {
				std::printf("collision t %.2f car %u gap %.1f old %.1f pos %.1f/%.1f mode %u room %.0f lane %.0f\n",time,i,gap,BodyGap(before[i],world.objects[0]),cars[i].p.x,cars[i].p.y,(unsigned)states[i].mode,states[i].room,states[i].path.lane);
				std::fflush(stdout); assert(false);
			}
		}
		if (count==2 && BodyGap(cars[0],cars[1])<-8) {
			std::printf("traffic collision t %.2f gap %.1f\n",time,BodyGap(cars[0],cars[1]));
			std::fflush(stdout); assert(false);
		}
		bool done=true; for (unsigned i=0;i<count;++i) if (cars[i].distance<5500) done=false;
		if (done) break;
	}
	for (unsigned i=0;i<count;++i) if (cars[i].distance<5500) {
		std::printf("stalled t %.1f car %u s %.0f x %.0f v %.2f mode %u stuck %.2f room %.0f rev %.0f lane %.0f queries %u\n",time,i,cars[i].distance,cars[i].lateral,cars[i].speed,(unsigned)states[i].mode,states[i].stuck,states[i].room,states[i].reverseTravel,states[i].path.lane,world.queries);
		std::fflush(stdout); assert(false);
	}
	std::printf("PASS scenery dt %.2f following %u touching %u cleared %.1fs\n",dt,following,touching,time);
}
static void Contracts()
{
	World world; auto access=Access(world); Nav::State state; Driver driver; Car car=Place(2000);
	world.unavailable=true;
	auto cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	//a query that cannot prove clearance caps the pace, it never parks the car
	assert(!cmd.brake && cmd.throttle>0 && world.queries>0);
	world.unavailable=false; world.casts=0; access.time=.2f;
	cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access); assert(cmd.throttle>0);
	access.plan=false; access.time=1;
	cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access); assert(cmd.brake==1 && !cmd.throttle);
	Nav::Obstacle target{9,{0,0,0},1200,6000,0,true};
	assert(Nav::ShoveSpeed(access,target,140)>3);
	target.movable=false; assert(Nav::ShoveSpeed(access,target,140)==0);
	target.movable=true; target.mass=12000; assert(Nav::ShoveSpeed(access,target,140)==0);
	target.mass=1200; Nav::FailPush(state,target); assert(Nav::Failed(state,target));
	target.p.x=200; assert(!Nav::Failed(state,target));
	world.count=1; world.objects[0]=Place(2400,0,9); world.objects[0].halfWidth=1000;
	world.movable=true; world.exitClear=false; car.speed=6; state={}; driver={}; access=Access(world);
	cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access); assert(!state.pushID);
	world.casts=0; world.exitClear=true; state={}; driver={};
	cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	assert(state.pushID==9 && state.pushSpeed>=3);
	car.speed=0;
	for (unsigned i=1;i<40;++i) {
		world.casts=0; access.time=i*.1f;
		Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	}
	assert(!state.pushID && state.failedNext==1);
	for (unsigned i=40;i<140;++i) {
		world.casts=0; access.time=i*.1f; car.speed=6;
		Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
		assert(!state.pushID);
	}
	state={}; driver={}; access=Access(world); world.casts=0; car.speed=6;
	Nav::Drive(track,state,driver,car,nullptr,0,.1f,access); assert(state.pushID==9);
	world.objects[0].p.y+=200; access.plan=false; access.time=.1f;
	Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	assert(!state.pushID && !state.failedNext);
	world.objects[0].p.y-=200; state={}; driver={}; access=Access(world); world.casts=0;
	Nav::Drive(track,state,driver,car,nullptr,0,.1f,access); assert(state.pushID==9);
	access.driveForce=0; access.time=.2f; world.casts=0;
	Nav::Drive(track,state,driver,car,nullptr,0,.1f,access); assert(!state.pushID && state.failedNext==1);
	Car jams[4]={Place(2000,0,1),Place(1400,0,2),Place(7000,0,3),Place(6400,0,4)};
	EscapeCandidate candidates[4]={{1,true},{2,true},{3,true},{4,true}};
	EscapeLease leases[4];
	for(unsigned i=0;i<4;++i)Nav::LocalLease(leases[i],jams[i],jams,candidates,4,0);
	assert(leases[0].owner==1 && leases[1].owner==1 && leases[2].owner==3 && leases[3].owner==3);
	assert(Nav::YieldBack(jams[1],jams[0]) && !Nav::YieldBack(jams[0],jams[1]) && !Nav::YieldBack(jams[1],jams[2]));
	Nav::LocalLease(leases[0],jams[0],jams,candidates,4,9); assert(leases[0].owner==2);
	candidates[1].eligible=false;
	Nav::LocalLease(leases[0],jams[0],jams,candidates,4,9.1f); assert(leases[0].owner==1);
	//stuck side by side with room between them both back out, inside the margin they take turns
	Car pair[2] = {Place(20000, -200, 5), Place(20000, 200, 6)};
	EscapeCandidate stuck[2] = {{5, true}, {6, true}};
	EscapeLease own[2];
	for (unsigned i = 0; i < 2; ++i) Nav::LocalLease(own[i], pair[i], pair, stuck, 2, 0);
	assert(own[0].owner == 5 && own[1].owner == 6);
	pair[1] = Place(20000, -200 + 2 * 93 + Nav::kBackOutMargin - 10, 6);
	own[0] = own[1] = {};
	for (unsigned i = 0; i < 2; ++i) Nav::LocalLease(own[i], pair[i], pair, stuck, 2, 0);
	assert(own[0].owner == 5 && own[1].owner == 5);
	std::puts("PASS unknown/stale world, force and exit checks, shove success/failure, independent jams, removed owners and side-by-side back-outs");
}
static void RecoveryFreedom()
{
	World world; world.count=1; world.objects[0]=Place(2400,0,90);
	world.objects[0].halfWidth=1200;
	Car car=Place(2000); auto access=Access(world);
	Nav::State state; Driver driver;
	auto stuck=[&]() { state={}; driver={}; state.observed=true;
		state.anchor=state.previous=car.p; state.stuck=1.3f; world.casts=0; };
	stuck();
	auto cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	assert(cmd.reverse>0 && cmd.brake==0 && state.mode==Nav::Mode::Reversing && !state.pushID);
	//the lease holder backs off, everyone else waits its turn instead of retreating too
	access.priority=false;
	stuck(); cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	assert(!cmd.reverse && state.mode!=Nav::Mode::Reversing);
	access.priority=true;
	world.count=2; world.objects[1]=Place(1600,0,91); world.objects[1].halfWidth=1200;
	stuck(); cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	assert(!cmd.reverse && !cmd.throttle && cmd.brake==1);
	world.count=1; world.unavailable=true;
	stuck(); cmd=Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	//an unproven rear backs out slowly rather than parking
	assert(cmd.reverse>0 && !cmd.brake && state.mode==Nav::Mode::Reversing);
	world.unavailable=false; world.movable=true; car.speed=6; access.priority=false;
	state={}; driver={}; world.casts=0;
	Nav::Drive(track,state,driver,car,nullptr,0,.1f,access);
	assert(!state.pushID);
	Nav::State owner; owner.mode=Nav::Mode::Shoving; owner.pushID=90; owner.stuck=2;
	assert(!Nav::NeedsRoom(owner));
	owner.pushID=0; assert(Nav::NeedsRoom(owner));
	owner.stuck=0; owner.mode=Nav::Mode::Reversing; assert(Nav::NeedsRoom(owner));
	owner.mode=Nav::Mode::Racing; assert(!Nav::NeedsRoom(owner));
	std::puts("PASS recovery coordination: the lease holder backs off, non-holders wait, blocked rear stops, unproven rear still backs out, shove still needs priority, only recovering owners request room");
}
static Nav::Hit ClearWorld(void*,const Nav::Path& path,unsigned) { return {path.length,0,PathStop::Clear,true}; }
static void ClearTrackPace()
{
	World world; Car car=Place(2000);
	car.topSpeed=33.04f; car.braking=5; car.cornerAcceleration=7.65f;
	Nav::State state; Driver driver; float rack=0, best=0, dt=.02f;
	float pace=Pace(track,car.distance,car,driver.personality,0);
	for (float t=0;t<40;t+=dt) {
		auto access=Access(world); access.query=ClearWorld; access.time=t;
		Command cmd=Nav::Drive(track,state,driver,car,nullptr,0,dt,access);
		Step(car,cmd,dt,rack);
		if (car.speed>best) best=car.speed;
	}
	//nothing is in the way, so the track's own pace must govern. asking the sweep only for
	//the current speed's stopping distance used to pin the car near its standing start
	std::printf("clear track peak %.1f m/s, pace here %.1f, top %.1f\n",best,pace,car.topSpeed);
	assert(best>.7f*pace && best>12);
	std::puts("PASS a clear track is driven at the track's pace, not at the speed the sweep happened to start from");
}
static void Following()
{
	//a road too narrow to pass on, so the only plan is the lane behind the leader
	float wide=track.halfWidth; track.halfWidth=170;
	World world; Car car=Place(2000); car.topSpeed=33.04f; car.braking=5; car.cornerAcceleration=7.65f;
	Car lead=Place(2800,0,2);   //800 units ahead in the same lane
	lead.topSpeed=33.04f; lead.speed=6;
	car.speed=10;
	Nav::State state; Driver driver;
	auto access=Access(world); access.query=ClearWorld;
	world.traffic=&lead; world.trafficCount=1;
	Command cmd=Nav::Drive(track,state,driver,car,&lead,1,.02f,access);
	assert(state.hit.stop==PathStop::Vehicle && state.hit.id==2);
	//the sweep meets the leader where it will be, well past its current position
	float gap=800-car.halfLength-lead.halfLength;
	assert(state.hit.room>gap*2 && state.hit.room<gap*3);
	//closing on a slower leader with room to shed the difference is not a reason to brake
	assert(!cmd.brake && cmd.throttle>0);
	//a leader holding our own speed is never caught, the lane is clear
	lead.speed=10; state={}; driver={}; world.casts=0; access=Access(world); access.query=ClearWorld;
	cmd=Nav::Drive(track,state,driver,car,&lead,1,.02f,access);
	assert(state.hit.stop==PathStop::Clear && !cmd.brake && cmd.throttle>0);
	//a stopped leader in the same place still has to be braked for
	lead.speed=0; state={}; driver={}; world.casts=0; access=Access(world); access.query=ClearWorld;
	cmd=Nav::Drive(track,state,driver,car,&lead,1,.02f,access);
	assert(state.hit.stop==PathStop::Vehicle && state.hit.room<gap+1 && cmd.brake>0 && !cmd.throttle);
	//the lead car clips the sweep before an immovable object in the same segment
	lead = Place(car.distance + car.halfLength * 2 + 20, 0, 2);
	lead.speed = 6;
	state = {};
	driver = {};
	access.query = [](void*, const Nav::Path& path, unsigned) {
		assert(path.length >= 85);
		return Nav::Hit{85, 99, PathStop::World, true};
	};
	cmd = Nav::Drive(track, state, driver, car, &lead, 1, .02f, access);
	assert(state.hit.id == lead.id && state.hit.room < 85 && state.lead > 0);
	assert(state.target == 0 && cmd.brake == 1 && !cmd.throttle);
	track.halfWidth=wide;
	std::puts("PASS a slower car ahead is closed on, an equal one never blocks, a stopped one is braked for");
}
static void Prediction()
{
	Car mover=Place(2600,40,91); mover.speed=12;
	Car same=Nav::Predict(track,mover,0);
	assert(Distance(same.p,mover.p)<.01f && same.heading==mover.heading);
	Car later=Nav::Predict(track,mover,1);
	//a car on the road follows the track: a second at 12 m/s is 840 units further along it
	auto at=Project(track,later.p,mover.distance);
	assert(std::fabs(at.distance-mover.distance-840)<2 && std::fabs(at.lateral-40)<2);
	mover.speed=0; Car parked=Nav::Predict(track,mover,1);
	assert(Distance(parked.p,mover.p)<.01f);
	//a car pointing across the road keeps its heading instead of the track's
	mover.speed=12; mover.heading=mover.heading+kPi/2; Car across=Nav::Predict(track,mover,1);
	Point forward{std::sin(mover.heading),std::cos(mover.heading),0};
	assert(Distance(across.p,mover.p+forward*840)<.01f);
	std::puts("PASS a moving car is predicted along the track, a parked or sideways one is not");
}
static void RearTraffic()
{
	World world; auto access=Access(world); access.query=ClearWorld;
	float width=track.halfWidth; track.halfWidth=170;
	for (float speed:{3.24f,7.19f}) {
		Car car=Place(6000); car.speed=speed;
		Car rear=Place(2000,0,2); rear.speed=18.5f;
		Nav::State state; Driver driver;
		auto cmd=Nav::Drive(track,state,driver,car,&rear,1,.02f,access);
		//traffic catching us from behind is its own to avoid, never in our sweep
		assert(state.hit.id != 2 && driver.pathBlocker != 2);
		assert(!Nav::Following(&rear,1,2,car) && Nav::LeadGap(&rear,1,2,car)<0);
		assert(!cmd.brake && cmd.throttle>.95f && state.target>speed+1);
	}
	//a future crossing or an oncoming car still needs stopping room; it is never a moving lead.
	Car car=Place(6000); car.speed=12;
	Car across=Place(6400,0,2); across.heading=kPi/2; across.speed=0;
	for (float heading:{kPi/2,kPi}) {
		across.heading=heading; Nav::State state; Driver driver;
		auto cmd=Nav::Drive(track,state,driver,car,&across,1,.02f,access);
		assert(!Nav::Following(&across,1,2,car));
		assert(state.hit.stop==PathStop::Vehicle && cmd.brake>.95f && !cmd.throttle);
	}
	track.halfWidth=width;
	std::puts("PASS catching traffic behind cannot impose a zero following gap; crossing and oncoming obstructions still brake");
}
static void LaneChanges()
{
	float width=track.halfWidth; track.halfWidth=360;
	World world; auto access=Access(world); access.query=ClearWorld;
	for (float dt:{.02f,.033333f}) for (float side:{-1.f,1.f}) {
		Car car=Place(4000,-162*side); car.speed=16;
		car.halfWidth=65.52f; car.halfLength=86; car.wheelbase=92; car.cornerAcceleration=12.9f;
		Driver driver; Nav::State state; state.observed=true; state.previous=state.anchor=car.p;
		state.holdUntil=10000; state.holdLane=162*side;
		auto cmd=Nav::Drive(track,state,driver,car,nullptr,0,dt,access);
		float lateral=car.speed*car.speed*std::tan(cmd.steer*car.steerLock)*kUnits/car.wheelbase;
		assert(lateral*side>0 && std::fabs(lateral)<car.cornerAcceleration*.85f);
		assert(std::fabs(state.path.steering-cmd.steer*car.steerLock)<.0001f);
		//the constrained approach must actually reach the chosen side, not merely stay straight.
		auto path=Nav::Build(track,car,162*side,5000);
		assert(path.poses[path.count].lateral*side>100);
		for(unsigned i=0;i<=path.count;++i) {
			const auto& p=path.poses[i];
			float occupied=std::fabs(p.lateral)+p.halfWidth*std::fabs(std::cos(p.heading))
				+p.halfLength*std::fabs(std::sin(p.heading));
			assert(occupied<track.halfWidth);
		}
		car.lateral=-270*side;
		assert(Nav::LaneAim(track,car,0,car.speed*kUnits*.55f)*side>-162);
	}
	track.halfWidth=width;
	std::puts("PASS fast lane reversals fit the grip budget, match the swept steering and reach the passing lane inside the rails");
}
static void Hounding()
{
	//a slower hounded 200 units ahead: the default lifts for it, a hounding driver stays on it
	World world; Car car=Place(2000); car.topSpeed=33.04f; car.braking=5; car.cornerAcceleration=7.65f; car.speed=10;
	Car lead=Place(2000+car.halfLength+200+car.halfLength,0,2); lead.speed=6;
	float wide=track.halfWidth; track.halfWidth=170;
	Nav::State state; Driver driver; driver.personality.aggression=1;
	lead.racing=false;
	auto access=Access(world); access.query=ClearWorld;
	Command plain=Nav::Drive(track,state,driver,car,&lead,1,.02f,access);
	assert(plain.brake>0 && !plain.throttle && !state.hound);
	state={}; lead.racing=true; world.casts=0; access=Access(world); access.query=ClearWorld;
	Command hound=Nav::Drive(track,state,driver,car,&lead,1,.02f,access);
	assert(!hound.brake && hound.throttle>0 && state.hound==1);
	//a timid driver hounds nobody
	driver.personality.aggression=0; state={}; world.casts=0; access=Access(world); access.query=ClearWorld; access.hounded=2;
	Command timid=Nav::Drive(track,state,driver,car,&lead,1,.02f,access);
	assert(timid.brake>0 && !timid.throttle);
	track.halfWidth=wide;
	std::puts("PASS an aggressive driver stays on the hounded car's bumper where the default lifts");
}
static void FieldContact()
{
	World world; auto access=Access(world); access.query=ClearWorld;
	float width=track.halfWidth; track.halfWidth=170;
	for (unsigned i=0;i<7;++i) for (float speed:{0.0f,2.0f,7.0f}) {
		Driver driver; driver.personality=RaceContactPolicy::Competitor({i/7.f,0,0,0});
		assert(driver.personality.aggression>=.9f && driver.personality.skill>=.9f);
		Car car=Place(2000,0,10+i); car.speed=speed;
		Car ahead=Place(2000+2*car.halfLength+5,0,99); ahead.speed=speed;
		Nav::State state;
		auto cmd=Nav::Drive(track,state,driver,car,&ahead,1,.02f,access);
		if (!(cmd.throttle>.95f && !cmd.brake && state.target>=speed+3.5f)) { std::printf("pressure i%u speed%.1f hound%u target%.1f room%.1f stop%u cmd%.1f/%.1f\n",i,speed,state.hound,state.target,state.room,(unsigned)state.hit.stop,cmd.throttle,cmd.brake); std::fflush(stdout); }
		assert(cmd.throttle>.95f && !cmd.brake && state.target>=speed+3.5f);
		//even an aggressive field sheds excessive closing speed before a hit
		state={}; car.speed=speed+12;
		cmd=Nav::Drive(track,state,driver,car,&ahead,1,.02f,access);
		assert(cmd.brake>.95f && !cmd.throttle);
		car.speed=speed;
		assert(RaceContactPolicy::Target(car,&ahead,1)==99);
		ahead.racing=false; assert(!RaceContactPolicy::Target(car,&ahead,1)); ahead.racing=true;
		ahead.heading+=kPi; assert(!RaceContactPolicy::Target(car,&ahead,1)); ahead.heading-=kPi;
		ahead.p.z+=200; assert(!RaceContactPolicy::Target(car,&ahead,1)); ahead.p.z-=200;
		ahead.allowContact=false; assert(!RaceContactPolicy::Target(car,&ahead,1));
	}
	//a wall remains a reason to stop, even with a contestable car behind it
	Car car=Place(2000); Car ahead=Place(2400,0,99); Driver driver;
	driver.personality=RaceContactPolicy::Competitor({}); Nav::State state;
	world.count=1; world.objects[0]=Place(2200,0,90); world.objects[0].halfWidth=1000;
	access.query=Query;
	auto cmd=Nav::Drive(track,state,driver,car,&ahead,1,.02f,access);
	assert(!cmd.throttle && cmd.brake==1);
	track.halfWidth=width;
	std::puts("PASS whole-field bumper pressure, slow/stopped opponents, closing-speed braking and contact exclusions");
}
static void ReverseSteering()
{
	World world; auto access=Access(world); access.query=ClearWorld;
	Car car=Place(4000,-250); car.heading=.6f; car.speed=-1;
	Nav::State state; state.observed=true; state.previous=state.anchor=car.p;
	state.mode=Nav::Mode::Reversing; state.reverseTravel=80;
	Driver driver;
	auto cmd=Nav::Drive(track,state,driver,car,nullptr,0,.02f,access);
	assert(state.path.reverse && cmd.steer>.5f && cmd.reverse>0);
	std::puts("PASS reversing evaluates a steering arc that straightens the car instead of locking straight back");
}
static void RollingDirectionChange()
{
	World world; auto access=Access(world); access.query=ClearWorld;
	for (float speed:{-.3f,-.8f,-2.0f}) {
		Car car=Place(4000); car.speed=speed; Driver driver; Nav::State state;
		auto cmd=Nav::Drive(track,state,driver,car,nullptr,0,.02f,access);
		if (speed>-1) assert(cmd.throttle>.95f && !cmd.brake && !cmd.reverse);
		else assert(!cmd.throttle && cmd.brake==1);
		//the same low-speed handoff works when a reversing car still rolls forward
		car.speed=-speed; state={}; state.observed=true; state.previous=state.anchor=car.p;
		state.mode=Nav::Mode::Reversing; state.reverseTravel=80;
		cmd=Nav::Drive(track,state,driver,car,nullptr,0,.02f,access);
		assert(state.path.reverse);
		if (car.speed<1) assert(cmd.reverse>.95f && !cmd.brake && !cmd.throttle);
		else assert(!cmd.reverse && cmd.brake==1);
	}
	std::puts("PASS a clear direction change powers out of a crawl and brakes first at higher speeds");
}
static void Tapping()
{
	//alongside the hounded car's rear quarter at a similar speed, with the square's corner 400 ahead
	World world; Car hounded=Place(12700,0,2); hounded.speed=8;
	Car car=Place(12400,180); car.topSpeed=33.04f; car.braking=5; car.cornerAcceleration=7.65f; car.speed=9;
	Driver driver; driver.personality.aggression=1;
	assert(Nav::TapMoment(track,car,&hounded,1,2));
	Car straightHounded=Place(6000,0,2); straightHounded.speed=8; Car straight=Place(5700,180); straight.speed=9;
	assert(!Nav::TapMoment(track,straight,&straightHounded,1,2));
	Car fast=car; fast.speed=13;
	assert(!Nav::TapMoment(track,fast,&hounded,1,2));
	Nav::State state; auto access=Access(world); access.query=ClearWorld; access.hounded=2;
	Command cmd=Nav::Drive(track,state,driver,car,&hounded,1,.02f,access);
	//the tap aims at the hounded car's line and does not lift for it
	assert(state.hound==2 && std::fabs(state.path.lane-hounded.lateral)<80 && !cmd.brake && cmd.throttle>0);
	std::puts("PASS a rival leans on the hounded car's rear quarter into a corner, never on a straight or when much faster");
}
static void SideBySide()
{
	//two cars abreast, bodies within the sweep's padding, both at pace on the straight
	World world; Car cars[2]={Place(2000,-95,1),Place(2000,95,2)};
	for (auto& car:cars) { car.topSpeed=33.04f; car.braking=5; car.cornerAcceleration=7.65f; car.speed=12; }
	assert(BodyGap(cars[0],cars[1])<10);
	Nav::State states[2]; Driver drivers[2]; float racks[2]{}; float dt=.02f, slowest=99;
	for (float t=0;t<6;t+=dt) {
		Car before[2]={cars[0],cars[1]}; Command commands[2];
		for (unsigned i=0;i<2;++i) {
			world.casts=0; auto access=Access(world); access.query=ClearWorld; access.time=t;
			commands[i]=Nav::Drive(track,states[i],drivers[i],cars[i],&before[1-i],1,dt,access);
		}
		for (unsigned i=0;i<2;++i) { Step(cars[i],commands[i],dt,racks[i]); slowest=(std::min)(slowest,cars[i].speed); }
		assert(BodyGap(cars[0],cars[1])>-8);
	}
	//a car beside us is not in our way, neither may lift for the other
	std::printf("side by side slowest %.1f m/s\n",slowest);
	assert(slowest>11.5f);
	std::puts("PASS cars abreast and touching keep racing instead of pacing off each other");
}
static void Seating()
{
	World world; Car car=Place(2000);
	auto access=Access(world);
	Nav::Path route=Nav::Build(track,car,0,850,false,0,&access);
	//no sampler, the route's own height stands
	for (unsigned i=1;i<=route.count;++i) assert(std::fabs(route.poses[i].p.z-car.p.z)<.01f);
	world.hasGround=true; world.groundSlope=.1f;
	access=Access(world);
	Nav::Path seated=Nav::Build(track,car,0,850,false,0,&access);
	assert(seated.count==route.count);
	for (unsigned i=1;i<=seated.count;++i) {
		float expected=car.p.z+world.groundSlope*(seated.poses[i].p.y-car.p.y);
		assert(std::fabs(seated.poses[i].p.z-expected)<.01f);
	}
	assert(seated.poses[seated.count].p.z>car.p.z+40);
	//the sampler only moves height, the ground track is unchanged
	for (unsigned i=1;i<=seated.count;++i) {
		assert(std::fabs(seated.poses[i].p.x-route.poses[i].p.x)<.01f);
		assert(std::fabs(seated.poses[i].p.y-route.poses[i].p.y)<.01f);
	}
	//a known ride height seats the poses on the route's surface and the terrain is not asked
	car.p.z=37; unsigned asked=world.queries;
	Nav::Path ridden=Nav::Build(track,car,0,850,false,0,&access,37);
	for (unsigned i=1;i<=ridden.count;++i) assert(std::fabs(ridden.poses[i].p.z-37)<.01f);
	assert(world.queries==asked);
	Nav::State state; Driver driver; Car flat=Place(2000); flat.p.z=12;
	Nav::Drive(track,state,driver,flat,nullptr,0,.1f,access);
	assert(state.rideKnown && std::fabs(state.ride-12)<.01f);
	flat.p.z=900; state={}; Nav::Drive(track,state,driver,flat,nullptr,0,.1f,access);
	assert(!state.rideKnown);
	std::puts("PASS predicted poses hold the car's clearance over the sampled surface, and fall back to the route without one");
	std::puts("PASS a learned ride height seats poses on the route surface, an implausible one leaves the route untrusted");
}
static void PassingLease()
{
	float wide=track.halfWidth; track.halfWidth=360;
	for (float dt:{.02f,.1f}) {
		World world; auto access=Access(world); access.query=ClearWorld; access.plan=false;
		Car car=Place(2000,-249.5f); car.halfWidth=65.5f; car.halfLength=86; car.speed=15; car.allowDraft=false;
		Car rival=Place(4000,0,2); rival.speed=18; rival.halfWidth=65.5f; rival.halfLength=86;
		Nav::State state; Driver driver; driver.tactic=Tactic::Pass; driver.rival=2;
		driver.personality.aggression=1; driver.passSide=-1; driver.passTime=8; driver.lane=driver.laneTarget=-249.5f;
		//a rival pulling away must not pin the kart against a rail indefinitely.
		for (float time=0;time<8.2f;time+=dt) {
			access.time=time;
			Nav::Drive(track,state,driver,car,&rival,1,dt,access);
		}
		assert(driver.passTime==0 && driver.tactic==Tactic::Line && driver.rival==0);
		assert(std::fabs(driver.laneTarget)<1);
		//a nearby slower rival still triggers a useful overtake.
		rival=Place(2600,0,2); rival.speed=10; rival.halfWidth=65.5f; rival.halfLength=86;
		Nav::Drive(track,state,driver,car,&rival,1,dt,access);
		assert(driver.tactic==Tactic::Pass && driver.passTime>0);
		//expiry cannot force a merge into a car still alongside.
		state={}; car=Place(2000,-180); car.speed=15;
		rival=Place(2000,0,2); rival.speed=15;
		driver={}; driver.tactic=Tactic::Pass; driver.rival=2; driver.passSide=-1;
		driver.passTime=.01f; driver.laneTarget=-180;
		Nav::Drive(track,state,driver,car,&rival,1,dt,access);
		assert(driver.passTime==0 && driver.tactic==Tactic::Pass && driver.rival==2);
		assert(driver.laneTarget<0);
	}
	track.halfWidth=wide;
	std::puts("PASS timed overtakes expire for a distant rival, retain side-by-side clearance and still pass nearby slower cars");
}
static void RailPassing()
{
	float wide=track.halfWidth; track.halfWidth=360;
	for (float dt:{.02f,.1f}) {
		World world; Car car=Place(2000,0), rival=Place(2700,0,2);
		for (Car* p:{&car,&rival}) { p->halfWidth=65.5f; p->halfLength=86; p->wheelbase=92; }
		car.speed=8; rival.speed=2;
		Nav::State state; Driver driver; driver.personality.aggression=1;
		float rack=0,time=0;
		for (;time<15 && car.distance<rival.distance+500;time+=dt) {
			world.casts=0;auto access=Access(world);access.query=ClearWorld;access.time=time;
			auto command=Nav::Drive(track,state,driver,car,&rival,1,dt,access);
			//each chosen lane must leave space for the whole body at any corner-entry yaw
			for (float angle=0;angle<kPi/2;angle+=.05f)
				assert(std::fabs(state.path.lane)+car.halfWidth*std::cos(angle)+car.halfLength*std::sin(angle)<=track.halfWidth-44.9f);
			Step(car,command,dt,rack);
			rival=Place(rival.distance+rival.speed*kUnits*dt,0,2);
			rival.speed=2;rival.halfWidth=65.5f;rival.halfLength=86;rival.wheelbase=92;
			assert(BodyGap(car,rival)>-8);
			assert(std::fabs(car.lateral)+car.halfWidth<track.halfWidth);
		}
		assert(time<15);
	}
	track.halfWidth=wide;
	std::puts("PASS rail clearance through corner-entry yaw and overtaking a slower kart in the middle of a narrow track");
}
int main()
{
	track.count=256; track.length=51200; track.halfWidth=550;
	for (unsigned i=0;i<64;++i) {
		track.points[i]={0,(float)i*200,0};
		track.points[i+64]={(float)i*200,12800,0};
		track.points[i+128]={12800,12800-(float)i*200,0};
		track.points[i+192]={12800-(float)i*200,0,0};
	}
	Contracts();
	Seating();
	ClearTrackPace();
	Following();
	Prediction();
	RearTraffic();
	LaneChanges();
	Hounding();
	Tapping();
	FieldContact();
	ReverseSteering();
	RollingDirectionChange();
	SideBySide();
	RecoveryFreedom();
	PassingLease();
	RailPassing();
	for (float dt:{.02f,.1f}) for (bool following:{false,true}) for (bool touching:{false,true}) PassScenery(dt,following,touching);
	return 0;
}
