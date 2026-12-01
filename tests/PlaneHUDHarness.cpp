#include "../drivables/PlaneHUDPolicy.h"
#include <cassert>
#include <cstring>
#include <limits>
using namespace PlaneHUD;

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
	Telemetry t;t.valid=true;t.speed=40;t.height=125;t.heading=kPi*.5f;t.grounded=false;t.throttle=.8f;t.gear=0;
	auto normal=Present(t,.7f,.9f,true);
	assert(!strcmp(normal.speed," 78")&&!strcmp(normal.height," 125"));
	assert(std::fabs(AircraftHUD::Knots(1852.0f/3600)-1)<.00001f);
	assert(!strcmp(Present(t,.7f,.9f,true).text[kUnits],"KT"));
	assert(Heading(0)==90&&Heading(kPi*.5f)==0&&Heading(kPi)==270&&Heading(-kPi*.5f)==180);
	assert(Heading(kPi*10)==90);
	assert(!strcmp(normal.text[kPayload]," "));
	AircraftHUD::Stores bay;bay.payload=VertibirdHardpoints::kNuke;bay.fitted=true;bay.count=2;
	assert(!strcmp(Present(t,.7f,.9f,true,bay).text[kPayload],"NUKE x2 READY"));
	bay.cooldown=11.2f;assert(!strcmp(Present(t,.7f,.9f,true,bay).text[kPayload],"NUKE x2 12s"));
	bay.count=0;assert(!strcmp(Present(t,.7f,.9f,true,bay).text[kPayload],"NUKE EMPTY"));
	bay.refusal="AMMO";assert(!strcmp(Present(t,.7f,.9f,true,bay).text[kPayload],"NUKE AMMO"));
	bay.refusal="";bay.count=2;bay.cooldown=0;bay.low=true;
	assert(!strcmp(Present(t,.7f,.9f,true,bay).text[kPayload],"NUKE x2 LOW"));
	bay.count=0;assert(!strcmp(Present(t,.7f,.9f,true,bay).text[kPayload],"NUKE EMPTY"));
	bay.low=false;
	bay.refusal="";bay.cooldown=0;bay.count=3;
	t.cruise=true;t.holdHeight=300;t.holdHeading=kPi*.5f;
	auto cruise=Present(t,.7f,.9f,true,bay);
	assert(!strcmp(cruise.text[kPayload],"NUKE x3 READY"));
	assert(cruise.value[kCruise]==1&&strstr(cruise.text[kTarget],"WORLD HEIGHT 300 m"));
	assert(!strcmp(cruise.height," 125"));
	assert(!strcmp(cruise.text[kCue],"HOLDING HEIGHT AND DIRECTION"));
	t.holdHeight=std::numeric_limits<float>::quiet_NaN();
	assert(Present(t,.7f,.9f,true).value[kCruise]==0);
	t.holdHeight=300;
	t.cruise=false;t.nose=.2f;t.bank=.4f;t.climb=4;
	auto climb=Present(t,.7f,.9f,true);
	assert(climb.value[kHorizonY]>0&&climb.value[kBank]>.39f);
	for(float bank:{-3.14f,-.8f,0.0f,.8f,3.14f})for(float nose:{-1.5f,-.1f,0.0f,.1f,1.5f}) {
		t.bank=bank;t.nose=nose;
		auto view=Present(t,.7f,.9f,true);
		float radius2=view.value[kHorizonX]*view.value[kHorizonX]+view.value[kHorizonY]*view.value[kHorizonY]
			+view.value[kHorizonWidth]*view.value[kHorizonWidth]*.25f;
		assert(std::fabs(radius2-43*43)<.01f);
		assert(view.value[kHorizonWidth]>0&&std::isfinite(view.value[kBank]));
	}
	t.nose=0;t.bank=0;t.height=18;t.speed=32;t.gear=1;t.flaps=1;t.climb=-2;t.throttle=.35f;
	t.approach=PlaneArcade::kApproach;
	auto approach=Present(t,.4f,.9f,true);
	assert(!strcmp(approach.text[kCue],"STEADY APPROACH")&&approach.value[kCueG]>approach.value[kCueR]);
	t.approach=PlaneArcade::kFast;t.speed=46;t.climb=-5;
	auto fast=Present(t,.4f,.9f,true);
	assert(strstr(fast.text[kCue],"TOO FAST"));
	t.stalled=true;
	auto stall=Present(t,.1f,.1f,true);
	assert(strstr(stall.text[kCue],"LOWER THE NOSE")&&stall.value[kCueR]>stall.value[kCueG]);
	t.stalled=false;t.grounded=true;t.speed=6;t.height=2;t.climb=0;t.approach=PlaneArcade::kNone;
	t.takeoff=PlaneNavigation::kBlocked;t.run=70;t.needed=190;
	auto obstacle=Present(t,.4f,.9f,true);
	assert(strstr(obstacle.text[kCue],"OBSTACLE 70m")&&strstr(obstacle.text[kCue],"190m"));
	//a clear strip tells the pilot the speed to pull at, and says when it has arrived
	t.takeoff=PlaneNavigation::kClear;t.rotate=47;t.speed=10;
	auto waiting=Present(t,.4f,.9f,true);
	assert(strstr(waiting.text[kCue],"CLEAR 70m")&&strstr(waiting.text[kCue],"NEEDS 91 KT"));
	//holding the nose command has to show on screen, because nothing else moves below flying speed
	t.pull=.6f;
	assert(strstr(Present(t,.4f,.9f,true).text[kTarget],"PULLING BACK 60%"));
	t.pull=-.4f;
	assert(strstr(Present(t,.4f,.9f,true).text[kTarget],"PUSHING DOWN 40%"));
	t.pull=0;
	assert(strstr(Present(t,.4f,.9f,true).text[kTarget],"FLAPS"));
	t.speed=47;
	assert(strstr(Present(t,.4f,.9f,true).text[kCue],"PULL BACK NOW"));
	t.pull=.8f;
	assert(strstr(Present(t,.4f,.9f,true).text[kCue],"HOLD IT THERE"));
	t.pull=0;
	t.rotate=29;t.speed=10;
	assert(strstr(Present(t,.4f,.9f,true).text[kCue],"NEEDS 56 KT"));
	//an aircraft with no authored rotation speed keeps the distance readout
	t.rotate=0;
	assert(strstr(Present(t,.4f,.9f,true).text[kCue],"NEED ~190m"));
	t.rotate=47;t.speed=10;
	t.takeoff=PlaneNavigation::kUnknown;
	assert(strstr(Present(t,.4f,.9f,true).text[kCue],"UNKNOWN"));
	t.takeoff=PlaneNavigation::kPower;
	assert(strstr(Present(t,.4f,.9f,true).text[kCue],"REPAIR"));
	t.grounded=false;t.height=-1;t.speed=40;t.gear=0;t.flaps=0;
	auto unknown=Present(t,.4f,.9f,true);
	assert(!strcmp(unknown.height,"----")&&strstr(unknown.text[kCue],"UNAVAILABLE"));
	t.height=100;t.gear=.5f;
	assert(!strcmp(Present(t,.4f,.9f,true).text[kGear],"MOVING"));
	assert(Present(t,.4f,.9f,true).value[kGearMoving]==1);
	assert(!strcmp(Present(t,0,.9f,false).text[kFuelText],"OFF"));
	t.engine[1]=0;
	auto twinOut=Present(t,.4f,.9f,true);
	assert(strstr(twinOut.text[kCue],"1 ENGINE OUT / FIND SOMEWHERE TO LAND"));
	assert(twinOut.value[kEngineCount]==2&&twinOut.value[kEngine1]==1&&twinOut.value[kEngine2]==0);
	assert(twinOut.value[kEngine0]==0&&twinOut.value[kEngine3]==0);
	auto heavy=t;heavy.engines=4;heavy.engine[0]=1;heavy.engine[1]=1;heavy.engine[2]=0;heavy.engine[3]=1;
	auto oneOut=Present(heavy,.4f,.9f,true);
	assert(strstr(oneOut.text[kCue],"1 ENGINE OUT")&&!strstr(oneOut.text[kCue],"FIND SOMEWHERE"));
	assert(oneOut.value[kEngineCount]==4&&oneOut.value[kEngine2]==0&&oneOut.value[kEngine3]==1);
	heavy.engine[3]=0;
	assert(strstr(Present(heavy,.4f,.9f,true).text[kCue],"2 ENGINES OUT / FIND SOMEWHERE TO LAND"));
	t.engine[1]=0;
	t.valid=false;
	assert(Present(t,.4f,.9f,true).value[kValid]==0);
	t.valid=true;t.nose=std::numeric_limits<float>::quiet_NaN();
	auto invalid=Present(t,.4f,.9f,true);
	assert(!strcmp(invalid.speed,"---")&&invalid.value[kValid]==0);
	if(argc>1) {
		std::puts("[");
		Print(cruise,"Cruise hold",false);Print(climb,"Climbing turn",false);
		Print(approach,"Landing approach",false);Print(fast,"Approach too fast",false);
		Print(obstacle,"Takeoff obstruction",false);Print(unknown,"Unknown ground height",true);
		std::puts("]");
	}
	else std::puts("PASS plane HUD: units, heading, hold datum, attitude bounds, gear and evidence-based guidance");
}
