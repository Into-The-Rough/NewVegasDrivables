#pragma once
#include "AircraftHUDPolicy.h"
#include "../dynamics/LandingFootprint.h"
#include "../dynamics/VertibirdHardpoints.h"
#include <algorithm>
#include <cstdio>

namespace VertibirdHUD
{
	using AircraftHUD::Clamp;
	struct Telemetry {
		float vx=0, vy=0, climb=0, heading=0, height=-1, holdHeight=0, rotor=0;
		float fuel=0, hull=0, cooldown=0, impactSeconds=-1;
		int stores=-1;	//inventory rounds for the payload, -1 when it feeds itself
		float releaseMin=0;	//metres of ground height a gravity drop needs
		bool valid=false, grounded=false, engine=false, starting=false, hold=false, blocked=false;
		bool gearKnown=false, gearDown=false, gearMoving=false, fuelOn=true;
		bool payloadFitted=false, locked=false, missileCamera=false;
		bool hardpoints=true, thermalSight=true;	//a craft without them shows neither readout
		VertibirdGear::Mode gearMode=VertibirdGear::kAuto;
		LandingFootprint::Status site=LandingFootprint::kUnknown;
		VertibirdHardpoints::Payload payload=VertibirdHardpoints::kGuided;
		const char* thermal="IR OFF";
		const char* refusal="";
	};
	enum Text { kMode,kTarget,kStatus,kClimb,kGear,kGearMode,kRotorText,kFuelText,kHullText,kPayload,kImpact,kThermal,kCue,kTexts };
	enum Value { kDriftX,kDriftY,kRotor,kFuel,kHull,kHold,kGearDown,kGearMoving,kCueR,kCueG,kCueB,kValid,kValues };
	struct View {
		char text[kTexts][80]={};
		char speed[4]="---", height[5]="----";
		float value[kValues]={};
	};
	inline bool Valid(const Telemetry& t) {
		return t.valid&&std::isfinite(t.vx)&&std::isfinite(t.vy)&&std::isfinite(t.climb)
			&&std::fabs(t.vx)<10000&&std::fabs(t.vy)<10000
			&&std::isfinite(t.heading)&&std::isfinite(t.height)&&(!t.hold||std::isfinite(t.holdHeight));
	}
	inline void Cue(View& v,const char* message,unsigned tone=0) {
		const float colors[][3]={{190,181,157},{137,211,153},{255,196,96},{255,112,89}};
		std::snprintf(v.text[kCue],80,"%s",message);
		for(unsigned i=0;i<3;++i)v.value[kCueR+i]=colors[tone][i];
	}
	inline View Present(const Telemetry& t)
	{
		View v;
		v.value[kRotor]=std::isfinite(t.rotor)?Clamp(t.rotor,0,1):0;
		v.value[kFuel]=t.fuelOn&&std::isfinite(t.fuel)?Clamp(t.fuel,0,1):0;
		v.value[kHull]=std::isfinite(t.hull)?Clamp(t.hull,0,1):0;
		v.value[kGearDown]=t.gearKnown&&t.gearDown&&!t.gearMoving?1.0f:0;
		v.value[kGearMoving]=t.gearKnown&&t.gearMoving?1.0f:0;
		std::snprintf(v.text[kGear],80,"%s",!t.gearKnown?"---":t.gearMoving?"MOVING":t.gearDown?"DOWN":"UP");
		std::snprintf(v.text[kGearMode],80,"%s",!t.gearKnown?"GEAR ---":t.gearMode==VertibirdGear::kAuto?"GEAR AUTO":t.gearMode==VertibirdGear::kDown?"HOLD DOWN":"HOLD UP");
		std::snprintf(v.text[kRotorText],80,"%.0f%%",v.value[kRotor]*100);
		if(t.fuelOn)std::snprintf(v.text[kFuelText],80,"%.0f%%",v.value[kFuel]*100);
		else std::snprintf(v.text[kFuelText],80,"OFF");
		std::snprintf(v.text[kHullText],80,"%.0f%%",v.value[kHull]*100);
		AircraftHUD::Stores stores;
		stores.payload=t.payload;stores.fitted=t.payloadFitted;stores.locked=t.locked;
		stores.count=t.stores;stores.cooldown=t.cooldown;stores.refusal=t.refusal;
		stores.low=VertibirdHardpoints::ReleaseTooLow(t.payload,t.height,t.releaseMin);
		AircraftHUD::PayloadReadout(v.text[kPayload],stores);
		if(std::isfinite(t.impactSeconds)&&t.impactSeconds>=0)
			std::snprintf(v.text[kImpact],80,"HIT ~%.1fs",std::ceil(Clamp(t.impactSeconds,0,99.9f)*10)/10);
		else std::snprintf(v.text[kImpact],80,"HIT ---");
		std::snprintf(v.text[kThermal],80,"%.12s",t.missileCamera?"MISSILE CAM":t.thermal?t.thermal:"IR OFF");
		if(!t.hardpoints){v.text[kPayload][0]=0;v.text[kImpact][0]=0;}
		if(!t.thermalSight&&!t.missileCamera)v.text[kThermal][0]=0;
		if(!Valid(t)) {
			std::snprintf(v.text[kMode],80,"VERTIBIRD");
			std::snprintf(v.text[kStatus],80,"STANDBY");
			std::snprintf(v.text[kClimb],80,"--- m/s");
			Cue(v,"WAITING FOR FLIGHT DATA");return v;
		}
		v.value[kValid]=1;
		float speed=std::hypot(t.vx,t.vy);
		std::snprintf(v.speed,sizeof(v.speed),"%3d",(int)std::lround(Clamp(AircraftHUD::Knots(speed),0,999)));
		if(t.height>=0)std::snprintf(v.height,sizeof(v.height),"%4d",(int)std::lround(Clamp(t.height,0,9999)));
		float forward=std::sin(t.heading)*t.vx+std::cos(t.heading)*t.vy;
		float right=std::cos(t.heading)*t.vx-std::sin(t.heading)*t.vy;
		//five knots reaches the outer ring; faster motion stays on the rim, retaining direction
		float scale=43/(std::max)(5.0f,AircraftHUD::Knots(speed));
		v.value[kDriftX]=AircraftHUD::Knots(right)*scale;
		v.value[kDriftY]=-AircraftHUD::Knots(forward)*scale;
		v.value[kHold]=t.hold?1.0f:0;
		bool approach=!t.grounded&&t.height>=0&&t.height<20&&t.climb<.5f;
		std::snprintf(v.text[kMode],80,"%s",t.grounded?"ON THE GROUND":approach?"LANDING APPROACH":speed<1?"HOVER":"IN FLIGHT");
		std::snprintf(v.text[kStatus],80,"%s",!t.engine?t.starting?"STARTING":"ENGINE OFF":t.grounded?"ROTOR IDLE":t.hold?"HEIGHT HOLD":"MANUAL LIFT");
		if(t.hold)std::snprintf(v.text[kTarget],80,"HEADING %03d / HOLD %.0f m WORLD",AircraftHUD::Heading(t.heading),Clamp(t.holdHeight,-9999,99999));
		else std::snprintf(v.text[kTarget],80,"HEADING %03d / VERTICAL FLIGHT",AircraftHUD::Heading(t.heading));
		std::snprintf(v.text[kClimb],80,"%+.1f m/s",Clamp(t.climb,-99.9f,99.9f));
		if(!t.engine)Cue(v,t.starting?"ENGINE STARTING / ROTORS SPOOLING":"ENGINE OFF / ROTORS COASTING",t.grounded?0:2);
		else if(v.value[kHull]<.2f)Cue(v,"CRITICAL DAMAGE / LOSING LIFT",3);
		else if(approach&&t.climb<-3)Cue(v,"SINK RATE / EASE THE DESCENT",3);
		else if(t.blocked)Cue(v,"FLIGHT PATH OBSTRUCTED",2);
		else if(approach) {
			if(!t.gearKnown)Cue(v,"LANDING GEAR UNKNOWN",2);
			else if(t.gearMoving)Cue(v,"WAIT FOR THE GEAR TO LOCK",2);
			else if(!t.gearDown)Cue(v,"GEAR UP / LOWER BEFORE LANDING",2);
			else if(t.site==LandingFootprint::kEdge)Cue(v,"LANDING EDGE / REPOSITION",2);
			else if(t.site==LandingFootprint::kSlope)Cue(v,"SLOPE TOO STEEP / REPOSITION",2);
			else if(t.site==LandingFootprint::kUneven)Cue(v,"UNEVEN GROUND / REPOSITION",2);
			else if(t.site==LandingFootprint::kObstructed)Cue(v,"LANDING AREA OBSTRUCTED",2);
			else if(t.site!=LandingFootprint::kSafe)Cue(v,"LANDING GROUND UNKNOWN",2);
			else if(speed>2)Cue(v,"REDUCE DRIFT BEFORE TOUCHDOWN",2);
			else if(t.climb<-1.5f)Cue(v,"CLEAR GROUND / EASE THE DESCENT",2);
			else Cue(v,"CLEAR GROUND / GENTLE TOUCHDOWN",1);
		}
		else if(t.fuelOn&&v.value[kFuel]<.15f)Cue(v,"LOW FUEL / FIND SOMEWHERE TO LAND",2);
		else if(v.value[kHull]<.4f)Cue(v,"AIRFRAME DAMAGED / REDUCED LIFT",2);
		else if(t.grounded)Cue(v,"ROTORS READY FOR VERTICAL TAKEOFF");
		else if(t.height<0)Cue(v,"GROUND HEIGHT UNAVAILABLE",2);
		else Cue(v,t.hold?"HEIGHT HELD / DOT SHOWS HORIZONTAL DRIFT":"DOT SHOWS HORIZONTAL MOVEMENT");
		return v;
	}
}
