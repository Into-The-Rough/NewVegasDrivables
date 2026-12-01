#pragma once
#include "AircraftHUDPolicy.h"
#include "../dynamics/PlaneArcade.h"
#include "../dynamics/PlaneNavigation.h"
#include <cstdio>

namespace PlaneHUD
{
	using namespace PlaneDynamics;
	struct Telemetry {
		float speed=0, height=-1, heading=0, climb=0, nose=0, bank=0;
		float throttle=0, gear=1, flaps=0, engine[PlaneDynamics::kMaxEngines]={1,1,1,1};
		unsigned engines=2;
		float holdHeight=0, holdHeading=0, run=0, needed=0;
		float rotate=0;	//m/s where the nose comes up, 0 hides the cue
		float pull=0;	//held nose-angle command, -1 pushed fully down, +1 pulled fully back
		PlaneArcade::Cue approach=PlaneArcade::kNone;
		PlaneNavigation::Clearance takeoff=PlaneNavigation::kChecking;
		bool valid=false, grounded=true, cruise=false, stalled=false;
	};
	enum Text { kMode, kTarget, kUnits, kClimb, kGear, kPowerText, kFuelText, kHullText, kCue, kPayload, kTexts };
	enum Value { kBank, kHorizonX, kHorizonY, kHorizonWidth, kPower, kFuel, kHull,
		kCruise, kGearDown, kGearMoving, kCueR, kCueG, kCueB,
		kEngine0, kEngine1, kEngine2, kEngine3, kEngineCount, kValid, kValues };
	struct View {
		char text[kTexts][80]={};
		char speed[4]="---", height[5]="----";
		float value[kValues]={};
	};
	inline int Heading(float radians) {
		return (int)std::lround(std::fmod(450-std::remainder(radians,2*kPi)*180/kPi,360))%360;
	}
	inline void Tone(View& view,unsigned tone) {
		const float colors[][3]={{190,181,157},{137,211,153},{255,196,96},{255,112,89}};
		for(unsigned i=0;i<3;++i)view.value[kCueR+i]=colors[tone][i];
	}
	inline View Present(const Telemetry& t,float fuel,float hull,bool fuelOn,
		const AircraftHUD::Stores& stores=AircraftHUD::Stores())
	{
		using namespace PlaneArcade;
		using namespace PlaneNavigation;
		View v;
		std::snprintf(v.text[kUnits],80,"KT");
		if(stores.fitted)AircraftHUD::PayloadReadout(v.text[kPayload],stores);
		else std::snprintf(v.text[kPayload],80," ");
		Tone(v,0);
		unsigned count=t.engines<1?1:t.engines>PlaneDynamics::kMaxEngines?PlaneDynamics::kMaxEngines:t.engines;
		bool valid=t.valid&&std::isfinite(t.speed)&&std::isfinite(t.height)&&std::isfinite(t.heading)
			&&std::isfinite(t.climb)&&std::isfinite(t.nose)&&std::isfinite(t.bank)
			&&std::isfinite(t.throttle)&&std::isfinite(t.gear)&&std::isfinite(t.flaps)
			&&(!t.cruise||(std::isfinite(t.holdHeight)&&std::isfinite(t.holdHeading)));
		for (unsigned i=0;i<count;++i) valid=valid&&std::isfinite(t.engine[i]);
		if (!valid) {
			std::snprintf(v.text[kMode],80,"FLIGHT INSTRUMENTS");
			std::snprintf(v.text[kCue],80,"WAITING FOR FLIGHT DATA");
			return v;
		}
		v.value[kValid]=1;
		float bank=std::remainder(t.bank,2*kPi);
		float offset=Clamp(t.nose*180/kPi,-30,30)*.9f;
		//the horizon moves opposite the aircraft; endpoints stay inside the 43px dial
		v.value[kBank]=bank;
		v.value[kHorizonX]=std::sin(bank)*offset;
		v.value[kHorizonY]=std::cos(bank)*offset;
		v.value[kHorizonWidth]=2*std::sqrt(43*43-offset*offset);
		v.value[kPower]=Clamp(t.throttle,0,1);
		v.value[kFuel]=fuelOn&&std::isfinite(fuel)?Clamp(fuel,0,1):0;
		v.value[kHull]=std::isfinite(hull)?Clamp(hull,0,1):0;
		v.value[kCruise]=t.cruise?1.0f:0;
		v.value[kGearDown]=t.gear>=.99f?1.0f:0;
		v.value[kGearMoving]=t.gear>.01f&&t.gear<.99f?1.0f:0;
		//two engines sit in the inner pair of bars so both airframes read left to right
		unsigned slot=count>=PlaneDynamics::kMaxEngines?0:1;
		unsigned lost=0;
		for (unsigned i=0;i<count;++i) {
			v.value[kEngine0+slot+i]=Clamp(t.engine[i],0,1);
			if (t.engine[i]<=0) ++lost;
		}
		v.value[kEngineCount]=(float)count;
		int speed=(int)std::lround(Clamp(AircraftHUD::Knots(t.speed),0,999));
		std::snprintf(v.speed,sizeof(v.speed),"%3d",speed);
		if (t.height>=0) std::snprintf(v.height,sizeof(v.height),"%4d",(int)std::lround(Clamp(t.height,0,9999)));
		std::snprintf(v.text[kMode],80,"%s",t.grounded?"ON THE GROUND":t.stalled?"STALL WARNING"
			:t.approach!=kNone&&t.approach!=kBrake?"LANDING APPROACH":"IN FLIGHT");
		if (t.cruise&&std::isfinite(t.holdHeight)&&std::isfinite(t.holdHeading))
			std::snprintf(v.text[kTarget],80,"HOLD %03d  /  WORLD HEIGHT %.0f m",Heading(t.holdHeading),Clamp(t.holdHeight,-9999,99999));
		//the nose angle is a held setting, not a sprung stick, so the ground roll shows it
		else if (t.grounded&&std::isfinite(t.pull)&&std::fabs(t.pull)>.05f)
			std::snprintf(v.text[kTarget],80,"HEADING %03d  /  %s %d%%",Heading(t.heading),
				t.pull>0?"PULLING BACK":"PUSHING DOWN",(int)std::lround(Clamp(std::fabs(t.pull),0,1)*100));
		else std::snprintf(v.text[kTarget],80,"HEADING %03d  /  FLAPS %s",Heading(t.heading),t.flaps>.9f?"DOWN":t.flaps<.1f?"UP":"MOVING");
		std::snprintf(v.text[kClimb],80,"%+.1f m/s",Clamp(t.climb,-99.9f,99.9f));
		std::snprintf(v.text[kGear],80,"%s",t.gear>=.99f?"DOWN":t.gear<=.01f?"UP":"MOVING");
		std::snprintf(v.text[kPowerText],80,"%.0f%%",v.value[kPower]*100);
		if (fuelOn) std::snprintf(v.text[kFuelText],80,"%.0f%%",v.value[kFuel]*100);
		else std::snprintf(v.text[kFuelText],80,"OFF");
		std::snprintf(v.text[kHullText],80,"%.0f%%",v.value[kHull]*100);
		unsigned tone=0;
		if (t.stalled) { std::snprintf(v.text[kCue],80,"LOWER THE NOSE / BUILD SPEED");tone=3; }
		else if (lost) {
			const char* plural=lost>1?"S":"";
			if (lost*2>=count) { std::snprintf(v.text[kCue],80,"%u ENGINE%s OUT / FIND SOMEWHERE TO LAND",lost,plural);tone=3; }
			else { std::snprintf(v.text[kCue],80,"%u ENGINE%s OUT",lost,plural);tone=2; }
		}
		else if (!t.grounded&&t.approach!=kNone) {
			std::snprintf(v.text[kCue],80,"%s",Label(t.approach));
			tone=t.approach==kApproach||t.approach==kFlare?1:t.approach==kSink?3:2;
		}
		else if (t.grounded) {
			int run=std::isfinite(t.run)?(int)Clamp(t.run,0,9999):0;
			int needed=std::isfinite(t.needed)?(int)std::ceil(Clamp(t.needed,0,9999)/5)*5:0;
			int rotate=std::isfinite(t.rotate)?(int)std::lround(Clamp(AircraftHUD::Knots(t.rotate),0,999)):0;
			if (t.takeoff==kChecking) std::snprintf(v.text[kCue],80,"TAKEOFF / CHECKING THE GROUND AHEAD");
			else if (t.takeoff==PlaneNavigation::kPower) { std::snprintf(v.text[kCue],80,"TAKEOFF / REPAIR PLANE FIRST");tone=2; }
			else if (t.takeoff==kClear&&rotate>0) {
				//on a clear strip the number the pilot still needs is the speed to pull at
				//no point telling a pilot to pull back while they already are
				bool pulling=std::isfinite(t.pull)&&t.pull>.2f;
				if (t.speed<t.rotate) std::snprintf(v.text[kCue],80,"CLEAR %dm / NEEDS %d KT",run,rotate);
				else if (pulling) std::snprintf(v.text[kCue],80,"CLEAR %dm / HOLD IT THERE",run);
				else std::snprintf(v.text[kCue],80,"CLEAR %dm / PULL BACK NOW",run);
				tone=1;
			}
			else {
				const char* label=t.takeoff==kClear?"CLEAR":t.takeoff==kBlocked?"OBSTACLE"
					:t.takeoff==kRough?"ROUGH":t.takeoff==kUnknown?"UNKNOWN":"SHORT RUN";
				std::snprintf(v.text[kCue],80,"%s %dm / NEED ~%dm TO TAKE OFF",label,run,needed);
				tone=t.takeoff==kClear?1:2;
			}
		}
		else if (t.height<0) { std::snprintf(v.text[kCue],80,"GROUND HEIGHT UNAVAILABLE");tone=2; }
		else if (fuelOn&&v.value[kFuel]<.15f) { std::snprintf(v.text[kCue],80,"LOW FUEL / FIND SOMEWHERE TO LAND");tone=2; }
		else if (v.value[kHull]<.3f) { std::snprintf(v.text[kCue],80,"AIRFRAME DAMAGED");tone=2; }
		else std::snprintf(v.text[kCue],80,"%s",t.cruise?"HOLDING HEIGHT AND DIRECTION":"MANUAL CONTROL");
		Tone(v,tone);
		return v;
	}
}
