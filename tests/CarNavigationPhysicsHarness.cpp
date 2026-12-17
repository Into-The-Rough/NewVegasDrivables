#define main FleetMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "dynamics/RaceCore.h"
#define main NavigationMain
#include "tests/CarNavigationHarness.cpp"
#undef main
#include <cstring>
#include "IvanpahPileup.h"
#include <cstdlib>

//havok keeps hulls apart in game, the model alone would let them drive through each other.
//a body without a state is scenery and takes none of the push
static void Separate(Car& a,Car& b,DrivingDynamics::State& sa,DrivingDynamics::State* sb)
{
	Point af{std::sin(a.heading),std::cos(a.heading),0}, ar{af.y,-af.x,0};
	Point bf{std::sin(b.heading),std::cos(b.heading),0}, br{bf.y,-bf.x,0};
	float gap=-1e30f; Point normal;
	for (Point axis:{af,ar,bf,br}) {
		float extent=a.halfLength*std::fabs(Dot(af,axis))+a.halfWidth*std::fabs(Dot(ar,axis))
			+b.halfLength*std::fabs(Dot(bf,axis))+b.halfWidth*std::fabs(Dot(br,axis));
		float along=Dot(b.p-a.p,axis), sep=std::fabs(along)-extent;
		if (sep>gap) { gap=sep; normal=along>=0?axis:axis*-1; }
	}
	if (gap>=0) return;
	float share=sb?.5f:1.0f, push=-gap*share;
	a.p=a.p-normal*push; sa.positionX=a.p.x/70; sa.positionY=a.p.y/70;
	if (sb) { b.p=b.p+normal*push; sb->positionX=b.p.x/70; sb->positionY=b.p.y/70; }
	auto world=[](const DrivingDynamics::State& s,float& x,float& y){ float c=std::cos(s.heading),n=std::sin(s.heading); x=c*s.forward-n*s.left; y=n*s.forward+c*s.left; };
	auto local=[](DrivingDynamics::State& s,float x,float y){ float c=std::cos(s.heading),n=std::sin(s.heading); s.forward=c*x+n*y; s.left=-n*x+c*y; };
	float ax,ay,bx=0,by=0; world(sa,ax,ay); if (sb) world(*sb,bx,by);
	float closing=(bx-ax)*normal.x+(by-ay)*normal.y;
	if (closing<0) {
		ax+=closing*share*normal.x; ay+=closing*share*normal.y; local(sa,ax,ay); a.speed=sa.forward;
		if (sb) { bx-=closing*share*normal.x; by-=closing*share*normal.y; local(*sb,bx,by); b.speed=sb->forward; }
	}
}
static void Circuit(const Parameters& parameters,float dt,unsigned count,bool obstacle, bool pileup = false)
{
	Car cars[4]; Driver drivers[4]; Nav::State navigation[4]; DrivingDynamics::State physical[4];
	Progress progress[4]; EscapeLease leases[4]; float rack[4]{}; World world;
	if (obstacle) { world.count=1; world.objects[0]=Place(5800,180,99); world.objects[0].halfWidth=80; world.objects[0].halfLength=90; }
	//SEED varies the grid and temperaments so a change is judged on several races, not one.
	//CORNER is the planner's cornering figure, production derives 7.65 from Vehicle1's envelope
	unsigned seed=std::getenv("SEED")?(unsigned)std::atoi(std::getenv("SEED")):0;
	float corner=std::getenv("CORNER")?(float)std::atof(std::getenv("CORNER")):7.65f;
	for (unsigned i=0;i<count;++i) {
		cars[i]=Place(-650.0f-650.0f*(i/2),(i%2?150.0f:-150.0f)+(float)((seed*7+i*3)%5)*20-40,i+1);
		cars[i].topSpeed=33.04f; cars[i].wheelbase=(parameters.frontDistance+parameters.rearDistance)*70;
		cars[i].cornerAcceleration=corner;
		drivers[i].personality={std::fmod(.3f+i*.15f+seed*.11f,1.0f),.65f,.8f,.7f};
		if (pileup) {
			cars[i].p = IvanpahPileup::positions[i];
			cars[i].distance = IvanpahPileup::distance[i];
			cars[i].lateral = IvanpahPileup::lateral[i];
			cars[i].heading = IvanpahPileup::heading[i];
			drivers[i].personality = IvanpahPileup::people[i];
		}
		drivers[i].lane=drivers[i].laneTarget=cars[i].lateral;
		Reset(physical[i],parameters); physical[i].positionX=cars[i].p.x/70;physical[i].positionY=cars[i].p.y/70;
		physical[i].heading=RaceCore::kPi/2-cars[i].heading;
	}
	float time=0,furthest[4]={-2000,-2000,-2000,-2000},lastProgress[4]{},longestWait=0;
	float stationary[4]{},longestStationary=0,offRoad=0;
	unsigned finished=0,after=count-1;
	unsigned laps=std::getenv("LAPS")?(unsigned)(std::max)(1,std::atoi(std::getenv("LAPS"))):3;
	float timeLimit=(std::max)(360.0f,laps*track.length/(kUnits*10));
	if (pileup) timeLimit = 60;
	bool trace=std::getenv("TRACE")!=nullptr; float traced=-1;
	for (;time<timeLimit && finished<count;time+=dt) {
		if(trace && time>=traced+1){traced=time;for(unsigned i=0;i<count;++i)if(!progress[i].finished)
			printf("trace %6.1f car %u s %6.0f lat %5.0f v %5.1f pace %5.1f mode %u lane %5.0f room %5.0f/%5.0f stop %u id %u lead %4.1f stuck %.1f\n",
				time,i,cars[i].distance,cars[i].lateral,cars[i].speed,navigation[i].pace,(unsigned)navigation[i].mode,navigation[i].path.lane,
				navigation[i].room,navigation[i].requested,(unsigned)navigation[i].hit.stop,navigation[i].hit.id,navigation[i].lead,navigation[i].stuck);}
		Car before[4];Command commands[4];for(unsigned i=0;i<count;++i)before[i]=cars[i];
		world.traffic=before;world.trafficCount=count;
		for(unsigned i=0;i<count;++i)if(progress[i].finished)before[i].present=false;
		EscapeCandidate candidates[4];
		for(unsigned i=0;i<count;++i)candidates[i]={cars[i].id,!progress[i].finished && (navigation[i].stuck>=1.2f || navigation[i].mode==Nav::Mode::Reversing || navigation[i].pushID)};
		for(unsigned i=0;i<count;++i)Nav::LocalLease(leases[i],cars[i],cars,candidates,count,time);
		world.casts=0;world.budget=96;
		unsigned planner=count;
		for(unsigned n=1;n<=count;++n){
			unsigned i=(after+n)%count;
			if(progress[i].finished || (navigation[i].valid && time<navigation[i].nextPlan))continue;
			planner=after=i;break;
		}
		for (unsigned i=0;i<count;++i) {
			if(progress[i].finished)continue;
			Car traffic[3];unsigned trafficCount=0;
			for(unsigned j=0;j<count;++j)if(i!=j && !progress[j].finished){
				auto other=before[j];other.distance=cars[i].distance+RaceCore::Wrap(other.distance-cars[i].distance+track.length*.5f,track.length)-track.length*.5f;
				traffic[trafficCount++]=other;
			}
			auto envelope=ResolveSteeringEnvelope(std::fabs(cars[i].speed),.66f,.78f,8,25,.16f);
			cars[i].steerLock=SpeedSensitiveSteeringLimit(std::fabs(cars[i].speed),cars[i].wheelbase/70,envelope.lateralG,24,1.5f)*RaceCore::kPi/180;
			auto access=Access(world);access.time=time;access.plan=planner==i;
			access.priority=!leases[i].owner || leases[i].owner==cars[i].id;
			for(unsigned j=0;j<count;++j)if(cars[j].id==leases[i].owner)
				access.yieldBack=Nav::NeedsRoom(navigation[j]) && Nav::YieldBack(cars[i],cars[j]);
			commands[i]=Nav::Drive(track,navigation[i],drivers[i],cars[i],traffic,trafficCount,dt,access);
		}
		for(unsigned i=0;i<count;++i){
			if(progress[i].finished)continue;
			auto cmd=commands[i];auto& state=physical[i];auto& car=cars[i];
			FrameInput input;input.dt=dt;input.integrate=input.drivetrain=input.engineOn=true;SetSupport(input,parameters,1.1f);
			rack[i]+=RaceCore::Clamp(-cmd.steer*car.steerLock-rack[i],-.75f*dt,.75f*dt);
			input.steering=rack[i];input.throttle=cmd.throttle+cmd.reverse;input.driveDirection=cmd.reverse>0?-1:cmd.throttle>0?1:0;
			input.positivePowerAllowed=input.throttle>0;input.brake=cmd.brake;
			input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
			assert(StepFrame(state,parameters,input));
			car.p={state.positionX*70,state.positionY*70,car.p.z};car.speed=state.forward;car.heading=RaceCore::Angle(RaceCore::kPi/2-state.heading);
			car.rack=-rack[i];car.slip=car.speed>2 ? -std::atan2(state.left,state.forward) : 0;
			//driving into the fixed obstacle is a navigation failure, being shoved into it by a neighbour is not
			if(obstacle){float gap=BodyGap(car,world.objects[0]);
				if(gap<-8 && gap<BodyGap(before[i],world.objects[0])-.5f && cmd.throttle>.3f && before[i].speed>1.5f){printf("physics scenery contact %.1f car %u gap %.1f speed %.2f room %.0f mode %u lane %.0f actual %.0f deviation %.1f steer %.2f rack %.2f\n",time,i,gap,car.speed,navigation[i].room,(unsigned)navigation[i].mode,navigation[i].path.lane,car.lateral,navigation[i].deviation,cmd.steer,rack[i]);fflush(stdout);assert(false);}
			}
		}
		for(unsigned pass=0;pass<3;++pass){
			for(unsigned i=0;i<count;++i)for(unsigned j=i+1;j<count;++j)
				if(!progress[i].finished && !progress[j].finished)Separate(cars[i],cars[j],physical[i],&physical[j]);
			if(obstacle)for(unsigned i=0;i<count;++i)if(!progress[i].finished)Separate(cars[i],world.objects[0],physical[i],nullptr);
		}
		for (unsigned i=0;i<count;++i) {
			if(progress[i].finished)continue;
			auto& car=cars[i];
			auto at=Project(track,car.p,car.distance);car.distance=progress[i].distance=at.distance;car.lateral=at.lateral;car.p.z=at.p.z;
			if(car.distance>furthest[i]+70){furthest[i]=car.distance;lastProgress[i]=time;}
			longestWait=(std::max)(longestWait,time-lastProgress[i]);
			stationary[i]=Distance(car.p,before[i].p)<dt*10 ? stationary[i]+dt : 0;
			longestStationary=(std::max)(longestStationary,stationary[i]);
			if(std::fabs(car.lateral)+car.halfWidth>track.halfWidth)offRoad+=dt;
			if (!pileup && Advance(track,progress[i],before[i].p,car.p,laps,time,dt) && progress[i].finished)++finished;
		}
		if (pileup) {
			finished = 0;
			for (unsigned i = 0; i < count; ++i)
				if (cars[i].distance >= IvanpahPileup::distance[i] + 1000) ++finished;
		}
	}
	printf("physical Ivanpah dt %.2f cars %u obstacle %u finished %u time %.1f longest recovery %.1f stationary %.1f offroad %.1f\n",dt,count,obstacle,finished,time,longestWait,longestStationary,offRoad);
	if(finished<count)for(unsigned i=0;i<count;++i)printf("car %u station %.0f lateral %.0f speed %.2f mode %u room %.0f lap %u gate %u\n",i,cars[i].distance,cars[i].lateral,cars[i].speed,(unsigned)navigation[i].mode,navigation[i].room,progress[i].laps,progress[i].next);
	//backtracking and queued waiting are diagnostics; every car must finish within the fixed time limit.
	fflush(stdout);assert(finished==count);
}
int main(int argc,char** argv)
{
	assert(argc==3);Parameters parameters;bool found=false;
	for(const auto& profile:ReadProfiles(argv[2]))if(profile.section=="Vehicle1"){parameters=BuildParameters(profile);found=true;}
	assert(found);FILE* file=std::fopen(argv[1],"r");assert(file);char line[512];unsigned count=0;
	while(std::fgets(line,sizeof line,file)){
		if(std::sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3)continue;
		if(!std::strncmp(line,"point ",6)){auto& p=track.points[track.count++];assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);}
		if(!std::strncmp(line,"gate ",5)){auto& g=track.gates[track.gateCount++];assert(std::sscanf(line+5,"%f %f %f %f %f %f %f",&g.distance,&g.p.x,&g.p.y,&g.p.z,&g.forward.x,&g.forward.y,&g.halfWidth)==7);}
	}
	std::fclose(file);assert(count==track.count);BuildLine(track);
	assert(track.halfWidth == 316);
	if (!std::getenv("SEED") || !std::atoi(std::getenv("SEED"))) {
		std::printf("production pile-up half-width %.0f\n", track.halfWidth);
		for (float dt : {.02f, .1f}) Circuit(parameters, dt, 3, false, true);
	}
	for(float dt:{.02f,.1f})for(unsigned cars:{1u,4u})for(bool obstacle:{false,true})Circuit(parameters,dt,cars,obstacle);
}
