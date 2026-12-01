#include "internal/prefix.h"
#include "drivables/CarCrushCollision.h"
#include "drivables/CarCrushCollisionMesh.h"
#include "drivables/Config.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "internal/CarCrushHavok.h"
#include "internal/RagdollSpring.h"
#include "dynamics/CarCrushSupport.h"
#include "nvse/GameObjects.h"
#include <vector>
#include <cstring>

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::CarCrushCollision
{
	using namespace CarCrushHavok;
	using CarCrushMesh::Vector;
	using CarCrushMesh::Add;
	using CarCrushMesh::Dot;
	constexpr float kInterval=.2f;
	struct State {
		CarCrushCollisionMesh::State* mesh=nullptr;
		UInt32 id=0;
		std::uintptr_t identity=0;
		hkpRigidBody* body=nullptr;
		bhkWorldObject* wrapper=nullptr;
		bhkShape* original=nullptr;
		bhkShape* source=nullptr;
		bhkShape* packed=nullptr;
		bhkShape* mopp=nullptr;
		Data* data=nullptr;
		hkVector4 scale;
		float radius=0,units=0,height=0,wait=0;
		Vector mapping[4]{},up{};
		std::vector<Vector> rest;
		CarCrushField::Grid applied;
		unsigned reports=0;
		bool stopped=false,committed=false;
	};
	static Vector Read(const NiVector3& p) { return {p.x,p.y,p.z}; }
	static Vector Rotate(const NiMatrix33& m,Vector p) { return Read(NiVector3(m.MultiplyVector(_mm_set_ps(0,p.z,p.y,p.x)))); }
	static bool Mapping(const State& state,NiTransform& world,Vector (&mapping)[4])
	{
		if (!std::isfinite(world.scale) || world.scale<.01f || world.scale>10) return false;
		NiTransform inverse; world.GetInverse(inverse);
		for (unsigned i=0;i<4;++i) {
			hkVector4 local(0,0,0,0),point;
			if (i) (&local.x)[i-1]=(&state.scale.x)[i-1];
			RagdollSpring::ToWorld(point,state.body,local);
			Vector game{point.x/state.units,point.y/state.units,point.z/state.units};
			mapping[i]=Add(Read(inverse.translate),Rotate(inverse.rotate,game),inverse.scale);
			if (i) mapping[i]=Add(mapping[i],mapping[0],-1);
			if (!BodyDent::Finite(mapping[i])) return false;
		}
		return true;
	}
	static bool Current(const State& state,NiNode* root)
	{
		TESObjectREFR* ref=nullptr; UInt8* wrapper=nullptr; NiAVObject* freshRoot=nullptr;
		auto body=(hkpRigidBody*)HkResolveBodyByID(state.id,&wrapper,&freshRoot,&ref);
		return body==state.body && (std::uintptr_t)ref==state.identity && freshRoot==root
			&& wrapper==(UInt8*)state.wrapper && body->motion.type==hkpMotion::kMotionType_FixedRigid
			&& body->cdBody.shape==(state.mopp ? state.mopp->refObject : state.original->refObject);
	}
	bool Release(State*& state)
	{
		if (!state) return true;
		if (state->mesh) {
			if (!CarCrushCollisionMesh::Release(state->mesh)) return false;
			delete state; state=nullptr; return true;
		}
		NiAVObject* root=nullptr; UInt8* wrapper=nullptr;
		HkResolveBodyByID(state->id,&wrapper,&root);
		if (!state->committed && state->mopp && root && Current(*state,(NiNode*)root)) {
			if (state->body->pWorld && !RagdollSpring::WritableWorld(state->body)) return false;
			//native setshape owns shape references, contact invalidation and broadphase updates
			state->body->SetShape((hkpShape*)state->original->refObject);
		}
		NiReplaceObject(&state->mopp,nullptr); NiReplaceObject(&state->packed,nullptr);
		NiReplaceObject(&state->data,nullptr); NiReplaceObject(&state->source,nullptr);
		NiReplaceObject(&state->original,nullptr); NiReplaceObject(&state->wrapper,nullptr);
		CarCrushHavok::Release(state->body);
		delete state; state=nullptr;
		return true;
	}
	State* Bind(TESObjectREFR* ref,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,const CarCrushCollisionMesh::Asset* asset)
	{
		UInt8* wrapper=nullptr; NiAVObject* bodyRoot=nullptr;
		auto body=(hkpRigidBody*)HkResolveBody(ref,&wrapper,&bodyRoot);
		auto shape=body ? body->cdBody.shape : nullptr;
		auto refused=[&](const char* reason)->State* {
			if (asset) if (auto mesh=CarCrushCollisionMesh::Bind(ref,root,*asset)) {
				auto state=new State; state->mesh=mesh; return state;
			}
			Log("car crush: collision refused ref %08X reason %s body %p motion %u shape-vtbl %08X",ref->refID,reason,
				body,body ? body->motion.type : 0,shape ? *(UInt32*)shape : 0);
			return nullptr;
		};
		if (asset && !asset->bodies.empty() && (asset->bodies.size()!=1 || asset->bodies[0].depth)) return refused("multiple collision bodies");
		unsigned bodyCount=0;
		if (!CarCrushCollisionMesh::CountBodies(root,bodyCount) || bodyCount!=1) return refused("incomplete collision manifest");
		if (!shape || bodyRoot!=root || body->motion.type!=hkpMotion::kMotionType_FixedRigid
			|| *(UInt32*)shape!=kVtbl_hkScaledMoppBvTreeShape || !shape->shape) return refused("fixed mopp body");
		auto mopp=(Mopp*)shape; auto child=mopp->child;
		if (!child || *(UInt32*)child!=kVtbl_hkPackedNiTriStripsShape || !child->shape || !mopp->code || !mopp->originalCode) return refused("packed collection");
		//the scaled mopp's code and collection must describe the same coordinate space
		float moppScale=mopp->code->offset.x/mopp->originalCode->offset.x;
		if (!std::isfinite(moppScale) || std::fabs(moppScale-1)>.0001f) return refused("mopp scale");
		auto packed=(Packed*)child; auto data=packed->data;
		if (!data || *(UInt32*)data!=kVtbl_hkPackedNiTriStripsData || !data->vertices || data->compressed
			|| !data->triangles || !data->subshapes || !data->vertexCount || data->vertexCount>4096
			|| !data->triangleCount || data->triangleCount>8192 || !data->subshapeCount || data->subshapeCount>32) return refused("packed arrays");
		unsigned total=0;
		for (unsigned i=0;i<data->subshapeCount;++i) total+=data->subshapes[i].vertices;
		if (total!=data->vertexCount || !std::isfinite(packed->radius) || packed->radius<0) return refused("subshapes or radius");
		for (unsigned i=0;i<data->triangleCount;++i) {
			//non-zero welding encodes angles from the old mesh
			if (data->triangles[i].welding) return refused("welded triangles");
			for (auto index:data->triangles[i].index) if (index>=data->vertexCount) return refused("triangle indices");
		}
		for (unsigned i=0;i<3;++i) if (!std::isfinite((&packed->scale.x)[i]) || (&packed->scale.x)[i]<=0) return refused("packed scale");
		auto state=new State;
		state->id=ref->refID; state->identity=(std::uintptr_t)ref; state->body=body;
		Retain(body);
		NiReplaceObject(&state->wrapper,(bhkWorldObject*)wrapper);
		NiReplaceObject(&state->original,shape->shape); NiReplaceObject(&state->source,child->shape);
		NiReplaceObject(&state->data,data);
		state->scale=packed->scale; state->radius=packed->radius;
		hkVector4 unit; NiVector3 unitX{1,0,0}; GamePoint(unit,unitX); state->units=unit.x;
		if (!std::isfinite(state->units) || state->units<=0 || !Mapping(*state,frame,state->mapping)) { Release(state); return nullptr; }
		state->rest.reserve(data->vertexCount);
		for (unsigned v=0;v<data->vertexCount;++v) {
			auto point=state->mapping[0];
			for (unsigned i=0;i<3;++i) point=Add(point,state->mapping[i+1],(&data->vertices[v].x)[i]);
			if (!BodyDent::Finite(point)) { Release(state); return nullptr; }
			state->rest.push_back(point);
			state->height=(std::max)(state->height,std::fabs(point.z-field.minimum.z));
		}
		for (unsigned i=0;i<3;++i) {
			auto axis=state->mapping[i+1]; float length2=Dot(axis,axis);
			if (length2<1e-8f || !std::isfinite(length2)) { Release(state); return nullptr; }
			(&state->up.x)[i]=axis.z/length2;
		}
		state->applied=field;
		for (auto& amount:state->applied.amount) amount=0;
		Log("car crush: collision bound ref %08X vertices %u triangles %u scale %.5f/%.5f/%.5f units %.6f",
			state->id,data->vertexCount,data->triangleCount,state->scale.x,state->scale.y,state->scale.z,state->units);
		return state;
	}
	void AccumulatePressure(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,
		const CarCrushField::Belt& belt,float slack,float (&weights)[CarCrushField::kCells])
	{
		if (state.mesh) CarCrushCollisionMesh::AccumulatePressure(*state.mesh,root,frame,field,belt,slack,weights);
	}
	bool CanPrepare(State& state,NiNode* root)
	{
		return state.mesh ? CarCrushCollisionMesh::CanPrepare(*state.mesh,root) : Healthy(state,root);
	}
	bool Prepare(State& state,NiNode* root,NiTransform& frame)
	{
		return state.mesh ? CarCrushCollisionMesh::Prepare(*state.mesh,root,frame) : Healthy(state,root);
	}
	bool Healthy(const State& state,NiNode* root)
	{
		if (state.mesh) return CarCrushCollisionMesh::Healthy(*state.mesh,root);
		unsigned count=0;
		return !state.stopped && Current(state,root)
			&& CarCrushCollisionMesh::CountBodies(root,count) && count==1;
	}
	void Commit(State& state)
	{
		state.committed=true;
		if (state.mesh) CarCrushCollisionMesh::Commit(*state.mesh);
	}
	static bool Build(const State& state,const CarCrushField::Grid& field,bhkShape*& packed,bhkShape*& mopp)
	{
		auto data=CdeclCall<Data*>(0xCA34C0);
		if (!data) return false;
		InterlockedIncrement(&data->m_uiRefCount);
		data->triangleCount=state.data->triangleCount; data->vertexCount=state.data->vertexCount; data->subshapeCount=state.data->subshapeCount;
		data->triangles=(Triangle*)Allocate(data->triangleCount*sizeof(Triangle));
		data->vertices=(NiVector3*)Allocate(data->vertexCount*sizeof(NiVector3));
		data->subshapes=(Subshape*)Allocate(data->subshapeCount*sizeof(Subshape));
		if (!data->triangles || !data->vertices || !data->subshapes) { NiReplaceObject(&data,nullptr); return false; }
		std::memcpy(data->triangles,state.data->triangles,data->triangleCount*sizeof(Triangle));
		std::memcpy(data->subshapes,state.data->subshapes,data->subshapeCount*sizeof(Subshape));
		for (unsigned v=0;v<data->vertexCount;++v) {
			float drop=CarCrushField::Deform(field,state.rest[v]).z-state.rest[v].z;
			auto point=Add(Read(state.data->vertices[v]),state.up,drop);
			data->vertices[v]={point.x,point.y,point.z};
		}
		packed=CdeclCall<bhkShape*>(0xCA53B0);
		if (packed) {
			InterlockedIncrement(&packed->m_uiRefCount);
			packed->materialType=state.source->materialType;
			PackedInfo info{}; info.material=packed->materialType; info.data=data; info.radius=state.radius; info.scale=state.scale;
			//native init retains packed data and owns the havok allocation
			ThisCall<void>(0xCA5870,packed,&info);
		}
		NiReplaceObject(&data,nullptr);
		if (!packed || !packed->refObject) { NiReplaceObject(&packed,nullptr); return false; }
		mopp=CdeclCall<bhkShape*>(0xCC9E60);
		if (mopp) {
			InterlockedIncrement(&mopp->m_uiRefCount);
			mopp->materialType=state.original->materialType;
			MoppInfo info{mopp->materialType,(hkpShape*)packed->refObject,nullptr,1};
			//null code invokes the native compiler for this collection, never reuse pristine mopp bytes
			ThisCall<void>(0xCCA6F0,mopp,&info);
		}
		if (mopp && mopp->refObject) return true;
		NiReplaceObject(&mopp,nullptr); NiReplaceObject(&packed,nullptr); return false;
	}
	bool Update(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,float dt,bool allowBuild)
	{
		if (state.mesh) return CarCrushCollisionMesh::Update(*state.mesh,root,frame,field,dt,allowBuild);
		state.wait-=dt;
		if (state.stopped || state.wait>0 || !allowBuild) return false;
		state.wait=kInterval;
		Vector mapping[4];
		bool intact=Current(state,root) && Mapping(state,frame,mapping);
		for (unsigned i=0;intact && i<4;++i) {
			auto delta=Add(mapping[i],state.mapping[i],-1);
			intact=Dot(delta,delta)<(i ? .0001f : .25f);
		}
		if (!intact) { state.stopped=true; Log("car crush: collision stopped ref %08X identity or transform changed",state.id); return false; }
		if (!RagdollSpring::WritableWorld(state.body)) return false;
		auto next=state.applied;
		float maxDrop=s_cfgGlobal.carCrushCollisionStep;
		if (!std::isfinite(maxDrop) || maxDrop<=0) return false;
		maxDrop=(std::min)(maxDrop,32.f);
		float drop=CarCrushSupport::Advance(next,field,state.height,maxDrop/frame.scale);
		if (drop<.05f) return false;
		bhkShape* packed=nullptr; bhkShape* mopp=nullptr;
		LARGE_INTEGER start,end,frequency; QueryPerformanceCounter(&start);
		if (!Build(state,next,packed,mopp)) { state.stopped=true; Log("car crush: collision build refused ref %08X",state.id); return true; }
		if (!Current(state,root) || !RagdollSpring::WritableWorld(state.body)) {
			NiReplaceObject(&mopp,nullptr); NiReplaceObject(&packed,nullptr); return true;
		}
		//retain both generations across callbacks from the native shape replacement
		state.body->SetShape((hkpShape*)mopp->refObject);
		bool installed=state.body->cdBody.shape==mopp->refObject;
		if (installed) {
			NiReplaceObject(&state.mopp,mopp); NiReplaceObject(&state.packed,packed);
			state.applied=next;
			if (!Current(state,root)) state.stopped=true;
		}
		else state.stopped=true;
		NiReplaceObject(&mopp,nullptr); NiReplaceObject(&packed,nullptr);
		QueryPerformanceCounter(&end); QueryPerformanceFrequency(&frequency);
		if (state.reports++<3 || !installed) Log("car crush: collision ref %08X installed %u drop %.2f rebuild %.2f ms",
			state.id,installed ? 1u : 0u,drop*frame.scale,1000.*(end.QuadPart-start.QuadPart)/frequency.QuadPart);
		return true;
	}
}
