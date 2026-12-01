#include "VehicleProfiles.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/PlaneStunts.h"
#include "dynamics/PlaneAim.h"
#include "drivables/StuntRims.h"
#include "drivables/FlightPathMarker.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "camera/DrivingCameraMotion.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include "drivables/RideControls.h"
#include "drivables/PlayerDriveInput.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/PlaneGearCollision.h"
#include "drivables/OneBody.h"
#include "drivables/FlightQuery.h"
#include "drivables/Rotorcraft.h"
#include "drivables/RideApi.h"
#include "drivables/DriveCamera.h"
#include "nvse/PluginAPI.h"
#include "audio/RotorcraftAudioState.h"
#include "dynamics/RotorWash.h"
#include "drivables/RotorWashActors.h"
#include "drivables/ParkedVehicles.h"
#include "dynamics/NacelleDynamics.h"

#include "drivables/Plane.h"
#include "drivables/PlaneInstruments.h"
#include "drivables/PlaneDamage.h"
#include "dynamics/PlaneEffects.h"
#include "dynamics/PlaneArcade.h"
#include "dynamics/PlaneTakeoff.h"
#include "dynamics/PlaneEngine.h"
#include "dynamics/PlaneNavigation.h"
#include "dynamics/PlaneFeedback.h"
#include "drivables/AerobaticsReadout.h"
#include "internal/StripParticleData.h"
namespace Drivables::Plane
{
	using namespace PlaneDynamics;
	using PlaneSpec::Aircraft;
	constexpr UInt32 kCapacity = 64;
	constexpr float kSurveySeconds = 3.0f;	//idle gap between takeoff surveys
	constexpr UInt32 kGamePadState = 0x11F35A8;
	constexpr UInt32 kGamePadReady = 0x11F35C8;
	struct Saved {
		float throttle = 0, spool = 0, gear = 1, flaps = 0;
		UInt32 gearDown = 1, flapDown = 0;
		Vec velocity, omega;
		float rotation[4] = {0,0,0,1};
		UInt32 resume = 0, running = 0;
		float starting = 0;
	};
	static_assert(sizeof(Saved)==76);
	struct DustPatch {
		NiVector3 sample = {0,0,0};
		float ground = 0, strength = 0, spray = 0;
		PlaneEffects::Surface surface=PlaneEffects::kNone;
	};
	struct Effects {
		DustPatch dust[2];
		UInt32 rootIdentity = 0, cellID = 0, loggedMask = 0;
		float sampleTimer = 0, trail = 0, logTimer = 0, geometryLogTimer = 0;
		bool reported = false, missing = false;
	};
	struct Takeoff {
		Vec origin, forward;
		float ground[3]={}, distance=0, needed=0, timer=0, height=0;
		PlaneNavigation::Clearance result=PlaneNavigation::kChecking;
		bool scanning=false;
	};
	struct Entry {
		UInt32 id = 0;
		const Aircraft* spec = &PlaneSpec::kSmallPlane;
		State state;
		Pilot pilot;
		Saved saved;
		Effects effects;
		float pitch = 0, roll = 0, rudder = 0;
		PlaneEffects::Surfaces surfaces;
		float gap = 0, impactCooldown = 0;
		Vec expectedVelocity;
		PlaneCrash::State crash;
		PlaneArcade::Approach approach;
		PlaneArcade::SlideState slide;
		PlaneTakeoff::State takeoffAssist;
		float touchdown=0, touchdownCooldown=0, scrape=0, scrapeRetry=0;
		bool rimTouch=false;
		PlaneEngine::State engines;
		PlaneEffects::Feel feel;
		PlaneNavigation::Cruise cruise;
		PlaneAim::Hold aim;
		PlaneNavigation::Takeover takeover, stuntGrip;
		PlaneStunts::Taps taps;
		PlaneStunts::Move stunt;
		PlaneFeedback::Cooldown messageCooldown, beepCooldown;
		PlaneFeedback::Stall stallWarning;
		PlaneNavigation::Flight flight;
		float nose=0, bank=0, runRemaining=0, runNeeded=0;
		Takeoff takeoff;
		float groundTimer=0, navigationTimer=0, instrumentTimer=0;
		bool cruiseKey=false, cruiseRequest=false, atEdge=false;
		PlaneDynamics::EdgeTurn edge;
		int surveyLogged=-1;
		char navigation[80]={};
		float audioRetry[3]={}, audioGain[3]={};
		std::uintptr_t bodyIdentity = 0, contactBody = 0;
		UInt32 stepFrame = 0, contactFrame = 0;
		float contactSpeed = 0;
		Vec waterPosition;
		float waterTime=0, waterHeight=0;
		UInt32 waterCell=0;
		bool waterPresent=false;
		bool velocityValid = false;
		bool gearKey = false, resume = false;
		bool pushbackHeld = false;
		bool stickHeld = false;
		bool airBrakeHeld = false;
		bool reported = false, gearMoving = false;
	};
	static Entry s_entries[kCapacity];
	static const Aircraft& SpecFor(UInt32 id)
	{
		UInt32 profile=id?OneBody::ProfileFormForHull(id):0;
		if (!profile) {
			//the hull registry is empty while a cosave loads, so fall back to the base form
			TESForm* form=id?LookupForm(id):nullptr;
			TESObjectREFR* ref=form&&form->GetIsReference()?(TESObjectREFR*)form:nullptr;
			if (ref&&ref->baseForm) profile=ref->baseForm->refID;
		}
		const Aircraft* found=PlaneSpec::Find(BuiltinVehicleLow(profile));
		return found?*found:PlaneSpec::kSmallPlane;
	}
	static Entry* EntryFor(UInt32 id, bool create = true)
	{
		if (!id) return nullptr;
		Entry* free = nullptr;
		for (Entry& e : s_entries) {
			if (e.id==id) return &e;
			if (!e.id&&!free) free=&e;
		}
		if (!create||!free) return nullptr;
		free->id=id;
		free->spec=&SpecFor(id);
		return free;
	}
	const State* Get(UInt32 id)
	{
		Entry* e=EntryFor(id,false);
		return e?&e->state:nullptr;
	}
	const char* Guidance(UInt32 id)
	{
		auto e=EntryFor(id,false);
		return e?PlaneArcade::Label(e->approach.cue):"";
	}
	PlaneHUD::Telemetry ReadHUD(UInt32 id)
	{
		PlaneHUD::Telemetry t;
		auto e=EntryFor(id,false);
		if (!e||!e->velocityValid||DrivablesFrame()-e->stepFrame>2) return t;
		t.valid=true;t.speed=e->state.airspeed;t.height=e->flight.clearance;
		t.heading=e->flight.heading;t.climb=e->flight.climb;t.nose=e->nose;t.bank=e->bank;
		t.throttle=e->state.throttle;t.gear=e->state.gear;t.flaps=e->state.flaps;
		t.engines=e->spec->engines;
		for(unsigned i=0;i<t.engines;++i)t.engine[i]=1-e->engines.side[i].damage;
		t.holdHeight=e->cruise.height;t.holdHeading=e->cruise.heading;
		t.cruise=e->cruise.active;t.grounded=e->state.grounded;t.stalled=e->stallWarning.active;
		t.approach = e->approach.cue;
		t.takeoff = e->takeoff.result;
		t.rotate = e->spec->rotate * PlaneTakeoff::Resolve(s_cfg.handlingPreset).rotation;
		t.pull = e->pitch;
		t.run=e->runRemaining;t.needed=e->runNeeded;
		return t;
	}
	const char* Navigation(UInt32 id) { auto e=EntryFor(id,false);return e?e->navigation:""; }
	float HeightAboveGround(UInt32 id) { auto e=EntryFor(id,false);return e?e->flight.clearance:-1; }
	float CameraRoll(UInt32 id) { auto e=EntryFor(id,false);return e?e->feel.roll:0; }
	bool Crashed(UInt32 id) { auto e=EntryFor(id,false);return e&&e->crash.crashed; }
	unsigned EngineCount(UInt32 id) { auto e=EntryFor(id,false);return e?e->spec->engines:0; }
	bool EnginesFailed(UInt32 id) {
		auto e=EntryFor(id,false);
		if (!e) return false;
		for (unsigned i=0;i<e->spec->engines;++i) if (e->engines.side[i].damage<1) return false;
		return true;
	}
	void ReportContact(UInt32 id,std::uintptr_t body,float speed)
	{
		Entry* e=EntryFor(id,false);
		if (!e||!body||!std::isfinite(speed)||speed<=0) return;
		UInt32 frame=DrivablesFrame();
		if (e->contactFrame!=frame||e->contactBody!=body) e->contactSpeed=0;
		e->contactFrame=frame;e->contactBody=body;
		e->contactSpeed=(std::max)(e->contactSpeed,speed);
	}
	static void Present(Entry& e,NiAVObject* root);
	static void StopEffects(NiAVObject* root);
	static bool CruiseHeld()
	{
		return RideControls::Held(RideControls::Action::Cruise);
	}
	static void Notice(Entry& e,const char* message,bool beep=false)
	{
		if (s_aiDriving||s_cur->passiveMotion) return;
		UInt32 now=GetTickCount();
		//drop repeats rather than building a queue of expired advice
		if (e.messageCooldown.Allow(now,3000)) CornerMessage(message);
		if (beep&&e.beepCooldown.Allow(now,2000))
			PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\smallplane\\stall.wav",.6f);
	}
	static void StopCruise(Entry& e,const char* reason)
	{
		if (!e.cruise.active) return;
		e.cruise={};e.takeover={};e.pilot.turn=e.roll=0;e.navigationTimer=0;
		Notice(e,reason);
		Log("plane cruise %08X: off %s",e.id,reason);
	}
	void Reset()
	{
		PlaneGearCollision::Reset();
		for (Entry& e:s_entries) {
			UInt32 id=e.id;
			TESForm* form=id?LookupForm(id):nullptr;
			NiNode* root=form&&form->GetIsReference()?((TESObjectREFR*)form)->GetRefNiNode():nullptr;
			e=Entry();
			if(root) { e.spec=&SpecFor(id);StopEffects(root);Present(e,root); }
		}
	}
	void Begin(UInt32 id)
	{
		PlaneGearCollision::Drop(id);
		PlaneDamage::Track(id);
		Entry* e=EntryFor(id);
		if (!e) return;
		e->spec=&SpecFor(id);
		e->pilot={};e->pitch=e->roll=e->rudder=0;e->velocityValid=false;
		e->crash={};e->contactSpeed=0;e->bodyIdentity=0;
		e->pushbackHeld=e->state.pushback=false;
		e->airBrakeHeld=false;e->state.airBrake=0;e->approach={};
		e->slide={};e->scrape=e->touchdown=e->touchdownCooldown=e->scrapeRetry=0;
		e->feel={};
		e->aim = {};
		e->cruise={};e->takeover={};e->stallWarning={};e->flight={};e->takeoff={};e->navigation[0]=0;
		e->groundTimer=e->navigationTimer=0;e->cruiseRequest=false;e->cruiseKey=CruiseHeld();
		e->surveyLogged=-1;
		for(unsigned i=0;i<3;++i)e->audioGain[i]=e->audioRetry[i]=0;
		e->gearKey=RideControls::Held(RideControls::Action::LandingGear);
		if (!e->resume) e->state.throttle=0;
	}
	bool ResumeEngine(UInt32 id,bool& running,float& starting)
	{
		Entry* e=EntryFor(id,false);
		if(!e||!e->resume) return false;
		running=e->saved.running!=0;starting=e->saved.starting;
		return true;
	}
	bool AimHeld()
	{
		return RideControls::Held(RideControls::Action::Aim);
	}

	bool ManualAerobatics()
	{
		Entry* entry = EntryFor(s_vehRefID, false);
		return entry && entry->spec->ManualRate();
	}

	bool FixedGear()
	{
		Entry* entry = EntryFor(s_vehRefID, false);
		return entry && entry->spec->fixedGear;
	}

	//the right stick and the look hold after it never fly the plane
	bool FreeLook()
	{
		return AimHeld()||DrivingCameraMotion::LookHeld(s_cfg);
	}
	void Controls(float dt,DriveActions& a,float right,float up)
	{
		Entry* e=EntryFor(s_vehRefID);
		if (!e||!std::isfinite(dt)||dt<=0||dt>.25f) {
			if (e) { e->pushbackHeld=e->airBrakeHeld=false;e->takeover={}; }
			a=DriveActions();return;
		}
		float increase=RideControls::Held(RideControls::Action::MoveForward)?1.0f:0;
		float decrease=RideControls::Held(RideControls::Action::MoveBack)?1.0f:0;
		e->pushbackHeld=decrease>0&&increase==0;
		e->airBrakeHeld=decrease>0;
		e->state.throttle=Throttle(e->state.throttle,increase,decrease,dt,e->state.grounded?-1:e->spec->springThrottle);
		right=std::isfinite(right)?std::remainder(right,2*kPi):0;
		bool looking=FreeLook();
		float rudder=(RideControls::Held(RideControls::Action::RudderRight)?1.0f:0)-(RideControls::Held(RideControls::Action::RudderLeft)?1.0f:0);
		OSInputGlobals* input=OSInputGlobals::GetSingleton();
		const XINPUT_GAMEPAD_EX* pad=RideControls::RawPad();
		bool padReady=*(volatile UInt8*)kGamePadReady!=0;
		float padLook=padReady?(std::max)(std::fabs(pad->sThumbRX/32768.0f),std::fabs(pad->sThumbRY/32768.0f)):0;
		float stickRoll=padReady?ShapePadAxis(pad->sThumbLX<0?pad->sThumbLX/32768.0f:pad->sThumbLX/32767.0f):0;
		float stickPitch=padReady?ShapePadAxis(pad->sThumbLY<0?pad->sThumbLY/32768.0f:pad->sThumbLY/32767.0f):0;
		bool stick=stickRoll!=0||stickPitch!=0;
		float steering=(RideControls::KeyboardHeld(RideControls::Action::MoveLeft)||RideControls::KeyboardHeld(RideControls::Action::MoveRight))?1.0f
			:(std::max)(std::fabs(stickRoll),std::fabs(stickPitch));
		float brake=(std::max)(decrease,padReady?a.padBrake:0);
		bool manual=PlaneNavigation::Manual(e->takeover,looking,
			input?(float)input->currMouseMovementX:0,input?(float)input->currMouseMovementY:0,
			padLook,steering,brake,dt);
		PlaneAim::Controls(e->aim, e->pilot, AimHeld(), manual || rudder != 0, e->spec->ManualRate());
		bool cruise=CruiseHeld();
		e->cruiseRequest=cruise&&!e->cruiseKey&&!manual;
		e->cruiseKey=cruise;
		if (manual&&e->cruise.active) {
			Log("plane cruise %08X: takeover mouse %d/%d accumulated %.1f/%.1f look %u pad %.3f steer %.3f brake %.3f angles %.5f/%.5f",
				e->id,input?input->currMouseMovementX:0,input?input->currMouseMovementY:0,
				e->takeover.mouseX,e->takeover.mouseY,looking,padLook,steering,brake,right,up);
			StopCruise(*e,"Cruise off - manual control.");
		}
		if (e->spec->stunts) {
			bool keys[PlaneStunts::kKeys]={RideControls::KeyboardHeld(RideControls::Action::MoveLeft),
				RideControls::KeyboardHeld(RideControls::Action::MoveRight),
				RideControls::KeyboardHeld(RideControls::Action::MoveForward),
				RideControls::KeyboardHeld(RideControls::Action::MoveBack)};
			PlaneStunts::Kind asked=PlaneStunts::Tap(e->taps,keys,dt);
			if (asked!=PlaneStunts::Kind::None&&!e->state.grounded&&!e->crash.crashed&&!e->atEdge&&e->spec->rollRate>0) {
				if (e->cruise.active) StopCruise(*e,"Cruise off - stunt.");
				PlaneStunts::Begin(e->stunt,asked,e->bank);
				e->stuntGrip={};
				Log("plane stunt %08X: %s at %.1f m/s",e->id,PlaneStunts::Name(asked),e->state.airspeed);
			}
			//a clear mouse movement or the stick takes the plane back mid-stunt
			else if (e->stunt.kind!=PlaneStunts::Kind::None&&PlaneNavigation::Manual(e->stuntGrip,looking,
				input?(float)input->currMouseMovementX:0,input?(float)input->currMouseMovementY:0,
				padLook,(std::max)(std::fabs(stickRoll),std::fabs(stickPitch)),0,dt)) {
				Log("plane stunt %08X: %s taken back after %.2f s",e->id,PlaneStunts::Name(e->stunt.kind),e->stunt.time);
				e->stunt={};
			}
		}
		if (!e->cruise.active) {
			Mouse(e->pilot, right, up, looking, dt, e->spec->ManualRate());
			//the left stick is a position, pulled back is nose up, centred is level
			if (stick) { e->pilot.pitch=-stickPitch;e->pilot.turn=stickRoll; }
			else if (e->stickHeld) e->pilot.pitch=e->pilot.turn=0;
		}
		e->stickHeld=stick;
		e->pitch=e->pilot.pitch;
		e->roll=e->pilot.turn;
		e->rudder=rudder;
		bool gear=RideControls::Held(RideControls::Action::LandingGear);
		if (gear&&!e->gearKey) {
			if (e->spec->fixedGear) Notice(*e,"The landing gear is fixed.");
			else if (!e->state.gearDown||MayRetract(e->state.grounded,e->gap)) {
				e->state.gearDown=!e->state.gearDown;
				Notice(*e,e->state.gearDown?"Landing gear deploying.":"Landing gear retracting.");
				Log("plane gear %08X: request %s",e->id,e->state.gearDown?"down":"up");
			}
			else Notice(*e,"Climb clear before retracting the landing gear.");
		}
		e->gearKey=gear;
		a=DriveActions();a.throttle=e->state.throttle;
		a.steer=e->rudder;
		a.brake=GroundBrake(e->state.grounded,decrease);
	}

	static NiAVObject* Find(NiAVObject* root,const char* name)
	{
		NiFixedString key=NiFixedString::Intern(name);
		return root?root->GetObjectByName(&key):nullptr;
	}
	struct Emitter {
		NiGeometry* object = nullptr;
		NiFloatInterpolator* rate = nullptr;
		int Live() const { return object&&object->geometryData?object->geometryData->GetVertexCount():-1; }
	};
	static const char* const kPatchNames[]={"PlaneVapourL","PlaneVapourR","PlaneDustL","PlaneDustR",
		"PlaneSprayL","PlaneSprayR","PlaneGritL","PlaneGritR","PlaneSparksL","PlaneSparksR"};
	static_assert(sizeof(kPatchNames)/sizeof(*kPatchNames)==PlaneEffects::kSmoke0);
	static const char* SmokeName(const Aircraft& spec,unsigned engine)
	{
		return engine<spec.engines?spec.nodes[engine].smoke:"";
	}
	static Emitter BindEmitter(NiAVObject* root,const char* name)
	{
		NiAVObject* object=Find(root,name);
		if (!object||(*(UInt32*)object!=kVtbl_NiParticleSystem&&*(UInt32*)object!=kVtbl_BSStripParticleSystem)) return {};
		NiTimeController* controller=object->m_controller;
		//the authored first controller owns a private, unkeyed birth-rate interpolator
		if (!controller||*(UInt32*)controller!=kVtbl_NiPSysEmitterCtlr||controller->target!=object) return {};
		NiInterpolator* interpolator=((NiInterpController*)controller)->GetInterpolator(0);
		if (!interpolator||*(UInt32*)interpolator!=kVtbl_NiFloatInterpolator) return {};
		auto* rate=(NiFloatInterpolator*)interpolator;
		return rate->data?Emitter{}:Emitter{(NiGeometry*)object,rate};
	}
	static void StopEffects(NiAVObject* root)
	{
		for (const char* name:kPatchNames) if (auto emitter=BindEmitter(root,name);emitter.rate) emitter.rate->value=0;
		//no entry is available here, so silence every smoke node either airframe can carry
		for (const Aircraft* spec:PlaneSpec::kAll)
			for (unsigned i=0;i<spec->engines;++i)
				if (auto emitter=BindEmitter(root,SmokeName(*spec,i));emitter.rate) emitter.rate->value=0;
	}
	static void UpdateAudio(Entry& e,const Input& in,float dt)
	{
		bool active=!s_cur->passiveMotion&&!s_mountPhase&&!s_cur->audio.frame.dismountAudioStarted;
		float damage=1-Clamp(s_dmgHpFrac,0,1);
		for (unsigned i=0;i<e.spec->engines;++i) damage=(std::max)(damage,e.engines.side[i].damage);
		e.feel=PlaneEffects::Maneuver(*e.spec,in.velocity.x,in.bank,e.state.airBrake,e.gap,
			damage,e.state.grounded,in.powered);
		if(in.crashed)e.feel.roll=0;
		SoundHandle* handles[]={&s_cur->audio.sndFlightWind,&s_cur->audio.sndHoverStrain,&s_cur->audio.sndFlightRattle};
		const char* paths[]={"Data\\Sound\\fx\\drivables\\vertibird\\wind_rush_lp.wav",
			"Data\\Sound\\fx\\drivables\\smallplane\\strain_lp.wav",
			"Data\\Sound\\fx\\drivables\\vertibird\\airframe_rattle_lp.wav"};
		const float targets[]={e.feel.wind,e.feel.strain,e.feel.rattle};
		for(unsigned i=0;i<3;++i) {
			e.audioRetry[i]-=dt;
			e.audioGain[i]=PlaneEffects::Fade(e.audioGain[i],active?targets[i]:0,dt);
			if(e.audioGain[i]>.01f&&handles[i]->soundKey==0xFFFFFFFF&&e.audioRetry[i]<=0) {
				e.audioRetry[i]=3;StartLoopFile(handles[i],paths[i],0);
			}
			SetLoopVolDb(*handles[i],e.audioGain[i]>.01f?-28+20*e.audioGain[i]:-100);
			if(e.audioGain[i]<=.01f||!active)StopLoopHandle(*handles[i]);
		}
	}
	static void LogTrailGeometry(UInt32 id,unsigned side,NiAVObject* root,const Emitter& emitter)
	{
		constexpr unsigned kMaxStrips=32,kMaxPoints=48;
		NiGeometry* object=emitter.object;
		NiGeometryData* geometry=object?object->geometryData:nullptr;
		if (!object||*(UInt32*)object!=kVtbl_BSStripParticleSystem||!geometry||*(UInt32*)geometry!=kVtbl_BSStripPSysData) {
			Log("plane trail geometry %08X %u: missing strip data",id,side);return;
		}
		auto* data=static_cast<StripParticleData::Data*>(geometry);
		unsigned live=geometry->GetVertexCount();
		if (live>data->numVertices||data->numVertices>kMaxStrips||!data->maxPoints||data->maxPoints>kMaxPoints||!data->strips) {
			Log("plane trail geometry %08X %u: invalid capacity live %u slots %u points %u",id,side,live,data->numVertices,data->maxPoints);return;
		}
		NiAVObject* mount=object->m_parent;
		const NiVector3& tip=mount?mount->m_transformWorld.translate:root->m_transformWorld.translate;
		unsigned strips=0,points=0,bad=0,outside=0;
		float alpha=geometry->vertexColors?0:-1,width=0,span=0,nearest=FLT_MAX;
		Vec nearestOffset;
		const NiBound* bound=object->m_kWorldBound;
		for (unsigned i=0;i<live;++i) {
			const auto& strip=data->strips[i];
			if (!strip.count) continue;
			if (!strip.points||strip.capacity!=data->maxPoints||strip.count>strip.capacity
				||strip.first<0||strip.first>=strip.capacity||strip.next<0||strip.next>=strip.capacity) { ++bad;continue; }
			if (strip.count>=2) ++strips;
			Vec first;
			bool haveFirst=false;
			for (unsigned j=0;j<strip.count;++j) {
				const auto& point=strip.points[(strip.first+j)%strip.capacity];
				Vec position={point.position.x,point.position.y,point.position.z};
				float extent=point.size*point.radius;
				if (!Finite(position)||!std::isfinite(extent)||(geometry->vertexColors&&!std::isfinite(point.color.a))) { ++bad;continue; }
				++points;
				if (!haveFirst) { first=position;haveFirst=true; }
				else span=(std::max)(span,std::hypot(position.x-first.x,position.y-first.y,position.z-first.z));
				if (geometry->vertexColors) alpha=(std::max)(alpha,point.color.a);
				width=(std::max)(width,std::fabs(extent));
				Vec offset={position.x-tip.x,position.y-tip.y,position.z-tip.z};
				float distance=std::hypot(offset.x,offset.y,offset.z);
				if (distance<nearest) { nearest=distance;nearestOffset=offset; }
				if (bound&&std::hypot(position.x-bound->center.x,position.y-bound->center.y,position.z-bound->center.z)>bound->radius+std::fabs(extent)) ++outside;
			}
		}
		BSShaderProperty* shader=object->shaderProp;
		bool knownShader=shader&&*(UInt32*)shader==kVtbl_BSShaderNoLightingProperty;
		Log("plane trail geometry %08X %u: live %u strips %u points %u bad %u alpha %.3f width %.2f span %.1f nearest %.1f offset %.1f/%.1f/%.1f",
			id,side,live,strips,points,bad,alpha,width,span,points?nearest:-1,nearestOffset.x,nearestOffset.y,nearestOffset.z);
		Log("plane trail scene %08X %u: tip %.1f/%.1f/%.1f flags %08X/%08X/%08X bound %.1f/%.1f/%.1f r %.1f outside %u shader %08X alpha %.3f/%.3f buffer %08X",
			id,side,tip.x,tip.y,tip.z,object->m_flags,mount?mount->m_flags:0,root->m_flags,
			bound?bound->center.x-tip.x:0,bound?bound->center.y-tip.y:0,bound?bound->center.z-tip.z:0,bound?bound->radius:-1,outside,
			shader?*(UInt32*)shader:0,knownShader?shader->alpha:-1,knownShader?shader->fadeAlpha:-1,(UInt32)geometry->bufferData);
	}
	static void UpdateEffects(TESObjectREFR* hull,NiAVObject* root,Entry& e,
		const Input& in,float climb,float up,float dt)
	{
		using namespace PlaneEffects;
		Effects& fx=e.effects;
		UInt32 cell=hull->parentCell?hull->parentCell->refID:0;
		if (fx.rootIdentity!=(UInt32)root) {
			fx=Effects();fx.rootIdentity=(UInt32)root;
		}
		if (fx.cellID!=cell) {
			fx.cellID=cell;fx.sampleTimer=0;
			for (auto& patch:fx.dust) patch=DustPatch();
		}
		const Aircraft& spec=*e.spec;
		unsigned used=kSmoke0+spec.engines;
		Drivables::Plane::Emitter emitters[kEmitters];bool missing=false;
		for (unsigned i=0;i<used;i++) {
			emitters[i]=BindEmitter(root,i<kSmoke0?kPatchNames[i]:SmokeName(spec,i-kSmoke0));
			if (emitters[i].rate) emitters[i].rate->value=0;
			else missing=true;
		}
		if (!fx.reported||fx.missing!=missing) {
			fx.reported=true;fx.missing=missing;
			Log("plane effects %08X: %s",e.id,missing?"missing particle contract":"trails, ground/water, scrape and engine smoke ready");
		}
		static UInt32 budgetFrame=0;static unsigned coasts=0;
		UInt32 frame=DrivablesFrame();
		if (frame!=budgetFrame) { budgetFrame=frame;coasts=0; }
		bool allowed=!s_mountPhase;
		if (s_cur!=&s_playerSession) {
			PlayerCharacter* pc=PlayerCharacter::GetSingleton();
			Vec delta;
			if (pc) delta={hull->position.x-pc->position.x,hull->position.y-pc->position.y,hull->position.z-pc->position.z};
			TESObjectCELL* playerCell=pc?pc->parentCell:nullptr;
			bool sameSpace=playerCell&&hull->parentCell&&(playerCell==hull->parentCell
				||(playerCell->worldSpace&&playerCell->worldSpace==hull->parentCell->worldSpace));
			allowed=allowed&&sameSpace&&Dot(delta,delta)<5500.0f*5500&&coasts<kMaxPlanes-1;
			if (allowed) ++coasts;
		}
		if (missing||!allowed) {
			fx.trail=0;fx.sampleTimer=0;
			for (auto& patch:fx.dust) patch=DustPatch();
			return;
		}
		fx.trail=e.state.grounded?0:Fade(fx.trail,Trail(spec,in.velocity.x,climb,in.bank,false),dt);
		unsigned missingWings=PlaneDamage::Missing(e.id);
		for (unsigned i=0;i<2;++i) emitters[i].rate->value=(missingWings&(1u<<i))?0:kTrailBirths*fx.trail;
		for(unsigned i=0;i<spec.engines;++i)emitters[kSmoke0+i].rate->value=kSmokeBirths*Unit(e.engines.side[i].smoke);
		fx.sampleTimer-=dt;
		bool sample=fx.sampleTimer<=0;
		if (sample) fx.sampleTimer=kSampleSeconds;
		const char* sources[]={"PlaneWashSourceL","PlaneWashSourceR"};
		const char* patches[]={"PlaneWashL","PlaneWashR"};
		for (int i=0;i<2;i++) {
			DustPatch& patch=fx.dust[i];
			NiAVObject* source=Find(root,sources[i]);NiAVObject* node=Find(root,patches[i]);
			if (!source||!node||!node->m_parent||up<.65f
				||(e.state.spool<.05f&&in.velocity.x<5&&e.touchdown<=0&&e.scrape<=0)) { patch=DustPatch();continue; }
			const NiVector3& hub=source->m_transformWorld.translate;
			if (!Finite({hub.x,hub.y,hub.z})) { patch=DustPatch();continue; }
			if (sample) {
				float ground=0,water=0;int material=-1;NiVector3 normal;bool complete=false;
				bool hit=ProbeRotorSurface(hub,VehicleFilterInfo(hull,LAYER_CAMERAPICK),
					&ground,&material,hull,PlayerCharacter::GetSingleton(),&normal,complete);
				bool wet=ProbeWaterHeight(hub,hull->parentCell,water);
				patch.sample=hub;patch.ground=ground;patch.surface=kNone;
				if (complete&&wet&&(!hit||water>ground+2)) {
					patch.ground=water;patch.surface=kWater;
				}
				else if (complete&&hit&&std::isfinite(ground)&&Finite({normal.x,normal.y,normal.z})&&normal.z>.55f) {
					if (material != kHavokWater) patch.surface = LooseGroundMaterial(material) ? kLoose : kHard;
				}
			}
			float travel=std::hypot(hub.x-patch.sample.x,hub.y-patch.sample.y);
			float clearance=hub.z-patch.ground;
			if (!patch.surface||travel>kSampleTravel||std::fabs(hub.z-patch.sample.z)>kSampleTravel||clearance<0||clearance>=900) { patch.strength=patch.spray=0;continue; }
			float pass=LowPass(spec,in.velocity.x,clearance,up);
			//each wash patch follows the inboard engine on its side
			unsigned inboard=spec.engines>1?(i?spec.engines/2:spec.engines/2-1):0;
			float prop=Dust(e.engines.side[inboard].speed,clearance,up,1);
			float contact=clearance<220?(std::max)(e.touchdown,e.scrape):0;
			float dust=patch.surface==kWater?0:(std::max)((std::max)(prop,pass),contact)*(patch.surface==kLoose?1.0f:.65f);
			patch.strength=Fade(patch.strength,dust,dt);
			patch.spray=Fade(patch.spray,patch.surface==kWater?(std::max)(pass,prop):0,dt);
			float scale=node->m_parent->m_transformWorld.scale;
			if (!std::isfinite(scale)||scale<=.001f) { patch.strength=0;continue; }
			NiTransform inverse;node->m_parent->m_transformWorld.GetInverse(inverse);
			NiVector3 position(hub.x,hub.y,patch.ground+24);
			node->m_transformLocal.translate.SetPS((inverse.rotate*position.PS())*_mm_set_ps1(inverse.scale)+inverse.translate.PS());
			node->m_transformLocal.scale=inverse.scale;
			NiUpdateData update;node->UpdateDownwardPass(update,0);
			emitters[kDustL+i].rate->value=kDustBirths*patch.strength;
			emitters[kSprayL+i].rate->value=kSprayBirths*patch.spray;
			emitters[kGritL+i].rate->value=patch.surface==kWater?0:kGritBirths*(std::max)(pass,contact)*(patch.surface==kLoose?1.0f:.5f);
			emitters[kSparksL+i].rate->value=patch.surface==kWater||clearance>=220?0:kSparkBirths*e.scrape*(patch.surface==kHard?1.0f:.3f);
		}
		UInt32 mask=0;for (unsigned i=0;i<used;i++) if (emitters[i].rate->value>.01f) mask|=1u<<i;
		fx.logTimer-=dt;
		fx.geometryLogTimer-=dt;
		if (s_cur==&s_playerSession&&(mask&3)&&fx.geometryLogTimer<=0) {
			fx.geometryLogTimer=5;
			for (unsigned i=0;i<2;++i) LogTrailGeometry(e.id,i,root,emitters[i]);
		}
		if (mask!=fx.loggedMask||(mask&&fx.logTimer<=0)) {
			fx.loggedMask=mask;fx.logTimer=5;
			Log("plane effects %08X: speed %.1f climb %.1f bank %.1f ground %u spool %.2f rates %.1f/%.1f/%.1f/%.1f live %d/%d/%d/%d clocks %.1f/%.1f/%.1f/%.1f",
				e.id,in.velocity.x,climb,in.bank*180/kPi,e.state.grounded,e.state.spool,
				emitters[0].rate->value,emitters[1].rate->value,emitters[2].rate->value,emitters[3].rate->value,
				emitters[0].Live(),emitters[1].Live(),emitters[2].Live(),emitters[3].Live(),
				emitters[0].object->m_controller->scaledTime,emitters[1].object->m_controller->scaledTime,
				emitters[2].object->m_controller->scaledTime,emitters[3].object->m_controller->scaledTime);
			Log("plane extra effects %08X: spray %.1f/%.1f grit %.1f/%.1f sparks %.1f/%.1f smoke %.1f/%.1f/%.1f/%.1f",e.id,
				emitters[kSprayL].rate->value,emitters[kSprayR].rate->value,emitters[kGritL].rate->value,emitters[kGritR].rate->value,
				emitters[kSparksL].rate->value,emitters[kSparksR].rate->value,
				emitters[kSmoke0].rate->value,spec.engines>1?emitters[kSmoke0+1].rate->value:0,
				spec.engines>2?emitters[kSmoke0+2].rate->value:0,spec.engines>3?emitters[kSmoke0+3].rate->value:0);
		}
	}
	static void Rotate(NiAVObject* root,const char* name,float x,float y,float z)
	{
		NiAVObject* node=Find(root,name);
		if (!node) return;
		//0xa59540 takes xyz radians, its row-major matrix needs negated angles for these pivots
		ThisCall(kAddr_MatrixFromEuler,&node->m_transformLocal.rotate,-x,-y,-z);
		NiUpdateData update;
		node->UpdateDownwardPass(update,0);
	}
	static void Present(Entry& e,NiAVObject* root)
	{
		const State& s=e.state;
		if (e.instrumentTimer<=0) {
			e.instrumentTimer=.05f;
			const auto needles=PlaneInstruments::Read(*e.spec,s.airspeed,e.flight);
			for(unsigned i=0;i<PlaneInstruments::kCount;++i)
				Rotate(root,PlaneInstruments::kNodes[i],needles.angle[i],0,0);
			auto bank=SessionForVehicle(e.id);
			bool lit=bank&&bank->driving&&bank->headlights.lightsOn;
			const char* day[]={"PlaneCockpitDay","PlaneNeedleDaySpeed","PlaneNeedleDayHeight",
				"PlaneNeedleDayHeading","PlaneNeedleDayClimb"};
			const char* night[]={"PlaneCockpitNight","PlaneNeedleNightSpeed","PlaneNeedleNightHeight",
				"PlaneNeedleNightHeading","PlaneNeedleNightClimb"};
			for(unsigned i=0;i<5;++i) {
				bool unknown=i==2&&e.flight.clearance<0;
				if (NiAVObject* node=Find(root,day[i])) node->SetHidden(lit||unknown);
				if (NiAVObject* node=Find(root,night[i])) node->SetHidden(!lit||unknown);
			}
		}
		const Aircraft& spec=*e.spec;
		float fold=(1-s.gear)*kPi*.5f;
		for (unsigned i=0;i<PlaneSpec::kWheels;i++) {
			const float* axis=spec.wheel[i].fold;
			Rotate(root,PlaneSpec::kGearNodes[i],fold*axis[0],fold*axis[1],fold*axis[2]);
			float turns=spec.wheel[i].radius>0?spec.wheel[1].radius/spec.wheel[i].radius:1;
			Rotate(root,PlaneSpec::kWheelNodes[i],0,s.wheelAngle*turns,0);
		}
		Rotate(root,PlaneSpec::kSteerNodes[0],0,0,SteerAngle(spec,e.rudder));
		for (unsigned i=0;i<spec.engines;i++) {
			const auto& names=spec.nodes[i];
			NiAVObject* prop=Find(root,names.prop);
			NiAVObject* disc=Find(prop,names.blade);
			NiAVObject* smear=Find(prop,names.blur);
			float mix=Clamp((e.engines.side[i].speed-.15f)/.35f,0,1);
			if (disc) disc->SetHidden(mix>=.98f);
			if (smear) { smear->SetHidden(mix<=.01f); smear->m_transformLocal.scale=.001f+.999f*mix; }
			Rotate(root,names.prop,0,0,spec.propSpin[i]*e.engines.side[i].angle);
		}
		Rotate(root,"PlaneAileronL",0,-e.surfaces.roll*.3f,0);
		Rotate(root,"PlaneAileronR",0,e.surfaces.roll*.3f,0);
		Rotate(root,"PlaneElevator",0,-e.surfaces.pitch*.3f,0);
		Rotate(root,"PlaneRudder",0,0,-e.surfaces.rudder*.35f);
		Rotate(root,"PlaneFlapL",0,-s.flaps*.45f,0);
		Rotate(root,"PlaneFlapR",0,-s.flaps*.45f,0);
		for (unsigned i=0;i<PlaneSpec::kWheels;i++) {
			if (NiAVObject* node=Find(root,PlaneSpec::kSteerNodes[i])) {
				node->m_transformLocal.translate.z=spec.wheel[i].rest+s.compression[i];
				NiUpdateData update;node->UpdateDownwardPass(update,0);
			}
		}
	}
	void PresentParked(UInt32 id,NiAVObject* root)
	{
		Entry* e=EntryFor(id);
		if (e&&root&&!e->resume) {
			e->spec=&SpecFor(id);
			StopEffects(root);e->effects=Effects();
			e->state.airspeed=0;
			e->cruise={};e->flight={};e->instrumentTimer=0;
			Advance(*e->spec,e->state,false,.25f);
			float damage[PlaneSpec::kMaxEngines];PlaneDamage::Engines(id,damage);
			PlaneEngine::Advance(*e->spec,e->engines,damage,1,e->state.spool,0,false,id,.25f);
			Present(*e,root);
		}
	}
	static void SurveyTakeoff(Entry& e,TESObjectREFR* veh,Vec origin,Vec forward,float scale,
		const Input& in,const PlaneArcade::Ground& ground,UInt32 filter,float dt)
	{
		using namespace PlaneNavigation;
		Takeoff& t=e.takeoff;
		if (!e.state.grounded||s_aiDriving||s_cur->passiveMotion||s_mountPhase) { t={};return; }
		Vec direction={forward.x,forward.y,0};
		float length=std::sqrt(Dot(direction,direction));
		if (length<.5f) { t={};return; }
		direction=Scale(direction,1/length);
		Vec travel=Scale(Add(origin,Scale(t.origin,-1)),1/70.0f);
		float along=Dot(travel,t.forward);
		Vec sideways=Add(travel,Scale(t.forward,-along));
		//the surveyed line stays good while the aircraft rolls along it, so it is only thrown
		//away once most of it has been used up, or the aircraft has turned or drifted off it
		float consumed=t.distance>1?along/t.distance:1;
		bool strayed=Dot(direction,t.forward)<.998f||Dot(sideways,sideways)>1||along< -2||consumed>.6f;
		if (strayed) t={};
		t.timer-=dt;
		if (!t.scanning&&t.timer>0) return;
		if (!t.scanning) {
			Clearance previous=t.result;
			t={};t.origin=origin;t.forward=direction;t.scanning=true;
			const Aircraft& spec=*e.spec;
			float running=0;
			for (unsigned i=0;i<spec.engines;++i) running+=in.engine[i];
			running/=spec.engines;
			t.needed = TakeoffRun(spec, in.velocity.x, e.state.spool, in.mass, in.power * running, s_cfg.handlingPreset);
			//stopped engines have no live thrust yet; the readout estimates a full-power run
			if (!in.powered) t.needed = TakeoffRun(spec, in.velocity.x, 0, in.mass, in.power * running, s_cfg.handlingPreset);
			if (t.needed<0||in.wing[0]<.85f||in.wing[1]<.85f) t.result=kPower;
			else if (ground.samples!=3) t.result=kUnknown;
			else if (!PlaneTakeoff::Runway(PlaneTakeoff::Resolve(s_cfg.handlingPreset), ground)) t.result = kRough;
			for (float& z:t.ground) z=ground.samples?ground.low/70:origin.z/70;
			t.height=origin.z-t.ground[1]*70;
			if (t.result!=kChecking) { t.scanning=false;t.timer=kSurveySeconds;return; }
			//hold the last verdict on screen while the replacement sweep runs
			t.result=previous;
		}
		Vec left={-t.forward.y,t.forward.x,0};
		constexpr float step=10;
		float next=t.distance+step;
		Section section;
		for (unsigned i=0;i<3;++i) {
			Vec at=Add(t.origin,Add(Scale(t.forward,next*70),Scale(left,((int)i-1)*152*scale)));
			float top=t.ground[i]*70+700, bottom=t.ground[i]*70-1400, fraction=1;
			NiVector3 normal;UInt32 actor=0;bool complete=false;
			bool hit=ProbeRay(at.x,at.y,top,at.x,at.y,bottom,filter,&fraction,&actor,
				nullptr,nullptr,nullptr,&normal,true,&complete);
			section.known[i]=hit&&complete;
			section.complete=section.complete&&complete;
			section.ground[i]=(top+(bottom-top)*fraction)/70;section.normal[i]=normal.z;
			section.obstruction=section.obstruction||actor!=0;
		}
		Vec centre=Add(t.origin,Scale(t.forward,next*70));
		float water=0;
		if (section.known[1]) section.wet=ProbeWaterHeight(NiVector3(centre.x,centre.y,section.ground[1]*70),
			veh->parentCell,water)&&water>section.ground[1]*70+2;
		Clearance result = Surface(section, t.ground, step, s_cfg.handlingPreset);
		if (result==kClear) {
			//sweep the native airframe, including the full wing span, between ground samples
			Vec start=Add(t.origin,Scale(t.forward,t.distance*70));
			FlightShell::CastRequest request;
			request.kind=FlightShell::kCastRouteSegment;
			request.startPos={start.x,start.y,t.ground[1]*70+t.height};
			request.endPos={centre.x,centre.y,section.ground[1]*70+t.height};
			FlightQuery::Params params;params.strictRecovery=true;
			params.excludeRefID[0]=e.id;
			if (auto pc=PlayerCharacter::GetSingleton()) params.excludeRefID[1]=pc->refID;
			FlightShell::CastResult cast;
			if (!(FlightQuery::Capabilities()&FlightQuery::kCapStartOverlapClassify)
				||!FlightQuery::Execute(s_hkRef,request,cast,params)||!cast.valid
				||(cast.rejectMask&(FlightShell::kReject_NonFinite|FlightShell::kReject_OutOfRange))) result=kUnknown;
			else if (cast.hasObstruction||cast.startOverlap||cast.trafficVeto) result=kBlocked;
		}
		if (result==kClear) {
			t.distance=next;
			for(unsigned i=0;i<3;++i)t.ground[i]=section.ground[i];
			if (next<(std::max)(t.needed,150.0f)&&next<300) return;
			result=next>=t.needed?kClear:kShort;
		}
		t.result=result;t.scanning=false;t.timer=kSurveySeconds;
		if (e.surveyLogged!=(int)result) {
			e.surveyLogged=(int)result;
			Log("plane takeoff %08X: result %u clear %.0fm need %.0fm at %.0f %.0f %.0f",
				e.id,(unsigned)result,t.distance,t.needed,t.origin.x,t.origin.y,t.origin.z);
		}
	}
	static void UpdateNavigation(Entry& e,TESObjectREFR* veh,Vec origin,Vec forward,float scale,
		Input& in,const PlaneArcade::Ground& ground,float climb,bool contact,UInt32 filter,float dt)
	{
		using namespace PlaneNavigation;
		e.instrumentTimer-=dt;
		e.flight.height=origin.z/70;e.flight.heading=std::atan2(forward.y,forward.x);
		e.flight.climb=climb;e.flight.contact=contact;
		e.nose=in.nose;e.bank=in.bank;
		e.groundTimer-=dt;
		if (e.groundTimer<=0) {
			e.groundTimer=.15f;
			float fraction=1;UInt32 actor=0;bool complete=false;
			bool hit=ProbeRay(origin.x,origin.y,origin.z+20,origin.x,origin.y,origin.z-50000,
				filter,&fraction,&actor,nullptr,nullptr,nullptr,nullptr,true,&complete);
			e.flight.clearance=hit&&complete&&!actor?(fraction*50020-20)/70:-1;
		}
		bool available=Available(*e.spec,e.state,in,e.flight)&&!s_aiDriving&&!s_mountPhase&&!s_cur->passiveMotion;
		if (e.cruiseRequest) {
			e.cruiseRequest=false;
			if (e.cruise.active) StopCruise(e,"Cruise off - manual control.");
			else if (available) {
				Engage(e.cruise,e.flight);e.takeover={};e.pilot={};e.navigationTimer=0;
				Notice(e,"Cruise on - holding height and direction.");
				Log("plane cruise %08X: on height %.1f heading %.1f speed %.1f",e.id,
					e.flight.height,e.flight.heading*180/kPi,in.velocity.x);
			}
			else Notice(e,"Cruise needs clear height, steady flight and enough power.");
		}
		if (!available) StopCruise(e,"Cruise off - take control.");
		if (e.cruise.active) {
			Guide(*e.spec,e.cruise,e.state,in,e.flight,dt);
			e.pitch=e.pilot.pitch=in.pitch;e.roll=in.roll;e.rudder=0;
		}
		SurveyTakeoff(e,veh,origin,forward,scale,in,ground,filter,dt);
		float travelled=Dot(Scale(Add(origin,Scale(e.takeoff.origin,-1)),1/70.0f),e.takeoff.forward);
		//the replacement sweep rebuilds its distance from zero, so the readout holds the last one
		if (!e.takeoff.scanning) {
			e.runRemaining=(std::max)(0.0f,e.takeoff.distance-travelled);
			e.runNeeded=(std::max)(0.0f,e.takeoff.needed-travelled);
		}
		e.navigationTimer-=dt;
		if (e.navigationTimer>0) return;
		e.navigationTimer=.2f;
		if (e.cruise.active) {
			int heading=(int)std::lround(std::fmod(450-e.cruise.heading*180/kPi,360))%360;
			sprintf_s(e.navigation,"CRUISE  |  HOLD %03d  |  HEIGHT LOCKED",heading);
		}
		else if (e.state.grounded) {
			const Takeoff& t=e.takeoff;
			float travelled=Dot(Scale(Add(origin,Scale(t.origin,-1)),1/70.0f),t.forward);
			int distance=(int)(std::max)(0.0f,t.distance-travelled);
			int needed=(int)std::ceil((std::max)(0.0f,t.needed-travelled)/5)*5;
			if (t.result==kPower) strcpy_s(e.navigation,"TAKEOFF  |  REPAIR PLANE FIRST");
			else if (t.result==kChecking) sprintf_s(e.navigation,"TAKEOFF  |  CHECKING AHEAD  |  NEED ~%dm",needed);
			else if (t.result==kClear)
				sprintf_s(e.navigation,"TAKEOFF  |  LOOKS CLEAR  |  NEED ~%dm",needed);
			else {
				const char* label=t.result==kBlocked?"OBSTACLE":t.result==kRough?"ROUGH GROUND"
					:t.result==kUnknown?"UNSURVEYED":"SHORT RUN";
				sprintf_s(e.navigation,"TAKEOFF  |  %s %dm  |  NEED ~%dm",label,distance,needed);
			}
		}
		else e.navigation[0]=0;
	}
	PlaneCrash::Result Step(TESObjectREFR* veh,float dt,float brake)
	{
		if (!veh||!HkActive()||!s_hkRoot||!std::isfinite(dt)||dt<=0||dt>.25f) return {};
		Entry* e=EntryFor(veh->refID);if (!e) return {};
		hkpRigidBody* body=(hkpRigidBody*)s_hkBody;
		UInt32 frame=DrivablesFrame();
		if (e->bodyIdentity!=(std::uintptr_t)body||frame-e->stepFrame>1) {
			e->spec=&SpecFor(veh->refID);
			//the engine builds the hull with a sphere inertia and throws the authored tensor away.
			//a wheel reaction is a real torque, so it then rotates the airframe as if it were a
			//2.5 m ball, and no elevator command can lift the nose off the runway
			if (e->spec->ownInertia) {
				NiVector3& spin=body->motion.inertia;
				for (unsigned i=0;i<3;++i) {
					float authored=e->spec->inertia[i]*100,&live=(&spin.x)[i];
					if (authored<=0||!std::isfinite(live)||live<=0) continue;
					if (std::fabs(1/live-authored)<=authored*.05f) continue;
					Log("plane inertia %08X: axis %u engine %.0f authored %.0f, taking the authored tensor",
						veh->refID,i,1/live,authored);
					live=1/authored;
				}
			}
			e->velocityValid=false;e->crash={};e->slide={};e->waterTime=0;
			e->takeoffAssist = {};
			e->aim = {};
			e->cruise={};e->takeover={};e->takeoff={};e->groundTimer=0;e->navigationTimer=0;
			e->cruiseRequest=false;e->cruiseKey=CruiseHeld();
		}
		e->bodyIdentity=(std::uintptr_t)body;e->stepFrame=frame;
		float invMass=body->motion.bodyMassInv;
		float pub=kHavokPerGameVel*70*s_hkImpScale;
		if (!std::isfinite(invMass)||invMass<=0||!std::isfinite(pub)||pub<=0) return {};
		if (e->resume) {
			e->resume=false;
			hkQuaternion q(e->saved.rotation[0],e->saved.rotation[1],e->saved.rotation[2],e->saved.rotation[3]);
			((bhkRigidBody*)s_hkWorldObj)->SetRotation(&q);
			hkVector4 v(e->saved.velocity.x*pub,e->saved.velocity.y*pub,e->saved.velocity.z*pub,0);
			hkVector4 w(e->saved.omega.x,e->saved.omega.y,e->saved.omega.z,0);
			body->motion.SetLinearVelocity(&v);body->motion.SetAngularVelocity(&w);
			Log("plane %08X: restored flight motion",veh->refID);
			e->velocityValid=false;e->contactSpeed=0;
			return {};
		}
		State& s=e->state;
		const Aircraft& spec=*e->spec;
		if (s_cur->passiveMotion||s_mountPhase) {
			e->pitch=e->roll=e->rudder=0;e->surfaces={};e->pilot={};e->pushbackHeld=e->airBrakeHeld=false;
		}
		bool powered=s_engineOn&&!s_cur->passiveMotion&&!s_mountPhase;
		int steps=(int)std::ceil(dt*120);float step=dt/steps;
		for (int n=0;n<steps;n++) Advance(spec,s,powered,step);
		const auto& xf=body->motion.motionState.transform;
		const float* r=xf.rotation;
		Vec forward={r[0],r[1],r[2]},left={r[4],r[5],r[6]},up={r[8],r[9],r[10]};
		auto world=[&](Vec v) { return Add(Add(Scale(forward,v.x),Scale(left,v.y)),Scale(up,v.z)); };
		auto local=[&](Vec v) { return Vec{Dot(v,forward),Dot(v,left),Dot(v,up)}; };
		const auto& lv=body->motion.linVelocity;const auto& av=body->motion.angVelocity;
		Vec velocity={lv.x/pub,lv.y/pub,lv.z/pub},omega={av.x,av.y,av.z};
		if (!Finite(velocity)||!Finite(omega)||!Finite(forward)||!Finite(left)||!Finite(up)) return {};
		float closing=e->contactBody==(std::uintptr_t)body&&frame-e->contactFrame<=1?e->contactSpeed:0;
		e->contactSpeed=0;
		bool hullContact=closing>0||HkRecentBodyContact(dt*2);
		Vec difference=e->velocityValid&&hullContact?Add(velocity,Scale(e->expectedVelocity,-1)):Vec{};
		float hullImpact=(std::max)(closing,std::sqrt(Dot(difference,difference)));
		Input in;in.velocity=local(velocity);in.omega=local(omega);
		s.airBrake=s.grounded?0:Approach(s.airBrake,e->airBrakeHeld?1.0f:0,5,dt);
		in.airBrake=s.airBrake;
		bool wasPushback=s.pushback;
		Pushback(s,e->pushbackHeld,in.velocity.x);
		float top=body->pWorld?body->pWorld->vector320.z*7:0;
		float height=xf.translation.z*7;
		float ceilingGap=(top-height-650)/70;
		in.ceiling=body->pWorld&&std::isfinite(top)&&ceilingGap<50;

		in.pitch=e->pitch;in.roll=e->roll;in.rudder=e->rudder;
		in.mass=1/invMass;in.powered=powered;in.grounded=s.grounded;
		PlaneDamage::Lift(e->id,in.wing);
		float damage[PlaneSpec::kMaxEngines];PlaneDamage::Engines(e->id,damage);
		bool coughing[PlaneSpec::kMaxEngines];unsigned stages[PlaneSpec::kMaxEngines];
		for(unsigned i=0;i<spec.engines;++i) {
			coughing[i]=e->engines.side[i].cough;
			stages[i]=PlaneEngine::Stage(e->engines.side[i].damage);
		}
		PlaneEngine::Advance(spec,e->engines,damage,s_dmgHpFrac,s.spool,std::sqrt(Dot(velocity,velocity)),powered,e->id,dt);
		for(unsigned i=0;i<spec.engines;++i) {
			const auto& engine=e->engines.side[i];
			in.engine[i]=engine.power;
			const char* label=PlaneDamagePolicy::EngineName(spec.profile,i);
			if(engine.cough&&!coughing[i]) {
				PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\smallplane\\cough.wav",.45f+.3f*engine.damage);
				Log("plane engine %08X: %s cough condition %.2f power %.2f",e->id,label,1-engine.damage,engine.power);
			}
			unsigned stage=PlaneEngine::Stage(engine.damage);
			if(stage!=stages[i]) {
				Log("plane engine %08X: %s stage %u condition %.2f",e->id,label,stage,1-engine.damage);
				if(stage>stages[i]&&!s_aiDriving&&!s_cur->passiveMotion) {
					unsigned lost=0;
					for(unsigned k=0;k<spec.engines;++k) if(e->engines.side[k].damage>=1) ++lost;
					char message[96];
					if(stage==3) sprintf_s(message,"%s lost.%s",label,
						lost*2>=spec.engines?" Find somewhere to land!":"");
					else sprintf_s(message,"%s struggling.",label);
					CornerMessage(message);
				}
			}
		}
		in.power=Clamp(s_dmgHpFrac,.15f,1);
		in.bank=std::atan2(left.z,up.z);in.nose=std::asin(Clamp(forward.z,-1,1));
		in.assisted=!s_cur->passiveMotion;
		in.rate = spec.ManualRate() && !e->cruise.active && !s_aiDriving;
		//the player's plane closing on the edge of its world is flown round and handed back level
		TESObjectCELL* cell=veh->parentCell;
		TESWorldSpace* space=cell&&!cell->IsInterior()?cell->worldSpace:nullptr;
		bool edge=space&&!s_aiDriving&&!s.grounded&&!e->crash.crashed&&in.assisted
			&&TurnBack(e->edge,{veh->position.x/70,veh->position.y/70,0},velocity,
				space->min.x/70,space->min.y/70,space->max.x/70,space->max.y/70);
		if (!edge) e->edge={};
		else {
			in.rate = spec.rollRate > 0;
			if (e->cruise.active) StopCruise(*e,"Cruise off - turning back.");
			e->cruiseRequest=false;
			if (!e->atEdge) {
				Notice(*e,"The edge of the map. Turning back.");
				Log("plane edge %08X: at %.0f/%.0f heading %.0f speed %.1f turn %+.0f bounds %.0f/%.0f..%.0f/%.0f",e->id,
					veh->position.x,veh->position.y,std::atan2(velocity.y,velocity.x)*57.2958f,
					std::sqrt(velocity.x*velocity.x+velocity.y*velocity.y),e->edge.roll,
					space->min.x,space->min.y,space->max.x,space->max.y);
			}
			EdgeSteer(e->edge,in.rate,in.bank,in.nose,in.pitch,in.roll);
			e->pitch=e->pilot.pitch=in.pitch;e->roll=e->pilot.turn=in.roll;
		}
		e->atEdge=edge;
		if (e->stunt.kind!=PlaneStunts::Kind::None) {
			PlaneStunts::Kind kind=e->stunt.kind;
			if (!in.rate||!in.assisted||edge||s.grounded||e->crash.crashed) {
				Log("plane stunt %08X: %s dropped",e->id,PlaneStunts::Name(kind));
				e->stunt={};
			}
			else {
				float seconds=e->stunt.time;
				bool going=PlaneStunts::Steer(e->stunt,in.bank,in.nose,-in.omega.y,dt,in.pitch,in.roll);
				e->pitch=e->pilot.pitch=in.pitch;e->roll=e->pilot.turn=in.roll;
				if (!going) Log("plane stunt %08X: %s handed back after %.2f s",e->id,PlaneStunts::Name(kind),seconds+dt);
			}
		}
		Vec acceleration={},moment={};
		const auto takeoffTune = PlaneTakeoff::Resolve(!s_aiDriving && !s_cur->passiveMotion
					&& !s_mountPhase && !e->crash.crashed
				? s_cfg.handlingPreset
				: DrivingDynamics::kHandlingSim);
		const auto& com=body->motion.motionState.sweptTransform.centerOfMass1;
		Vec origin={xf.translation.x*7,xf.translation.y*7,xf.translation.z*7};
		float scale=s_hkRoot->m_transformWorld.scale;
		if (!std::isfinite(scale)||scale<=.01f||scale>100) return {};
		Vec wheels[PlaneSpec::kWheels];
		for (unsigned i=0;i<PlaneSpec::kWheels;i++)
			wheels[i]={spec.wheel[i].x,spec.wheel[i].y,spec.wheel[i].z};
		float wheelbase=spec.wheel[0].x-spec.wheel[1].x;
		float frontShare=std::fabs(wheelbase)>1?Clamp((spec.centreX-spec.wheel[1].x)/wheelbase,.05f,.5f):.2f;
		const float share[]={frontShare,(1-frontShare)*.5f,(1-frontShare)*.5f};
		unsigned contacts=0;float minGap=100000,landingSpeed=0;
		PlaneArcade::Ground landingGround;
		Vec groundNormal = {};
		UInt32 filter=VehicleFilterInfo(veh,LAYER_CAMERAPICK);
		for (int i=0;i<4;i++) s_fPhHit[i]=false;
		for (int i=0;i<(int)PlaneSpec::kWheels;i++) {
			s.compression[i]=0;
			Vec point=Add(origin,Scale(world(wheels[i]),scale));
			float ground=0;NiVector3 normal;TESForm* surface=nullptr;
			if (!ProbeGround(point.x,point.y,point.z,filter,&ground,nullptr,&surface,veh,
				PlayerCharacter::GetSingleton(),nullptr,nullptr,&normal)||normal.z<.55f
				||StuntRims::IsHoop(surface)) continue;
			s_cur->springs.fGndZ[i]=ground;s_fPhHit[i]=true;
			float gap=point.z-ground-spec.wheel[i].radius*scale;
			landingGround.Add(gap,ground,normal.z);
			groundNormal = Add(groundNormal, {normal.x, normal.y, normal.z});
			minGap=(std::min)(minGap,gap);
			if (s.gear<.99f||up.z<.45f) continue;
			Vec lever={point.x/7-com.x,point.y/7-com.y,point.z/7-com.z};
			Vec pointVelocity=Add(velocity,Scale(Cross(omega,lever),1/pub));
			Vec n = PlaneTakeoff::Normal(takeoffTune, {normal.x, normal.y, normal.z}, in.velocity.x);
			//an unloading spring near the runway is not a takeoff before flying speed
			float normalSpeed = Dot(pointVelocity, n);
			if (!std::isfinite(normalSpeed) || !PlaneTakeoff::Contact(takeoffTune, gap / scale, spec.gearBite)) continue;
			float load = PlaneTakeoff::Load(takeoffTune, gap / scale, normalSpeed, share[i], spec.gearBite);
			if (load > 0 || std::fabs(in.velocity.x) < spec.rotate) {
				contacts++;
				landingSpeed = (std::max)(landingSpeed, -normalSpeed);
			}
			s.compression[i] = Clamp(-gap, 0, spec.gearTravel * scale) / scale;
			if (load<=0) continue;
			Vec along=forward;
			float steer=SteerAngle(spec,e->rudder);
			if (!i) along=Add(Scale(forward,std::cos(steer)),Scale(left,std::sin(steer)));
			along=Add(along,Scale(n,-Dot(along,n)));
			float norm=std::sqrt(Dot(along,along));
			if (norm<.1f) continue;
			along=Scale(along,1/norm);Vec across=Cross(n,along);
			float vx=Dot(pointVelocity,along),vy=Dot(pointVelocity,across);
			float drag=WheelDrive(vx,share[i],load,brake,s.pushback);
			float side=Clamp(-vy*5*share[i],-load*.8f,load*.8f);
			Vec force=Add(Scale(n,load),Add(Scale(along,drag),Scale(across,side)));
			acceleration=Add(acceleration,force);moment=Add(moment,Cross(lever,force));
		}
		if (takeoffTune.strength > 0) moment = world(PlaneTakeoff::Moment(takeoffTune, local(moment), in.velocity.x));
		if (!s_aiDriving&&!s_cur->passiveMotion) StuntRims::Update(veh,dt);
		HoopRim::Ring rings[StuntRims::kMost];
		unsigned ringCount=s.grounded?0:StuntRims::Rings(rings,StuntRims::kMost);
		float rimPush=0;
		if (ringCount) {
			Vec reach[HoopRim::kPoints];unsigned points=HoopRim::Points(spec,reach);
			Vec centre=Scale(origin,1/70.0f);
			for (unsigned k=0;k<ringCount;++k) {
				bool inside=HoopRim::Inside(rings[k],centre);
				for (unsigned i=0;i<points;++i) {
					Vec point=Add(origin,Scale(world(reach[i]),scale));
					Vec lever={point.x/7-com.x,point.y/7-com.y,point.z/7-com.z};
					Vec pointVelocity=Add(velocity,Scale(Cross(omega,lever),1/pub));
					Vec push;
					if (!HoopRim::Push(rings[k],inside,Scale(point,1/70.0f),pointVelocity,push)) continue;
					acceleration=Add(acceleration,push);
					moment=Add(moment,Scale(Cross(lever,push),HoopRim::kSpin));
					rimPush=(std::max)(rimPush,HoopRim::Length(push));
				}
			}
		}
		if (rimPush>0&&!e->rimTouch) {
			Log("plane rim %08X: clipped a hoop at %.1f m/s push %.0f",e->id,std::sqrt(Dot(velocity,velocity)),rimPush);
			PlaySuspensionThud(Clamp(rimPush/HoopRim::kMostPush,.2f,1),kSuspension_Landing);
			if(!s_aiDriving&&!s_cur->passiveMotion) TriggerCameraShake(Clamp(rimPush/HoopRim::kMostPush*.3f,.08f,.3f),.22f,-.5f,0);
		}
		e->rimTouch=rimPush>0;
		PlaneTakeoff::Ground takeoffGround{landingGround, velocity.z, up.z, brake, contacts != 0};
		takeoffGround.surface.gap /= scale;
		if (landingGround.samples) takeoffGround.normal = Scale(groundNormal, 1.0f / landingGround.samples);
		bool supported = PlaneTakeoff::Supported(e->takeoffAssist, takeoffTune, spec, s, in, takeoffGround, dt);
		bool landed = !s.grounded && supported;
		s.grounded = supported;
		e->gap = minGap;
		in.grounded=s.grounded;
		e->waterTime-=dt;
		if (landingGround.samples&&minGap<2100) {
			UInt32 cell=veh->parentCell?veh->parentCell->refID:0;
			Vec travel=Add(origin,Scale(e->waterPosition,-1));
			if(e->waterTime<=0||e->waterCell!=cell||Dot(travel,travel)>400*400) {
				e->waterTime=.1f;e->waterCell=cell;e->waterPosition=origin;
				e->waterPresent=ProbeWaterHeight(NiVector3(origin.x,origin.y,origin.z),veh->parentCell,e->waterHeight);
			}
			landingGround.wet=e->waterPresent&&e->waterHeight>landingGround.low+2;
		}
		bool wasCrashed=e->crash.crashed;
		float speed=std::sqrt(Dot(velocity,velocity));
		float sink=(std::max)(0.0f,-velocity.z);
		if(e->velocityValid) sink=(std::max)(sink,-e->expectedVelocity.z);
		auto slide=PlaneArcade::Belly(e->slide,landingGround,s.gear,up.z,speed,sink,hullImpact,hullContact,dt);
		Vec crashDelta=slide.active?Vec{0,0,difference.z}:difference;
		auto impactResult=PlaneCrash::Advance(e->crash,crashDelta,closing,landed?landingSpeed:0,hullContact,dt);
		impactResult.damage+=slide.damage;
		impactResult.cutEngine=impactResult.cutEngine||slide.started;
		if(slide.damage>0)impactResult.speed=(std::max)(impactResult.speed,speed);
		if(slide.active)e->crash.crashed=true;
		e->scrape=(std::max)(slide.scrape,Clamp(rimPush/HoopRim::kMostPush,0,1));
		e->touchdown=(std::max)(0.0f,e->touchdown-dt*2);
		e->touchdownCooldown-=dt;e->scrapeRetry-=dt;
		if(landed&&e->touchdownCooldown<=0&&speed>4) {
			e->touchdown=1;e->touchdownCooldown=1;
			PlayVehicleSound("Data\\Sound\\fx\\drivables\\smallplane\\touchdown.wav",Clamp(.25f+landingSpeed*.1f,.25f,.8f));
			if(!s_aiDriving&&!s_cur->passiveMotion) TriggerCameraShake(Clamp(landingSpeed*.06f,.08f,.3f),.22f,-.5f,0);
			Log("plane touchdown %08X: speed %.2f sink %.2f",e->id,speed,landingSpeed);
		}
		if(slide.started)Log("plane belly %08X: sliding speed %.2f sink %.2f",e->id,speed,sink);
		if(!s_cur->passiveMotion&&!s_mountPhase) {
			if(e->scrape>.01f&&s_cur->audio.sndFlightScrape.soundKey==0xFFFFFFFF&&e->scrapeRetry<=0) {
				e->scrapeRetry=3;
				StartLoopFile(&s_cur->audio.sndFlightScrape,"Data\\Sound\\fx\\drivables\\vertibird\\impact\\belly_scrape_lp.wav",0);
			}
			SetLoopVolDb(s_cur->audio.sndFlightScrape,e->scrape>.01f?-15+10*e->scrape:-100);
		}
		if(e->scrape<=.01f||s_cur->passiveMotion||s_mountPhase)StopLoopHandle(s_cur->audio.sndFlightScrape);
		PlaneCrash::Recover(e->crash,!hullContact,
			!s.grounded&&minGap>210&&minGap<100000&&speed>12,
			s.grounded&&speed<1&&up.z>.85f,dt);
		in.crashed=e->crash.crashed;
		takeoffGround.surface.wet = landingGround.wet;
		if (in.rate&&in.assisted) {
			AerobaticsJudge::Frame stunt;
			stunt.flying=!s.grounded;stunt.crashed=e->crash.crashed;
			stunt.rollRate=in.omega.x;stunt.pitchRate=-in.omega.y;
			stunt.upZ = up.z;
			stunt.forwardZ = forward.z;
			stunt.speed = std::sqrt(Dot(velocity, velocity));
			stunt.dt = dt;
			stunt.knots = spec.dialKnots;
			AerobaticsReadout::Update(stunt);
		}
		UpdateNavigation(*e,veh,origin,forward,scale,in,landingGround,velocity.z,hullContact,filter,dt);
		if (PlaneAim::Advance(e->aim, s_cfg.handlingPreset, spec, s, in, e->flight,
				!s_aiDriving && !s_cur->passiveMotion && !s_mountPhase && !e->cruise.active
					&& !edge && e->stunt.kind == PlaneStunts::Kind::None,
				dt)) {
			e->pitch = in.pitch;
			e->roll = in.roll;
			e->rudder = 0;
			e->pilot = spec.ManualRate() ? Pilot{} : Pilot{in.pitch, in.roll};
		}
		if (e->cruise.active || e->aim.course.active || edge || e->stunt.kind != PlaneStunts::Kind::None) e->takeoffAssist = {};
		else PlaneTakeoff::Advance(e->takeoffAssist, takeoffTune, spec, s, in, takeoffGround, dt);
		if (!s_aiDriving&&!s_cur->passiveMotion) {
			float speed=std::sqrt(Dot(velocity,velocity));
			if (s_cfgGlobal.flightPathMarker&&in.rate&&!s.grounded&&!e->crash.crashed&&speed>5) {
				Vec direction=Scale(velocity,1/speed);
				float lead=HoopRim::Lead(rings,ringCount,Scale(origin,1/70.0f),direction)*70;
				FlightPathMarker::Show(NiVector3(origin.x+direction.x*lead,origin.y+direction.y*lead,origin.z+direction.z*lead));
			}
			else FlightPathMarker::Hide();
		}
		e->approach=PlaneArcade::Landing(spec,s,in,landingGround,velocity.z);
		Output out=Evaluate(spec,s,in);
		PlaneArcade::Stabilize(spec,e->approach,in,out);
		s.airspeed=out.speed;s.alpha=out.alpha;s.stalled=out.stalled;
		acceleration=Add(acceleration,world(out.acceleration));
		acceleration=Add(acceleration,PlaneArcade::FlareForce(e->approach,landingGround,velocity.z,acceleration.z));
		PlaneTakeoff::Assist(e->takeoffAssist, takeoffTune, spec, in, takeoffGround, forward, acceleration, out);
		//keep the moving hull inside the live broadphase; its border freezes bodies
		if(in.ceiling&&velocity.z>0) {
			float stopping=velocity.z*velocity.z/(2*(std::max)(ceilingGap,1.0f));
			acceleration.z=(std::min)(acceleration.z,9.81f-stopping);
		}
		if (wasCrashed!=e->crash.crashed)
			Log("plane crash %08X: assist %s hull %.2f episode %.2f",e->id,
				e->crash.crashed?"released":"restored",hullImpact,impactResult.speed);
		if (!s.grounded) s.pushback=false;
		float rolling=spec.wheel[1].radius>1?spec.wheel[1].radius/70:.30f;
		s.wheelAngle=std::fmod(s.wheelAngle+(s.grounded?in.velocity.x/rolling:0)*dt,2*kPi);
		if (wasPushback!=s.pushback)
			Log("plane pushback %08X: %s",e->id,s.pushback?"start":"stop");
		if (e->impactCooldown>0) e->impactCooldown-=dt;
		float impact=(std::max)(landed?landingSpeed:0,hullImpact);
		if (impact>2&&e->impactCooldown<=0) {
			e->impactCooldown=1;
			PlaySuspensionThud(Clamp(impact/8,.2f,1),kSuspension_Landing);
		}
		e->expectedVelocity=Add(velocity,Scale(acceleration,dt));
		e->expectedVelocity.z-=9.81f*dt;
		e->velocityValid=true;
		Vec linearImpulse=Scale(acceleration,pub*dt/invMass);
		Vec groundImpulse=Scale(moment,pub*dt/invMass);
		const NiVector3& inverse=body->motion.inertia;
		Vec torque={inverse.x>0?out.angularAcceleration.x*dt/inverse.x:0,
			inverse.y>0?out.angularAcceleration.y*dt/inverse.y:0,
			inverse.z>0?out.angularAcceleration.z*dt/inverse.z:0};
		Vec angularImpulse=Add(world(torque),groundImpulse);
		HkApplyBodyImpulse(hkVector4(linearImpulse.x,linearImpulse.y,linearImpulse.z,0),
			hkVector4(angularImpulse.x,angularImpulse.y,angularImpulse.z,0));
		s_dynamics.forward=in.velocity.x;s_dynamics.left=in.velocity.y;s_dynamics.yawRate=-av.z;
		s_dynamics.gear=1;s_dynamics.direction=1;s_dynamics.parkingBrake=false;
		float engineSpeed=0;
		for(unsigned i=0;i<spec.engines;++i) engineSpeed+=e->engines.side[i].speed/spec.engines;
		s_cur->drivetrain.rpm=powered&&engineSpeed>.01f?800+1900*engineSpeed:0;s_dynamics.engineOmega=DrivingDynamics::RPMToOmega(s_cur->drivetrain.rpm);
		s_cur->planarMotion.speed=out.speed*70;s_cur->drivetrain.gear=1;s_cur->drivetrain.clutch=1;s_cur->drivetrain.torqueNorm=s.throttle;s_cur->drivetrain.driveWheelMS=in.velocity.x;
		s_airborne=!s.grounded;s_heading=s_fAlpha;
		s_fPitchApply=in.nose*180/kPi;s_fRollApply=in.bank*180/kPi;
		for (int i=0;i<4;i++) { s_cur->springs.fWheelSupport[i]=s.grounded?1.0f:0;s_cur->springs.fWheelGnd[i]=s.grounded; }
		PlaneEffects::Move(e->surfaces,e->roll,e->pitch,e->rudder,dt);
		HkPoseVehicle(veh);Present(*e,s_hkRoot);
		UpdateEffects(veh,s_hkRoot,*e,in,velocity.z,up.z,dt);
		UpdateAudio(*e,in,dt);
		if (!e->reported) {
			e->reported=true;
			unsigned dialMask=0;
			for(unsigned i=0;i<PlaneInstruments::kCount;++i)
				if(Find(s_hkRoot,PlaneInstruments::kNodes[i]))dialMask|=1u<<i;
			Log("plane instruments %08X: pivots %X/F speed %s",
				e->id, dialMask, spec.dialKnots ? "KT" : "MPH");
			Log("plane %08X: body ready mass %.0f engines %u prop/gear rig %s",e->id,1/invMass,spec.engines,
				Find(s_hkRoot,spec.nodes[0].prop)&&Find(s_hkRoot,PlaneSpec::kGearNodes[0])?"found":"missing");
		}
		bool stalled=e->stallWarning.active;
		if (e->stallWarning.Update(s.stalled,s.grounded,s.alpha,dt))
			Notice(*e,"Stall: lower the nose and build airspeed.",true);
		if (stalled!=e->stallWarning.active)
			Log("plane %08X: stall warning %u airspeed %.2f alpha %.2f",e->id,e->stallWarning.active,out.speed,out.alpha);
		bool moving=s.gear>.001f&&s.gear<.999f;
		if (moving!=e->gearMoving) {
			e->gearMoving=moving;
			if (!s_cur->passiveMotion)
				PlayAttachedVehicleSound(moving?"Data\\Sound\\fx\\drivables\\smallplane\\gear.wav"
					:"Data\\Sound\\fx\\drivables\\vertibird\\gear\\lock.wav",.5f);
		}
		e->saved.velocity=velocity;e->saved.omega=omega;
		const hkQuaternion& q=body->motion.motionState.sweptTransform.rotation1;
		e->saved.rotation[0]=q.x;e->saved.rotation[1]=q.y;e->saved.rotation[2]=q.z;e->saved.rotation[3]=q.w;
		return impactResult;
	}
	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DPLN',1)) return;
		UInt32 count=0;for (const Entry& e:s_entries) if(e.id) count++;
		ser->WriteRecord32(count);
		for (Entry& e:s_entries) if(e.id) {
			e.saved.throttle=e.state.throttle;e.saved.spool=e.state.spool;
			e.saved.gear=e.state.gear;e.saved.flaps=e.state.flaps;
			e.saved.gearDown=e.state.gearDown;e.saved.flapDown=e.state.flapDown;
			VehicleSessionState* bank=SessionForVehicle(e.id);
			e.saved.resume=bank&&bank->driving;
			e.saved.running=e.saved.resume&&bank->engineDemand.running;
			e.saved.starting=e.saved.resume?bank->engineDemand.startTimer:0;
			ser->WriteRecord32(e.id);ser->WriteRecordData(&e.saved,sizeof(Saved));
		}
	}
	void Load(NVSESerializationInterface* ser,UInt32 version,UInt32 length)
	{
		if (version!=1||length<4) return;
		UInt32 count=ser->ReadRecord32();
		if (count>kCapacity||length!=4+count*(4+sizeof(Saved))) return;
		for(UInt32 i=0;i<count;i++) {
			UInt32 id=ser->ReadRecord32(),resolved=0;Saved saved;
			if (ser->ReadRecordData(&saved,sizeof(saved))!=sizeof(saved)) return;
			if (!ser->ResolveRefID(id,&resolved)||!Finite(saved.velocity)||!Finite(saved.omega)
				||Dot(saved.velocity,saved.velocity)>40000||Dot(saved.omega,saved.omega)>400
				||!std::isfinite(saved.throttle)||saved.throttle<0||saved.throttle>1
				||!std::isfinite(saved.spool)||saved.spool<0||saved.spool>1
				||!std::isfinite(saved.gear)||saved.gear<0||saved.gear>1
				||!std::isfinite(saved.flaps)||saved.flaps<0||saved.flaps>1
				||saved.gearDown>1||saved.flapDown>1||saved.resume>1||saved.running>1
				||!std::isfinite(saved.starting)||saved.starting<0||saved.starting>10) continue;
			float norm=0;for(float q:saved.rotation) norm+=q*q;
			if (!std::isfinite(norm)||norm<.99f||norm>1.01f) continue;
			Entry* e=EntryFor(resolved);if(!e) continue;
			e->saved=saved;e->state.throttle=saved.throttle;e->state.spool=saved.spool;
			e->state.gear=saved.gear;e->state.flaps=saved.flaps;
			e->state.gearDown=saved.gearDown!=0;e->state.flapDown=saved.flapDown!=0;
			e->resume=saved.resume!=0;
		}
	}
}
