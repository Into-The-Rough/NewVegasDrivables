#include "VehicleProfiles.h"
#ifndef PLANE_DAMAGE_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/SceneApi.h"
#include "drivables/OneBody.h"
#include "drivables/BonnetDebris.h"
#include "drivables/Log.h"
#include "internal/RagdollSpring.h"
#endif
#include "PlaneDamage.h"
#include "BodyDeformation.h"
#include "BumperContacts.h"
#include "dynamics/BumperContact.h"
#include "dynamics/PlaneDamage.h"
#include <cstring>

namespace Drivables::PlaneDamage
{
	using namespace PlaneDamagePolicy;
	constexpr unsigned kCapacity=64;
	struct Entry {
		unsigned id=0, applied=0, debris=0;
		UInt32 identity=0, root=0, body=0;
		float damage[2]={};
		float engine[PlaneSpec::kMaxEngines]={};
		bhkShape* original=nullptr;
		bool blocked=false;
	};
	struct Request {
		unsigned id=0, side=0, tick=0;
		float damage=0;
		bool collision=false, engine=false;
		BumperContact::Binding binding{};
		BodyDeformation::MeleeHit surface{};
	};
	static Entry s_entries[kCapacity];
	static Request s_pending[kCapacity];
	static BumperContact::Episodes s_episodes;
	static BumperContact::Episodes s_engineEpisodes;
	//immutable, unattached models stay retained across world resets; bodies share their shapes
	static NiNode* s_templates[4]{};
	static bool s_attempted=false, s_busy=false, s_enabled=true;
	static unsigned s_generation=0;
	static Entry* Find(unsigned id,bool create=false)
	{
		if (!id) return nullptr;
		unsigned first=id%kCapacity;
		for (unsigned i=0;i<kCapacity;++i) {
			auto& entry=s_entries[(first+i)%kCapacity];
			if (entry.id==id) return &entry;
			if (!entry.id) {
				if (!create) return nullptr;
				entry.id=id;return &entry;
			}
		}
		return nullptr;
	}
	static TESObjectREFR* Resolve(unsigned id)
	{
		auto form=id?LookupForm(id):nullptr;
		auto ref=form&&form->typeID==kFormType_TESObjectREFR?(TESObjectREFR*)form:nullptr;
		return ref&&!ref->IsDeleted()&&!ref->GetDisabled()&&ref->baseForm&&OneBody::IsHull(id)
			&&Supports(BuiltinVehicleLow(OneBody::ProfileFormForRef(ref)))?ref:nullptr;
	}
	static unsigned ProfileOf(unsigned id) { return BuiltinVehicleLow(OneBody::ProfileFormForHull(id)); }
	static NiAVObject* Node(NiAVObject* root,const char* name)
	{
		NiFixedString key=NiFixedString::Intern(name);
		return root?root->GetObjectByName(&key):nullptr;
	}
	static hkpShape* ModelShape(NiNode* root)
	{
		auto collision=root?root->m_collisionObject:nullptr;
		auto wrapper=collision?collision->worldObj:nullptr;
		auto body=wrapper?(hkpWorldObject*)wrapper->refObject:nullptr;
		return body&&body->collisionType==1?body->cdBody.shape:nullptr;
	}
	static bool Warm()
	{
		if (!s_attempted) {
			s_attempted=true;
			auto loader=ModelLoader::GetSingleton();
			if (!loader) { s_attempted=false;return false; }
			const char* paths[]={"drivables\\smallplane\\smallplane_collision_0.nif","drivables\\smallplane\\smallplane_collision_1.nif",
				"drivables\\smallplane\\smallplane_collision_2.nif","drivables\\smallplane\\smallplane_collision_3.nif"};
			for (unsigned i=0;i<4;++i) if (!s_templates[i]) {
				auto model=loader->LoadModel(paths[i],0,true,false,false);
				if (ModelShape(model)) NiReplaceObject(&s_templates[i],model);
				ThisCall(0x45A5E0,loader,paths[i]);
			}
			Log("plane damage: collision variants %u/%u/%u/%u",s_templates[0]!=nullptr,s_templates[1]!=nullptr,s_templates[2]!=nullptr,s_templates[3]!=nullptr);
		}
		return s_templates[0]&&s_templates[1]&&s_templates[2]&&s_templates[3];
	}
	static bool Variant(hkpShape* shape)
	{
		for (auto model:s_templates) if (model&&ModelShape(model)==shape) return true;
		return false;
	}
	void Track(unsigned id) { if (!s_busy) Find(id,true); }
	unsigned Missing(unsigned id) { auto entry=Find(id);return entry?entry->applied:0; }
	void Lift(unsigned id,float (&wings)[2])
	{
		auto entry=Find(id);
		for (unsigned i=0;i<2;++i) wings[i]=entry?PlaneDamagePolicy::Lift(entry->damage[i],(entry->applied&(1u<<i))!=0):1;
	}
	void Engines(unsigned id,float (&damage)[PlaneSpec::kMaxEngines])
	{
		auto entry=Find(id);
		for (unsigned i=0;i<PlaneSpec::kMaxEngines;++i) damage[i]=entry?entry->engine[i]:0;
	}
	void SetEnabled(bool enabled) { s_enabled=enabled; }
	void QueueContact(const BumperContact::Contact& contact,unsigned side,float speed)
	{
		if (!s_enabled||s_busy||side>1) return;
		unsigned profile=BuiltinVehicleLow(contact.vehicle[side].profile);
		if (!Supports(profile)) return;
		auto point=contact.local[side];
		int part=EngineSide(profile,point[0],point[1],point[2]);
		bool engine=part>=0;
		if (!engine) part=Side(profile,point[0],point[1],point[2]);
		float damage=(engine?EngineCrash(speed):Crash(speed))/Toughness(profile);
		if (part<0||damage<=0) return;
		for (auto& request:s_pending) if (!request.id) {
			damage=(engine?s_engineEpisodes:s_episodes).Delta(contact,side,part,damage);
			if (damage<=0) return;
			request={};request.id=contact.vehicle[side].refID;request.side=part;request.damage=damage;request.engine=engine;
			request.tick=contact.tick;request.collision=true;request.binding=contact.vehicle[side];return;
		}
	}
	void QueueShot(const BodyDeformation::Shot& shot)
	{
		if (!s_enabled||s_busy||!shot.surface.id) return;
		unsigned profile=ProfileOf(shot.surface.id);
		if (!Supports(profile)) return;
		auto point=shot.surface.point;
		int part=EngineSide(profile,point.x,point.y,point.z);
		bool engine=part>=0;
		if (!engine) part=Side(profile,point.x,point.y,point.z);
		float damage=(engine?EngineShot(shot.damage):Shot(shot.damage))/Toughness(profile);
		if (part<0||damage<=0) return;
		for (auto& request:s_pending) if (!request.id) {
			request={};request.id=shot.surface.id;request.side=part;request.damage=damage;request.engine=engine;
			request.tick=shot.surface.tick;request.surface=shot.surface;return;
		}
	}
	static void Present(NiAVObject* root,unsigned mask)
	{
		for (unsigned i=0;i<2;++i) {
			if (auto wing=Node(root,kNodes[i])) wing->SetHidden((mask&(1u<<i))!=0);
			if (auto cap=Node(root,kCaps[i])) cap->SetHidden((mask&(1u<<i))==0);
		}
		NiUpdateData update;root->UpdateDownwardPass(update,0);
	}
	static void Apply(Entry& slot)
	{
		unsigned id=slot.id;
		auto ref=Resolve(id);auto entry=&slot;
		if (!ref||!entry) return;
		//a heavy bomber has no detached-wing artwork; its damage stays in the flight model
		if (!WingLoss(BuiltinVehicleLow(OneBody::ProfileFormForRef(ref)))) return;
		UInt8* wrapper=nullptr;NiAVObject* root=nullptr;
		auto body=(hkpRigidBody*)HkResolveBody(ref,&wrapper,&root);
		if (!body||!root||!body->cdBody.shape) return;
		if (entry->identity&&(UInt32)ref!=entry->identity) return;
		entry->identity=(UInt32)ref;
		bool rebuilt=entry->root!=(UInt32)root||entry->body!=(UInt32)body;
		if (rebuilt) {
			if (!Node(root,"PlaneDamageRigv1")) return;
			if (!Variant(body->cdBody.shape)) NiReplaceObject(&entry->original,body->cdBody.shape->shape);
			else if (!entry->original) NiReplaceObject(&entry->original,ModelShape(s_templates[0])->shape);
			entry->root=(UInt32)root;entry->body=(UInt32)body;entry->blocked=false;
		}
		if (!entry->original||entry->blocked) return;
		auto original=(hkpShape*)entry->original->refObject;
		auto current=body->cdBody.shape;
		if (current!=original&&!Variant(current)) {
			entry->blocked=true;Log("plane damage: foreign collision on %08X; leaving it untouched",id);return;
		}
		unsigned wanted=Mask(entry->damage);
		if (!wanted&&current==original) {
			if (rebuilt||entry->applied) Present(root,0);
			entry->applied=0;return;
		}
		if (!Warm()) return;
		auto target=wanted?ModelShape(s_templates[wanted]):original;
		if (!target) return;
		if (current==target&&!rebuilt&&entry->applied==wanted) return;
		if (!RagdollSpring::WritableWorld(body)) return;
		if (std::fabs(root->m_transformWorld.scale-1)>.001f) return;
		NiTransform poses[2];NiVector3 velocities[2], angular[2];
		unsigned spawn=wanted&~entry->debris,generation=s_generation;
		for (unsigned i=0;i<2;++i) if (spawn&(1u<<i)) {
			poses[i]=root->m_transformWorld;
			poses[i].scale=root->m_transformWorld.scale;
			const auto& m=poses[i].rotate;
			const auto* center=kCenters[i];
			for (unsigned a=0;a<3;++a)
				(&poses[i].translate.x)[a]+=m.cr[a][0]*center[0]+m.cr[a][1]*center[1]+m.cr[a][2]*center[2];
			hkVector4 point,velocity;
			CdeclCall<hkVector4*>(0x4A3E00,&point,&poses[i].translate);
			RagdollSpring::PointVelocity(velocity,body,point);
			const auto& w=body->motion.angVelocity;
			velocities[i]={velocity.x,velocity.y,velocity.z};
			angular[i]={w.x,w.y,w.z};
			float sign=i?-1.0f:1.0f,units=HavokBody::kVelScale*s_hkImpScale;
			for (unsigned a=0;a<3;++a) {
				(&velocities[i].x)[a]+=m.cr[a][1]*sign*2*units;
				(&angular[i].x)[a]+=m.cr[a][0]*sign*.8f;
			}
		}
		//native SetShape owns refcounts, broadphase removal/re-add and existing contact invalidation
		if (current!=target) body->SetShape(target);
		if (generation!=s_generation) return;
		ref=Resolve(id);entry=Find(id);
		auto fresh=(hkpRigidBody*)HkResolveBody(ref,&wrapper,&root);
		if (!entry||!ref||fresh!=body||!root||(UInt32)root!=entry->root||fresh->cdBody.shape!=target) return;
		spawn&=Mask(entry->damage);
		entry->applied=wanted;entry->debris|=wanted&Mask(entry->damage);
		Present(root,wanted);
		if (generation!=s_generation) return;
		ref=Resolve(id);
		if (!ref||ref->GetRefNiNode()!=root) return;
		BumperContacts::Bind(ref);
		Log("plane damage: %08X wings missing %u collision %p",id,wanted,target);
		for (unsigned i=0;i<2;++i) if (spawn&(1u<<i)) {
			ref=Resolve(id);
			if (generation!=s_generation||!ref) return;
			entry=Find(id);
			if (!entry||!(Mask(entry->damage)&(1u<<i))) continue;
			bool debris=BonnetDebris::Spawn(ref,kProps[i],poses[i],velocities[i],angular[i]);
			if (generation!=s_generation) return;
			Log("plane damage: %08X %s wing detached debris %u",id,i?"right":"left",debris);
			if (id==s_vehRefID) CornerMessage(i?"Right wing lost! Bail out!":"Left wing lost! Bail out!");
		}
	}
	void Update()
	{
		if (s_busy) return;
		s_busy=true;struct Guard { ~Guard(){s_busy=false;} } guard;
		unsigned generation=s_generation,now=GetTickCount();
		//only the light twin has collision variants to warm
		for (const auto& entry:s_entries)
			if (entry.id&&Resolve(entry.id)&&WingLoss(ProfileOf(entry.id))) { Warm();break; }
		if (generation!=s_generation) return;
		Request pending[kCapacity];std::memcpy(pending,s_pending,sizeof(pending));
		for (auto& request:s_pending) request={};
		for (const auto& request:pending) {
			if (!request.id||now-request.tick>BumperContact::kMaxAgeMs) continue;
			auto ref=request.collision?BumperContacts::ResolveCurrent(request.binding):BodyDeformation::ResolveSurface(request.surface);
			if (!ref||ref!=Resolve(request.id)||OneBody::Health(request.id)<=0) continue;
			auto entry=Find(request.id,true);if (!entry) continue;
			auto& damage=request.engine?entry->engine[request.side]:entry->damage[request.side];
			float before=damage;
			damage=Unit(before+request.damage);
			if (damage!=before) Log("plane damage: %08X %s %s %.3f -> %.3f %s",request.id,
				request.side?"right":"left",request.engine?"engine":"wing",before,damage,request.collision?"impact":"shot");
			if (!request.engine&&before<.5f&&damage>=.5f&&damage<1&&request.id==s_vehRefID)
				CornerMessage(request.side?"Right wing badly damaged.":"Left wing badly damaged.");
		}
		for (auto& entry:s_entries) if (entry.id) {
			Apply(entry);
			if (generation!=s_generation) break;
		}
	}
	void Repair(unsigned id)
	{
		for (auto& request:s_pending) if (request.id==id) request={};
		if (auto entry=Find(id)) {
			entry->damage[0]=entry->damage[1]=0;entry->debris=0;
			for (float& engine:entry->engine) engine=0;
		}
		//the main-loop transaction publishes restored collision before restoring the visible wing
	}
	void Reset()
	{
		++s_generation;
		for (auto& request:s_pending) request={};
		s_episodes.Reset();s_engineEpisodes.Reset();s_attempted=false;
		for (auto& entry:s_entries) { NiReplaceObject(&entry.original,nullptr);entry={}; }
	}
	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DPDM',3)) return;
		auto damaged=[](const Entry& e){
			if (!e.id) return false;
			if (e.damage[0]>0||e.damage[1]>0) return true;
			for (float engine:e.engine) if (engine>0) return true;
			return false;
		};
		unsigned count=0;for (auto& entry:s_entries) if (damaged(entry)) ++count;
		ser->WriteRecord32(count);
		for (auto& entry:s_entries) if (damaged(entry)) {
			ser->WriteRecord32(entry.id);ser->WriteRecordData(entry.damage,sizeof(entry.damage));
			ser->WriteRecordData(entry.engine,sizeof(entry.engine));
		}
	}
	void Load(NVSESerializationInterface* ser,unsigned version,unsigned length)
	{
		if (version<1||version>3||length<4) return;
		unsigned count=ser->ReadRecord32();
		unsigned stored=version==1?0:version==2?2:PlaneSpec::kMaxEngines;
		if (count>kCapacity||length!=4+count*(12+stored*4)) return;
		for (unsigned i=0;i<count;++i) {
			UInt32 id=ser->ReadRecord32(),resolved=0;float damage[2],engine[PlaneSpec::kMaxEngines]={};
			if (ser->ReadRecordData(damage,sizeof(damage))!=sizeof(damage)) return;
			if (stored&&ser->ReadRecordData(engine,stored*sizeof(float))!=stored*sizeof(float)) return;
			bool bad=!ser->ResolveRefID(id,&resolved)||!std::isfinite(damage[0])||!std::isfinite(damage[1])
				||damage[0]<0||damage[0]>1||damage[1]<0||damage[1]>1;
			for (float value:engine) bad=bad||!std::isfinite(value)||value<0||value>1;
			if (bad) continue;
			if (auto entry=Find(resolved,true)) {
				std::memcpy(entry->damage,damage,sizeof(damage));entry->debris=Mask(entry->damage);
				std::memcpy(entry->engine,engine,sizeof(engine));
			}
		}
	}
}
