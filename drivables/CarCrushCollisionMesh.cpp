#include "internal/prefix.h"
#include "drivables/CarCrushCollisionMesh.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "internal/RagdollSpring.h"
#include "dynamics/CarCrushSupport.h"
#include "dynamics/CarCrushSurface.h"
#include "nvse/GameObjects.h"
#include <cstdio>
#include <cstring>

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::CarCrushCollisionMesh
{
	using namespace CarCrushHavok;
	using CarCrushMesh::Vector;
	using CarCrushMesh::Add;
	constexpr unsigned kMaxBodies=64,kMaxSceneNodes=1024,kMaxSceneDepth=32,kRigidBodyType=1;
	constexpr float kMaxSpeedSquared=.01f,kMaxSpinSquared=.01f;
	struct Body {
		const Source* source=nullptr;
		NiAVObject* node=nullptr;
		bhkRigidBody* wrapper=nullptr;
		hkpRigidBody* body=nullptr;
		bhkShape* original=nullptr;
		bhkShape* current=nullptr;
		UInt8 motion=0;
		bool frozen=false;
		float wait=0,height=0;
		Vector mapping[4]{},up{};
		std::vector<Vector> rest;
		CarCrushField::Grid applied;
		bool seeded=false;
	};
	struct State {
		UInt32 id=0;
		std::uintptr_t identity=0;
		NiNode* root=nullptr;
		std::vector<Body> bodies;
		unsigned next=0,reports=0,deferrals=0;
		CarCrushSurface::Map surface;
		bool surfaceReady=false;
		bool prepared=false,stopped=false,committed=false;
	};
	static bool CountBodies(NiAVObject* object,unsigned& count,unsigned& budget,unsigned depth)
	{
		if (!object || !budget-- || depth>kMaxSceneDepth) return false;
		if (auto collision=object->m_collisionObject) {
			auto wrapper=collision->worldObj;
			auto body=wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
			if (!body || body->collisionType!=kRigidBodyType || ++count>kMaxBodies) return false;
		}
		if (auto node=object->GetNiNode()) {
			if (node->m_children.Size() && !node->m_children.data) return false;
			for (unsigned i=0;i<node->m_children.Size();++i) {
				if (node->m_children[i]) { if (!CountBodies(node->m_children[i],count,budget,depth+1)) return false; }
				else if (!budget--) return false;
			}
		}
		return true;
	}
	bool CountBodies(NiAVObject* root,unsigned& count)
	{
		//jip getcollisionnodes traversal, bounded here because manifest completeness must fail closed
		unsigned budget=kMaxSceneNodes; count=0;
		return CountBodies(root,count,budget,0);
	}
	NiAVObject* Find(NiNode* root,const Source& source)
	{
		NiAVObject* object=root;
		for (unsigned i=0;object && i<source.depth;++i) {
			auto node=object->GetNiNode();
			object=node && node->m_children.data && source.path[i]<node->m_children.Size() ? node->m_children[source.path[i]] : nullptr;
		}
		return object;
	}
	static Vector Read(const NiVector3& p) { return {p.x,p.y,p.z}; }
	static Vector Rotate(const NiMatrix33& matrix,Vector p)
	{
		return Read(NiVector3(matrix.MultiplyVector(_mm_set_ps(0,p.z,p.y,p.x))));
	}
	static bool Current(const State& state,NiNode* root,const Body& part)
	{
		auto form=LookupForm(state.id);
		if ((std::uintptr_t)form!=state.identity || !form || !form->GetIsReference()) return false;
		auto ref=(TESObjectREFR*)form;
		if (ref->IsDeleted() || ref->GetDisabled() || ref->GetRefNiNode()!=root || root!=state.root
			|| Find(root,*part.source)!=part.node) return false;
		auto collision=part.node->m_collisionObject;
		return collision && collision->worldObj==part.wrapper
			&& part.wrapper->refObject==part.body && part.body->cdBody.shape==(part.current ? part.current : part.original)->refObject;
	}
	static bool Mapping(const Body& part,NiTransform& world,Vector (&mapping)[4])
	{
		//the sdk transform copy omits scale
		if (!std::isfinite(world.scale) || world.scale<=0) return false;
		NiTransform inverse; world.GetInverse(inverse);
		for (unsigned i=0;i<4;++i) {
			hkVector4 local(0,0,0,0),point;
			if (i) (&local.x)[i-1]=1;
			RagdollSpring::ToWorld(point,part.body,local);
			Vector game{point.x*HavokUnits::kGameUnitsPerPosition,point.y*HavokUnits::kGameUnitsPerPosition,point.z*HavokUnits::kGameUnitsPerPosition};
			mapping[i]=Add(Read(inverse.translate),Rotate(inverse.rotate,game),inverse.scale);
			if (i) mapping[i]=Add(mapping[i],mapping[0],-1);
			if (!BodyDent::Finite(mapping[i])) return false;
		}
		return true;
	}
	static bool Map(Body& part,NiTransform& frame)
	{
		if (!Mapping(part,frame,part.mapping)) return false;
		for (unsigned i=0;i<3;++i) {
			auto axis=part.mapping[i+1]; float length2=BodyDent::Dot(axis,axis);
			if (!std::isfinite(length2) || length2<=0) return false;
			(&part.up.x)[i]=axis.z/length2;
		}
		part.rest.clear(); part.rest.reserve(part.source->vertices.size());
		for (const auto& vertex:part.source->vertices) {
			auto p=part.mapping[0];
			for (unsigned i=0;i<3;++i) p=Add(p,part.mapping[i+1],(&vertex.x)[i]);
			if (!BodyDent::Finite(p)) return false;
			part.rest.push_back(p);
		}
		return true;
	}
	bool Load(Asset& asset,const char* path,const char* model,const UInt8* digest)
	{
		FILE* file=nullptr; fopen_s(&file,path,"rb"); if (!file) return false;
		struct Close { FILE* f; ~Close(){std::fclose(f);} } close{file};
		char magic[4],key[128]; UInt32 version=0,count=0; UInt8 sha[32];
		auto read=[&](void* data,size_t bytes){return std::fread(data,1,bytes,file)==bytes;};
		if (!read(magic,4) || !read(&version,4) || !read(&count,4) || !read(key,128) || !read(sha,32)
			|| std::memcmp(magic,"CCOL",4) || version!=1 || !count || count>64 || key[127] || std::memcmp(sha,digest,32)) return false;
		const char* relative=!_strnicmp(key,"meshes\\",7) ? key+7 : key;
		if (_stricmp(relative,model)) return false;
		std::vector<Source> sources(count);
		for (auto& source:sources) {
			UInt32 vertices=0,triangles=0,subshapes=0;
			if (!read(&source.depth,4) || !read(source.path,sizeof(source.path)) || !read(&vertices,4)
				|| !read(&triangles,4) || !read(&subshapes,4) || source.depth>16 || vertices<4 || vertices>8192
				|| !triangles || triangles>16384 || !subshapes || subshapes>128) return false;
			source.vertices.resize(vertices); source.triangles.resize(triangles); source.subshapes.resize(subshapes);
			if (!read(source.vertices.data(),vertices*sizeof(NiVector3)) || !read(source.triangles.data(),triangles*sizeof(Triangle))
				|| !read(source.subshapes.data(),subshapes*sizeof(Subshape))) return false;
			for (const auto& p:source.vertices) if (!BodyDent::Finite(Read(p))) return false;
			for (const auto& triangle:source.triangles) {
				if (triangle.welding) return false;
				for (auto index:triangle.index) if (index>=vertices) return false;
			}
			unsigned total=0; for (const auto& sub:source.subshapes) total+=sub.vertices;
			if (total!=vertices) return false;
		}
		if (std::fgetc(file)!=EOF) return false;
		asset.bodies=std::move(sources); return true;
	}
	State* Bind(TESObjectREFR* ref,NiNode* root,const Asset& asset)
	{
		unsigned bodies=0;
		if (asset.bodies.empty() || !CountBodies(root,bodies) || bodies!=asset.bodies.size()) return nullptr;
		auto state=new State;
		state->id=ref->refID; state->identity=(std::uintptr_t)ref; NiReplaceObject(&state->root,root);
		state->bodies.resize(asset.bodies.size());
		for (unsigned i=0;i<asset.bodies.size();++i) {
			auto& part=state->bodies[i]; part.source=&asset.bodies[i];
			auto node=Find(root,*part.source);
			auto collision=node ? node->m_collisionObject : nullptr;
			auto wrapper=collision ? (bhkRigidBody*)collision->worldObj : nullptr;
			auto body=wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
			if (!body || body->collisionType!=kRigidBodyType || !body->cdBody.shape || !body->cdBody.shape->shape
				|| body->motion.type<hkpMotion::kMotionType_Dynamic || body->motion.type>hkpMotion::kMotionType_ThinBox) {
				Release(state); return nullptr;
			}
			for (unsigned j=0;j<i;++j) if (state->bodies[j].body==body) { Release(state); return nullptr; }
			NiReplaceObject(&part.node,node); NiReplaceObject(&part.wrapper,wrapper);
			NiReplaceObject(&part.original,body->cdBody.shape->shape); part.body=body; Retain(body);
		}
		Log("car crush: compound collision bound ref %08X bodies %u",state->id,(unsigned)state->bodies.size());
		return state;
	}
	bool CanPrepare(State& state,NiNode* root)
	{
		if (state.stopped) return false;
		if (state.prepared) return Healthy(state,root);
		unsigned bodies=0;
		if (!CountBodies(root,bodies) || bodies!=state.bodies.size()) return false;
		for (const auto& part:state.bodies) {
			if (!Current(state,root,part) || !RagdollSpring::WritableWorld(part.body)) return false;
			const auto& linear=part.body->motion.linVelocity;
			const auto& angular=part.body->motion.angVelocity;
			float speed2=linear.x*linear.x+linear.y*linear.y+linear.z*linear.z;
			float spin2=angular.x*angular.x+angular.y*angular.y+angular.z*angular.z;
			if (!std::isfinite(speed2) || !std::isfinite(spin2) || speed2>kMaxSpeedSquared || spin2>kMaxSpinSquared) {
				if (state.deferrals<4) {
					++state.deferrals;
					Log("car crush: prepare deferred ref %08X body %u motion %u speed2 %.4f spin2 %.4f",state.id,
						(unsigned)(&part-state.bodies.data()),part.body->motion.type,speed2,spin2);
				}
				return false;
			}
		}
		return true;
	}
	bool Prepare(State& state,NiNode* root,NiTransform& frame)
	{
		if (!CanPrepare(state,root)) return false;
		if (state.prepared) return true;
		for (auto& part:state.bodies) {
			if (!Current(state,root,part) || !RagdollSpring::WritableWorld(part.body)) return false;
			if (!part.frozen) {
				part.motion=part.body->motion.type; part.frozen=true;
				if (part.motion!=hkpMotion::kMotionType_FixedRigid)
					part.node->m_collisionObject->SetMotionType(hkpMotion::kMotionType_FixedRigid,part.wrapper,true);
			}
			const char* failure=!Current(state,root,part) ? "identity" :
				part.body->motion.type!=hkpMotion::kMotionType_FixedRigid ? "motion" : !Map(part,frame) ? "mapping" : nullptr;
			if (failure) {
				Log("car crush: prepare ref %08X body %u after freeze failed %s motion %u original %u",
					state.id,(unsigned)(&part-state.bodies.data()),failure,part.body->motion.type,part.motion);
				state.stopped=true; return false;
			}
		}
		state.prepared=true; return true;
	}
	bool Healthy(const State& state,NiNode* root)
	{
		if (!state.prepared || state.stopped) return false;
		unsigned count=0;
		if (!CountBodies(root,count) || count!=state.bodies.size()) return false;
		for (const auto& part:state.bodies)
			if (!Current(state,root,part) || part.body->motion.type!=hkpMotion::kMotionType_FixedRigid) return false;
		return true;
	}
	void Commit(State& state) { state.committed=true; }
	static bhkShape* Build(const Body& part,const CarCrushField::Grid& field)
	{
		auto data=CdeclCall<Data*>(0xCA34C0);
		if (!data) return nullptr;
		InterlockedIncrement(&data->m_uiRefCount);
		const auto& source=*part.source;
		data->vertexCount=(UInt32)source.vertices.size(); data->triangleCount=(UInt32)source.triangles.size(); data->subshapeCount=(UInt16)source.subshapes.size();
		data->vertices=(NiVector3*)Allocate(data->vertexCount*sizeof(NiVector3));
		data->triangles=(Triangle*)Allocate(data->triangleCount*sizeof(Triangle));
		data->subshapes=(Subshape*)Allocate(data->subshapeCount*sizeof(Subshape));
		if (!data->vertices || !data->triangles || !data->subshapes) { NiReplaceObject(&data,nullptr); return nullptr; }
		std::memcpy(data->triangles,source.triangles.data(),data->triangleCount*sizeof(Triangle));
		std::memcpy(data->subshapes,source.subshapes.data(),data->subshapeCount*sizeof(Subshape));
		for (unsigned i=0;i<data->vertexCount;++i) {
			float drop=CarCrushField::Deform(field,part.rest[i]).z-part.rest[i].z;
			auto p=Add(Read(source.vertices[i]),part.up,drop); data->vertices[i]={p.x,p.y,p.z};
		}
		auto packed=CdeclCall<bhkShape*>(0xCA53B0);
		if (packed) {
			InterlockedIncrement(&packed->m_uiRefCount); packed->materialType=part.original->materialType;
			PackedInfo info{}; info.material=packed->materialType; info.data=data; info.radius=.1f; info.scale=hkVector4(1,1,1,0);
			ThisCall<void>(0xCA5870,packed,&info);
		}
		NiReplaceObject(&data,nullptr);
		if (!packed || !packed->refObject) { NiReplaceObject(&packed,nullptr); return nullptr; }
		auto mopp=CdeclCall<bhkShape*>(0xCC9E60);
		if (mopp) {
			InterlockedIncrement(&mopp->m_uiRefCount); mopp->materialType=part.original->materialType;
			MoppInfo info{mopp->materialType,(hkpShape*)packed->refObject,nullptr,1};
			ThisCall<void>(0xCCA6F0,mopp,&info);
		}
		NiReplaceObject(&packed,nullptr);
		if (mopp && !mopp->refObject) NiReplaceObject(&mopp,nullptr);
		return mopp;
	}
	bool Update(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,float dt,bool allowBuild)
	{
		if (!state.prepared || state.stopped) return false;
		for (auto& part:state.bodies) part.wait-=dt;
		if (!allowBuild) return false;
		for (unsigned n=0;n<state.bodies.size();++n) {
			auto& part=state.bodies[state.next++%state.bodies.size()];
			if (part.wait>0) continue;
			if (!Current(state,root,part) || part.body->motion.type!=hkpMotion::kMotionType_FixedRigid) { state.stopped=true; return false; }
			if (!RagdollSpring::WritableWorld(part.body)) continue;
			part.wait=.2f;
			Vector mapping[4];
			if (!Mapping(part,frame,mapping)) { state.stopped=true; return false; }
			for (unsigned i=0;i<4;++i) {
				auto delta=Add(mapping[i],part.mapping[i],-1);
				if (BodyDent::Dot(delta,delta)>(i ? .0001f : .25f)) { state.stopped=true; return false; }
			}
			if (!part.seeded) {
				part.applied=field; for (auto& amount:part.applied.amount) amount=0;
				for (const auto& p:part.rest) part.height=(std::max)(part.height,std::fabs(p.z-field.minimum.z));
				part.seeded=true;
			}
			auto next=part.applied;
			float limit=s_cfgGlobal.carCrushCollisionStep;
			if (!std::isfinite(limit) || limit<=0) return false;
			float drop=CarCrushSupport::Advance(next,field,part.height,(std::min)(limit,32.f)/frame.scale);
			if (drop<.05f) continue;
			auto shape=Build(part,next);
			if (!shape) { state.stopped=true; return true; }
			if (!Current(state,root,part) || !RagdollSpring::WritableWorld(part.body)) { NiReplaceObject(&shape,nullptr); return true; }
			part.body->SetShape((hkpShape*)shape->refObject);
			bool installed=part.body->cdBody.shape==shape->refObject;
			if (installed) { NiReplaceObject(&part.current,shape); part.applied=next; }
			NiReplaceObject(&shape,nullptr);
			if (!installed || !Current(state,root,part)) state.stopped=true;
			if (state.reports++<3 || state.stopped) Log("car crush: compound collision ref %08X installed %u drop %.2f bodies %u",state.id,installed,drop,(unsigned)state.bodies.size());
			return true;
		}
		return false;
	}
	void AccumulatePressure(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,
		const CarCrushField::Belt& belt,float slack,float (&weights)[CarCrushField::kCells])
	{
		if (!state.prepared || !Healthy(state,root)) return;
		if (!state.surfaceReady) {
			for (unsigned body=0;body<state.bodies.size();++body) {
				const auto& part=state.bodies[body];
				for (const auto& tri:part.source->triangles)
					CarCrushSurface::Cover(state.surface,field,body,part.rest[tri.index[0]],part.rest[tri.index[1]],part.rest[tri.index[2]]);
			}
			state.surfaceReady=true;
		}
		auto& world=frame;
		for (unsigned i=0;i<CarCrushField::kCells;++i) {
			const auto& cell=state.surface.cell[i];
			if (cell.body==CarCrushSurface::kNoBody) continue;
			const auto& part=state.bodies[cell.body];
			auto point=CarCrushSurface::Point(cell,part.seeded ? &part.applied : nullptr);
			auto top=Add(Read(world.translate),Rotate(world.rotate,point),world.scale);
			point.z=field.minimum.z;
			float bottom=Add(Read(world.translate),Rotate(world.rotate,point),world.scale).z;
			float weight=CarCrushField::Weight(belt,top,bottom,slack);
			CarCrushSurface::Transfer(cell,field,weight,weights);
		}
	}
	bool Release(State*& state)
	{
		if (!state) return true;
		for (auto& part:state->bodies) {
			bool owned=!state->committed && part.body && part.original && Current(*state,state->root,part);
			if (owned && (part.current || part.frozen) && part.body->pWorld && !RagdollSpring::WritableWorld(part.body)) return false;
			if (owned && part.current) {
				part.body->SetShape((hkpShape*)part.original->refObject);
				NiReplaceObject(&part.current,nullptr);
				owned=Current(*state,state->root,part);
				if (owned && part.body->pWorld && !RagdollSpring::WritableWorld(part.body)) return false;
			}
			if (owned && part.frozen && part.motion!=hkpMotion::kMotionType_FixedRigid && part.body->motion.type==hkpMotion::kMotionType_FixedRigid
				&& part.wrapper->refObject==part.body && part.node->m_collisionObject && part.node->m_collisionObject->worldObj==part.wrapper)
				part.node->m_collisionObject->SetMotionType(part.motion,part.wrapper,true);
			NiReplaceObject(&part.current,nullptr); NiReplaceObject(&part.original,nullptr);
			NiReplaceObject(&part.wrapper,nullptr); NiReplaceObject(&part.node,nullptr);
			CarCrushHavok::Release(part.body); part.body=nullptr;
		}
		NiReplaceObject(&state->root,nullptr); delete state; state=nullptr; return true;
	}
}
