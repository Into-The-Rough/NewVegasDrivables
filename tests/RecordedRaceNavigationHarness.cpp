#define main NavigationMain
#include "tests/CarNavigationHarness.cpp"
#undef main
#include <cstring>
static void RecordedRearTraffic()
{
	//boone's three logged false stops; retain the observed sweep room and current car poses.
	struct Snapshot {Point own,other;float distance,behind,speed,theirSpeed,lateral,theirLateral,heading,theirHeading,lane,room;};
	const Snapshot samples[]={
		{{7262.8f,15594.9f,675.9f},{9947.4f,15221.2f,429.1f},76365,72969,7.19f,18.65f,148.9f,4.4f,3.250f,5.558f,0,1955},
		{{7222.2f,14801.3f,745.2f},{10261,14862.7f,393.4f},77131,72493,3.24f,18.51f,-34.7f,5.9f,3.058f,5.586f,-162,939},
		{{7236.8f,14228.7f,794.8f},{10698.3f,14321.9f,343.5f},77698,71799,3.47f,18.09f,-150.2f,1,3.250f,5.611f,-162,1362}
	};
	World world; auto access=Access(world); access.query=ClearWorld; access.plan=false;
	for (const auto& s:samples) {
		Car car=Place(s.distance,s.lateral),other=Place(s.behind,s.theirLateral,2);
		car.p=s.own; other.p=s.other; car.heading=s.heading; other.heading=s.theirHeading;
		car.speed=s.speed; other.speed=s.theirSpeed;
		for(auto p:{&car,&other}) {p->halfWidth=65.5f;p->halfLength=85.9f;p->wheelbase=92;p->braking=5;p->cornerAcceleration=12.9f;p->topSpeed=25;}
		Nav::State state; state.observed=state.valid=true; state.previous=state.anchor=car.p;
		state.path=Nav::Build(track,car,s.lane,4595); state.hit={s.room,2,PathStop::Vehicle,true};
		state.checkedAt=0; state.nextPlan=1;
		Driver driver; driver.personality=RaceContactPolicy::Competitor({});
		auto cmd=Nav::Drive(track,state,driver,car,&other,1,.02f,access);
		assert(driver.pathStop==PathStop::Vehicle && !Nav::Following(&other,1,2,car));
		assert(Nav::LeadGap(&other,1,2,car)<0 && Nav::LeadSpeed(&other,1,2,car)<0);
		assert(state.target>s.speed+1 && cmd.throttle>.95f && !cmd.brake);
	}
	puts("PASS recorded Boone rear-traffic stops at 92.86, 96.10 and 99.32 seconds now request acceleration");
}
int main()
{
 FILE* file=std::fopen("mod/config/drivables/races/repconn_arena.txt","r");assert(file);
 char line[512];unsigned count=0;
 while(std::fgets(line,sizeof line,file)) {
  if(std::sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3)continue;
  if(!std::strncmp(line,"point ",6)){auto& p=track.points[track.count++];assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);}
 }
 std::fclose(file);assert(count==track.count);BuildLine(track);
 RecordedRearTraffic();
}
