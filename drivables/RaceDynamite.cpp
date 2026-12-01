#include "RideControls.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameProcess.h"
#include "nvse/GameData.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "nvse/PluginAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/ContactFilter.h"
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
#include "drivables/ConfigKeys.h"
#include "drivables/CoreState.h"
#include "drivables/DriveCamera.h"
#include "drivables/EngineUI.h"
#include "drivables/RaceDynamite.h"
#include "drivables/Racing.h"
#include "drivables/HavokPhysics.h"
#include "drivables/VehicleCombat.h"
#include "drivables/Log.h"
#include "internal/xinput.h"
#include <cstdio>
#include <cstring>

namespace Drivables::Dynamite
{
	using namespace RaceDynamite;
	constexpr UInt32 kWeapon=0xBA0F3;
	constexpr UInt32 kExplosionHitCall=0x9B0503;
	struct Owned { UInt32 id=0, base=0; };
	struct Visual { NiNode* holder=nullptr; Point position; bool lit=false, posed=false; Sound sound; };
	struct Flight {
		UInt32 id=0, base=0;
		Point previous, velocity;
		bool sampled=false, launchPending=false;
		float remaining=0, distance=0;
	};
	static Pickup s_pickups[kPickups];
	static bool s_readyLogged[kPickups]{};
	static Owned s_refs[kPickups], s_cleanup[kPickups];
	static unsigned s_pickupCount=0, s_cleanupCount=0, s_count=0, s_generation=0;
	static Hand s_hands[kRacers];
	static Rider s_riders[kRacers];
	static Visual s_visual[kRacers];
	static Flight s_flights[kFlights];
	static Threat s_threats[kFlights+kRacers];
	static unsigned s_threatCount=0;
	static UInt32 s_litBase=0, s_projectile=0, s_explosion=0;
	static bool s_active=false, s_hookReady=false, s_enabled=true;
	static UInt32 s_mainThreadId=0;
	static bool s_down=false, s_held=false, s_latched=true, s_aimCaptured=false;
	static Point s_aim;
	static const char* s_failure=nullptr;
	static int s_press=0;
	static float s_aiPoll[kRacers]{}, s_aiRelease[kRacers]{}, s_poseAge[kRacers]{};
	static unsigned s_target[kRacers]{};
	static float s_laneAfter[kRacers]{}, s_laneTarget[kRacers]{};
	static bool s_laneValid[kRacers]{};
	static bool s_escapeClear[kRacers]{};
	static CallDetour s_hit;
	using HitFn=void(__thiscall*)(Actor*,ActorHitData*,UInt8);
	struct BlastContext { UInt32 explosion=0; UInt32 hit[kRacers]{}; unsigned count=0; BlastContext* previous=nullptr; };
	static thread_local BlastContext* s_blast=nullptr;

	static TESObjectREFR* Ref(UInt32 id)
	{
		TESForm* f=id ? LookupForm(id) : nullptr;
		return f && f->GetIsReference() && !((TESObjectREFR*)f)->IsDeleted() ? (TESObjectREFR*)f : nullptr;
	}
	static BGSProjectile* ProjectileBase()
	{
		TESForm* f=LookupForm(s_projectile);
		return f && f->typeID==kFormType_BGSProjectile ? (BGSProjectile*)f : nullptr;
	}
	static void Silence(Visual& v)
	{
		if (v.sound.soundKey!=0xFFFFFFFF) ThisCall<bool>(0xAD88F0,&v.sound);
		v.sound=Sound();
	}
	static void Detach(Visual& v)
	{
		Silence(v);
		NiNode* holder=v.holder; v.holder=nullptr;
		if (!holder) return;
		if (holder->m_parent) holder->m_parent->RemoveObject(holder);
		if (!InterlockedDecrement(&holder->m_uiRefCount)) holder->Free();
	}
	static void Retire(Owned& owned)
	{
		Owned old=owned; owned={};
		TESObjectREFR* ref=Ref(old.id);
		if (!ref || !ref->baseForm || ref->baseForm->refID!=old.base) return;
		ThisCall<void>(0x565480,ref,false);
		ref=Ref(old.id);
		if (ref && ref->baseForm && ref->baseForm->refID==old.base) SafeDeleteSpawnedRef(ref);
	}
	static void __fastcall HitHook(Actor* actor, void*, ActorHitData* hit, UInt8 noHitEffect)
	{
		if (s_active && s_blast && actor && hit && (hit->flags&ActorHitData::kFlag_IsExplosionHit)
			&& hit->explosion && hit->explosion->refID==s_blast->explosion) {
			//the hull sweep owns explosion damage to surrogates; their delayed health
			//forwarding would otherwise charge the same blast to the bicycle twice.
			if (IsCombatSurrogate(actor->refID)) return;
			for (unsigned i=0;i<s_count;++i) if (s_riders[i].actor==actor->refID) {
				if (s_blast->count<kRacers) s_blast->hit[s_blast->count++]=actor->refID;
				break;
			}
		}
		((HitFn)s_hit.GetOverwrittenAddr())(actor,hit,noHitEffect);
	}
	bool InitHooks()
	{
		s_mainThreadId=GetCurrentThreadId();
		if (!s_hookReady) s_hookReady=s_hit.ReplaceCall(kExplosionHitCall,(UInt32)HitHook);
		return s_hookReady;
	}
	void ReloadSettings(const char* path)
	{
		char current[32];
		if (!GetPrivateProfileStringA("Race","bDynamitePickups","",current,sizeof current,path))
			WritePrivateProfileStringA("Race","bDynamitePickups","1",path);
		s_enabled=GetPrivateProfileIntA("Race","bDynamitePickups",1,path)!=0;
	}
	static Point LookDirection()
	{
		NiVector3 origin, direction;
		if (CameraAimRay(origin,direction)) {
			float length=std::sqrt(direction.x*direction.x+direction.y*direction.y+direction.z*direction.z);
			if (std::isfinite(length) && length>.001f) return {direction.x/length,direction.y/length,direction.z/length};
		}
		return {std::sin(s_riders[0].car.heading),std::cos(s_riders[0].car.heading),0};
	}
	static void ResetInput()
	{
		s_press=0; s_latched=true; s_down=s_held=false;
	}
	void CaptureInput(bool allowed)
	{
		OSInputGlobals* in=OSInputGlobals::GetSingleton();
		if (!in || !s_active || !allowed) { ResetInput(); return; }
		bool down=RideControls::Held(RideControls::Action::Throw);
		s_held=down;
		if (down && !s_down && !s_latched && !s_press) {
			s_press=1;
			if (s_hands[0].phase==Armed && s_hands[0].cooldown<=0) s_aimCaptured=false;
		}
		if (!down) {
			if (s_down && !s_latched && !s_aimCaptured) { s_aim=LookDirection(); s_aimCaptured=true; }
			s_latched=false;
		}
		s_down=down;
		//the native action query has no per-poll consume operation. mask only its mapped inputs.
		unsigned key=in->keyBinds[eCtrlID_AimBlock], mouse=in->mouseBinds[eCtrlID_AimBlock];
		if (key!=0xFF) in->currKeyStates[key]=in->lastKeyStates[key]=0;
		if (mouse<2 && in->ltrtButtonState) mouse=1-mouse;
		if (mouse<8) in->currButtonStates[mouse]=in->lastButtonStates[mouse]=0;
		else if (mouse==8 || mouse==9) {
			if ((mouse==8 && in->currMouseWheelScroll>0) || (mouse==9 && in->currMouseWheelScroll<0)) in->currMouseWheelScroll=0;
			if ((mouse==8 && in->lastMouseWheelScroll>0) || (mouse==9 && in->lastMouseWheelScroll<0)) in->lastMouseWheelScroll=0;
		}
		unsigned button=in->controllerBinds[eCtrlID_AimBlock];
		//use the native controller-code mapping, which differs from xinput button bit numbers.
		UInt16 mask=(UInt16)((unsigned(__stdcall*)(unsigned))0xA24080)(button);
		XINPUT_GAMEPAD_EX* states[]={ (XINPUT_GAMEPAD_EX*)0x11F35A8, (XINPUT_GAMEPAD_EX*)0x11F35B8 };
		for (auto state:states) {
			state->wButtons&=~mask;
			if (button==kXboxCtrl_LT) state->bLeftTrigger=0;
			else if (button==kXboxCtrl_RT) state->bRightTrigger=0;
			else if ((button==kXboxCtrl_LS_UP && state->sThumbLY>0) || (button==kXboxCtrl_LS_DOWN && state->sThumbLY<0)) state->sThumbLY=0;
			else if ((button==kXboxCtrl_LS_LEFT && state->sThumbLX<0) || (button==kXboxCtrl_LS_RIGHT && state->sThumbLX>0)) state->sThumbLX=0;
		}
	}
	void Paused()
	{
		ResetInput();
		for (auto& v:s_visual) Silence(v);
		for (auto& age:s_poseAge) age=0;
	}
	bool Running() { return s_active; }
	bool Busy(unsigned actor)
	{
		if (s_active) for (unsigned i=0;i<s_count;++i)
			if (s_riders[i].actor==actor) return RaceDynamite::Busy(s_hands[i]);
		return false;
	}
	bool ArmPose(unsigned actor, Point& offset, float& weight)
	{
		if (GetCurrentThreadId()!=s_mainThreadId) return false;
		if (s_active) for (unsigned i=0;i<s_count;++i) if (s_riders[i].actor==actor && RaceDynamite::Busy(s_hands[i])) {
			offset=Arm(s_hands[i]); weight=ArmWeight(s_hands[i]); return true;
		}
		return false;
	}
	void Posed(unsigned actorID, NiNode* hand)
	{
		if (!s_active || !hand || GetCurrentThreadId()!=s_mainThreadId) return;
		for (unsigned i=0;i<s_count;++i) if (s_riders[i].actor==actorID && RaceDynamite::Busy(s_hands[i])) {
			Visual& v=s_visual[i];
			v.position={hand->m_transformWorld.translate.x,hand->m_transformWorld.translate.y,hand->m_transformWorld.translate.z};
			v.posed=true; s_poseAge[i]=0;
			//model creation stays in the game-loop update, never in the pose hook.
			return;
		}
	}
	static bool ShowHand(unsigned i)
	{
		unsigned generation=s_generation;
		Visual& v=s_visual[i]; Hand& h=s_hands[i];
		if (h.phase<Preparing || h.phase>Throwing) { if (v.holder) Detach(v); return false; }
		TESObjectREFR* actor=Ref(s_riders[i].actor);
		if (!actor || !actor->IsActor() || !actor->GetRefNiNode()) { Detach(v); return false; }
		static NiFixedString name=NiFixedString::Intern("Bip01 L Hand");
		NiAVObject* node=actor->GetRefNiNode()->GetObjectByName(&name);
		NiNode* hand=node ? node->GetNiNode() : nullptr;
		if (!hand) { Detach(v); return false; }
		bool lit=h.phase!=Preparing;
		if (v.holder && (v.holder->m_parent!=hand || v.lit!=lit)) Detach(v);
		if (!v.holder) {
			TESForm* base=LookupForm(lit ? s_litBase : kWeapon);
			if (!base || (lit ? base->typeID!=kFormType_TESObjectSTAT : base->typeID!=kFormType_TESObjectWEAP)) return false;
			TESModel* model=lit ? &((TESObjectSTAT*)base)->model : (TESModel*)&((TESObjectWEAP*)base)->textureSwap;
			NiNode* holder=CdeclCall<NiNode*>(0xA5F030);
			if (!holder) return false;
			InterlockedIncrement(&holder->m_uiRefCount);
			holder->m_blockName=NiFixedString::Intern("DrvRaceDynamite");
			holder->m_transformLocal.rotate=NiMatrix33(.396343f,-.911457f,-.110260f,
				-.342543f,-.258229f,.903317f,-.851808f,-.320254f,-.414561f);
			holder->m_transformLocal.translate={8.488120f,2.367695f,-4.834615f};
			holder->m_transformLocal.scale=1;
			hand->AddObject(holder,true);
			NiAVObject* visual=CdeclCall<NiAVObject*>(0x4AEED0,base,model,-1,actor,holder);
			if (generation!=s_generation || !visual || visual->m_parent!=holder) {
				if (holder->m_parent) holder->m_parent->RemoveObject(holder);
				if (!InterlockedDecrement(&holder->m_uiRefCount)) holder->Free();
				return false;
			}
			v.holder=holder; v.lit=lit;
			NiUpdateData update; holder->UpdateDownwardPass(update,0);
		}
		if (lit && v.sound.soundKey==0xFFFFFFFF) {
			auto base=ProjectileBase();
			if (base && base->soundCountDown) {
				BSAudioManager::Get()->InitSoundForm(v.sound,base->soundCountDown->refID,BSGameSound::kFlag_Loop);
				if (v.sound.soundKey!=0xFFFFFFFF) { v.sound.SetNiNode(v.holder); v.sound.Play(); }
			}
		}
		return true;
	}
	static Point Origin(unsigned i)
	{
		if (s_visual[i].posed && s_poseAge[i]<.2f && Distance(s_visual[i].position,s_riders[i].car.p)<250)
			return s_visual[i].position;
		Point p=s_riders[i].car.p; p.z+=90; return p;
	}
	static bool ClearThrow(const Rider& rider, Point origin, Point velocity, float time, float gravity)
	{
		TESObjectREFR* bike=Ref(rider.car.id);
		if (!bike) return false;
		unsigned filter=VehicleFilterInfo(bike,37);
		Point previous=origin;
		for (unsigned n=1;n<=4;++n) {
			float t=time*n/4;
			Point p=origin+velocity*t; p.z-=.5f*gravity*t*t;
			float fraction=1; bool complete=false; TESObjectREFR* owner=nullptr;
			bool hit=ProbeRay(previous.x,previous.y,previous.z,p.x,p.y,p.z,filter,&fraction,nullptr,&owner,
				nullptr,nullptr,nullptr,false,&complete);
			if (!complete || (hit && n<4 && (!owner || (owner->refID!=rider.car.id && owner->refID!=rider.actor)))) return false;
			previous=p;
		}
		return true;
	}
	static bool Fire(unsigned i, Release release, const Track* track)
	{
		auto base=ProjectileBase();
		TESForm* weapon=LookupForm(kWeapon);
		TESObjectREFR* source=Ref(s_riders[i].actor), *bike=Ref(s_riders[i].car.id);
		if (!base || !weapon || weapon->typeID!=kFormType_TESObjectWEAP || !source || !bike || !bike->parentCell) return false;
		unsigned slot=kFlights;
		for (unsigned n=0;n<kFlights;++n) if (!s_flights[n].id || !Ref(s_flights[n].id)) { slot=n; break; }
		if (slot==kFlights) return false;
		Point origin=Origin(i), forward={std::sin(s_riders[i].car.heading),std::cos(s_riders[i].car.heading),0};
		Point velocity=s_riders[i].velocity;
		if (!release.drop) {
			if (!i) {
				Point aim=s_aimCaptured ? s_aim : LookDirection();
				velocity=velocity+aim*base->speed;
			} else {
				velocity=velocity+forward*(base->speed*.65f*release.direction);
				velocity.z+=base->speed*.38f;
			}
			if (track && i && s_target[i]<s_count) {
				Point aim;
				if (Aim(*track,s_riders[i],s_riders[s_target[i]],origin,release.fuse,base->speed,
					686*base->gravity,base->explosion->radius,release.direction,aim)
					&& ClearThrow(s_riders[i],origin,aim,release.fuse,686*base->gravity)) velocity=aim;
				else {
					//a lost target gets a lateral discard, away from the road centre.
					float side=s_riders[i].car.lateral>=0 ? 1.0f : -1.0f;
					velocity=s_riders[i].velocity+Point{forward.y,-forward.x,0}*(side*base->speed*.8f);
					velocity.z=base->speed*.35f;
				}
			}
		}
		NiVector3 nativeVelocity{velocity.x,velocity.y,velocity.z};
		float yaw=std::atan2(velocity.x,velocity.y), pitch=-std::atan2(velocity.z,(std::max)(1.0f,std::hypot(velocity.x,velocity.y)));
		using Spawn=Projectile*(__cdecl*)(BGSProjectile*,TESObjectREFR*,UInt32,TESObjectWEAP*,
			float,float,float,float,float,UInt32,UInt32,UInt32,UInt32,float,float,TESObjectCELL*);
		unsigned generation=s_generation;
		Projectile* shot=((Spawn)0x9BCA60)(base,source,0,(TESObjectWEAP*)weapon,
			origin.x,origin.y,origin.z,pitch,yaw,0,0,0,0,1.0f,1.0f,bike->parentCell);
		if (!shot) return false;
		if (generation!=s_generation) return true;
		//Do3DLoaded seeds native launch motion. replace it once with the complete
		//world velocity, using the native game-unit-to-havok scene velocity setter.
		shot->detonationTime=release.fuse;
		NiNode* root=shot->GetRefNiNode();
		if (root) CdeclCall<void>(0x62B8D0,root,&nativeVelocity,true);
		if (generation!=s_generation) return true;
		s_flights[slot]={shot->refID,s_projectile,origin,velocity,true,!root,release.fuse,s_riders[i].car.distance};
		Log("race dynamite: release rider %08X shot %08X dir %d drop %u fuse %.2f pos %.1f/%.1f/%.1f velocity %.1f/%.1f/%.1f",
			s_riders[i].actor,shot->refID,release.direction,release.drop,release.fuse,origin.x,origin.y,origin.z,velocity.x,velocity.y,velocity.z);
		return true;
	}
	void Stop(bool worldReset)
	{
		bool wasActive=s_active; s_active=false; unsigned generation=++s_generation;
		for (unsigned i=0;i<kRacers;++i) {
			if (!worldReset && wasActive && s_hands[i].phase>=Lit && s_hands[i].phase<=Throwing)
				Fire(i,{true,true,s_hands[i].fuse,s_hands[i].direction},nullptr);
			if (generation!=s_generation) return;
			Detach(s_visual[i]); s_visual[i]={}; s_hands[i]={}; s_riders[i]={}; s_poseAge[i]=0;
		}
		for (auto& ref:s_refs) {
			if (!worldReset) Retire(ref); else ref={};
			if (generation!=s_generation) return;
		}
		for (auto& flight:s_flights) flight={};
		s_pickupCount=s_count=s_threatCount=0; s_press=0; s_failure=nullptr; s_aimCaptured=false;
		if (worldReset) s_cleanupCount=0;
	}
	void Start(const Track& track, unsigned worldID, unsigned pickupBase, unsigned litBase, unsigned projectileBase)
	{
		Stop();
		Log("race dynamite: start enabled %u world %08X pickup %08X lit %08X projectile %08X",s_enabled,worldID,pickupBase,litBase,projectileBase);
		if (!s_enabled) return;
		if (!InitHooks()) {
			s_failure="DYNAMITE UNAVAILABLE";
			Log("race dynamite: startup FAILED: explosion hit call opcode %02X",*(UInt8*)kExplosionHitCall); return;
		}
		TESForm* weapon=LookupForm(kWeapon), *pickup=LookupForm(pickupBase), *world=LookupForm(worldID), *projectile=LookupForm(projectileBase);
		if (!weapon || weapon->typeID!=kFormType_TESObjectWEAP || !pickup || pickup->typeID!=kFormType_TESObjectSTAT
			|| !world || world->typeID!=kFormType_TESWorldSpace || !projectile || projectile->typeID!=kFormType_BGSProjectile || !DataHandler::GetSingleton()) {
			s_failure="DYNAMITE PICKUPS UNAVAILABLE";
			Log("race dynamite: startup FAILED: forms weapon %08X type %u pickup %08X type %u world %08X type %u projectile %08X type %u data %u",
				kWeapon,weapon?weapon->typeID:255,pickupBase,pickup?pickup->typeID:255,worldID,world?world->typeID:255,
				projectileBase,projectile?projectile->typeID:255,DataHandler::GetSingleton()!=nullptr); return;
		}
		//the race owns its timed projectile; impact-dynamite mods change the weapon's base at runtime.
		BGSProjectile* base=(BGSProjectile*)projectile;
		if (base->type!=BGSProjectile::eProjType_Lobber || !base->explosion || !(base->projFlags&BGSProjectile::kFlags_AltTrigger)
			|| !std::isfinite(base->altTimer) || base->altTimer<=0 || !std::isfinite(base->speed) || base->speed<=0) {
			s_failure="DYNAMITE UNAVAILABLE";
			Log("race dynamite: startup FAILED: projectile %08X type %u flags %04X explosion %08X timer %.3f speed %.3f",
				base?base->refID:0,base?base->type:0,base?base->projFlags:0,base&&base->explosion?base->explosion->refID:0,
				base?base->altTimer:0,base?base->speed:0); return;
		}
		s_projectile=base->refID; s_explosion=base->explosion->refID; s_litBase=litBase;
		s_pickupCount=Place(track,s_pickups);
		unsigned generation=s_generation, spawned=0;
		for (unsigned i=0;i<s_pickupCount;++i) {
			s_readyLogged[i]=false;
			Point p=s_pickups[i].p; NiVector3 pos{p.x,p.y,p.z+55}, rot{0,0,0};
			TESObjectREFR* ref=ThisCall<TESObjectREFR*>(0x4698A0,DataHandler::GetSingleton(),pickup,&pos,&rot,
				(TESObjectCELL*)nullptr,(TESWorldSpace*)world,(TESObjectREFR*)nullptr,0,(ExtraDataList*)nullptr);
			if (generation!=s_generation) return;
			if (ref) { s_refs[i]={ref->refID,pickupBase}; ++spawned; ThisCall<void>(0x565480,ref,true); }
			else s_pickups[i].readyAt=1e30f;
			Log("race dynamite: station %u ref %08X at %.1f/%.1f/%.1f route %.0f lane %.0f",i,s_refs[i].id,pos.x,pos.y,pos.z,s_pickups[i].distance,s_pickups[i].lateral);
			if (generation!=s_generation) return;
		}
		s_active=spawned>0; Paused();
		if (!s_active) s_failure="DYNAMITE PICKUPS UNAVAILABLE";
		for (unsigned i=0;i<kRacers;++i) { s_aiPoll[i]=.2f+i*.137f; s_laneAfter[i]=0; s_laneValid[i]=s_escapeClear[i]=false; }
		Log("race dynamite: %u/%u stations spawned, projectile %08X explosion %08X fuse %.2f speed %.0f control Aim",
			spawned,s_pickupCount,s_projectile,s_explosion,base->altTimer,base->speed);
	}
	void Update(const Track& track, const Rider* riders, unsigned count, float now, float dt)
	{
		if (!s_active || !std::isfinite(dt) || dt<=0) return;
		unsigned generation=s_generation;
		s_count=(std::min)(count,kRacers);
		for (unsigned i=0;i<s_count;++i) {
			Rider old=s_riders[i]; s_riders[i]=riders[i];
			s_riders[i].slot=i; s_riders[i].previous=old.car.p;
			s_riders[i].continuous=old.eligible && riders[i].eligible && old.car.id==riders[i].car.id;
			s_poseAge[i]+=dt;
		}
		for (unsigned i=0;i<s_pickupCount;++i) {
			TESObjectREFR* ref=Ref(s_refs[i].id);
			if (!ref || !ref->baseForm || ref->baseForm->refID!=s_refs[i].base || !ref->GetRefNiNode() || ref->GetDisabled()) continue;
			if (!s_readyLogged[i]) {
				s_readyLogged[i]=true;
				Log("race dynamite: station %u ready ref %08X at %.2f",i,ref->refID,now);
			}
			int collected=Collect(s_pickups[i],s_riders,s_hands,s_count,now,dt);
			if (collected>=0) {
				Log("race dynamite: pickup %u rider %08X lap %u at %.2f",i,s_riders[collected].actor,s_riders[collected].lap,now);
				if (!collected) PlayOneShotVol("Data\\Sound\\fx\\ui\\hacking\\ui_hacking_passgood.wav",.6f);
			}
			ref=Ref(s_refs[i].id);
			if (ref && ref->baseForm && ref->baseForm->refID==s_refs[i].base)
				if (NiNode* root=ref->GetRefNiNode()) root->SetHidden(now<s_pickups[i].readyAt);
		}
		auto base=ProjectileBase(); if (!base || !base->explosion) { Stop(); return; }
		s_threatCount=0;
		for (auto& flight:s_flights) {
			TESObjectREFR* ref=Ref(flight.id);
			if (!ref || !ref->baseForm || ref->baseForm->refID!=flight.base || ref->typeID!=kFormType_GrenadeProjectile) { flight={}; continue; }
			auto shot=(Projectile*)ref;
			if (flight.launchPending) {
				flight.remaining=(std::max)(0.0f,flight.remaining-dt);
				NiNode* root=shot->GetRefNiNode();
				if (!root) continue;
				NiVector3 velocity{flight.velocity.x,flight.velocity.y,flight.velocity.z};
				CdeclCall<void>(0x62B8D0,root,&velocity,true);
				shot->detonationTime=flight.remaining; flight.launchPending=false;
			}
			if (shot->detonationTime<=0 || shot->detonationTime>10) { flight={}; continue; }
			Point pos{ref->position.x,ref->position.y,ref->position.z};
			if (flight.sampled) flight.velocity=(pos-flight.previous)*(1/dt);
			flight.previous=pos; flight.sampled=true;
			Sample floor=Project(track,pos,flight.distance); flight.distance=floor.distance;
			s_threats[s_threatCount++]={pos,flight.velocity,shot->detonationTime,base->explosion->radius,true,686*base->gravity,floor.p.z,0};
		}
		for (unsigned i=0;i<s_count;++i) {
			Hand& h=s_hands[i]; const Rider rider=s_riders[i];
			if (i && (s_aiPoll[i]-=dt)<=0) {
				s_aiPoll[i]=.35f+i*.017f;
				if (h.phase==Armed && h.cooldown<=0 && rider.eligible && rider.car.speed>3 && s_escapeClear[i]) {
					bool found=false;
					for (unsigned n=0;n<s_count && !found;++n) if (n!=i) for (int direction:{1,-1}) {
						Point velocity;
						if (!Aim(track,rider,s_riders[n],Origin(i),1.15f,base->speed,686*base->gravity,base->explosion->radius,direction,velocity)
							|| !ClearThrow(rider,Origin(i),velocity,1.15f,686*base->gravity)) continue;
						if (Begin(h,direction)) { s_target[i]=n; s_aiRelease[i]=1.15f; found=true; break; }
					}
				}
			}
			if (!i && s_press) {
				bool begun=rider.eligible && Begin(h,1);
				Log("race dynamite: player Aim pressed phase %u eligible %u cooldown %.2f begun %u",(unsigned)h.phase,rider.eligible,h.cooldown,begun);
				s_press=0;
			}
			if (!i && (h.phase==Preparing || h.phase==Lit)) {
				Point aim=s_aimCaptured ? s_aim : LookDirection();
				h.direction=Dot(aim,{std::sin(rider.car.heading),std::cos(rider.car.heading),0})<0 ? -1 : 1;
			}
			bool model=ShowHand(i);
			if (generation!=s_generation) return;
			bool held=i ? h.fuse>s_aiRelease[i]+kRelease || h.phase==Preparing : s_held;
			Phase before=h.phase;
			Release release=Step(h,dt,rider.eligible,held,model && s_visual[i].posed && s_poseAge[i]<.2f,base->altTimer);
			if (before==Preparing && h.phase==Lit) {
				bool lit=ShowHand(i);
				if (generation!=s_generation) return;
				if (!lit) { h.phase=Armed; h.age=h.fuse=0; }
				else Log("race dynamite: lit rider %08X dir %d fuse %.2f",rider.actor,h.direction,h.fuse);
			}
			if (release.fire) {
				if (!Fire(i,release,&track)) Log("race dynamite: native launch FAILED rider %08X",rider.actor);
				if (generation!=s_generation) return;
				Detach(s_visual[i]);
			}
			if (h.phase==Lit || h.phase==Throwing)
				s_threats[s_threatCount++]={Origin(i),rider.velocity,h.fuse,base->explosion->radius,true,686*base->gravity,rider.car.p.z,rider.car.id};
		}
	}
	bool Lane(unsigned vehicle, const Track& track, const Car* traffic, unsigned count, float now, float& target)
	{
		if (s_active) for (unsigned i=1;i<s_count;++i) if (s_riders[i].car.id==vehicle) {
			if (now>=s_laneAfter[i]) {
				s_laneAfter[i]=now+.15f;
				auto base=ProjectileBase();
				s_escapeClear[i]=base && s_hands[i].phase==Armed && s_hands[i].cooldown<=0
					&& Escape(track,s_riders[i].car,traffic,count,base->altTimer+kIgnition);
				s_laneValid[i]=RaceDynamite::Lane(track,s_riders[i],s_hands[i],s_pickups,s_pickupCount,
					s_threats,s_threatCount,traffic,count,now,s_laneTarget[i]);
			}
			target=s_laneTarget[i]; return s_laneValid[i];
		}
		return false;
	}
	void Hud(char* text, unsigned capacity)
	{
		if (!capacity) return; *text=0;
		if (s_failure) { std::snprintf(text,capacity,"%s",s_failure); return; }
		if (!s_active || !s_count) return;
		const Hand& h=s_hands[0];
		if (h.phase==Lit || h.phase==Throwing) std::snprintf(text,capacity,"DYNAMITE LIT: %.1f s  |  RELEASE TO THROW",h.fuse);
		else if (Occupied(h) && h.cooldown>0) std::snprintf(text,capacity,"DYNAMITE READY  |  COOLDOWN %.1f s",h.cooldown);
		else if (Occupied(h)) {
			char binding[256]={}; ControlPushText(eCtrlID_AimBlock,binding);
			std::snprintf(text,capacity,"DYNAMITE READY  |  HOLD %s, RELEASE TO THROW WHERE YOU LOOK",*binding?binding:"Aim");
		}
		else std::snprintf(text,capacity,"DYNAMITE EMPTY  |  RIDE THROUGH A GLOWING BUNDLE");
		for (unsigned i=0;i<s_threatCount;++i) {
			const auto& t=s_threats[i];
			if (t.holder==s_riders[0].car.id) continue;
			Point delta=t.p-s_riders[0].car.p;
			if (Distance(t.p,s_riders[0].car.p)>t.radius+1000) continue;
			float along=Dot(delta,{std::sin(s_riders[0].car.heading),std::cos(s_riders[0].car.heading),0});
			unsigned used=(unsigned)std::strlen(text);
			std::snprintf(text+used,capacity-used,"  |  LIT DYNAMITE %s %.1f s",along>=0 ? "AHEAD" : "BEHIND",t.fuse); break;
		}
	}
	static bool Blocked(Explosion* explosion, const Rider& rider)
	{
		Point target=rider.car.p; target.z+=70;
		NiVector3 at=explosion->position;
		float fraction=1; TESObjectREFR* owner=nullptr; bool complete=false;
		bool hit=ProbeRay(at.x,at.y,at.z+4,target.x,target.y,target.z,6,&fraction,nullptr,&owner,nullptr,nullptr,nullptr,false,&complete);
		return !complete || (hit && fraction<.97f && (!owner || (owner->refID!=rider.car.id && owner->refID!=rider.actor)));
	}
	bool BlastBlocked(Explosion* explosion, unsigned vehicle)
	{
		if (s_active && explosion && explosion->baseForm && explosion->baseForm->refID==s_explosion)
			for (unsigned i=0;i<s_count;++i) if (s_riders[i].car.id==vehicle) return Blocked(explosion,s_riders[i]);
		return false;
	}
	void ApplyExplosion(Explosion* explosion, void(__thiscall* original)(Explosion*))
	{
		if (!s_active || !s_hookReady || !explosion || !explosion->baseForm || explosion->baseForm->refID!=s_explosion
			|| GetCurrentThreadId()!=s_mainThreadId) { original(explosion); return; }
		//a later replacement can remove hit accounting. do not add damage if the
		//call no longer enters this adapter; never reclaim another plugin's hook.
		if (*(UInt8*)kExplosionHitCall!=0xE8 || kExplosionHitCall+5+*(SInt32*)(kExplosionHitCall+1)!=(UInt32)HitHook) {
			original(explosion); return;
		}
		unsigned generation=s_generation, count=s_count; Rider riders[kRacers];
		for (unsigned i=0;i<count;++i) riders[i]=s_riders[i];
		UInt32 id=explosion->refID;
		BlastContext context; context.explosion=id; context.previous=s_blast; s_blast=&context;
		struct Scope { BlastContext* old; ~Scope() { s_blast=old; } } scope{context.previous};
		original(explosion);
		for (unsigned i=0;i<count && generation==s_generation;++i) {
			TESObjectREFR* ref=Ref(id);
			if (!ref || !ref->IsExplosion()) break;
			explosion=(Explosion*)ref;
			const auto& rider=riders[i];
			if (!rider.eligible || Blocked(explosion,rider)) continue;
			Point at=rider.car.p; at.z+=70; Point origin{explosion->position.x,explosion->position.y,explosion->position.z};
			Point delta=at-origin; float distance=std::sqrt(Dot(delta,delta)+delta.z*delta.z);
			if (distance>=explosion->radius) continue;
			float falloff=CdeclCall<float>(0x647920,explosion->radius,distance);
			bool native=false; for (unsigned n=0;n<context.count;++n) if (context.hit[n]==rider.actor) native=true;
			TESObjectREFR* actorRef=Ref(rider.actor);
			Actor* actor=actorRef && actorRef->IsActor() ? (Actor*)actorRef : nullptr;
			if (!actor || actor->GetDead()) continue;
			if (!native) {
				float damage=ThisCall<float>(0x9B0F80,explosion)*falloff;
				Actor* source=explosion->sourceRef && explosion->sourceRef->IsActor() ? (Actor*)explosion->sourceRef : nullptr;
				unsigned sourceID=source ? source->refID : 0;
				ActorHitData hit;
				ThisCall<void>(0x9B4D90,&hit);
				CdeclCall<void>(0x9B5770,&hit,source,actor,explosion,damage);
				if (generation!=s_generation || Ref(rider.actor)!=actor || Ref(id)!=explosion) break;
				if (source && Ref(sourceID)!=source) hit.source=nullptr;
				((HitFn)s_hit.GetOverwrittenAddr())(actor,&hit,0);
			}
			if (generation!=s_generation) break;
			Racing::DynamiteBlast(rider.car.id,rider.actor,origin,falloff);
			Log("race dynamite: blast %08X rider %08X distance %.1f falloff %.2f native %u",id,rider.actor,distance,falloff,native);
		}
	}
	void Save(NVSESerializationInterface* ser)
	{
		Owned refs[kPickups]; unsigned count=0;
		for (auto ref:s_refs) if (ref.id) refs[count++]=ref;
		if (count && ser->OpenRecord('DRDY',1)) { ser->WriteRecord32(count); ser->WriteRecordData(refs,count*sizeof(Owned)); }
	}
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		s_cleanupCount=0;
		if (version!=1 || length<4) return;
		UInt32 count=ser->ReadRecord32();
		if (count>kPickups || length!=4+count*sizeof(Owned)) return;
		for (unsigned i=0;i<count;++i) {
			Owned ref;
			if (ser->ReadRecordData(&ref,sizeof ref)!=sizeof ref) break;
			if (ser->ResolveRefID(ref.id,&ref.id) && ser->ResolveRefID(ref.base,&ref.base)) s_cleanup[s_cleanupCount++]=ref;
		}
	}
	void Cleanup()
	{
		unsigned count=s_cleanupCount, generation=s_generation; s_cleanupCount=0;
		Owned refs[kPickups];
		for (unsigned i=0;i<count;++i) { refs[i]=s_cleanup[i]; s_cleanup[i]={}; }
		for (unsigned i=0;i<count && generation==s_generation;++i) Retire(refs[i]);
	}
}
