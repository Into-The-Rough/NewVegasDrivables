#include "drivables/FoliageClip.h"
#include "drivables/FoliageClipLayout.h"
#include "drivables/FoliageClipDevice.h"
#include "drivables/GrassShield.h"
#include "dynamics/FoliageCabin.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "nvse/nvse/SafeWrite.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <cmath>

namespace Drivables::FoliageClip
{
	constexpr unsigned kPlants=64, kLevels=8, kShapes=2*kLevels+1, kCandidates=512;
	constexpr float kRange=3400;
	constexpr UInt32 kWasteland=0x0001C487;
	struct Profile { UInt32 base; const char* names[2]; };
	static const Profile s_profiles[]={
		{0x000EC8D2,{"DrvCreosoteLg",nullptr}},
		{0x000EC8D3,{"DrvCreosoteSm",nullptr}},
		{0x0011650C,{"DrvSagebrush0","DrvSagebrush1"}},
		{kWasteland,{nullptr,nullptr}},
	};
	struct Draw {
		UInt32 shape=0, data=0;
		FoliageClipMask::Box box;
	};
	struct Frame {
		Draw draws[kPlants*kShapes];
		NiGeometry* retained[kPlants*kShapes]{};
		NiNode* roots[kPlants]{};
		unsigned count=0, plants=0, trees=0;
	};
	static Frame s_frames[2];
	static unsigned s_current=0;
	static std::mutex s_mutex;
	static std::atomic_uint s_published{0}, s_generation{1};
	static RenderFn s_render[4]{};
	static thread_local NiGeometry* s_rendering=nullptr;
	static bool s_installed=false, s_busy=false, s_reset=false;
	static UInt32 s_candidates[kCandidates];
	static unsigned s_count=0;
	static float s_scanWait=0, s_logWait=0;
	static NiVector3 s_scanOrigin;

	static const Profile* ProfileFor(UInt32 id)
	{
		for (const auto& profile:s_profiles) if (profile.base==id) return &profile;
		return nullptr;
	}
	static void ReleaseFrame(Frame& frame)
	{
		//only main-thread buffers own scene references; the published buffer is released after swapping
		for (auto& shape:frame.retained) NiReplaceObject(&shape,nullptr);
		for (auto& root:frame.roots) NiReplaceObject(&root,nullptr);
		frame.count=frame.plants=frame.trees=0;
	}
	struct Invocation {
		RenderFn original;
		NiDX9Renderer* renderer;
		NiGeometry* shape;
		NiGeometryData* data;
		unsigned generation;
	};
	static bool DrawOriginal(void* pointer)
	{
		auto& call=*(Invocation*)pointer;
		if (s_generation.load()!=call.generation || call.shape->geometryData!=call.data) return false;
		call.original(call.renderer,call.shape);
		return true;
	}
	template<unsigned Site> static void __fastcall RenderHook(NiDX9Renderer* renderer,void*,NiGeometry* shape)
	{
		auto original=s_render[Site];
		if (!shape) { original(renderer,shape); return; }
		Invocation call{original,renderer,shape,shape->geometryData,s_generation.load()};
		if (s_rendering) {
			if (shape==s_rendering) DrawOriginal(&call);
			else DeviceApi::Unclipped(DrawOriginal,&call);
			return;
		}
		Draw draw;
		if (s_published.load()) {
			std::lock_guard<std::mutex> lock(s_mutex);
			const auto& frame=s_frames[s_current];
			auto end=frame.draws+s_published.load();
			auto found=std::lower_bound(frame.draws,end,(UInt32)shape,[](const Draw& item,UInt32 key){return item.shape<key;});
			if (found!=end && found->shape==(UInt32)shape && found->data==(UInt32)call.data) draw=*found;
		}
		if (!draw.shape) { original(renderer,shape); return; }
		NiGeometry* retained=nullptr;
		NiReplaceObject(&retained,shape);
		s_rendering=shape;
		const auto origin=(NiVector3*(__cdecl*)())0x4ED180;
		if (!DeviceApi::Render(((RendererView*)renderer)->viewProjection,(float*)origin(),draw.box,DrawOriginal,&call))
			DrawOriginal(&call);
		s_rendering=nullptr;
		NiReplaceObject(&retained,nullptr);
	}
	bool Init()
	{
		if (s_installed) return true;
		if (GetModuleHandleA("NewVegasReloaded.dll") || GetModuleHandleA("VegasShaders.dll")
			|| GetModuleHandleA("nvr.dll") || GetModuleHandleA("TESReloaded.dll")
			|| GetModuleHandleA("Shadows.dll") || GetModuleHandleA("ShadowsNVSE.dll")) {
			Log("foliageclip: custom renderer detected, overlap trial disabled"); return false;
		}
		if (!DeviceApi::Init()) return false;
		auto table=(RendererVtable*)kVtbl_NiDX9Renderer;
		const UInt32 hooks[]={(UInt32)RenderHook<0>,(UInt32)RenderHook<1>,(UInt32)RenderHook<2>,(UInt32)RenderHook<3>};
		for (unsigned i=0;i<4;++i) s_render[i]=table->render[i];
		for (unsigned i=0;i<4;++i) SafeWrite32((UInt32)&table->render[i],hooks[i]);
		s_installed=true;
		Log("foliageclip: old rusty cabin trial ready, floor %.1f roof %.1f, tapered sides; creosote/sagebrush/wasteland, capacity %u",
			FoliageCabin::kOldRusty.minimum[2],FoliageCabin::kOldRusty.maximum[2],kPlants);
		return true;
	}
	static void Collect(TESObjectCELL* cell,const NiVector3& observer)
	{
		if (!cell || !cell->IsAttached()) return;
		//the sdk lock helper needs unlinked LightCS code; native wrappers use the same cell lock
		ThisCall<void>(0x541AC0,cell);
		for (auto it=cell->objectList.Begin();(bool)it;++it) {
			auto ref=*it;
			if (!ref || !ref->baseForm || !ProfileFor(ref->baseForm->refID)) continue;
			float x=ref->position.x-observer.x,y=ref->position.y-observer.y,z=ref->position.z-observer.z;
			if (x*x+y*y+z*z>kRange*kRange) continue;
			if (s_count==kCandidates) break;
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
			if (grid->gridCells && grid->gridSize && grid->gridSize<=15) for (auto it=grid->Begin();(bool)it;++it) {
				auto cell=*it;
				if (!cell || !cell->exteriorCoords) continue;
				float x=std::fabs((cell->exteriorCoords->x+.5f)*4096-observer.x)-2048;
				float y=std::fabs((cell->exteriorCoords->y+.5f)*4096-observer.y)-2048;
				if (x<=kRange && y<=kRange) Collect(cell,observer);
			}
		}
		s_scanOrigin=observer; s_scanWait=.25f;
	}
	static int Nearest(const NiBound* bound,const GrassMask::Volume* cars,unsigned count)
	{
		if (!bound) return -1;
		int result=-1; float distance=0;
		for (unsigned i=0;i<count;++i) {
			if (!FoliageClipMask::Intersects(cars[i],(const float*)&bound->center,bound->radius)) continue;
			float next=0;
			for (unsigned a=0;a<3;++a) {
				float d=((const float*)&bound->center)[a]-(cars[i].worldMinimum[a]+cars[i].worldMaximum[a])*.5f;
				next+=d*d;
			}
			if (result<0 || next<distance) { result=(int)i; distance=next; }
		}
		return result;
	}
	static void Add(Frame& frame,NiGeometry* shape,const GrassMask::Volume* cars,unsigned count)
	{
		if (!shape || !shape->geometryData || shape->skinInstance || frame.count==kPlants*kShapes) return;
		int car=Nearest(shape->m_kWorldBound,cars,count);
		if (car<0) return;
		auto& draw=frame.draws[frame.count];
		draw={(UInt32)shape,(UInt32)shape->geometryData,FoliageCabin::MakeBox(cars[car])};
		NiReplaceObject(&frame.retained[frame.count],shape);
		++frame.count;
	}
	static void Gather(Frame& frame,TESObjectREFR* ref,const Profile& profile,const GrassMask::Volume* cars,unsigned count)
	{
		auto root=ref->GetRefNiNode();
		if (!root || Nearest(root->m_kWorldBound,cars,count)<0) return;
		unsigned before=frame.count;
		if (profile.base==kWasteland) {
			if (*(UInt32*)root!=kVtbl_BSTreeNode) return;
			auto tree=(BSTreeNode*)root;
			for (unsigned i=0;i<kLevels;++i) {
				Add(frame,tree->GetBranchLevel((UInt16)i),cars,count);
				Add(frame,tree->GetLeafLevel((UInt16)i),cars,count);
			}
			auto billboard=tree->GetBillboard();
			if (billboard) Add(frame,billboard->GetTriBasedGeom(),cars,count);
		}
		else for (const auto name:profile.names) if (name) {
			NiFixedString key=NiFixedString::Intern(name);
			auto object=root->GetObjectByName(&key);
			if (object) Add(frame,object->GetTriBasedGeom(),cars,count);
		}
		if (frame.count!=before) {
			NiReplaceObject(&frame.roots[frame.plants++],root);
			if (profile.base==kWasteland) ++frame.trees;
		}
	}
	void Update()
	{
		if (!s_installed || s_busy) return;
		s_busy=true;
		struct Guard { ~Guard(){s_busy=false;if(s_reset)Reset();} } guard;
		unsigned generation=s_generation.load();
		auto& frame=s_frames[s_current^1];
		auto player=PlayerCharacter::GetSingleton();
		float dt=TimeGlobal::Get()->secondsPassed;
		if (!std::isfinite(dt) || dt<0) dt=0;
		if (dt>.1f) dt=.1f;
		s_scanWait-=dt; s_logWait-=dt;
		GrassMask::Volume cars[GrassMask::kCapacity];
		unsigned count=player ? GrassShield::CopyFittedVolumes(FoliageCabin::kOldRusty,cars,_countof(cars)) : 0;
		if (count) {
			float x=player->position.x-s_scanOrigin.x,y=player->position.y-s_scanOrigin.y,z=player->position.z-s_scanOrigin.z;
			if (s_scanWait<=0 || x*x+y*y+z*z>512*512) Scan(player->position);
			for (unsigned i=0;i<s_count && frame.plants<kPlants;++i) {
				auto form=LookupForm(s_candidates[i]);
				if (!form || !form->GetIsReference()) continue;
				auto ref=(TESObjectREFR*)form;
				if (!ref->baseForm || ref->IsDeleted() || ref->GetDisabled()) continue;
				auto profile=ProfileFor(ref->baseForm->refID);
				if (profile) Gather(frame,ref,*profile,cars,count);
			}
		}
		std::sort(frame.draws,frame.draws+frame.count,[](const Draw& a,const Draw& b){return a.shape<b.shape;});
		if (s_generation.load()==generation) {
			std::lock_guard<std::mutex> lock(s_mutex);
			s_current^=1;
			s_published=frame.count;
		}
		else { ReleaseFrame(frame); return; }
		ReleaseFrame(s_frames[s_current^1]);
		if (s_logWait<=0) {
			unsigned draws,skipped,failures; DeviceApi::ReadCounters(draws,skipped,failures);
			Log("foliageclip: old rusty cabins %u nearby %u shrubs %u wasteland %u shapes %u trimmed draws %u skipped %u failures %u",
				count,s_count,frame.plants,frame.trees,frame.count,draws,skipped,failures);
			s_logWait=5;
		}
	}
	void Reset()
	{
		++s_generation;
		{ std::lock_guard<std::mutex> lock(s_mutex); s_published=0; }
		if (s_busy) { s_reset=true; return; }
		s_busy=true;
		ReleaseFrame(s_frames[0]); ReleaseFrame(s_frames[1]);
		s_count=0; s_scanWait=s_logWait=0; s_reset=false; s_busy=false;
	}
}
