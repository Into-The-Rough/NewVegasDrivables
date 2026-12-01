//offline steeplechase planner: takeoff lead, one fire per pass, refusal hop, cars untouched
#include "dynamics/RaceCore.h"
#include <cstdio>
using namespace RaceCore;

static int s_failures=0;
static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n",ok ? "PASS" : "FAIL",what);
	if (!ok) ++s_failures;
}
static Track track;
static Car Mount(float distance, float lateral, float speed)
{
	Car car; car.id=7; car.present=true; car.racing=true;
	car.cycle=car.mount=true; car.allowDraft=car.allowContact=false;
	car.halfWidth=30; car.halfLength=80; car.wheelbase=120; car.braking=4; car.steerLock=.42f;
	car.topSpeed=507.2f/kUnits; car.canterSpeed=260/kUnits; car.gallopSpeed=420/kUnits;
	car.distance=distance; car.lateral=lateral; car.speed=speed;
	auto at=At(track,distance); car.p=at.p+Point{at.forward.y,-at.forward.x,0}*lateral;
	car.heading=std::atan2(at.forward.x,at.forward.y);
	return car;
}
static void Place(Car& car, float distance)
{
	car.distance=distance;
	auto at=At(track,distance); car.p=at.p+Point{at.forward.y,-at.forward.x,0}*car.lateral;
	car.heading=std::atan2(at.forward.x,at.forward.y);
}
static float Ahead(const Car& car) { return Wrap(track.jumps[0].distance-car.distance,track.length); }
struct Pass { unsigned fires=0; float fireAhead=-1, minPace=1e9f, maxPace=0, laneMin=1e9f, laneMax=-1e9f; bool brakeOnCommit=false; };
static Pass Run(Car car, Driver& driver, float from, float to, float dt)
{
	Pass pass;
	for (float d=from;d<to;d+=car.speed*kUnits*dt) {
		Place(car,d);
		Command cmd=Drive(track,driver,car,nullptr,dt,0);
		if (cmd.jump) { ++pass.fires; pass.fireAhead=Ahead(car); }
		if (driver.jump.approach && !driver.jump.commit) {
			pass.minPace=(std::min)(pass.minPace,cmd.pace); pass.maxPace=(std::max)(pass.maxPace,cmd.pace);
			pass.laneMin=(std::min)(pass.laneMin,driver.laneTarget); pass.laneMax=(std::max)(pass.laneMax,driver.laneTarget);
		}
		if (driver.jump.commit && cmd.brake>0) pass.brakeOnCommit=true;
	}
	return pass;
}

int main()
{
	track.count=4; track.length=400000; track.halfWidth=420;
	track.points[0]={0,0,0}; track.points[1]={100000,0,0};
	track.points[2]={100000,100000,0}; track.points[3]={0,100000,0};
	Jump fence; fence.distance=50000; fence.lateral=0; fence.halfWidth=483; fence.height=42;
	Check(ValidJump(track,fence),"fence validates");
	Jump bad=fence; bad.distance=track.length;
	Check(!ValidJump(track,bad),"fence at the track length is rejected");
	bad=fence; bad.halfWidth=0;
	Check(!ValidJump(track,bad),"fence without width is rejected");
	track.jumps[track.jumpCount++]=fence;
	const float top=507.2f/kUnits;
	struct Case { float speed, launch; const char* gait; } cases[]={{5,.567f,"canter"},{7,.4f,"gallop"},{9,.4f,"gallop"}};
	for (const Case& c:cases) {
		Driver driver; driver.personality={.5f,.5f,1,.5f};
		Pass pass=Run(Mount(40000,150,c.speed),driver,40000,52000,.02f);
		float lead=c.speed*kUnits*(c.launch+.46f);
		char what[160];
		std::snprintf(what,sizeof what,"%.0f m/s %s fires once at %.0f for lead %.0f",c.speed,c.gait,pass.fireAhead,lead);
		Check(pass.fires==1 && pass.fireAhead>=lead-60 && pass.fireAhead<=lead+60,what);
		std::snprintf(what,sizeof what,"%.0f m/s planner records lead %.0f launch %.3f",c.speed,driver.jump.lead,driver.jump.launchTime);
		Check(std::fabs(driver.jump.lead-lead)<1 && std::fabs(driver.jump.launchTime-c.launch)<1e-4f,what);
		std::snprintf(what,sizeof what,"%.0f m/s approach pace floor %.2f holds the canter",c.speed,pass.minPace);
		Check(pass.minPace>=top*.6f-1e-3f,what);
		std::snprintf(what,sizeof what,"approach lane frozen at the entry lateral (%.0f..%.0f)",pass.laneMin,pass.laneMax);
		Check(pass.laneMin==150 && pass.laneMax==150,what);
		Check(!pass.brakeOnCommit,"no brake once committed to the rail");
	}
	for (float dt : { .016f, .033f, .1f }) {
		Driver driver; driver.personality={.5f,.5f,1,.5f};
		Car car=Mount(40000,0,8.7f);
		car.topSpeed=608.64f/kUnits;
		car.jumpApexSeconds=5.0f/9.81f;
		Pass pass=Run(car,driver,40000,52000,dt);
		float lead=car.speed*kUnits*(.4f+5.0f/9.81f);
		Check(pass.fires==1 && pass.fireAhead<=lead && pass.fireAhead>=lead-car.speed*kUnits*dt-1,
			"faster gallop and stronger jump keep the takeoff aimed at the fence apex");
		Check(!pass.brakeOnCommit,"faster gallop keeps the committed jump free of braking");
	}

	{
		//a narrow fence pulls the entry lateral inside its span, wider than the road it leaves it alone
		Track narrow=track; narrow.jumps[0].halfWidth=200;
		Driver driver; driver.personality={.5f,.5f,1,.5f};
		Car car=Mount(40000,240,7); Pass pass;
		for (float d=40000;d<52000;d+=7*kUnits*.02f) {
			Place(car,d);
			Command cmd=Drive(narrow,driver,car,nullptr,.02f,0);
			pass.fires+=cmd.jump;
			if (driver.jump.approach) { pass.laneMin=(std::min)(pass.laneMin,driver.laneTarget); pass.laneMax=(std::max)(pass.laneMax,driver.laneTarget); }
		}
		char what[160];
		std::snprintf(what,sizeof what,"entry lateral clamped inside the rail span (%.0f..%.0f)",pass.laneMin,pass.laneMax);
		Check(pass.fires==1 && pass.laneMin==150 && pass.laneMax==150,what);
	}
	{
		Driver driver; driver.personality={.5f,.5f,1,.5f};
		Pass lap=Run(Mount(40000,0,9),driver,40000,40000+track.length+20000,.1f);
		Check(lap.fires==2,"one fire per pass over a lap and a bit");
	}
	{
		Driver driver; driver.personality={.5f,.5f,0,.5f};
		Pass pass=Run(Mount(40000,0,7),driver,40000,52000,.02f);
		float lead=7*kUnits*.86f, slack=.15f*7*kUnits+7*kUnits*.02f;
		char what[160];
		std::snprintf(what,sizeof what,"skill 0 error %.3fs fires at %.0f within %.0f of %.0f",driver.jump.error,pass.fireAhead,slack,lead);
		Check(std::fabs(driver.jump.error)<=.15f && pass.fires==1 && std::fabs(pass.fireAhead-lead)<=slack+1,what);
		Driver again; again.personality=driver.personality;
		Run(Mount(40000,0,7),again,40000,52000,.02f);
		Check(again.jump.error==driver.jump.error,"the timing error is deterministic per driver");
	}
	{
		Car car=Mount(40000,0,1.8f); car.refuse=true;
		Driver driver; driver.personality={.5f,.5f,1,.5f};
		Pass pass=Run(car,driver,49000,50500,.02f);
		char what[160];
		std::snprintf(what,sizeof what,"refusing walk hops at %.0f from the rail",pass.fireAhead);
		float hop=2*kUnits*kJumpApexSeconds+20;
		Check(pass.fires==1 && pass.fireAhead<=hop && pass.fireAhead>=hop-1.8f*kUnits*.02f-1,what);
		Check(pass.maxPace<=top*.25f+1e-3f && pass.maxPace>0,"refusing mount walks up to the rail");
	}
	{
		//a struck rail turns into a refusal, the standing hop re-arms in front of the beam
		Driver driver; driver.personality={.5f,.5f,1,.5f};
		Pass pass=Run(Mount(40000,0,7),driver,40000,49900,.02f);
		Check(pass.fires==1,"gallop takeoff fired before the strike");
		Car stopped=Mount(49950,0,0); stopped.refuse=true;
		unsigned fires=0;
		for (unsigned i=0;i<5;++i) { Command cmd=Drive(track,driver,stopped,nullptr,.02f,0); fires+=cmd.jump; }
		Check(fires==1,"a struck mount hops once more from the rail");
	}
	{
		Car cycle=Mount(40000,0,7); cycle.mount=false;
		Driver driver;
		Pass pass=Run(cycle,driver,40000,52000,.02f);
		Check(pass.fires==0 && driver.jump.index==~0u,"a bicycle never sees a jump command");
		Car car=Mount(40000,0,20); car.mount=car.cycle=false; car.allowContact=true; car.halfWidth=85; car.halfLength=200; car.wheelbase=210; car.topSpeed=30;
		Driver plain;
		pass=Run(car,plain,40000,52000,.02f);
		Check(pass.fires==0 && plain.jump.index==~0u,"a car never sees a jump command");
	}
	{
		Track bare=track; bare.jumpCount=0;
		Driver driver;
		Car car=Mount(40000,0,7);
		unsigned fires=0;
		for (float d=40000;d<52000;d+=7*kUnits*.02f) { Place(car,d); fires+=Drive(bare,driver,car,nullptr,.02f,0).jump; }
		Check(fires==0 && !driver.jump.approach,"a course without fences never approaches");
	}
	std::printf("%d failure%s\n",s_failures,s_failures==1 ? "" : "s");
	return s_failures ? 1 : 0;
}
