#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/netimmerse.h"
#include "drivables/RaceCorridor.h"
#include "drivables/Racing.h"
#include "drivables/FlightBoundary.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "dynamics/RaceCorridor.h"

namespace Drivables::RaceRoad
{
	using namespace RaceCorridor;
	struct Entry {
		Coord coord;
		UInt32 id=0;
		float hold=0;
		bool used=false, owned=false, requested=false, models=false;
	};
	static Entry s_cells[kMaxCells];
	constexpr unsigned kMaxGridOrphans=256, kMaxGridSize=11;
	static UInt32 s_gridOrphans[kMaxGridOrphans]={};
	static UInt32 s_world=0, s_thread=0, s_epoch=0;
	static bool s_installed=false, s_active=false, s_busy=false, s_ending=false, s_ready=false;
	static unsigned s_sceneUpdates=0;
	static float s_timer=0, s_report=0;
	static unsigned s_attached=0, s_released=0, s_detachedHeld=0, s_evictedHeld=0, s_boundaryHeld[3]={};
	constexpr float kBoundaryHeightAllowance=768;
	static RaceCore::Point s_boundaryLow, s_boundaryHigh;
	struct BoundarySample { UInt32 actor, body; unsigned group; RaceCore::Point position; };
	static BoundarySample s_boundarySamples[16];
	static unsigned s_boundarySampleCount=0, s_boundarySamplesRead=0, s_loadedHeld[2]={};
	constexpr UInt32 kDetachCell=0x552BD0, kAttachCell=0x552970;
	constexpr UInt32 kAddBuffer=0x454B90, kInBuffer=0x453490;
	constexpr UInt32 kLoaderSlot=0x11C9618;
	constexpr UInt32 kAssignNiPointer=0x66B0D0;
	constexpr UInt32 kIsDeleted=0x440D80;
	constexpr UInt32 kCellChildNode=0x456FC0;
	//child 2 is the land node. a cell held outside the grid draws its land over the distant
	//land lod, which the engine only clips inside the grid, so the land hides while held
	static void ShowLand(TESObjectCELL* cell, bool show)
	{
		NiAVObject* land=ThisCall<NiAVObject*>(kCellChildNode,cell,2);
		if (!land) return;
		if (show) land->Show(); else land->Hide();
	}
	struct RetainedNode {
		NiRefObject* object=nullptr;
		explicit RetainedNode(NiRefObject* value) { ThisCall<void>(kAssignNiPointer,&object,value); }
		~RetainedNode() { ThisCall<void>(kAssignNiPointer,&object,(NiRefObject*)nullptr); }
		RetainedNode(const RetainedNode&)=delete;
		RetainedNode& operator=(const RetainedNode&)=delete;
	};
	using DetachFn=void(__thiscall*)(TESObjectCELL*,bool);
	using AttachFn=void(__thiscall*)(TESObjectCELL*,NiNode*);
	using UnloadFn=void(__thiscall*)(DataHandler*,TESObjectCELL*);
	using ClearFn=void*(__cdecl*)(void*);
	using DetachGridFn=void(__thiscall*)(TES*,bool,void*);
	using VelocityFn=void(__thiscall*)(bhkRigidBody*,const void*);
	using BufferedFn=bool(__thiscall*)(TES*,TESObjectCELL*);
	static CallDetour s_hooks[8];
	static DetachFn s_detach=nullptr;
	static AttachFn s_attach=nullptr;
	static UnloadFn s_unload=nullptr;
	static ClearFn s_clear[2]={};
	static DetachGridFn s_detachGrid=nullptr;
	static VelocityFn s_velocity=nullptr;
	static BufferedFn s_buffered=nullptr;

	static TESWorldSpace* World()
	{
		TESForm* f=s_world ? LookupForm(s_world) : nullptr;
		return f && f->typeID==kFormType_TESWorldSpace ? (TESWorldSpace*)f : nullptr;
	}
	static TESObjectCELL* Cell(UInt32 id)
	{
		TESForm* f=id ? LookupForm(id) : nullptr;
		if (!f || f->typeID!=kFormType_TESObjectCELL || ThisCall<bool>(kIsDeleted,f)) return nullptr;
		TESObjectCELL* cell=(TESObjectCELL*)f;
		return cell->worldSpace && cell->worldSpace->refID==s_world ? cell : nullptr;
	}
	static bool CurrentWorld()
	{
		TES* tes=TES::GetSingleton();
		return tes && !tes->currentInterior && tes->currentWrldspc
			&& tes->currentWrldspc->refID==s_world && tes->objRoot && tes->gridCellArray;
	}
	static bool InGrid(TESObjectCELL* cell)
	{
		TES* tes=TES::GetSingleton();
		GridCellArray* grid=tes ? tes->gridCellArray : nullptr;
		if (!grid || !cell || !cell->exteriorCoords) return false;
		//the sdk's optimized coordinate lookup assumes particular grid sizes.
		SInt32 x=cell->exteriorCoords->x-grid->worldXY.x+(SInt32)(grid->gridSize/2);
		SInt32 y=cell->exteriorCoords->y-grid->worldXY.y+(SInt32)(grid->gridSize/2);
		if (x<0 || y<0 || (UInt32)x>=grid->gridSize || (UInt32)y>=grid->gridSize) return false;
		TESObjectCELL** slot=ThisCall<TESObjectCELL**>(0x4BA490,grid,x,y);
		return slot && *slot==cell;
	}
	static bool ModelsDone(TESObjectCELL* cell)
	{
		//the sdk's lightcs implementation is not linked; use the native cell methods.
		ThisCall<void>(0x541AC0,cell);
		bool done=cell->queuedRefCount==0 && cell->criticalQueuedRefCount==0;
		ThisCall<void>(0x541AE0,cell);
		return done;
	}
	static Entry* Held(TESObjectCELL* cell)
	{
		if (!s_active || GetCurrentThreadId()!=s_thread || !cell
			|| !cell->worldSpace || cell->worldSpace->refID!=s_world) return nullptr;
		for (auto& e:s_cells) if (e.used && e.id==cell->refID && e.hold>0) return &e;
		return nullptr;
	}
	static bool LoadedAt(const RaceCore::Point& p)
	{
		if (!RaceCore::Finite(p) || p.x<s_boundaryLow.x || p.x>s_boundaryHigh.x
			|| p.y<s_boundaryLow.y || p.y>s_boundaryHigh.y
			|| p.z<s_boundaryLow.z || p.z>s_boundaryHigh.z) return false;
		TESWorldSpace* world=World();
		TESObjectCELL* cell=world ? world->GetCellAtPos(_mm_set_ps(0,p.z,p.y,p.x)) : nullptr;
		return cell && Held(cell) && !ThisCall<bool>(kIsDeleted,cell) && cell->IsAttached()
			&& cell->renderData && cell->renderData->masterNode && !InGrid(cell);
	}
	static void RecordLoadedBoundary(UInt32 actor, UInt32 body, unsigned group, const RaceCore::Point& p)
	{
		++s_loadedHeld[body ? 1 : 0];
		if (s_boundarySampleCount<16) s_boundarySamples[s_boundarySampleCount++]={actor,body,group,p};
	}
	static void LogLoadedBoundaries()
	{
		while (s_boundarySamplesRead<s_boundarySampleCount) {
			const auto& sample=s_boundarySamples[s_boundarySamplesRead++];
			Log("race road: held loaded-area recovery in retained cell actor %08X body %08X group %04X at %.1f/%.1f/%.1f",
				sample.actor,sample.body,sample.group,sample.position.x,sample.position.y,sample.position.z);
		}
	}
	bool KeepLoadedActor(Actor* actor)
	{
		if (!Active() || !CurrentWorld() || !actor || !actor->parentCell
			|| !actor->parentCell->worldSpace || actor->parentCell->worldSpace->refID!=s_world) return false;
		RaceCore::Point p{actor->position.x,actor->position.y,actor->position.z};
		if (!LoadedAt(p)) return false;
		RecordLoadedBoundary(actor->refID,0,0,p);
		BoundaryHeld(0);
		return true;
	}
	bool KeepLoadedBody(bhkRigidBody* body)
	{
		if (!Active() || !CurrentWorld() || !body || !body->refObject) return false;
		bhkWorldM* exterior=bhkWorldM::GetSingleton();
		hkpRigidBody* rigid=(hkpRigidBody*)body->refObject;
		if (!exterior || !exterior->refObject || rigid->pWorld!=exterior->refObject) return false;
		//each ragdoll part must be judged at its own physics position, not its actor's root.
		alignas(16) hkVector4 position;
		body->GetPosition(&position);
		RaceCore::Point p{position.x*kGameUnitsPerHavok,position.y*kGameUnitsPerHavok,position.z*kGameUnitsPerHavok};
		if (!LoadedAt(p)) return false;
		RecordLoadedBoundary(0,(UInt32)rigid,rigid->group,p);
		return true;
	}
	static bool ProtectGrid(TESObjectCELL* cell)
	{
		if (!s_world || GetCurrentThreadId()!=s_thread || !cell || !cell->worldSpace
			|| cell->worldSpace->refID!=s_world || !InGrid(cell)) return false;
		for (UInt32 id:s_gridOrphans) if (id==cell->refID) return true;
		for (UInt32& id:s_gridOrphans) if (!id) { id=cell->refID; return true; }
		return false;
	}
	struct WorldBatch {
		void* world=CdeclCall<void*>(0x451010);
		RetainedNode retained{(NiRefObject*)world};
		WorldBatch() { if (world) ThisCall<void>(0xC66300,world); }
		~WorldBatch() { if (world) ThisCall<void>(0xC6B540,world,false); }
	};
	static void ReturnCell(UInt32 id, bool owned)
	{
		TESObjectCELL* cell=Cell(id);
		if (cell && cell->IsAttached()) ShowLand(cell,true);
		if (!cell || !TES::GetSingleton() || !owned) return;
		if (!InGrid(cell) && (cell->IsAttached() || cell->loadingStage==TESObjectCELL::kState_Attaching)) {
			Log("race road: returning cell %08X (%d,%d) stage %u",id,
				cell->exteriorCoords ? cell->exteriorCoords->x : 0,
				cell->exteriorCoords ? cell->exteriorCoords->y : 0,(unsigned)cell->loadingStage);
			ThisCall<void>(kDetachCell,cell,true);
			++s_released;
		}
		cell=Cell(id);
		TES* tes=TES::GetSingleton();
		//an overflow may have removed this cell from the native buffer while we held it.
		//give it back through the engine before dropping our last ownership record.
		if (cell && tes && cell->loadingStage>=TESObjectCELL::kState_Loaded
			&& !ThisCall<bool>(kInBuffer,tes,cell)) ThisCall<void>(kAddBuffer,tes,cell);
	}
	void End()
	{
		if (!s_world || s_ending || GetCurrentThreadId()!=s_thread) return;
		s_ending=true;
		struct Guard { ~Guard() { s_ending=false; } } guard;
		s_active=s_ready=false;
		++s_epoch;
		LogLoadedBoundaries();
		WorldBatch batch;
		for (auto& e:s_cells) {
			Entry old=e; e={};
			if (old.used) ReturnCell(old.id,old.owned);
		}
		//buffering one cell can evict another. current grid cells stay owned by the grid
		//while this bounded queue returns them to the native buffer.
		for (unsigned pass=0;pass<4;++pass) {
			UInt32 ids[kMaxGridOrphans];
			bool any=false;
			for (unsigned i=0;i<kMaxGridOrphans;++i) { ids[i]=s_gridOrphans[i]; s_gridOrphans[i]=0; any|=ids[i]!=0; }
			if (!any) break;
			for (UInt32 id:ids) if (id) ReturnCell(id,true);
		}
		Log("race road: released corridor; attach %u release %u held detach %u eviction %u boundary %u/%u/%u",
			s_attached,s_released,s_detachedHeld,s_evictedHeld,s_boundaryHeld[0],s_boundaryHeld[1],s_boundaryHeld[2]);
		Log("race road: retained-cell recoveries held actor %u body %u",s_loadedHeld[0],s_loadedHeld[1]);
		for (UInt32 id:s_gridOrphans) if (id) {
			Log("race road: grid buffer return deferred; retaining cleanup ownership");
			return;
		}
		s_world=0;
	}
	static void __fastcall DetachHook(TESObjectCELL* cell, void*, bool arg)
	{
		if (Entry* e=Held(cell)) { e->owned=true; ++s_detachedHeld; return; }
		s_detach(cell,arg);
	}
	static void __fastcall AttachHook(TESObjectCELL* cell, void*, NiNode* root)
	{
		if (Held(cell) && cell->IsAttached()) return;
		s_attach(cell,root);
	}
	static void __fastcall EvictHook(DataHandler* data, void*, TESObjectCELL* cell)
	{
		if (Entry* e=Held(cell)) { e->owned=true; ++s_evictedHeld; return; }
		if (ProtectGrid(cell)) return;
		s_unload(data,cell);
	}
	template<unsigned N> static void* __cdecl ClearHook(void* value)
	{
		End();
		return s_clear[N](value);
	}
	static void __fastcall DetachGridHook(TES* tes, void*, bool detach, void* position)
	{
		if (detach) End();
		s_detachGrid(tes,detach,position);
	}
	static void __fastcall VelocityHook(bhkRigidBody* body, void*, const void* velocity)
	{
		if (LoadedAreaFlightFix::KeepFlightVelocity(body)) return;
		if (Racing::KeepRoadBody(body,Racing::RoadCorrection::VelocityReflection) || KeepLoadedBody(body)) { BoundaryHeld(2); return; }
		s_velocity(body,velocity);
	}
	static bool __fastcall BufferedHook(TES* tes, void*, TESObjectCELL* cell)
	{
		//native preloading must reuse an attached cell held outside its buffer.
		if (GetCurrentThreadId()==s_thread && cell && cell->IsAttached()
			&& (Held(cell) || (s_world && InGrid(cell)))) return true;
		return s_buffered(tes,cell);
	}
	static void UpdateExtraCells(UInt32 epoch)
	{
		UInt32 ids[kMaxCells];
		unsigned count=0;
		for (const auto& e:s_cells) if (e.used && e.id && e.hold>0) ids[count++]=e.id;
		for (unsigned i=0;i<count;++i) {
			TESObjectCELL* cell=Cell(ids[i]);
			if (!cell || !cell->IsAttached() || !cell->renderData || !cell->renderData->masterNode) continue;
			if (InGrid(cell)) { ShowLand(cell,true); continue; }
			ShowLand(cell,false);
			RetainedNode retained(cell->renderData->masterNode);
			//the native grid omits these cells. its transform-only pass publishes havok
			//to moving nodes, references and bounds without advancing physics or controllers.
			ThisCall<void>(0x552840,cell);
			if (epoch!=s_epoch || !s_active || !CurrentWorld()) return;
			++s_sceneUpdates;
		}
	}
	bool InitHooks()
	{
		if (s_installed) return true;
		s_thread=GetCurrentThreadId();
		const UInt32 sites[]={0x4BA6DB,0x4BA98D,0x454FA3,0x453969,0x451325,0x454027,0x6276B3,0x528416};
		const UInt32 hooks[]={(UInt32)DetachHook,(UInt32)AttachHook,(UInt32)EvictHook,
			(UInt32)ClearHook<0>,(UInt32)ClearHook<1>,(UInt32)DetachGridHook,(UInt32)VelocityHook,(UInt32)BufferedHook};
		unsigned installed=0;
		for (;installed<8;++installed) if (!s_hooks[installed].ReplaceCall(sites[installed],hooks[installed])) break;
		if (installed!=8) {
			for (unsigned i=0;i<installed;++i) WriteRelCall(sites[i],s_hooks[i].GetOverwrittenAddr());
			Log("race road: hook installation failed at %u/8; rolled back",installed);
			return false;
		}
		s_detach=(DetachFn)s_hooks[0].GetOverwrittenAddr();
		s_attach=(AttachFn)s_hooks[1].GetOverwrittenAddr();
		s_unload=(UnloadFn)s_hooks[2].GetOverwrittenAddr();
		s_clear[0]=(ClearFn)s_hooks[3].GetOverwrittenAddr(); s_clear[1]=(ClearFn)s_hooks[4].GetOverwrittenAddr();
		s_detachGrid=(DetachGridFn)s_hooks[5].GetOverwrittenAddr(); s_velocity=(VelocityFn)s_hooks[6].GetOverwrittenAddr();
		s_buffered=(BufferedFn)s_hooks[7].GetOverwrittenAddr();
		s_installed=true;
		Log("race road: corridor hooks installed with native transform updates; budget %u cells, up to %u opponents",kMaxCells,RaceCore::kRacers-1);
		return true;
	}
	static bool CenterPhysics(const RaceCore::Track& track)
	{
		bhkWorldM* exterior=bhkWorldM::GetSingleton();
		if (!exterior || !exterior->refObject || !track.count || track.count>RaceCore::kMaxPoints) return false;
		RaceCore::Point low=track.points[0], high=low;
		for (unsigned i=0;i<track.count;++i) {
			const auto& p=track.points[i];
			if (!RaceCore::Finite(p)) return false;
			low.x=(std::min)(low.x,p.x); low.y=(std::min)(low.y,p.y); low.z=(std::min)(low.z,p.z);
			high.x=(std::max)(high.x,p.x); high.y=(std::max)(high.y,p.y); high.z=(std::max)(high.z,p.z);
		}
		NiVector3 center{(low.x+high.x)*.5f,(low.y+high.y)*.5f,0};
		//cover whole cells and their neighbours, not just the racing line.
		low.x=(std::floor(low.x/kCellSize)-1)*kCellSize;
		low.y=(std::floor(low.y/kCellSize)-1)*kCellSize;
		high.x=(std::floor(high.x/kCellSize)+2)*kCellSize;
		high.y=(std::floor(high.y/kCellSize)+2)*kCellSize;
		s_boundaryLow={low.x,low.y,low.z-kBoundaryHeightAllowance};
		s_boundaryHigh={high.x,high.y,high.z+kBoundaryHeightAllowance};
		low.z-=kCellSize; high.z+=kCellSize;
		const float minimum[]={low.x,low.y,low.z}, maximum[]={high.x,high.y,high.z};
		const float origin[]={center.x,center.y,center.z};
		const float half[]={exterior->broadPhaseSize.x,exterior->broadPhaseSize.y,exterior->broadPhaseSize.z};
		const float border[]={exterior->borderSize.x,exterior->borderSize.y,exterior->borderSize.z};
		//bhkWorldM +b0 is the native recenter threshold, despite the sdk field name.
		const float threshold[]={exterior->worldTotalSize.x,exterior->worldTotalSize.y,exterior->worldTotalSize.z};
		for (unsigned axis=0;axis<3;++axis) {
			float reach=(std::max)(origin[axis]-minimum[axis],maximum[axis]-origin[axis])+kCellSize;
			if (!std::isfinite(half[axis]) || !std::isfinite(border[axis]) || !std::isfinite(threshold[axis])
				|| reach>=half[axis]*kGameUnitsPerHavok || reach>=threshold[axis]*kGameUnitsPerHavok
				|| std::fabs(origin[axis])/kGameUnitsPerHavok+half[axis]>=border[axis]) {
				Log("race road: track exceeds physics coverage on axis %u",axis);
				return false;
			}
		}
		UInt32 epoch=s_epoch;
		RetainedNode retained(exterior);
		//the sdk has no world-origin method. native conversion and shift update the broadphase and bhk origin together.
		ThisCall<void>(0xC68750,exterior,&center);
		if (epoch!=s_epoch || exterior!=bhkWorldM::GetSingleton() || !CurrentWorld() || !exterior->refObject) return false;
		hkpWorld* physics=(hkpWorld*)exterior->refObject;
		bool covered=physics->vector310.x*kGameUnitsPerHavok<low.x && physics->vector320.x*kGameUnitsPerHavok>high.x
			&& physics->vector310.y*kGameUnitsPerHavok<low.y && physics->vector320.y*kGameUnitsPerHavok>high.y
			&& physics->vector310.z*kGameUnitsPerHavok<low.z && physics->vector320.z*kGameUnitsPerHavok>high.z;
		Log("race road: physics centered %.0f/%.0f/%.0f bounds %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f covered %u",
			center.x,center.y,center.z,physics->vector310.x*kGameUnitsPerHavok,
			physics->vector310.y*kGameUnitsPerHavok,physics->vector310.z*kGameUnitsPerHavok,
			physics->vector320.x*kGameUnitsPerHavok,physics->vector320.y*kGameUnitsPerHavok,
			physics->vector320.z*kGameUnitsPerHavok,(unsigned)covered);
		return covered;
	}
	bool Begin(UInt32 world, const RaceCore::Track& track)
	{
		if (!s_installed || s_busy || s_ending || GetCurrentThreadId()!=s_thread) return false;
		End();
		if (s_world) return false;
		s_busy=true;
		struct Guard { ~Guard() { s_busy=false; } } guard;
		s_world=world;
		if (!World() || !CurrentWorld()) { s_world=0; return false; }
		TES* tes=TES::GetSingleton();
		unsigned grid=tes->gridCellArray->gridSize;
		unsigned buffer=ThisCall<UInt32>(0x453980,tes);
		if (!grid || grid>kMaxGridSize || buffer<grid*grid) {
			Log("race road: unsupported grid/buffer size %u/%u",grid,buffer);
			s_world=0; return false;
		}
		if (!CenterPhysics(track)) { s_world=0; return false; }
		s_attached=s_released=s_detachedHeld=s_evictedHeld=0;
		for (unsigned& n:s_boundaryHeld) n=0;
		for (unsigned& n:s_loadedHeld) n=0;
		s_boundarySampleCount=s_boundarySamplesRead=0;
		s_sceneUpdates=0;
		s_timer=s_report=0; s_ready=false; s_active=true;
		Log("race road: corridor started in world %08X",world);
		return true;
	}
	bool Active() { return GetCurrentThreadId()==s_thread && s_active; }
	bool Ready() { return s_active && s_ready; }
	void BoundaryHeld(unsigned kind) { if (kind<3) ++s_boundaryHeld[kind]; }
	void Update(const RaceCore::Track& track, float distance, float topSpeed, float dt)
	{
		Focus focus{distance,topSpeed};
		Update(track,&focus,1,dt);
	}
	void Update(const RaceCore::Track& track, const Focus* focus, unsigned count, float dt)
	{
		if (!s_active || s_busy || GetCurrentThreadId()!=s_thread) return;
		if (!focus || !count || count>RaceCore::kRacers) { End(); return; }
		if (!CurrentWorld()) { End(); return; }
		s_busy=true;
		struct Guard { ~Guard() { s_busy=false; } } guard;
		UInt32 epoch=s_epoch;
		LogLoadedBoundaries();
		UpdateExtraCells(epoch);
		if (epoch!=s_epoch || !s_active) return;
		s_timer-=dt; s_report+=dt;
		if (s_timer>0) return;
		s_timer=kRefresh;
		Plan plan;
		for (unsigned i=0;i<count;++i) {
			Plan part=Build(track,focus[i].distance,focus[i].topSpeed);
			plan.full|=part.full;
			for (unsigned j=0;j<part.count;++j) plan.Add(part.cells[j]);
		}
		if (plan.full) { Log("race road: corridor exceeds cell budget; ending experiment"); End(); return; }
		for (auto& e:s_cells) if (e.used) { e.hold-=kRefresh; e.requested=false; }
		for (unsigned i=0;i<plan.count;++i) {
			Entry* found=nullptr;
			for (auto& e:s_cells) if (e.used && e.coord==plan.cells[i]) { found=&e; break; }
			if (!found) for (auto& e:s_cells) if (!e.used) { found=&e; e.used=true; e.coord=plan.cells[i]; break; }
			if (!found) { Log("race road: retention budget exhausted; ending experiment"); End(); return; }
			found->hold=kReleaseDelay; found->requested=true;
		}
		void* loader=*(void**)kLoaderSlot;
		if (!loader) { End(); return; }
		//this only postprocesses finished work; it does not wait on the shared queue.
		ThisCall<void>(0x528110,loader);
		if (epoch!=s_epoch || !s_active) return;
		unsigned queued=0, attached=0, waiting=0, held=0;
		const unsigned loadBudget=(std::max)(2u,count/2+1);
		const unsigned attachBudget=(std::max)(2u,(count+1)/3);
		WorldBatch batch;
		for (UInt32& id:s_gridOrphans) if (id) {
			TESObjectCELL* cell=Cell(id);
			if (!cell) { id=0; continue; }
			if (InGrid(cell)) continue;
			UInt32 old=id; id=0;
			if (Entry* e=Held(cell)) e->owned=true;
			else ReturnCell(old,true);
			if (epoch!=s_epoch || !s_active) return;
		}
		for (auto& e:s_cells) {
			if (!e.used) continue;
			if (e.hold<=0) {
				Entry old=e; e={}; ReturnCell(old.id,old.owned);
				if (epoch!=s_epoch || !s_active) return;
				continue;
			}
			++held;
			TESWorldSpace* world=World();
			if (!world) { End(); return; }
			TESObjectCELL* cell=world->GetCellAtPos(_mm_set_ps(0,0,(e.coord.y+.5f)*kCellSize,(e.coord.x+.5f)*kCellSize));
			if (cell) e.id=cell->refID;
			if (cell && cell->IsAttached()) continue;
			if (e.requested) ++waiting;
			if (ThisCall<bool>(0x528080,loader,e.coord.x,e.coord.y)) continue;
			if (!cell || cell->loadingStage<TESObjectCELL::kState_Loaded || !cell->renderData || !cell->renderData->masterNode) {
				if (queued<loadBudget) {
					ThisCall<void>(0x5283C0,loader,world,e.coord.x,e.coord.y);
					if (epoch!=s_epoch || !s_active) return;
					++queued; e.models=false;
				}
				continue;
			}
			if (cell->loadingStage!=TESObjectCELL::kState_Loaded) continue;
			if (!e.models) {
				if (queued>=loadBudget) continue;
				ThisCall<void>(0x5571A0,cell,false);
				if (epoch!=s_epoch || !s_active) return;
				++queued; e.models=true;
				continue;
			}
			if (!ModelsDone(cell) || attached>=attachBudget) continue;
			e.owned=true;
			ThisCall<void>(kAttachCell,cell,TES::GetSingleton()->objRoot);
			if (epoch!=s_epoch || !s_active) return;
			cell=Cell(e.id);
			if (!cell || cell->loadingStage!=TESObjectCELL::kState_Attaching) continue;
			ThisCall<void>(0x54BCF0,cell,false);
			if (epoch!=s_epoch || !s_active) return;
			cell=Cell(e.id);
			if (cell && cell->IsAttached()) {
				NiNode* root=cell->renderData ? cell->renderData->masterNode : nullptr;
				if (root) {
					RetainedNode retained(root);
					ThisCall<void>(0xA5A040,root);
					NiUpdateData update;
					ThisCall<void>(0xA59C60,root,&update);
				}
				if (epoch!=s_epoch || !s_active) return;
				cell=Cell(e.id);
				if (!cell || !cell->IsAttached()) continue;
				ThisCall<void>(0x5573E0,cell);
				if (epoch!=s_epoch || !s_active) return;
				++attached; ++s_attached;
				Log("race road: attached cell %08X (%d,%d) outside grid %u",e.id,e.coord.x,e.coord.y,!InGrid(cell));
			}
		}
		s_ready=waiting==0;
		//a five second dump never lands inside a stall, keep the shakedown at one hertz
		if (s_report>=1) {
			s_report=0;
			Log("race road: cells %u wanted %u waiting %u attach %u release %u held %u/%u boundary %u/%u/%u scene %u route %.0f",
				held,plan.count,waiting,s_attached,s_released,s_detachedHeld,s_evictedHeld,
				s_boundaryHeld[0],s_boundaryHeld[1],s_boundaryHeld[2],s_sceneUpdates,focus[0].distance);
			Racing::LogPhysics();
		}
	}
}
