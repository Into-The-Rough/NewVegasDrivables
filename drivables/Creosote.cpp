#include "drivables/Creosote.h"
#include "drivables/GrassShield.h"
#include "drivables/TreeBend.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "dynamics/GrassMask.h"
#include "dynamics/CreosoteBend.h"
#include <cstring>
#include <algorithm>

namespace Drivables::Creosote
{
	using Vector=CreosoteBend::Vector;
	constexpr UInt32 kLarge=0x000EC8D2, kSmall=0x000EC8D3, kSage=0x0011650C;
	constexpr unsigned kParts=2;
	struct Profile { UInt32 base; const char* names[kParts]; };
	static const Profile kProfiles[]={
		{kLarge,{"DrvCreosoteLg",nullptr}},
		{kSmall,{"DrvCreosoteSm",nullptr}},
		{kSage,{"DrvSagebrush0","DrvSagebrush1"}},
		{TreeBend::kWastelandShrub,{nullptr,nullptr}},
	};
	constexpr unsigned kCapacity=64, kCandidates=512, kMaxVertices=4096, kMaxIndices=16384;
	constexpr float kDiscoveryRange=3400;
	struct Part {
		UInt32 shape=0;
		NiTriStripsData* original=nullptr;
		NiTriStripsData* current=nullptr;
	};
	struct State {
		UInt32 id=0, identity=0, root=0, base=0;
		Part parts[kParts];
		float amount=0, hold=0, radius=0;
		Vector direction;
		TreeBend::Plant* tree=nullptr;
	};
	static State s_states[kCapacity];
	static UInt32 s_candidates[kCandidates];
	static unsigned s_count=0, s_nextCandidate=0, s_bound=0, s_recovered=0, s_rejected=0, s_missing=0, s_full=0, s_failureLogs=0;
	static float s_scanWait=0, s_logWait=0;
	static NiVector3 s_scanOrigin;
	static bool s_busy=false, s_started=false;

	static Vector Read(const NiVector3& v) { return {v.x,v.y,v.z}; }
	static void Write(NiVector3& out, Vector v) { out.x=v.x; out.y=v.y; out.z=v.z; }
	static const Profile* GetProfile(UInt32 base) {
		for (const auto& profile : kProfiles) if (profile.base==base) return &profile;
		return nullptr;
	}
	static TESObjectREFR* Resolve(UInt32 id, bool inactive=false)
	{
		auto form=LookupForm(id);
		auto ref=form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && ref->baseForm && GetProfile(ref->baseForm->refID)
			&& !ref->IsDeleted() && (inactive || !ref->GetDisabled()) && ref->GetRefNiNode() ? ref : nullptr;
	}
	static NiTriStrips* Find(TESObjectREFR* ref, unsigned part=0, bool restoring=false)
	{
		auto profile=GetProfile(ref->baseForm->refID);
		if (!profile || part>=kParts || !profile->names[part]) return nullptr;
		auto root=ref->GetRefNiNode();
		if (!root || (!restoring && (root->m_collisionObject || root->m_controller
			|| (root->m_flags & (NiAVObject::kNiFlag_Hidden|NiAVObject::kNiFlag_FixedBound))))) return nullptr;
		NiFixedString name=NiFixedString::Intern(profile->names[part]);
		auto object=root->GetObjectByName(&name);
		auto shape=object ? object->GetTriStrips() : nullptr;
		return shape && (restoring || (!shape->skinInstance && !shape->m_controller && !shape->m_collisionObject
			&& !(shape->m_flags & (NiAVObject::kNiFlag_Hidden|NiAVObject::kNiFlag_FixedBound)))) ? shape : nullptr;
	}
	static void Release(State& state, bool restore)
	{
		if (state.tree) TreeBend::Release(state.tree);
		auto ref=restore ? Resolve(state.id,true) : nullptr;
		bool restored=false;
		for (unsigned i=0;i<kParts;++i) {
			auto& part=state.parts[i];
			if (part.current && ref && (UInt32)ref==state.identity && ref->baseForm->refID==state.base) {
				auto shape=Find(ref,i,true);
				if (shape && shape->geometryData==part.current) {
					shape->SetGeometryData(part.original);
					shape->UpdateWorldBound();
					restored=true;
				}
			}
			NiReplaceObject(&part.current,nullptr);
			NiReplaceObject(&part.original,nullptr);
		}
		if (restored) ref->GetRefNiNode()->UpdateUpwardPass();
		state={};
	}
	static bool Valid(NiTriStripsData* data, unsigned& indices)
	{
		indices=0;
		if (!data || !data->numVertices || data->numVertices>kMaxVertices || !data->numTriangles
			|| !data->numStrips || data->numStrips>1024
			|| (data->dataFlags!=NiGeometryData::eData_UVSet
				&& data->dataFlags!=(NiGeometryData::eData_UVSet|NiGeometryData::eData_NBT))
			|| data->additionalData || !data->vertices || !data->normals || !data->uvCoords
			|| !data->stripLengths || !data->strips || !std::isfinite(data->bounds.radius)
			|| data->bounds.radius<=0) return false;
		for (unsigned i=0;i<data->numStrips;++i) {
			if (data->stripLengths[i]<3) return false;
			indices+=data->stripLengths[i];
			if (indices>kMaxIndices) return false;
		}
		for (unsigned i=0;i<indices;++i) if (data->strips[i]>=data->numVertices) return false;
		//the native renderer uploads numTriangles + 2*numStrips indices
		return indices==data->numTriangles+2*data->numStrips;
	}
	struct Arrays {
		unsigned vertices, indices, strips, frames;
		NiVector3* positions; NiVector3* normals; NiPoint2* uv; NiColorAlpha* colors;
		UInt16* lengths; UInt16* points;
		Arrays(NiTriStripsData* source, unsigned count) : vertices(source->numVertices), indices(count), strips(source->numStrips),
			frames((source->dataFlags & NiGeometryData::eData_NBT) ? 3 : 1), positions(Ni_Alloc<NiVector3>(vertices)),
			normals(Ni_Alloc<NiVector3>(vertices*frames)), uv(Ni_Alloc<NiPoint2>(vertices)),
			colors(source->vertexColors ? Ni_Alloc<NiColorAlpha>(vertices) : nullptr),
			lengths(Ni_Alloc<UInt16>(strips)), points(Ni_Alloc<UInt16>(indices)) {}
		~Arrays() {
			Ni_Free(positions,vertices); Ni_Free(normals,vertices*frames); Ni_Free(uv,vertices);
			Ni_Free(colors,vertices); Ni_Free(lengths,strips); Ni_Free(points,indices);
		}
		void Transfer() { positions=normals=nullptr; uv=nullptr; colors=nullptr; lengths=points=nullptr; }
	};
	static bool Prepare(Part& part, NiTriStrips* shape)
	{
		auto source=shape->geometryData ? shape->geometryData->GetStripsData() : nullptr;
		unsigned indices;
		if (!Valid(source,indices)) return false;
		Arrays arrays(source,indices);
		if (!arrays.positions || !arrays.normals || !arrays.uv || !arrays.lengths || !arrays.points
			|| (source->vertexColors && !arrays.colors)) return false;
		std::memcpy(arrays.positions,source->vertices,sizeof(NiVector3)*arrays.vertices);
		std::memcpy(arrays.normals,source->normals,sizeof(NiVector3)*arrays.vertices*arrays.frames);
		std::memcpy(arrays.uv,source->uvCoords,sizeof(NiPoint2)*arrays.vertices);
		std::memcpy(arrays.lengths,source->stripLengths,sizeof(UInt16)*arrays.strips);
		std::memcpy(arrays.points,source->strips,sizeof(UInt16)*arrays.indices);
		if (arrays.colors) std::memcpy(arrays.colors,source->vertexColors,sizeof(NiColorAlpha)*arrays.vertices);
		auto data=NiTriStripsData::Create(arrays.vertices,arrays.positions,arrays.normals,arrays.colors,arrays.uv,
			source->numTriangles,arrays.strips,arrays.lengths,arrays.points,NiGeometryData::eData_UVSet,
			source->dataFlags & NiGeometryData::eData_NBT);
		if (!data) return false;
		arrays.Transfer();
		data->keepFlags=NiGeometryData::eKeep_All;
		data->SetConsistency(NiGeometryData::eConsistency_Mutable);
		//a conservative rest/envelope bound avoids per-frame scene updates while branches spread
		data->bounds=source->bounds;
		data->bounds.radius=source->bounds.radius*2.75f;
		part.shape=(UInt32)shape;
		NiReplaceObject(&part.original,source);
		NiReplaceObject(&part.current,data);
		return true;
	}
	static bool Bind(State& state, TESObjectREFR* ref, NiTriStrips* first)
	{
		auto profile=GetProfile(ref->baseForm->refID);
		if (!profile) return false;
		NiTriStrips* shapes[kParts]={first};
		for (unsigned i=0;i<kParts && profile->names[i];++i) {
			if (i) shapes[i]=Find(ref,i);
			if (!shapes[i] || !Prepare(state.parts[i],shapes[i])) { Release(state,false); return false; }
			float radius=state.parts[i].original->bounds.radius*.8f;
			if (radius>state.radius) state.radius=radius;
		}
		state.id=ref->refID; state.identity=(UInt32)ref; state.root=(UInt32)ref->GetRefNiNode();
		state.base=ref->baseForm->refID;
		//prepare every part before attaching any, so a rejected canopy leaves the whole bush untouched
		for (unsigned i=0;i<kParts && shapes[i];++i) {
			shapes[i]->SetGeometryData(state.parts[i].current);
			shapes[i]->UpdateWorldBound();
		}
		ref->GetRefNiNode()->UpdateUpwardPass();
		++s_bound;
		return true;
	}
	static void Collect(TESObjectCELL* cell, const NiVector3& observer)
	{
		if (!cell || !cell->IsAttached()) return;
		//the sdk lock helper depends on unlinked LightCS code; these native wrappers own the same cell lock
		ThisCall<void>(0x541AC0,cell);
		for (auto it=cell->objectList.Begin(); (bool)it; ++it) {
			auto ref=*it;
			if (!ref || !ref->baseForm || !GetProfile(ref->baseForm->refID)) continue;
			float x=ref->position.x-observer.x, y=ref->position.y-observer.y, z=ref->position.z-observer.z;
			if (x*x+y*y+z*z>kDiscoveryRange*kDiscoveryRange) continue;
			if (s_count==kCandidates) { ++s_full; break; }
			s_candidates[s_count++]=ref->refID;
		}
		ThisCall<void>(0x541AE0,cell);
	}
	static void Scan(const NiVector3& observer)
	{
		s_count=0;
		auto tes=TES::GetSingleton();
		if (tes && tes->currentInterior) Collect(tes->currentInterior,observer);
		else if (tes && tes->gridCellArray) {
			auto grid=tes->gridCellArray;
			if (grid->gridCells && grid->gridSize && grid->gridSize<=15) {
				for (auto it=grid->Begin(); (bool)it; ++it) {
					auto cell=*it;
					if (!cell || !cell->exteriorCoords) continue;
					float dx=std::fabs((cell->exteriorCoords->x+.5f)*4096-observer.x)-2048;
					float dy=std::fabs((cell->exteriorCoords->y+.5f)*4096-observer.y)-2048;
					if (dx>kDiscoveryRange || dy>kDiscoveryRange) continue;
					Collect(cell,observer);
				}
			}
		}
		s_scanOrigin=observer; s_scanWait=.25f;
	}
	static float Contact(NiAVObject* shape, float radius, const GrassMask::Volume* cars, unsigned count, Vector& direction)
	{
		const auto& transform=shape->m_transformWorld;
		if (!std::isfinite(transform.scale) || transform.scale<.01f || transform.scale>10) return 0;
		const auto& p=transform.translate;
		if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return 0;
		float strength=0;
		for (unsigned i=0;i<count;++i) {
			const auto& car=cars[i];
			float local[3];
			for (unsigned a=0;a<3;++a) {
				const float* plane=car.inverse[a];
				local[a]=p.x*plane[0]+p.y*plane[1]+p.z*plane[2]+plane[3];
			}
			if (local[2]<car.minimum[2] || local[2]>car.maximum[2]) continue;
			float outside=0, scale=0;
			for (unsigned a=0;a<2;++a) {
				float gap=local[a]<car.minimum[a] ? car.minimum[a]-local[a]
					: local[a]>car.maximum[a] ? local[a]-car.maximum[a] : 0;
				if (gap>outside) outside=gap;
			}
			for (unsigned a=0;a<3;++a) scale+=car.inverse[0][a]*car.inverse[0][a];
			float reach=radius*transform.scale*std::sqrt(scale);
			if (!(reach>0)) continue;
			float amount=CreosoteBend::Clamp(1-outside/reach,0,1);
			if (amount<=strength) continue;
			strength=amount;
			float x=p.x-(car.worldMinimum[0]+car.worldMaximum[0])*.5f;
			float y=p.y-(car.worldMinimum[1]+car.worldMaximum[1])*.5f;
			if (x*x+y*y<1) { x=car.inverse[0][0]; y=car.inverse[0][1]; }
			NiTransform inverse;
			shape->m_transformWorld.GetInverse(inverse);
			NiVector3 localDirection(inverse.rotate.MultiplyVector(_mm_set_ps(0,0,y,x)));
			direction=CreosoteBend::Normalize({localDirection.x,localDirection.y,0});
		}
		return strength;
	}
	static void DeformPart(Part& part, float amount, Vector direction)
	{
		auto source=part.original, data=part.current;
		unsigned count=source->numVertices;
		for (unsigned i=0;i<count;++i) {
			auto sample=CreosoteBend::Evaluate(Read(source->vertices[i]),amount,direction);
			Write(data->vertices[i],sample.position);
			auto normal=CreosoteBend::Normal(sample,Read(source->normals[i]));
			Write(data->normals[i],normal);
			if (source->dataFlags & NiGeometryData::eData_NBT) {
				auto tangent=CreosoteBend::Tangent(sample,Read(source->normals[i+2*count]));
				float projection=CreosoteBend::Dot(normal,tangent);
				tangent=CreosoteBend::Normalize({tangent.x-normal.x*projection,tangent.y-normal.y*projection,tangent.z-normal.z*projection});
				auto binormal=CreosoteBend::Cross(normal,tangent);
				float sign=CreosoteBend::Dot(CreosoteBend::Cross(Read(source->normals[i]),Read(source->normals[i+2*count])),Read(source->normals[i+count]))<0 ? -1.0f : 1.0f;
				Write(data->normals[i+count],{binormal.x*sign,binormal.y*sign,binormal.z*sign});
				Write(data->normals[i+2*count],tangent);
			}
		}
		//mutable data must be selected before its first GPU allocation; retain it if consistency is recalculated
		data->SetConsistency(NiGeometryData::eConsistency_Mutable);
		data->MarkAsChanged(NiGeometryData::eDirty_Vertices|NiGeometryData::eDirty_Normals);
	}
	static void Deform(State& state)
	{
		if (state.tree) { TreeBend::SetBend(state.tree,state.amount,state.direction); return; }
		for (auto& part : state.parts) if (part.current) DeformPart(part,state.amount,state.direction);
	}
	void Update()
	{
		if (s_busy) return;
		s_busy=true;
		struct Guard { ~Guard() { s_busy=false; } } guard;
		if (!s_started) { Log("shrubs: bending ready, creosote %08X/%08X sagebrush %08X capacity %u",kSmall,kLarge,kSage,kCapacity); s_started=true; }
		auto player=PlayerCharacter::GetSingleton();
		float dt=TimeGlobal::Get()->secondsPassed;
		if (!player || !std::isfinite(dt) || dt<=0) return;
		if (dt>.1f) dt=.1f;
		GrassMask::Volume cars[GrassMask::kCapacity];
		unsigned count=GrassShield::CopyVolumes(cars,_countof(cars));
		s_scanWait-=dt; s_logWait-=dt;
		float x=player->position.x-s_scanOrigin.x,y=player->position.y-s_scanOrigin.y,z=player->position.z-s_scanOrigin.z;
		if (count && (s_scanWait<=0 || x*x+y*y+z*z>512*512)) Scan(player->position);
		unsigned active=0, pressed=0, binds=0, sage=0, wasteland=0;
		for (auto& state : s_states) {
			if (!state.id) continue;
			auto ref=Resolve(state.id);
			NiAVObject* shape=ref ? (state.tree ? (NiAVObject*)ref->GetRefNiNode() : Find(ref)) : nullptr;
			bool owned=!state.tree || (ref && TreeBend::Valid(state.tree,ref->GetRefNiNode()));
			for (unsigned i=0;i<kParts;++i) {
				const auto& part=state.parts[i];
				if (!part.current) continue;
				auto object=ref ? Find(ref,i) : nullptr;
				if (!object || (UInt32)object!=part.shape || object->geometryData!=part.current) owned=false;
			}
			if (!ref || (UInt32)ref!=state.identity || (UInt32)ref->GetRefNiNode()!=state.root
				|| ref->baseForm->refID!=state.base || !shape || !owned) {
				Release(state,true); continue;
			}
			Vector direction;
			float target=Contact(shape,state.radius,cars,count,direction);
			if (target>.01f) {
				if (state.amount<.02f) state.direction=direction;
				state.hold=1.5f; ++pressed;
			}
			else if (state.hold>0) { state.hold-=dt; target=state.amount; }
			float prior=state.amount;
			state.amount=CreosoteBend::Approach(prior,target,dt);
			if (state.amount<.001f && target==0) { Release(state,true); ++s_recovered; continue; }
			if (std::fabs(state.amount-prior)>.00001f) Deform(state);
			++active;
			if (state.base==kSage) ++sage;
			if (state.tree) ++wasteland;
		}
		UInt32 activeIDs[kCapacity]; State* freeSlots[kCapacity];
		unsigned activeCount=0, freeCount=0, nextFree=0;
		for (auto& state : s_states) {
			if (state.id) activeIDs[activeCount++]=state.id;
			else freeSlots[freeCount++]=&state;
		}
		std::sort(activeIDs,activeIDs+activeCount);
		for (unsigned attempted=0;count && attempted<s_count && binds<2;++attempted) {
			unsigned i=s_nextCandidate++%s_count;
			if (std::binary_search(activeIDs,activeIDs+activeCount,s_candidates[i])) continue;
			if (nextFree==freeCount) { ++s_full; break; }
			auto slot=freeSlots[nextFree];
			auto ref=Resolve(s_candidates[i]);
			if (!ref) continue;
			bool tree=ref->baseForm->refID==TreeBend::kWastelandShrub;
			if (tree && !TreeBend::Ready()) continue;
			auto root=ref->GetRefNiNode();
			if (root->m_kWorldBound && root->m_transformWorld.scale>0) {
				Vector direction;
				if (Contact(root,root->m_kWorldBound->radius*.8f/root->m_transformWorld.scale,cars,count,direction)<=.01f) continue;
			}
			if (tree) {
				++binds;
				auto plant=TreeBend::Bind(root);
				if (!plant) {
					++s_rejected;
					if (s_failureLogs++<8) Log("shrubs: tree geometry rejected ref %08X root %p vtable %08X",ref->refID,root,*(UInt32*)root);
					continue;
				}
				slot->id=ref->refID; slot->identity=(UInt32)ref; slot->root=(UInt32)root; slot->base=ref->baseForm->refID;
				slot->tree=plant; slot->radius=TreeBend::Radius(plant); slot->hold=1.5f;
				float target=Contact(root,slot->radius,cars,count,slot->direction);
				slot->amount=CreosoteBend::Approach(0,target,dt);
				Deform(*slot); ++s_bound; ++active; ++pressed; ++wasteland;
				++nextFree; activeIDs[activeCount++]=slot->id;
				std::sort(activeIDs,activeIDs+activeCount);
				continue;
			}
			auto shape=Find(ref);
			if (!shape) { ++s_missing; continue; }
			auto data=shape->geometryData;
			if (!data) continue;
			Vector direction;
			float target=Contact(shape,data->bounds.radius*.8f,cars,count,direction);
			if (target<=.01f) continue;
			++binds;
			if (!Bind(*slot,ref,shape)) {
				++s_rejected;
				if (s_failureLogs++<8) Log("shrubs: unsupported geometry ref %08X base %08X data %p flags %04X verts %u",ref->refID,ref->baseForm->refID,data,data->dataFlags,data->numVertices);
				continue;
			}
			slot->direction=direction; slot->hold=1.5f;
			slot->amount=CreosoteBend::Approach(0,target,dt);
			Deform(*slot); ++active; ++pressed;
			++nextFree; activeIDs[activeCount++]=slot->id;
			std::sort(activeIDs,activeIDs+activeCount);
			if (slot->base==kSage) ++sage;
		}
		TreeBend::Publish();
		if (s_logWait<=0) {
			unsigned treeDraws=0, treeLods=0;
			TreeBend::ReadCounters(treeDraws,treeLods);
			if (count || active || s_bound || s_recovered || s_rejected)
				Log("shrubs: cars %u nearby %u bending %u sagebrush %u wasteland %u pressed %u bound %u recovered %u rejected %u unprepared %u full %u tree draws %u lod %u",count,s_count,active,sage,wasteland,pressed,s_bound,s_recovered,s_rejected,s_missing,s_full,treeDraws,treeLods);
			s_bound=s_recovered=s_rejected=s_missing=s_full=0; s_logWait=5;
		}
	}
	void Reset()
	{
		TreeBend::Clear();
		for (auto& state : s_states) if (state.id) Release(state,true);
		s_count=0; s_nextCandidate=0; s_scanWait=0; s_logWait=0;
	}
}
