#include "dynamics/VehiclePresentation.h"
#include "VehicleProfiles.h"
#include "drivables/CreosoteCrush.h"
#include "drivables/CreosoteCrushProfiles.h"
#include "drivables/GrassShield.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "dynamics/CreosoteCrushPose.h"
#include "dynamics/CreosoteBend.h"
#include <algorithm>
#include <cstring>
#include <cstdio>

namespace Drivables::CreosoteCrush
{
	using namespace CreosoteCrushPose;
	using Vector=CreosoteBend::Vector;
	constexpr UInt32 kSmall=0x000EC8D3, kLarge=0x000EC8D2;
	constexpr unsigned kCapacity=64, kCandidates=512, kRecords=1024;
	constexpr float kDiscoveryRange=3400, kDiagnosticRange=500;
	struct Profile { UInt32 base; const char* name; const char* file; Asset asset{}; bool ready=false; };
	static Profile s_profiles[]={
		{kSmall,"DrvCreosoteSm","creosote_sm.crush"},
		{kLarge,"DrvCreosoteLg","creosote_lg.crush"}
	};
	struct Record { UInt32 id, base, direction; };
	struct State {
		UInt32 id=0;
		std::uintptr_t identity=0;
		NiNode* root=nullptr;
		NiTriStrips* shape=nullptr;
		NiTriStripsData* original=nullptr;
		NiTriStripsData* current=nullptr;
		const Asset* asset=nullptr;
		unsigned direction=0;
		float amount=0, duration=.25f;
	};
	static State s_states[kCapacity];
	static Record s_records[kRecords];
	static unsigned s_recordCount=0, s_count=0, s_nextCandidate=0, s_full=0, s_rejected=0, s_crushed=0;
	static unsigned s_failureLogs=0, s_successLogs=0;
	static UInt32 s_candidates[kCandidates], s_vehicle=0, s_profile=0;
	static NiVector3 s_scanOrigin, s_carOrigin, s_nearestLocal;
	static UInt32 s_nearest=0;
	static float s_nearestDistance=kDiagnosticRange*kDiagnosticRange;
	static float s_scanWait=0, s_logWait=0;
	static bool s_ready=false, s_busy=false, s_reset=false;

	static Profile* GetProfile(UInt32 base)
	{
		for (auto& profile:s_profiles) if (profile.base==base && profile.ready) return &profile;
		return nullptr;
	}
	static Record* FindRecord(UInt32 id)
	{
		auto end=s_records+s_recordCount;
		auto found=std::lower_bound(s_records,end,id,[](const Record& row,UInt32 key){return row.id<key;});
		return found!=end && found->id==id ? found : nullptr;
	}
	static bool Remember(Record record)
	{
		if (!record.id || (record.base!=kSmall && record.base!=kLarge) || record.direction>=kDirections) return false;
		if (auto existing=FindRecord(record.id)) { *existing=record; return true; }
		if (s_recordCount==kRecords) { ++s_full; return false; }
		auto slot=std::lower_bound(s_records,s_records+s_recordCount,record.id,[](const Record& row,UInt32 key){return row.id<key;});
		std::move_backward(slot,s_records+s_recordCount,s_records+s_recordCount+1);
		*slot=record; ++s_recordCount;
		return true;
	}
	static bool LoadAsset(Asset& asset,const char* path)
	{
		FILE* file=nullptr;
		fopen_s(&file,path,"rb");
		if (!file) return false;
		bool read=std::fread(&asset,1,sizeof(asset),file)==sizeof(asset) && std::fgetc(file)==EOF;
		std::fclose(file);
		auto& h=asset.header;
		if (!read || std::memcmp(h.magic,"CRSH",4) || h.version!=2 || h.vertices!=kVertices
			|| h.indices!=kIndices || h.sourceBytes!=kSourceBytes || h.poses!=kDirections*kSteps
			|| !std::isfinite(h.radius) || h.radius<=0 || h.radius>1000) return false;
		for (auto& frame:asset.frames) for (auto& vertex:frame) {
			for (float p:vertex.position) if (!std::isfinite(p)) return false;
			float n=0,t=0;
			for (unsigned i=0;i<3;++i) { n+=vertex.normal[i]*vertex.normal[i]; t+=vertex.tangent[i]*vertex.tangent[i]; }
			if (!std::isfinite(n) || !std::isfinite(t) || n<.5f || n>1.5f || t<.5f || t>1.5f) return false;
		}
		return true;
	}
	bool Init()
	{
		if (s_ready) return true;
		char directory[MAX_PATH];
		unsigned length=GetModuleFileNameA(nullptr,directory,sizeof(directory));
		if (!length || length>=sizeof(directory)) return false;
		auto slash=std::strrchr(directory,'\\');
		if (!slash) return false;
		slash[1]=0;
		for (auto& profile:s_profiles) {
			char path[MAX_PATH];
			if (sprintf_s(path,"%sData\\meshes\\drivables\\effects\\%s",directory,profile.file)<0) continue;
			profile.ready=LoadAsset(profile.asset,path);
			s_ready|=profile.ready;
			Log("creosote crush: pose %08X %s",profile.base,profile.ready ? "ready" : "missing or invalid");
		}
		Log("creosote crush: fleet %s, %u car profiles, planted roots, session-only crush; shrub clipping disabled",
			s_ready ? "ready" : "unavailable",(unsigned)_countof(kTracks));
		return s_ready;
	}
	static TESObjectREFR* Resolve(UInt32 id)
	{
		auto form=LookupForm(id);
		auto ref=form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && ref->baseForm && GetProfile(ref->baseForm->refID) && !ref->IsDeleted()
			&& !ref->GetDisabled() && ref->GetRefNiNode() ? ref : nullptr;
	}
	static NiTriStrips* Find(TESObjectREFR* ref)
	{
		auto root=ref->GetRefNiNode();
		if (root->m_collisionObject || root->m_controller
			|| root->m_flags & (NiAVObject::kNiFlag_Hidden|NiAVObject::kNiFlag_FixedBound)) return nullptr;
		NiFixedString key=NiFixedString::Intern(GetProfile(ref->baseForm->refID)->name);
		auto object=root->GetObjectByName(&key);
		auto shape=object ? object->GetTriStrips() : nullptr;
		if (shape) {
			auto& transform=shape->m_transformWorld;
			if (!std::isfinite(transform.scale) || transform.scale<.01f || transform.scale>10) return nullptr;
			for (unsigned a=0;a<3;++a) {
				if (!std::isfinite((&transform.translate.x)[a])) return nullptr;
				for (unsigned b=0;b<3;++b) if (!std::isfinite(transform.rotate.cr[a][b])) return nullptr;
			}
		}
		return shape && !shape->skinInstance && !shape->m_controller && !shape->m_collisionObject
			&& !(shape->m_flags & (NiAVObject::kNiFlag_Hidden|NiAVObject::kNiFlag_FixedBound)) ? shape : nullptr;
	}
	static void Release(State& state)
	{
		if (state.shape && state.shape->geometryData==state.current) {
			state.shape->SetGeometryData(state.original);
			state.shape->UpdateWorldBound();
			state.root->UpdateUpwardPass();
		}
		NiReplaceObject(&state.current,nullptr); NiReplaceObject(&state.original,nullptr);
		NiReplaceObject(&state.shape,nullptr); NiReplaceObject(&state.root,nullptr);
		state={};
	}
	static const char* Mismatch(NiTriStripsData* data,const Asset& asset)
	{
		if (!data || data->numVertices!=kVertices || data->numStrips!=1 || data->numTriangles!=kIndices-2
			|| data->additionalData
			|| data->dataFlags!=(NiGeometryData::eData_UVSet|NiGeometryData::eData_NBT)
			|| !data->vertices || !data->normals || !data->uvCoords || !data->stripLengths || !data->strips
			|| data->stripLengths[0]!=kIndices || !std::isfinite(data->bounds.radius) || data->bounds.radius<=0) return "layout";
		const auto* source=asset.source;
		if (std::memcmp(source,data->vertices,kVertices*sizeof(NiVector3))) return "positions";
		source+=kVertices*sizeof(NiVector3);
		if (std::memcmp(source,data->normals,3*kVertices*sizeof(NiVector3))) return "shading";
		source+=3*kVertices*sizeof(NiVector3);
		if (std::memcmp(source,data->uvCoords,kVertices*sizeof(NiPoint2))) return "uv";
		source+=kVertices*sizeof(NiPoint2);
		return std::memcmp(source,data->strips,kIndices*sizeof(UInt16)) ? "indices" : nullptr;
	}
	static bool Reject(TESObjectREFR* ref,NiTriStripsData* data,const char* reason)
	{
		if (s_failureLogs++<8) Log("creosote crush: rejected ref %08X base %08X reason %s flags %04X vertices %u triangles %u strips %u",
			ref->refID,ref->baseForm->refID,reason,data ? data->dataFlags : 0,data ? data->numVertices : 0,
			data ? data->numTriangles : 0,data ? data->numStrips : 0);
		return false;
	}
	struct Arrays {
		NiVector3* positions=Ni_Alloc<NiVector3>(kVertices);
		NiVector3* normals=Ni_Alloc<NiVector3>(3*kVertices);
		NiPoint2* uv=Ni_Alloc<NiPoint2>(kVertices);
		NiColorAlpha* colors=nullptr;
		UInt16* lengths=Ni_Alloc<UInt16>(1);
		UInt16* points=Ni_Alloc<UInt16>(kIndices);
		~Arrays() {
			Ni_Free(positions,kVertices); Ni_Free(normals,3*kVertices); Ni_Free(uv,kVertices);
			Ni_Free(colors,kVertices); Ni_Free(lengths,1); Ni_Free(points,kIndices);
		}
	};
	static bool Bind(State& state,TESObjectREFR* ref,NiTriStrips* shape)
	{
		auto data=shape->geometryData ? shape->geometryData->GetStripsData() : nullptr;
		auto& asset=GetProfile(ref->baseForm->refID)->asset;
		if (const char* reason=Mismatch(data,asset)) return Reject(ref,data,reason);
		Arrays arrays;
		if (data->vertexColors) arrays.colors=Ni_Alloc<NiColorAlpha>(kVertices);
		if (!arrays.positions || !arrays.normals || !arrays.uv || !arrays.lengths || !arrays.points
			|| (data->vertexColors && !arrays.colors)) return Reject(ref,data,"allocation");
		std::memcpy(arrays.positions,data->vertices,kVertices*sizeof(NiVector3));
		std::memcpy(arrays.normals,data->normals,3*kVertices*sizeof(NiVector3));
		std::memcpy(arrays.uv,data->uvCoords,kVertices*sizeof(NiPoint2));
		std::memcpy(arrays.points,data->strips,kIndices*sizeof(UInt16));
		arrays.lengths[0]=kIndices;
		if (arrays.colors) std::memcpy(arrays.colors,data->vertexColors,kVertices*sizeof(NiColorAlpha));
		auto current=NiTriStripsData::Create(kVertices,arrays.positions,arrays.normals,arrays.colors,arrays.uv,
			kIndices-2,1,arrays.lengths,arrays.points,NiGeometryData::eData_UVSet,NiGeometryData::eData_NBT);
		if (!current) return Reject(ref,data,"constructor");
		arrays.positions=arrays.normals=nullptr; arrays.uv=nullptr; arrays.colors=nullptr; arrays.lengths=arrays.points=nullptr;
		current->keepFlags=NiGeometryData::eKeep_All;
		current->SetConsistency(NiGeometryData::eConsistency_Mutable);
		current->bounds=data->bounds; current->bounds.radius=asset.header.radius;
		state.id=ref->refID; state.identity=(std::uintptr_t)ref; state.asset=&asset;
		NiReplaceObject(&state.original,data); NiReplaceObject(&state.current,current);
		NiReplaceObject(&state.root,ref->GetRefNiNode()); NiReplaceObject(&state.shape,shape);
		shape->SetGeometryData(current); shape->UpdateWorldBound(); state.root->UpdateUpwardPass();
		return true;
	}
	static void Deform(State& state)
	{
		float frame=state.amount*kSteps;
		unsigned low=(unsigned)frame;
		if (low>=kSteps) low=kSteps-1;
		float fraction=frame-low;
		unsigned first=low ? 1+state.direction*kSteps+low-1 : 0;
		unsigned second=1+state.direction*kSteps+low;
		for (unsigned i=0;i<kVertices;++i) {
			const auto& a=state.asset->frames[first][i]; const auto& b=state.asset->frames[second][i];
			Vector n,t;
			float* normal=&n.x; float* tangent=&t.x; float* position=&state.current->vertices[i].x;
			for (unsigned j=0;j<3;++j) {
				position[j]=a.position[j]+fraction*(b.position[j]-a.position[j]);
				normal[j]=a.normal[j]+fraction*(b.normal[j]-a.normal[j]);
				tangent[j]=a.tangent[j]+fraction*(b.tangent[j]-a.tangent[j]);
			}
			n=CreosoteBend::Normalize(n);
			float projection=CreosoteBend::Dot(n,t);
			t=CreosoteBend::Normalize({t.x-n.x*projection,t.y-n.y*projection,t.z-n.z*projection});
			auto read=[](const NiVector3& v){return Vector{v.x,v.y,v.z};};
			float sign=CreosoteBend::Dot(CreosoteBend::Cross(read(state.original->normals[i]),read(state.original->normals[i+2*kVertices])),read(state.original->normals[i+kVertices]))<0 ? -1.f : 1.f;
			auto binormal=CreosoteBend::Cross(n,t);
			state.current->normals[i]={n.x,n.y,n.z};
			state.current->normals[i+kVertices]={binormal.x*sign,binormal.y*sign,binormal.z*sign};
			state.current->normals[i+2*kVertices]={t.x,t.y,t.z};
		}
		state.current->SetConsistency(NiGeometryData::eConsistency_Mutable);
		state.current->MarkAsChanged(NiGeometryData::eDirty_Vertices|NiGeometryData::eDirty_Normals);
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

	void Update()
	{
		if (!s_ready || s_busy) return;
		s_busy=true;
		struct Guard { ~Guard(){s_busy=false;if(s_reset)Reset();} } guard;
		auto player=PlayerCharacter::GetSingleton();
		float dt=TimeGlobal::Get()->secondsPassed;
		if (!player || !std::isfinite(dt) || dt<=0) return;
		if (dt>.1f) dt=.1f;
		s_scanWait-=dt; s_logWait-=dt;
		GrassMask::Volume car{};
		UInt32 vehicle=GetPlayerVehicle();
		UInt32 profile=vehicle ? OneBody::ProfileFormForHull(vehicle) : 0;
		const GrassMask::Profile* track=nullptr;
		for (const auto& candidate:kTracks)
			if (candidate.low == VehiclePresentation::BaseLow(BuiltinVehicleLow(profile))) {
				track = &candidate;
				break;
			}
		if (vehicle!=s_vehicle || profile!=s_profile) {
			s_nearest=0; s_nearestDistance=kDiagnosticRange*kDiagnosticRange;
		}
		bool driving=track && GrassShield::FitVolume(vehicle,*track,car);
		NiVector3 delta;
		float speed=0;
		if (driving) {
			NiVector3 origin;
			for (unsigned a=0;a<3;++a) (&origin.x)[a]=(car.worldMinimum[a]+car.worldMaximum[a])*.5f;
			delta={origin.x-s_carOrigin.x,origin.y-s_carOrigin.y,origin.z-s_carOrigin.z};
			float distance=std::sqrt(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
			if (vehicle==s_vehicle && profile==s_profile && distance<256) speed=distance/dt;
			s_carOrigin=origin;
		}
		s_vehicle=driving ? vehicle : 0;
		s_profile=driving ? profile : 0;
		float dx=player->position.x-s_scanOrigin.x,dy=player->position.y-s_scanOrigin.y,dz=player->position.z-s_scanOrigin.z;
		if ((driving || s_recordCount) && (s_scanWait<=0 || dx*dx+dy*dy+dz*dz>512*512)) Scan(player->position);
		unsigned active=0,folding=0,attempts=0;
		UInt32 ids[kCapacity]; State* free[kCapacity]; unsigned used=0,slots=0;
		for (auto& state:s_states) {
			if (state.id) {
				auto ref=Resolve(state.id);
				if (!ref || (std::uintptr_t)ref!=state.identity || ref->GetRefNiNode()!=state.root
					|| Find(ref)!=state.shape || state.shape->geometryData!=state.current) Release(state);
				else {
					float x=ref->position.x-player->position.x,y=ref->position.y-player->position.y,z=ref->position.z-player->position.z;
					if (x*x+y*y+z*z>kDiscoveryRange*kDiscoveryRange) Release(state);
				}
			}
			if (state.id) {
				if (state.amount<1) { state.amount=(std::min)(1.f,state.amount+dt/state.duration); Deform(state); ++folding; }
				ids[used++]=state.id; ++active;
			}
			else free[slots++]=&state;
		}
		std::sort(ids,ids+used);
		unsigned next=0;
		for (unsigned scanned=0;scanned<s_count && attempts<2 && next<slots && !s_reset;++scanned) {
			UInt32 id=s_candidates[s_nextCandidate++%s_count];
			if (std::binary_search(ids,ids+used,id)) continue;
			auto ref=Resolve(id);
			if (!ref) continue;
			float x=ref->position.x-player->position.x,y=ref->position.y-player->position.y,z=ref->position.z-player->position.z;
			if (x*x+y*y+z*z>kDiscoveryRange*kDiscoveryRange) continue;
			auto record=FindRecord(id);
			if (record && record->base!=ref->baseForm->refID) continue;
			const auto& position=ref->GetRefNiNode()->WorldTranslate();
			if (!record) {
				if (!driving || speed<12) continue;
				float x=position.x-s_carOrigin.x,y=position.y-s_carOrigin.y,z=position.z-s_carOrigin.z;
				float distance=x*x+y*y+z*z;
				if (distance<s_nearestDistance) {
					s_nearest=id; s_nearestDistance=distance;
					for (unsigned a=0;a<3;++a) {
						const float* plane=car.inverse[a];
						(&s_nearestLocal.x)[a]=position.x*plane[0]+position.y*plane[1]+position.z*plane[2]+plane[3];
					}
				}
				if (!GrassMask::Contains(car,&position.x)) continue;
			}
			auto shape=Find(ref);
			if (!shape) continue;
			unsigned direction=record ? record->direction : 0;
			if (!record) {
				if (s_recordCount==kRecords) { ++s_full; break; }
				NiTransform inverse; shape->m_transformWorld.GetInverse(inverse);
				NiVector3 local(inverse.rotate.MultiplyVector(_mm_set_ps(0,delta.z,delta.y,delta.x)));
				float angle=std::atan2(local.y,local.x);
				direction=(unsigned)((int)std::floor(angle*(kDirections/6.28318530718f)+.5f)+(int)kDirections)%kDirections;
			}
			++attempts;
			auto& state=*free[next];
			if (!Bind(state,ref,shape)) { ++s_rejected; continue; }
			state.direction=direction;
			state.duration=(std::max)(.1f,(std::min)(.32f,40.f/(std::max)(speed,1.f)));
			state.amount=record ? 1.f : (std::min)(1.f,dt/state.duration);
			if (!record) { Remember({id,ref->baseForm->refID,direction}); ++s_crushed; }
			if (s_successLogs++<8) Log("creosote crush: applied ref %08X base %08X direction %u duration %.2f restored %u",
				id,ref->baseForm->refID,direction,state.duration,record ? 1u : 0u);
			Deform(state); ++next; ++active;
			ids[used++]=id; std::sort(ids,ids+used);
		}
		if (s_logWait<=0) {
			Log("creosote crush: vehicle %08X profile %s speed %.1f nearby %u active %u folding %u remembered %u new %u rejected %u full %u",
				s_vehicle,track ? track->name : "none",speed,s_count,active,folding,s_recordCount,s_crushed,s_rejected,s_full);
			if (s_nearest) Log("creosote crush: closest approach ref %08X track local %.1f/%.1f/%.1f",
				s_nearest,s_nearestLocal.x,s_nearestLocal.y,s_nearestLocal.z);
			s_nearest=0; s_nearestDistance=kDiagnosticRange*kDiagnosticRange;
			s_crushed=s_rejected=s_full=0; s_logWait=5;
		}
	}
	void Reset()
	{
		if (s_busy) { s_reset=true; return; }
		s_busy=true;
		for (auto& state:s_states) if (state.id) Release(state);
		s_count=s_nextCandidate=s_recordCount=s_vehicle=s_profile=0;
		s_failureLogs=s_successLogs=s_full=s_rejected=s_crushed=0;
		s_nearest=0; s_nearestDistance=kDiagnosticRange*kDiagnosticRange;
		s_scanWait=s_logWait=0; s_reset=false; s_busy=false;
	}
}
