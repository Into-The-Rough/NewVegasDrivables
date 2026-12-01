#include "internal/prefix.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/CarCrushClimb.h"
#include "drivables/CarCrush.h"
#include "drivables/CarCrushContact.h"
#include "drivables/ContactSampling.h"
#include "drivables/Tracks.h"
#include "drivables/SceneQueries.h"
#include "drivables/FlightQuery.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "internal/RagdollSpring.h"
#include "dynamics/CarCrushMount.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/HavokUnits.h"
#include "dynamics/SuspensionContactShadow.h"

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::CarCrushClimb
{
	using namespace TrackClimb;
	using Vector=TrackClimb::Vector;
	constexpr float kContact=4, kExit=12, kInset=12, kMaxTrackReach=600, kApproachCosine=.05f, kRefineYawSlack=.1f, kRadians=.0174532925f;
	constexpr unsigned kTyreArcSamples=3*kSamples;
	//havok contact impulses jitter per step, a face press is averaged over this many seconds
	constexpr float kPressTime=.1f;
	struct Entry { UInt32 owner=0; Vector point{},track{}; float rise=0; bool edge=false; };
	struct Encounter {
		UInt32 id=0,owners[4]{};
		std::uintptr_t body=0,root=0;
		unsigned count=0,phase=0;
		int direction=0;
		float pitch=0,roll=0,report=0,stalled=0;
		unsigned snapshots=0;
		unsigned samples=0,hits=0,ready=0,unsupported=0,refused=0,queryStage=0;
		UInt32 candidate=0,hullOwner=0;
		unsigned groundHits=0; float targetBottom=0,groundTop=0;
		bool response=false,refined=false;
		float clearanceYaw=0,capacity[CarCrushMount::kPoints]{};
		//travel speed the drive left the hull with, and the push a face took off it since
		float pressSpeed=NAN,press=0;
		FlightShell::CastResult clearance;
		Vector low{},high{};
	};
	static Encounter s_encounters[6];
	static unsigned s_epoch=0;
	static bool s_busy=false;
	struct Guard { Guard(){s_busy=true;} ~Guard(){s_busy=false;} };
	static NiVector3 Read(Vector p) { return {p.x,p.y,p.z}; }
	static Vector Read(const hkVector4& p) { return {p.x,p.y,p.z}; }
	static Vector Axis(const NiTransform& world,unsigned axis) {
		Vector v{}; (&v.x)[axis]=1;
		NiVector3 out(world.rotate.MultiplyVector(_mm_set_ps(0,v.z,v.y,v.x)));
		return {out.x,out.y,out.z};
	}
	float LongitudinalSpeed(TESObjectREFR* vehicle) {
		UInt8* wrapper=nullptr; NiAVObject* root=nullptr;
		auto body=(hkpRigidBody*)HkResolveBody(vehicle,&wrapper,&root);
		float units=70*kHavokPerGameVel*s_hkImpScale;
		if (!body || !root || !std::isfinite(units) || units<=0) return NAN;
		Vector axis=Axis(root->m_transformWorld,0); axis.z=0;
		return Normalize(axis) ? Dot(Read(body->motion.linVelocity),axis)/units : NAN;
	}
	static bool Live(UInt32 id,TESObjectREFR* ref,hkpRigidBody* body,NiAVObject* root) {
		UInt8* wrapper=nullptr; NiAVObject* current=nullptr; TESObjectREFR* owner=nullptr;
		return HkResolveBodyByID(id,&wrapper,&current,&owner)==(UInt8*)body && owner==ref && current==root
			&& RagdollSpring::WritableWorld(body);
	}
	static Encounter* Find(UInt32 id) {
		for (auto& e:s_encounters) if (e.id==id) return &e;
		return nullptr;
	}
	static bool AddOwner(Encounter& e,UInt32 id) {
		for (unsigned i=0;i<e.count;++i) if (e.owners[i]==id) return true;
		if (!id || e.count==_countof(e.owners)) return false;
		e.owners[e.count++]=id; return true;
	}
	bool Supports(const Config& c) {
		//loader tracks must push loads; crushing fixes them in place
		return !c.industrialMachine && std::isfinite(c.mass) && c.mass>0 && (c.monsterTruck
			|| (c.tracked && std::isfinite(s_cfgGlobal.carCrushMinMass)
				&& s_cfgGlobal.carCrushMinMass>=0 && c.mass>=s_cfgGlobal.carCrushMinMass));
	}
	static bool Eligible(const Config& c,const Input& in) {
		return s_cfgGlobal.carCrush && s_cfgGlobal.carCrushCollision && !s_cfgGlobal.carCrushDebugNudge && Supports(c)
			&& std::isfinite(in.dt) && in.dt>0 && std::isfinite(in.throttle)
			&& std::fabs(in.throttle)>=.1f && std::isfinite(in.brake) && in.brake<=0 && in.powered;
	}
	static unsigned Points(const Config& c) { return c.monsterTruck ? CarCrushMount::kPoints : 2; }
	//tank tracks climb per side, monster tyres per wheel in patch order
	//foot is the tyre's lowest point, the height a tyre still has to climb is measured from it
	static unsigned LeadingArc(TESObjectREFR* vehicle,const Config& c,NiAVObject* root,unsigned index,int direction,Sample (&out)[kTyreArcSamples],float& foot) {
		unsigned side=index&1;
		foot=NAN;
		if (!c.monsterTruck) {
			Sample arc[kSamples]; Vector forward;
			unsigned count=Tracks::ClimbArc(vehicle,root,side,direction,arc,forward);
			for (unsigned i=0;i<count;++i) out[i]=arc[i];
			return count;
		}
		const auto& world=root->m_transformWorld;
		bool front=index<2;
		float radius=front ? c.wheelRadF : c.wheelRadR;
		float width=front ? c.wheelHalfWidthF : c.wheelHalfWidthR;
		float axle=front ? EffectiveDynamicsFrontDistance(c) : -EffectiveDynamicsRearDistance(c);
		float half=SuspensionContactShadow::AxleHalfTrack(index,
			EffectiveDynamicsHalfTrack(c),c.suspensionHalfTrackF,c.suspensionHalfTrackR);
		for (float value:{world.scale,radius,half,width}) if (!std::isfinite(value) || value<=0) return 0;
		if (!std::isfinite(axle)) return 0;
		NiVector3 hub(world.rotate.MultiplyVector(_mm_set_ps(0,radius,side ? -half : half,axle)));
		foot=world.translate.z+(hub.z-radius)*world.scale;
		if (!std::isfinite(foot)) return 0;
		for (unsigned lane=0;lane<3;++lane) for (unsigned i=0;i<kSamples;++i) {
			float radial=radius-(lane==1 ? 0 : 3); //authored shoulder bevel
			if (radial<=0) return 0;
			float dz=radial*(-.8f+.32f*i),z=radius+dz;
			float x=std::sqrt((std::max)(0.f,radial*radial-dz*dz))*direction;
			float y=(side ? -half : half)+(int(lane)-1)*width;
			NiVector3 point(world.rotate.MultiplyVector(_mm_set_ps(0,z,y,axle+x)));
			auto& sample=out[lane*kSamples+i];
			sample.point=Add({world.translate.x,world.translate.y,world.translate.z},{point.x,point.y,point.z},world.scale);
			if (!BodyDent::Finite(sample.point)) return 0;
		}
		return kTyreArcSamples;
	}
	static bool SupportedTarget(TESObjectREFR* target,TESObjectREFR* crusher,UInt32 filter,Encounter& e) {
		FlightShell::Vec3 low,high;
		if (!FlightQuery::ReadShapeAabb(target,low,high,true)) return false;
		unsigned hits=0; e.targetBottom=low.z; e.groundTop=low.z; e.groundHits=0;
		for (unsigned i=0;i<4;++i) {
			NiVector3 point{low.x+(high.x-low.x)*(i&1 ? .75f : .25f),
				low.y+(high.y-low.y)*(i&2 ? .75f : .25f),low.z};
			GroundProbePolicy policy; policy.parkedSupport=true; policy.above=8; policy.below=24; policy.axleZ=low.z+8;
			float height=0; GroundContactTrace trace;
			if (SceneQueries::ProbeGroundSelected({}, {point,filter,target,crusher,&policy},
				{&height,nullptr,nullptr,nullptr,nullptr,nullptr,&trace})) {
				e.groundTop=height;
				if (std::fabs(height-low.z)<=24) ++hits;
			}
		}
		e.groundHits=hits; return hits>=3;
	}
	static bool Claim(UInt32 target,TESObjectREFR* vehicle,const Input& in,Encounter& e) {
		if (!target || target==vehicle->refID || !CarCrush::IsReady(target)) return false;
		e.candidate=target; ++e.ready;
		if (CarCrush::IsCrushed(target)) return true;
		auto form=LookupForm(target);
		if (!form || !form->GetIsReference() || !SupportedTarget((TESObjectREFR*)form,vehicle,in.filter,e)) {
			++e.unsupported; return false;
		}
		bool claimed=CarCrush::TryClaim(target);
		if (!claimed) ++e.refused;
		return claimed;
	}
	static Entry HullContact(TESObjectREFR* vehicle,hkpRigidBody* body,Vector forward,Encounter& e) {
		FlightShell::CastRequest query;
		const auto& position=body->motion.motionState.transform.translation;
		query.startPos={position.x*HavokUnits::kGameUnitsPerPosition,position.y*HavokUnits::kGameUnitsPerPosition,position.z*HavokUnits::kGameUnitsPerPosition};
		query.endPos={query.startPos.x+forward.x*kContact,query.startPos.y+forward.y*kContact,query.startPos.z+forward.z*kContact};
		FlightQuery::Params params;
		params.driveSurface=true; params.driveDirection={forward.x*kContact,forward.y*kContact,forward.z*kContact};
		params.driveOrigin=query.startPos;
		FlightShell::CastResult hit;
		bool valid=FlightQuery::Execute(vehicle,query,hit,params);
		e.queryStage=hit.stage;
		if (!valid || !hit.valid || (hit.rejectMask&(FlightShell::kReject_NonFinite|FlightShell::kReject_OutOfRange))) return {};
		UInt32 owner=hit.startOverlap ? hit.startRefID : hit.hasObstruction ? hit.obstructionRefID : 0;
		auto normal=hit.startOverlap ? hit.startNormal : hit.obstructionNormal;
		auto point=hit.startOverlap ? hit.startPoint : hit.obstructionPoint;
		e.hullOwner=owner;
		if (!owner || !CarCrush::IsReady(owner) || !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)
			|| normal.x*forward.x+normal.y*forward.y+normal.z*forward.z>=-kApproachCosine) return {};
		Entry result; result.owner=owner; result.point={point.x,point.y,point.z}; return result;
	}
	static bool Leading(TESObjectREFR* vehicle,hkpRigidBody* body,NiAVObject* root,const Config& config,
		const Input& in,Encounter& encounter,Entry (&entry)[CarCrushMount::kPoints])
	{
		const UInt32 vehicleID=vehicle->refID;
		const unsigned epoch=s_epoch;
		const int direction=in.throttle>0 ? 1 : -1;
		Vector forward=Axis(root->m_transformWorld,0); forward.z=0;
		if (!Normalize(forward)) return true;
		forward=Add({},forward,(float)direction);
		Entry hull=HullContact(vehicle,body,forward,encounter);
		if (s_epoch!=epoch || encounter.id!=vehicleID || !Live(vehicleID,vehicle,body,root)) return false;
		const unsigned points=Points(config);
		Sample arcs[CarCrushMount::kPoints][kTyreArcSamples]; unsigned counts[CarCrushMount::kPoints]{};
		float feet[CarCrushMount::kPoints];
		unsigned nearestSide=points,nearestSample=0; float nearest=1e9f;
		for (unsigned side=0;side<points;++side) {
			counts[side]=LeadingArc(vehicle,config,root,side,direction,arcs[side],feet[side]);
			float best=1e9f;
			for (unsigned i=0;i<counts[side];++i) {
				const auto& sample=arcs[side][i]; ++encounter.samples;
				float reach=kContact;
				if (hull.owner) {
					Vector delta=Add(hull.point,sample.point,-1);
					float distance=Dot(delta,delta);
					if (distance<nearest) { nearest=distance; nearestSide=side; nearestSample=i; }
					//the live hull proves contact while track centres can sit behind its armour
					reach=(std::max)(reach,Dot(delta,forward)+kContact);
				}
				if (!std::isfinite(reach) || reach>kMaxTrackReach) continue;
				Vector from=Add(sample.point,forward,-kInset),to=Add(sample.point,forward,reach);
				float fraction=0; TESObjectREFR* owner=nullptr;
				if (!SceneQueries::ProbeRay({(UInt8*)body},{Read(from),Read(to),in.filter,true},
					{&fraction,nullptr,&owner}) || !owner || !std::isfinite(fraction) || fraction<0 || fraction>1) continue;
				++encounter.hits;
				UInt32 id=owner->refID;
				if (!CarCrush::IsReady(id)) continue;
				float gap=fraction*(kInset+reach)-kInset;
				if (gap>kContact && id!=hull.owner) continue;
				if (gap>=best) continue;
				best=gap; entry[side].owner=id; entry[side].track=sample.point;
				entry[side].point=Add(from,Add(to,from,-1),fraction);
			}
		}
		if (nearestSide<points && !entry[nearestSide].owner) {
			entry[nearestSide]=hull; entry[nearestSide].track=arcs[nearestSide][nearestSample].point;
		}
		for (unsigned side=0;side<points;++side) {
			auto& e=entry[side];
			if (!e.owner) continue;
			bool claimed=Claim(e.owner,vehicle,in,encounter);
			if (s_epoch!=epoch || !Live(vehicleID,vehicle,body,root) || encounter.id!=vehicleID) return false;
			if (!claimed) { e={}; continue; }
			if (!AddOwner(encounter,e.owner)) { e={}; continue; }
			auto target=LookupForm(e.owner);
			FlightShell::Vec3 low,high;
			if (!target || !target->GetIsReference() || !FlightQuery::ReadShapeAabb((TESObjectREFR*)target,low,high,true)) continue;
			Vector from=Add(e.point,forward,kContact),to=from;
			from.z=high.z+kContact; to.z=low.z-kContact;
			float fraction=0; TESObjectREFR* owner=nullptr; NiVector3 normal;
			if (!SceneQueries::ProbeRay({(UInt8*)body},{Read(from),Read(to),in.filter,true},
				{&fraction,nullptr,&owner,nullptr,nullptr,&normal}) || !owner || owner->refID!=e.owner
				|| !std::isfinite(fraction) || fraction<0 || fraction>1 || !std::isfinite(normal.z) || normal.z<.45f) continue;
			float top=from.z+(to.z-from.z)*fraction;
			float base=std::isfinite(feet[side]) ? feet[side] : e.track.z;
			e.rise=(std::max)(0.f,top+kContact-base)/70.f;
			e.edge=true;
		}
		return true;
	}
	static bool Clear(TESObjectREFR* vehicle,hkpRigidBody* body,Encounter& encounter,Vector movement,float dt,UInt32& blocker,bool tyres) {
		const unsigned epoch=s_epoch; const UInt32 id=encounter.id;
		auto root=(NiAVObject*)encounter.root;
		encounter.clearance={}; encounter.refined=false; encounter.clearanceYaw=0;
		FlightShell::CastRequest request;
		request.shape=FlightShell::kShapeDriveEnvelope;
		const auto& pos=body->motion.motionState.transform.translation;
		request.startPos={pos.x*HavokUnits::kGameUnitsPerPosition,pos.y*HavokUnits::kGameUnitsPerPosition,pos.z*HavokUnits::kGameUnitsPerPosition};
		request.endPos={request.startPos.x+movement.x,request.startPos.y+movement.y,request.startPos.z+movement.z};
		FlightQuery::Params params;
		params.driveSurface=true; params.driveDirection={movement.x,movement.y,movement.z}; params.driveOrigin=request.startPos;
		params.driveYaw=body->motion.angVelocity.z*dt;
		//monster tyres are climb contacts, the envelope sweeps the chassis above them
		if (!FlightQuery::ReadShapeAabb(vehicle,params.driveMin,params.driveMax,false,tyres ? 0 : -1)) return false;
		float radius=std::sqrt(std::pow((std::max)(std::fabs(params.driveMin.x),std::fabs(params.driveMax.x)),2.f)
			+std::pow((std::max)(std::fabs(params.driveMin.y),std::fabs(params.driveMax.y)),2.f));
		params.driveMargin=std::fabs(params.driveYaw)*radius;
		encounter.clearanceYaw=params.driveMargin;
		if (!std::isfinite(params.driveMargin) || params.driveMargin>100) return false;
		for (unsigned i=0;i<encounter.count;++i) {
			if (!CarCrush::IsCrushed(encounter.owners[i]) || !CarCrush::IsBound(encounter.owners[i])) return false;
			params.excludeRefID[i]=encounter.owners[i];
		}
		constexpr unsigned invalid=FlightShell::kReject_NonFinite|FlightShell::kReject_OutOfRange|FlightShell::kReject_ClutterRoot;
		auto blocked=[](const FlightShell::CastResult& hit) { return hit.hasObstruction || hit.startOverlap || hit.trafficVeto; };
		FlightShell::CastResult result;
		bool queried=FlightQuery::Execute(vehicle,request,result,params);
		if (s_epoch!=epoch || encounter.id!=id || !Live(id,vehicle,body,root)) return false;
		encounter.clearance=result;
		if (!queried || !result.valid || (result.rejectMask&invalid)) return false;
		blocker=result.trafficVeto ? result.trafficRefID : result.startOverlap ? result.startRefID : result.obstructionRefID;
		if (!blocked(result)) return true;
		//keep the swept box during turns, confirm empty box corners against the live hull
		if (params.driveMargin>kRefineYawSlack) return false;
		for (unsigned i=0;i<encounter.count;++i) if (!CarCrush::IsBound(encounter.owners[i])) return false;
		request.shape=FlightShell::kShapeExactLive; params.driveMargin=0;
		queried=FlightQuery::Execute(vehicle,request,result,params);
		if (s_epoch!=epoch || encounter.id!=id || !Live(id,vehicle,body,root)) return false;
		encounter.clearance=result; encounter.refined=true;
		for (unsigned i=0;i<encounter.count;++i) if (!CarCrush::IsBound(encounter.owners[i])) return false;
		blocker=result.trafficVeto ? result.trafficRefID : result.startOverlap ? result.startRefID : result.obstructionRefID;
		return queried && result.valid && !blocked(result) && !(result.rejectMask&invalid);
	}
	static void RetireClear(Encounter& e,TESObjectREFR* vehicle) {
		FlightShell::Vec3 low,high;
		if (!FlightQuery::ReadShapeAabb(vehicle,low,high,true)) { e={}; return; }
		e.low={low.x,low.y,low.z}; e.high={high.x,high.y,high.z};
		for (unsigned i=0;i<e.count;) {
			auto form=LookupForm(e.owners[i]); FlightShell::Vec3 a,b;
			bool overlap=form && form->GetIsReference() && CarCrush::IsBound(e.owners[i])
				&& FlightQuery::ReadShapeAabb((TESObjectREFR*)form,a,b,true)
				&& a.x<=high.x+kExit && b.x>=low.x-kExit && a.y<=high.y+kExit && b.y>=low.y-kExit
				&& a.z<=high.z+kExit && b.z>=low.z-kExit;
			if (overlap) ++i;
			else { Log("car mount: crusher %08X release %08X",e.id,e.owners[i]); e.owners[i]=e.owners[--e.count]; }
		}
	}
	static UInt32 HullSupport(TESObjectREFR* vehicle,hkpRigidBody* body,Vector* point=nullptr) {
		FlightShell::CastRequest supportQuery;
		supportQuery.kind=FlightShell::kCastSupport;
		const auto& position=body->motion.motionState.transform.translation;
		supportQuery.startPos={position.x*HavokUnits::kGameUnitsPerPosition,position.y*HavokUnits::kGameUnitsPerPosition,position.z*HavokUnits::kGameUnitsPerPosition};
		supportQuery.endPos=supportQuery.startPos; supportQuery.endPos.z-=kContact;
		FlightQuery::Params supportParams; supportParams.strictRecovery=true;
		FlightShell::CastResult hullSupport;
		if (FlightQuery::Execute(vehicle,supportQuery,hullSupport,supportParams) && hullSupport.valid
			&& !(hullSupport.rejectMask&(FlightShell::kReject_NonFinite|FlightShell::kReject_OutOfRange))) {
			UInt32 owner=hullSupport.hasSupport ? hullSupport.supportRefID : 0;
			auto contact=hullSupport.supportPoint;
			if (hullSupport.startOverlap && hullSupport.startNormal.z>=supportParams.supportMinNormalZ
				&& CarCrush::IsCrushed(hullSupport.startRefID) && CarCrush::IsBound(hullSupport.startRefID)) {
				owner=hullSupport.startRefID; contact=hullSupport.startPoint;
			}
			if (owner && CarCrush::IsCrushed(owner) && CarCrush::IsBound(owner)
				&& std::isfinite(contact.x) && std::isfinite(contact.y) && std::isfinite(contact.z)) {
				if (point) *point={contact.x,contact.y,contact.z};
				return owner;
			}
		}
		return 0;
	}
	bool Begin(TESObjectREFR* vehicle,const Config& config,const Input& input)
	{
		if (!vehicle || s_busy) return false;
		Guard guard;
		if (s_cfgGlobal.carCrush && Supports(config)) CarCrush::RequirePreparation(vehicle->refID, vehicle->position);
		unsigned epoch=s_epoch;
		auto encounter=Find(vehicle->refID);
		if (encounter) encounter->response=false;
		if (!Eligible(config,input) || !CarCrush::NearBound(vehicle->position,600)) {
			if (encounter && encounter->count && encounter->phase!=3) {
				encounter->phase=3; Log("car mount: crusher %08X Held",vehicle->refID);
			}
			return true;
		}
		UInt8* wrapper=nullptr; NiAVObject* root=nullptr;
		auto body=(hkpRigidBody*)HkResolveBody(vehicle,&wrapper,&root);
		if (!body || !root || !RagdollSpring::WritableWorld(body)) return true;
		UInt32 id=vehicle->refID;
		if (!encounter) for (auto& e:s_encounters) if (!e.id || !e.count || !LookupForm(e.id)) { e={}; e.id=id; encounter=&e; break; }
		if (!encounter) return true;
		if (encounter->root!=(std::uintptr_t)root || encounter->body!=(std::uintptr_t)body) {
			*encounter={}; encounter->id=id; encounter->root=(std::uintptr_t)root; encounter->body=(std::uintptr_t)body;
			Log("car mount: crusher %08X limits forward %.2f up %.2f response %.2f pitch %.1f roll %.1f rate %.1f allowance %.2f",
				id, s_cfgGlobal.carCrushClimbSpeed, s_cfgGlobal.carCrushEntrySpeed, s_cfgGlobal.carCrushEntryResponse,
				s_cfgGlobal.carCrushEntryPitch, s_cfgGlobal.carCrushEntryRoll, s_cfgGlobal.carCrushEntryAngularRate, s_cfgGlobal.carCrushClimbLift);
			if (config.monsterTruck)
				Log("car mount: tyres %08X mass %.0f scale %.3f axle %.2f/%.2f radius %.2f/%.2f width %.2f/%.2f",
					id,config.mass,root->m_transformWorld.scale,EffectiveDynamicsFrontDistance(config),EffectiveDynamicsRearDistance(config),
					config.wheelRadF,config.wheelRadR,config.wheelHalfWidthF,config.wheelHalfWidthR);
		}
		encounter->samples=encounter->hits=encounter->ready=encounter->unsupported=encounter->refused=0;
		encounter->candidate=encounter->hullOwner=0;
		RetireClear(*encounter,vehicle);
		if (!encounter->id) return true;
		Vector along=Axis(root->m_transformWorld,0),left=Axis(root->m_transformWorld,1);
		if (!encounter->count) { encounter->pitch=std::asin(BodyDent::Clamp(along.z,-1,1)); encounter->roll=std::asin(BodyDent::Clamp(left.z,-1,1)); }
		Entry entry[CarCrushMount::kPoints];
		if (!Leading(vehicle,body,root,config,input,*encounter,entry)) { *encounter={}; return false; }
		if (!Live(id,vehicle,body,root)) { *encounter={}; return false; }
		bool edge=false;
		for (const auto& e:entry) edge|=e.edge;
		UInt32 supportedOwner=HullSupport(vehicle,body);
		if (s_epoch!=epoch || encounter->id!=id || !Live(id,vehicle,body,root)) { *encounter={}; return false; }
		if (supportedOwner) { AddOwner(*encounter,supportedOwner); edge=true; }
		Vector forward{along.x,along.y,0}; Normalize(forward);
		encounter->direction=input.throttle>0 ? 1 : -1;
		UInt32 blocker=0;
		bool response=encounter->count && edge && Clear(vehicle,body,*encounter,Add({},forward,encounter->direction*108.f),input.dt,blocker,config.monsterTruck!=0);
		if (s_epoch!=epoch || encounter->id!=id || !Live(id,vehicle,body,root)) { *encounter={}; return false; }
		encounter->response=response;
		return true;
	}
	bool Contact(TESObjectREFR* vehicle,UInt32 target,const Config& config,const Input& input) {
		if (!vehicle || s_busy) return false;
		if (!Eligible(config,input)) return true;
		Guard guard;
		const unsigned epoch=s_epoch; const UInt32 id=vehicle->refID;
		auto e=Find(id);
		if (!e || e->count==_countof(e->owners)) return true;
		UInt8* wrapper=nullptr; NiAVObject* root=nullptr;
		auto body=(hkpRigidBody*)HkResolveBody(vehicle,&wrapper,&root);
		if (!body || (std::uintptr_t)body!=e->body || (std::uintptr_t)root!=e->root || !Live(id,vehicle,body,root)) return false;
		auto form=LookupForm(target); FlightShell::Vec3 low,high,a,b;
		if (!form || !form->GetIsReference() || !FlightQuery::ReadShapeAabb(vehicle,low,high,true)
			|| !FlightQuery::ReadShapeAabb((TESObjectREFR*)form,a,b,true)
			|| a.x>high.x+kContact || b.x<low.x-kContact || a.y>high.y+kContact || b.y<low.y-kContact
			|| a.z>high.z+kContact || b.z<low.z-kContact) return true;
		bool claimed=Claim(target,vehicle,input,*e);
		if (s_epoch!=epoch || e->id!=id || !Live(id,vehicle,body,root)) return false;
		if (claimed) AddOwner(*e,target);
		return true;
	}
	bool OwnsResponse(UInt32 crusher,UInt32 target,const NiVector3& point) {
		auto e=Find(crusher);
		if (!e || !e->response || !CarCrush::IsBound(target) || !CarCrush::IsCrushed(target)) return false;
		if (point.x<e->low.x-108 || point.x>e->high.x+108 || point.y<e->low.y-108 || point.y>e->high.y+108
			|| point.z<e->low.z-kContact || point.z>e->high.z+kContact) return false;
		for (unsigned i=0;i<e->count;++i) if (e->owners[i]==target) return true;
		return false;
	}
	static CarCrushMount::Limits MountLimits(const Config& c) {
		CarCrushMount::Limits limits;
		limits.forwardSpeed=c.climbForwardSpeed>0 ? c.climbForwardSpeed : s_cfgGlobal.carCrushClimbSpeed;
		limits.verticalSpeed=c.climbEntrySpeed>0 ? c.climbEntrySpeed : s_cfgGlobal.carCrushEntrySpeed;
		limits.responseTime=s_cfgGlobal.carCrushEntryResponse;
		limits.pitch=(c.climbPitch>0 ? c.climbPitch : s_cfgGlobal.carCrushEntryPitch)*kRadians;
		limits.roll=(c.climbRoll>0 ? c.climbRoll : s_cfgGlobal.carCrushEntryRoll)*kRadians; limits.angularRate=(c.climbRate>0 ? c.climbRate : s_cfgGlobal.carCrushEntryAngularRate)*kRadians;
		return limits;
	}
	static void ReadAttitude(CarCrushMount::Frame& frame,const Encounter& encounter,NiAVObject* root,hkpRigidBody* body) {
		Vector along=Axis(root->m_transformWorld,0),left=Axis(root->m_transformWorld,1);
		frame.pitch=std::asin(BodyDent::Clamp(along.z,-1,1))-encounter.pitch;
		frame.roll=std::asin(BodyDent::Clamp(left.z,-1,1))-encounter.roll;
		Vector omega=Read(body->motion.angVelocity);
		frame.angularSpeed=std::sqrt(Dot(omega,omega));
		frame.pitchRate=-Dot(omega,left); frame.rollRate=Dot(omega,along);
		frame.up=Axis(root->m_transformWorld,2).z;
	}
	float DriveScale(TESObjectREFR* vehicle,const Config& config) {
		if (!vehicle || s_busy || !Supports(config) || !s_cfgGlobal.carCrush || !s_cfgGlobal.carCrushCollision) return 1;
		auto e=Find(vehicle->refID); if (!e || !e->count) return 1;
		UInt8* wrapper=nullptr; NiAVObject* root=nullptr;
		auto body=(hkpRigidBody*)HkResolveBody(vehicle,&wrapper,&root);
		if (!body || !root || (std::uintptr_t)body!=e->body || (std::uintptr_t)root!=e->root) return 1;
		RetireClear(*e,vehicle);
		if (!e->count) return 1;
		CarCrushMount::Frame frame;
		ReadAttitude(frame,*e,root,body);
		auto limits=MountLimits(config);
		if (!CarCrushMount::Valid(limits)) return 0;
		for (float value:{frame.pitch,frame.roll,frame.pitchRate,frame.rollRate,frame.angularSpeed,frame.up})
			if (!std::isfinite(value)) return 0;
		//tyre climbs fade the face push they accept, the tyres keep their ordinary drive
		if (config.monsterTruck) return 1;
		return CarCrushMount::Stability(frame,limits);
	}
	void Reset() { ++s_epoch; for (auto& e:s_encounters) e={}; }
	void TyreClimb(UInt32 vehicle,float (&capacity)[4]) {
		for (auto& value:capacity) value=0;
		auto e=vehicle ? Find(vehicle) : nullptr;
		if (!e) return;
		for (unsigned w=0;w<4;++w) { capacity[w]=e->capacity[w]; e->capacity[w]=0; }
	}
	void Step(TESObjectREFR* vehicle,const Config& config,const DrivingDynamics::State& dynamics,
		const SuspensionContactFrame& contacts,const Input& input)
	{
		if (!vehicle || s_busy || !Eligible(config,input)) return;
		Guard guard;
		unsigned epoch=s_epoch;
		auto e=Find(vehicle->refID); if (!e) return;
		UInt8* wrapper=nullptr; NiAVObject* root=nullptr;
		auto body=(hkpRigidBody*)HkResolveBody(vehicle,&wrapper,&root);
		if (!body || (std::uintptr_t)body!=e->body || (std::uintptr_t)root!=e->root || !RagdollSpring::WritableWorld(body)
			|| (body->motion.type!=hkpMotion::kMotionType_Box && body->motion.type!=hkpMotion::kMotionType_Sphere)) { *e={}; return; }
		UInt32 id=vehicle->refID;
		for (auto& value:e->capacity) value=0;
		const unsigned count=Points(config);
		Entry entry[CarCrushMount::kPoints];
		if (!Leading(vehicle,body,root,config,input,*e,entry)) { *e={}; return; }
		if (s_epoch!=epoch || e->id!=id || !Live(id,vehicle,body,root)) { *e={}; return; }
		float dt=(std::min)(input.dt,.05f),units=70*kHavokPerGameVel*s_hkImpScale;
		float inverseMass=body->motion.bodyMassInv;
		if (!std::isfinite(units) || units<=0 || !std::isfinite(inverseMass) || inverseMass<=0) return;
		Vector along=Axis(root->m_transformWorld,0),left=Axis(root->m_transformWorld,1),forward{along.x,along.y,0};
		if (!Normalize(forward)) return;
		int direction=input.throttle>0 ? 1 : -1;
		CarCrushMount::Frame frame;
		frame.mass=config.mass; frame.dt=dt; frame.throttle=input.throttle; frame.brake=input.brake; frame.powered=input.powered;
		frame.lift=config.climbLift>0 ? config.climbLift : s_cfgGlobal.carCrushClimbLift;
		frame.forwardSpeed=Dot(Read(body->motion.linVelocity),forward)/units;
		frame.driveImpulse=input.driveImpulse;
		//whatever the step took off the travel speed after the drive pushed is the face pressing back
		float startSpeed=frame.forwardSpeed-input.driveImpulse/config.mass;
		if (std::isfinite(e->pressSpeed) && std::isfinite(startSpeed)) {
			float press=(std::max)(0.f,direction*(e->pressSpeed-startSpeed))*config.mass/dt;
			if (std::isfinite(press)) e->press+=(press-e->press)*(std::min)(1.f,dt/kPressTime);
		}
		e->pressSpeed=frame.forwardSpeed;
		ReadAttitude(frame,*e,root,body);
		Vector omega=Read(body->motion.angVelocity);
		float trackLoad=0; bool axleSupport[2]{};
		for (unsigned w=0;w<4;++w) {
			const auto& patch=dynamics.patch[w]; const auto& trace=contacts.groundTrace[w];
			if (!contacts.hit[w] || !trace.valid || !patch.supported || !std::isfinite(patch.normalLoad) || patch.normalLoad<=0) continue;
			trackLoad+=patch.normalLoad;
			frame.supported=true; axleSupport[w>>1]=true;
			if (direction>0 ? w>=2 : w<2) frame.rearSupport=true;

			if (CarCrush::IsCrushed(trace.ownerRefID) && CarCrush::IsBound(trace.ownerRefID)) {
				frame.freshContact=true; AddOwner(*e,trace.ownerRefID);
			}
		}
		Vector bellyPoint;
		UInt32 supportedOwner=HullSupport(vehicle,body,&bellyPoint);
		if (s_epoch!=epoch || e->id!=id || !Live(id,vehicle,body,root)) { *e={}; return; }
		if (supportedOwner) { frame.freshContact=frame.supported=true; AddOwner(*e,supportedOwner); }
		hkVector4 points[CarCrushMount::kPoints]; Vector levers[CarCrushMount::kPoints]{}; float pointSpeeds[CarCrushMount::kPoints]{};
		float rise=0; bool missingEdge=false; unsigned faces=0;
		const auto& com=body->motion.motionState.sweptTransform.centerOfMass1;
		hkMatrix3x4 inertia; body->motion.GetInertiaInvWorld(&inertia);
		auto turn=[&](const Vector& torque) {
			Vector angular{};
			for (unsigned i=0;i<3;++i) for (unsigned j=0;j<3;++j) (&angular.x)[i]+=inertia.cr[j][i]*(&torque.x)[j];
			return angular;
		};
		for (unsigned side=0;side<count;++side) {
			const auto& hit=entry[side];
			if (!hit.owner || !CarCrush::IsBound(hit.owner)) continue;
			frame.freshContact=true;
			missingEdge|=!hit.edge;
			if (!hit.edge) continue;
			rise=(std::max)(rise,hit.rise);
			points[side]=hkVector4(hit.track.x/HavokUnits::kGameUnitsPerPosition,hit.track.y/HavokUnits::kGameUnitsPerPosition,hit.track.z/HavokUnits::kGameUnitsPerPosition,0);
			hkVector4 axis(0,0,1,0),velocity; float projected=0,inverse=0;
			RagdollSpring::PointVelocity(velocity,body,points[side]);
			body->motion.GetProjectedPointVelocity(&points[side],&axis,&projected,&inverse);
			if (!std::isfinite(inverse) || inverse<=0) continue;
			pointSpeeds[side]=velocity.z/units; levers[side]=Add(Read(points[side]),Read(com),-1);
			auto& point=frame.entry[side];
			point={true,hit.rise,pointSpeeds[side],config.mass*inverseMass/inverse};
			if (!config.monsterTruck) continue;
			point.drive=(std::max)(0.f,dynamics.climbForce[side]*direction)*dt;
			point.anchored=axleSupport[side<2 ? 1 : 0] || supportedOwner;
			Vector lean=turn({levers[side].y,-levers[side].x,0});
			point.pitchTurn=-Dot(lean,left); point.rollTurn=Dot(lean,along);
			if (point.anchored && hit.rise>0) ++faces;
		}
		//the faces grip the tyres pressed into them, split between the tyres that touch
		float faceGrip=(config.climbGrip>0 ? config.climbGrip : config.gripMetal)*e->press;
		if (faces && std::isfinite(faceGrip) && faceGrip>0)
			for (unsigned side=0;side<count;++side) if (frame.entry[side].anchored && frame.entry[side].rise>0)
				frame.entry[side].grip=faceGrip/faces*dt;

		auto limits=MountLimits(config);
		frame.forwardBlend=missingEdge ? 0 : CarCrushMount::EntryForwardBlend(rise,limits);
		auto command=config.monsterTruck ? CarCrushMount::AllocateTyres(frame,limits) : CarCrushMount::Allocate(frame,limits);
		float conversion=units/(config.mass*inverseMass);
		float pitchRate=-Dot(omega,left),rollRate=Dot(omega,along);
		auto attitude=config.monsterTruck ? CarCrushMount::ScaleLevelling : CarCrushMount::ScalePointVelocity;
		auto correction=[&](const float (&lift)[CarCrushMount::kPoints]) {
			Vector torque{},linear{};
			for (unsigned side=0;side<count;++side) {
				float impulse=lift[side]*conversion;
				linear.z+=impulse*inverseMass;
				torque.x+=levers[side].y*impulse; torque.y-=levers[side].x*impulse;
			}
			Vector angular=turn(torque);
			float scale=CarCrushMount::ScaleCorrection({omega.x,omega.y,omega.z},{angular.x,angular.y,angular.z},limits.angularRate);
			for (unsigned side=0;side<count;++side) if (frame.entry[side].valid) {
				float delta=(linear.z+angular.x*levers[side].y-angular.y*levers[side].x)/units;
				scale=(std::min)(scale,CarCrushMount::ScalePointVelocity(pointSpeeds[side],delta,limits.verticalSpeed));
			}
			scale=(std::min)(scale,CarCrushMount::ScalePointVelocity(body->motion.linVelocity.z/units,linear.z/units,limits.verticalSpeed));
			float pitchDelta=-Dot(angular,left),rollDelta=Dot(angular,along);
			for (float sign:{-1.f,1.f}) {
				scale=(std::min)(scale,attitude(sign*(frame.pitch+pitchRate*dt),sign*pitchDelta*dt,limits.pitch));
				scale=(std::min)(scale,attitude(sign*(frame.roll+rollRate*dt),sign*rollDelta*dt,limits.roll));
			}
			return scale;
		};
		float scale=correction(command.lift),acceptScale=config.monsterTruck ? correction(command.accept) : 0;
		UInt32 blocker=0;
		Vector movement=Add({},forward,direction*(std::max)(kContact,std::fabs(frame.forwardSpeed)*70*dt));
		movement.z=limits.verticalSpeed*70*dt;
		bool clear=frame.freshContact && Clear(vehicle,body,*e,movement,dt,blocker,config.monsterTruck!=0);
		if (!clear) { scale=acceptScale=0; command.forward=0; }
		if (s_epoch!=epoch || e->id!=id || !Live(id,vehicle,body,root)) { *e={}; return; }
		for (unsigned side=0;side<count;++side) {
			float accepted=command.accept[side]*acceptScale/dt;
			if (std::isfinite(accepted) && accepted>0) e->capacity[side]=accepted;
		}
		//motion virtuals are callback-free, predict the combined inertia response before either point write
		for (unsigned side=0;side<count;++side) if (command.lift[side]*scale>0) {
			hkVector4 impulse(0,0,command.lift[side]*scale*conversion,0);
			body->motion.ApplyPointImpulse(&impulse,&points[side]);
		}
		if (command.forward) {
			hkVector4 impulse(forward.x*command.forward*conversion,forward.y*command.forward*conversion,0,0);
			body->motion.ApplyLinearImpulse(&impulse);
		}
		float entryLoad=0;
		for (unsigned side=0;side<count;++side) if (entry[side].owner && frame.supported) {
			CarCrushField::Belt belt;
			//rear tyre entries share the wheel's hull slot, a wheel belt needs a car under that wheel
			belt.vehicle=id; belt.owner[0]=belt.owner[1]=entry[side].owner; belt.side=side<2 ? side+2 : side+3; belt.contactOnly=true;
			belt.rear=entry[side].point; belt.front=Add(belt.rear,forward,direction*10.f);
			belt.halfWidth=s_cfgGlobal.carCrushTrackHalfWidth; belt.load=config.mass*9.81f*.25f*(std::min)(1.f,std::fabs(input.throttle)); belt.dt=dt;
			entryLoad+=belt.load;
			CarCrushContact::CaptureContact(belt);
		}
		if (supportedOwner && CarCrush::IsBound(supportedOwner)) {
			float load=(std::max)(0.f,config.mass*CarCrushMount::kGravity-trackLoad-entryLoad);
			if (load>0 && BodyDent::Finite(bellyPoint)) {
				CarCrushField::Belt belt;
				belt.vehicle=id; belt.owner[0]=belt.owner[1]=supportedOwner; belt.side=4; belt.contactOnly=true;
				belt.rear=Add(bellyPoint,forward,-1); belt.front=Add(bellyPoint,forward,1);
				belt.halfWidth=s_cfgGlobal.carCrushTrackHalfWidth; belt.endFalloff=belt.halfWidth;
				belt.load=load; belt.dt=dt;
				CarCrushContact::CaptureContact(belt);
			}
		}
		if (frame.freshContact && std::fabs(frame.forwardSpeed)<.1f) e->stalled+=dt;
		else e->stalled=0;
		if (e->stalled>.75f && e->snapshots<4) {
			++e->snapshots; e->stalled=-1;
			Log("car mount stall: crusher %08X root %.2f/%.2f/%.2f pitch %.3f roll %.3f omega %.3f/%.3f/%.3f actual-drive %.0f owned %08X/%08X/%08X/%08X blocker %08X",
				id,root->m_transformWorld.translate.x,root->m_transformWorld.translate.y,root->m_transformWorld.translate.z,
				frame.pitch,frame.roll,omega.x,omega.y,omega.z,frame.driveImpulse,e->owners[0],e->owners[1],e->owners[2],e->owners[3],blocker);
			for (unsigned side=0;side<count;++side) Log("car mount edge: crusher %08X side %u owner %08X found %u point %.2f/%.2f/%.2f track %.2f/%.2f/%.2f rise %.3f velocity %.3f",
				id,side,entry[side].owner,entry[side].edge,entry[side].point.x,entry[side].point.y,entry[side].point.z,
				entry[side].track.x,entry[side].track.y,entry[side].track.z,entry[side].rise,pointSpeeds[side]);
		}
		unsigned phase=!frame.freshContact ? 4 : missingEdge ? 5 : !clear ? 6 : rise>.01f ? 1 : 2;
		e->report-=dt;
		if (e->phase!=phase || e->report<=0) {
			const char* phases[]={"Observed","Mounting","Crossing","Held","NoContact","NoEntrySurface","UnownedObstacle"};
			Log("car mount: crusher %08X phase %s owners %u contact %u rear %u rise %.2f speed %.2f budget %.0f drive %.0f lift %.0f/%.0f/%.0f/%.0f forward %.0f scale %.3f blocker %08X",
				id,phases[phase],e->count,frame.freshContact,frame.rearSupport,rise,frame.forwardSpeed,command.budget,command.driveCredit,
				command.lift[0],command.lift[1],command.lift[2],command.lift[3],command.forward,scale,blocker);
			if (config.monsterTruck)
				Log("car mount tyres: crusher %08X press %.0f face %.0f/%.0f/%.0f/%.0f capacity %.0f/%.0f/%.0f/%.0f anchored %u%u%u%u rise %.2f/%.2f/%.2f/%.2f",
					id,e->press,dynamics.climbForce[0],dynamics.climbForce[1],dynamics.climbForce[2],dynamics.climbForce[3],
					e->capacity[0],e->capacity[1],e->capacity[2],e->capacity[3],
					frame.entry[0].anchored,frame.entry[1].anchored,frame.entry[2].anchored,frame.entry[3].anchored,
					entry[0].rise,entry[1].rise,entry[2].rise,entry[3].rise);
			Log("car mount contact: crusher %08X samples %u hits %u ready %u unsupported %u refused %u candidate %08X hull %08X query %u ground %u bottom %.2f groundZ %.2f",
				id,e->samples,e->hits,e->ready,e->unsupported,e->refused,e->candidate,e->hullOwner,e->queryStage,e->groundHits,e->targetBottom,e->groundTop);
			if (frame.freshContact) {
				Log("car mount stability: crusher %08X pitch %.3f roll %.3f rate %.3f up %.3f gain %.3f belly %08X load %.0f",
					id,frame.pitch,frame.roll,frame.angularSpeed,frame.up,CarCrushMount::Stability(frame,limits),supportedOwner,(std::max)(0.f,config.mass*CarCrushMount::kGravity-trackLoad-entryLoad));
				const auto& hit=e->clearance;
				auto normal=hit.startOverlap ? hit.startNormal : hit.obstructionNormal;
				auto point=hit.startOverlap ? hit.startPoint : hit.obstructionPoint;
				Log("car mount clearance: crusher %08X exact %u valid %u stage %u overlap %u obstruction %u traffic %u rejects %02X yaw-margin %.3f owner %08X normal %.3f/%.3f/%.3f point %.2f/%.2f/%.2f",
					id,e->refined,hit.valid,hit.stage,hit.startOverlap,hit.hasObstruction,hit.trafficVeto,hit.rejectMask,e->clearanceYaw,blocker,
					normal.x,normal.y,normal.z,point.x,point.y,point.z);
			}
			e->phase=phase; e->report=1;
		}
		RetireClear(*e,vehicle);
	}
}
