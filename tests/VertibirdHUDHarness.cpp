#include "../drivables/VertibirdHUDPolicy.h"
#include <cassert>
#include <cstring>
#include <limits>
using namespace VertibirdHUD;

static void Print(const View& v,const char* name,bool last)
{
	std::printf("{\"name\":\"%s\",\"speed\":\"%s\",\"height\":\"%s\",\"text\":[",name,v.speed,v.height);
	for(unsigned i=0;i<kTexts;++i)std::printf("%s\"%s\"",i?",":"",v.text[i]);
	std::printf("],\"value\":[");
	for(unsigned i=0;i<kValues;++i)std::printf("%s%.6f",i?",":"",v.value[i]);
	std::printf("]}%s\n",last?"":",");
}

int main(int argc,char**)
{
	Telemetry t;t.valid=true;t.engine=true;t.rotor=1;t.fuel=.75f;t.hull=.9f;
	t.gearKnown=true;t.height=120;t.hold=true;t.holdHeight=350;t.payloadFitted=true;
	auto hover=Present(t);
	assert(!strcmp(hover.speed,"  0")&&!strcmp(hover.height," 120"));
	assert(!strcmp(hover.text[kMode],"HOVER")&&!strcmp(hover.text[kStatus],"HEIGHT HOLD"));
	assert(strstr(hover.text[kTarget],"HOLD 350 m WORLD"));
	assert(!strcmp(hover.text[kPayload],"MSL READY")&&!strcmp(hover.text[kImpact],"HIT ---"));
	assert(hover.value[kDriftX]==0&&hover.value[kDriftY]==0);
	constexpr float knot=1852.0f/3600;
	t.vx=knot;t.vy=0;
	auto right=Present(t);
	assert(!strcmp(right.speed,"  1")&&right.value[kDriftX]>0&&right.value[kDriftY]==0);
	t.vx=0;t.vy=knot;
	assert(Present(t).value[kDriftY]<0&&Present(t).value[kDriftX]==0);
	t.heading=AircraftHUD::kPi*.5f;
	assert(Present(t).value[kDriftX]<0);
	t.vx=knot;t.vy=0;
	assert(Present(t).value[kDriftY]<0&&std::fabs(Present(t).value[kDriftX])<.001f);
	assert(AircraftHUD::Heading(0)==0&&AircraftHUD::Heading(AircraftHUD::kPi*.5f)==90);
	assert(AircraftHUD::Heading(-AircraftHUD::kPi*.5f)==270);
	t.vx=20;t.vy=30;t.climb=4;
	auto flight=Present(t);
	assert(!strcmp(flight.speed," 70"));
	assert(std::fabs(std::hypot(flight.value[kDriftX],flight.value[kDriftY])-43)<.001f);
	for(float h:{0.0f,1.5f,-1.5f,3.14f})for(float x:{-50.0f,0.0f,50.0f})for(float y:{-50.0f,0.0f,50.0f}) {
		t.vx=x;t.vy=y;t.heading=h;auto v=Present(t);
		assert(std::hypot(v.value[kDriftX],v.value[kDriftY])<=43.001f);
	}
	t.vx=.2f;t.vy=-.1f;t.climb=-.7f;t.height=6;t.gearDown=true;t.hold=false;t.heading=0;
	t.site=LandingFootprint::kSafe;
	auto landing=Present(t);
	assert(strstr(landing.text[kCue],"GENTLE TOUCHDOWN")&&landing.value[kCueG]>landing.value[kCueR]);
	t.vx=3;
	assert(strstr(Present(t).text[kCue],"REDUCE DRIFT"));
	t.vx=.2f;t.site=LandingFootprint::kEdge;
	auto edge=Present(t);
	assert(strstr(edge.text[kCue],"LANDING EDGE"));
	for(auto status:{LandingFootprint::kSlope,LandingFootprint::kUneven,LandingFootprint::kObstructed,LandingFootprint::kUnknown}) {
		t.site=status;auto v=Present(t);
		assert(!strstr(v.text[kCue],"CLEAR GROUND")&&v.value[kCueR]>v.value[kCueG]);
	}
	t.gearMoving=true;
	assert(strstr(Present(t).text[kCue],"GEAR TO LOCK")&&Present(t).value[kGearDown]==0);
	t.gearMoving=false;t.gearDown=false;
	assert(strstr(Present(t).text[kCue],"GEAR UP"));
	t.gearKnown=false;
	assert(strstr(Present(t).text[kCue],"GEAR UNKNOWN"));
	t.climb=-5;
	auto sink=Present(t);
	assert(strstr(sink.text[kCue],"SINK RATE"));
	t.gearKnown=true;t.gearDown=true;t.gearMode=VertibirdGear::kDown;
	assert(!strcmp(Present(t).text[kGearMode],"HOLD DOWN"));
	t.height=-1;t.climb=0;
	auto unknown=Present(t);
	assert(!strcmp(unknown.height,"----")&&strstr(unknown.text[kCue],"UNAVAILABLE"));
	t.height=120;t.locked=true;t.impactSeconds=3.23f;t.thermal="IR WHT";
	auto combat=Present(t);
	assert(!strcmp(combat.text[kPayload],"MSL LOCK")&&!strcmp(combat.text[kImpact],"HIT ~3.3s"));
	t.payload=VertibirdHardpoints::kRockets;
	assert(!strcmp(Present(t).text[kPayload],"RKT READY"));
	t.payload=VertibirdHardpoints::kNuke;t.cooldown=2.4f;
	assert(!strcmp(Present(t).text[kPayload],"NUKE 3s"));
	t.stores=3;assert(!strcmp(Present(t).text[kPayload],"NUKE x3 3s"));
	t.cooldown=0;assert(!strcmp(Present(t).text[kPayload],"NUKE x3 READY"));
	t.stores=140;assert(!strcmp(Present(t).text[kPayload],"NUKE x99 READY"));
	t.releaseMin=36;t.height=20;assert(!strcmp(Present(t).text[kPayload],"NUKE x99 LOW"));
	t.height=36;assert(!strcmp(Present(t).text[kPayload],"NUKE x99 READY"));
	t.height=-1;assert(!strcmp(Present(t).text[kPayload],"NUKE x99 READY"));
	t.payload=VertibirdHardpoints::kRockets;t.stores=-1;t.height=5;assert(!strcmp(Present(t).text[kPayload],"RKT READY"));
	t.payload=VertibirdHardpoints::kNuke;t.height=120;
	t.stores=0;assert(!strcmp(Present(t).text[kPayload],"NUKE EMPTY"));
	t.cooldown=2.4f;assert(!strcmp(Present(t).text[kPayload],"NUKE EMPTY"));
	t.refusal="AMMO";assert(!strcmp(Present(t).text[kPayload],"NUKE AMMO"));
	t.missileCamera=true;assert(!strcmp(Present(t).text[kThermal],"MISSILE CAM"));
	t.refusal="";t.payloadFitted=false;assert(!strcmp(Present(t).text[kPayload],"NUKE ---"));
	t.fuelOn=false;assert(!strcmp(Present(t).text[kFuelText],"OFF"));
	t.engine=false;t.grounded=true;t.rotor=0;
	assert(!strcmp(Present(t).text[kStatus],"ENGINE OFF"));
	t.starting=true;assert(strstr(Present(t).text[kCue],"SPOOLING"));
	t.valid=false;assert(!strcmp(Present(t).speed,"---")&&Present(t).value[kValid]==0);
	t.valid=true;t.vx=std::numeric_limits<float>::infinity();
	assert(Present(t).value[kValid]==0);
	t.vx=std::numeric_limits<float>::max();assert(Present(t).value[kValid]==0);
	t.vx=0;t.hold=true;t.holdHeight=std::numeric_limits<float>::quiet_NaN();
	assert(Present(t).value[kHold]==0);
	if(argc>1) {
		std::puts("[");Print(hover,"Height hold",false);Print(flight,"Forward flight",false);
		Print(landing,"Gentle landing",false);Print(edge,"Landing edge",false);
		Print(sink,"Excess descent",false);Print(combat,"Target locked",true);std::puts("]");
	}
	else std::puts("PASS Vertibird HUD: knots, measured drift, height hold, landing evidence, gear, stores and unavailable data");
}
