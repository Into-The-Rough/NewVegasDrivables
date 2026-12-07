#include "drivables/TreeBend.h"
#include "drivables/TreeBendLayout.h"
#include "drivables/Log.h"
#include "drivables/TreeBendDevice.h"
#include "nvse/nvse/SafeWrite.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <cmath>
#include <cstring>

namespace Drivables::TreeBend
{
	constexpr unsigned kCapacity=64, kLevels=8, kShapes=2*kLevels;
	constexpr UInt8 kFullDetailAlpha=84, kInvisibleAlpha=255;
	constexpr UInt32 kFactorySites[]={0xBD3B00,0xBD3BEA,0xBB1590};
	constexpr unsigned kBranchShader=4, kLeafShader=6;
	struct Shape {
		NiTriBasedGeom* object=nullptr;
		NiGeometryData* data=nullptr;
		NiBound* bound=nullptr;
		NiBound envelope{0,0,0,0};
		NiBound originalBound{0,0,0,0};
		float transform[sizeof(NiTransform)/sizeof(float)]{};
	};
	struct Plant {
		BSTreeNode* root=nullptr;
		NiRefObject* model=nullptr;
		Shape shapes[kShapes];
		unsigned branches=0, leaves=0;
		float radius=0, constants[4]{};
	};
	struct Draw {
		UInt32 shape=0, data=0;
		float constants[4]{};
	};
	struct Detail {
		UInt32 root=0, model=0;
		unsigned branches=0, leaves=0;
	};
	struct Frame {
		Draw draws[kCapacity*kShapes];
		Detail details[kCapacity];
		unsigned count=0, plants=0;
	};
	static Plant s_plants[kCapacity];
	static Frame s_frame;
	static std::mutex s_mutex;
	static std::mutex s_shaderMutex;
	static std::atomic_bool s_healthy{false};
	static std::atomic_uint s_draws{0}, s_lods{0};
	static std::atomic_bool s_uploadFailed{false};
	static bool s_installed=false;
	static CallDetour s_factory[3];
	static SetupFn s_setup[2]{};
	static LodFn s_lod=nullptr;
	static std::atomic_uint s_patched{0};
	using CreateFn=void*(__stdcall*)(const char*,void*,const char*,const char*);
	static void Swap(VertexShaderView* shader, void* replacement)
	{
		if (!replacement) return;
		auto old=(void*)shader->handle;
		shader->handle=replacement;
		DeviceApi::ReleaseShader(old); ++s_patched;
	}
	static void* Create(unsigned site, const char* path, void* macros, const char* version, const char* name)
	{
		auto shader=(VertexShaderView*)((CreateFn)s_factory[site].GetOverwrittenAddr())(path,macros,version,name);
		if (s_healthy) {
			std::lock_guard<std::mutex> lock(s_shaderMutex);
			if (!s_healthy) return shader;
			void* replacement=nullptr;
			if (DeviceApi::Replacement(shader ? shader->handle : nullptr,site==2,replacement)) Swap(shader,replacement);
			else {
				s_healthy=false;
				Log("treebend: shader reload rejected (%s), response disabled",name ? name : "unknown");
			}
		}
		return shader;
	}
	template<unsigned Site> static void* __stdcall CreateHook(const char* path,void* macros,const char* version,const char* name)
	{
		return Create(Site,path,macros,version,name);
	}
	static void Upload(NiGeometry* shape)
	{
		float values[4]{};
		if (shape && s_healthy) {
			std::lock_guard<std::mutex> lock(s_mutex);
			auto end=s_frame.draws+s_frame.count;
			auto found=std::lower_bound(s_frame.draws,end,(UInt32)shape,[](const Draw& d,UInt32 key){return d.shape<key;});
			if (found!=end && found->shape==(UInt32)shape && found->data==(UInt32)shape->geometryData) {
				std::memcpy(values,found->constants,sizeof(values)); ++s_draws;
			}
		}
		//every tree draw writes this, including other bases and later lighting passes
		if (!DeviceApi::Upload(values)) { s_healthy=false; s_uploadFailed=true; }
	}
	template<unsigned Kind> static UInt32 __fastcall SetupHook(void* self,void*,NiGeometry* geometry,const void* skin,const void* partition,
		void* rendererData,const void* properties,const void* effects,const NiTransform* world,const NiBound* bound)
	{
		auto result=s_setup[Kind](self,geometry,skin,partition,rendererData,properties,effects,world,bound);
		Upload(geometry);
		return result;
	}
	static void DetailMesh(BSTreeNode* root, unsigned branches, unsigned leaves)
	{
		root->SetVisibilityForBillboards(false);
		root->SetVisibilityForBranches(branches!=0);
		root->SetVisibilityForLeaves(leaves!=0);
		for (unsigned i=0;i<branches;++i) root->SetVisibilityOnBranch((UInt16)i,i ? kInvisibleAlpha : kFullDetailAlpha);
		for (unsigned i=0;i<leaves;++i) root->SetVisibilityOnLeaf((UInt16)i,i ? kInvisibleAlpha : kFullDetailAlpha);
	}
	static UInt32 __fastcall LodHook(void* model,void*,BSTreeNode* root)
	{
		auto result=s_lod(model,root);
		Detail detail;
		if (root && s_healthy) {
			std::lock_guard<std::mutex> lock(s_mutex);
			auto end=s_frame.details+s_frame.plants;
			auto found=std::lower_bound(s_frame.details,end,(UInt32)root,[](const Detail& d,UInt32 key){return d.root<key;});
			if (found!=end && found->root==(UInt32)root && found->model==(UInt32)model) detail=*found;
		}
		if (detail.root) { DetailMesh(root,detail.branches,detail.leaves); ++s_lods; }
		return result;
	}
	bool Init()
	{
		if (s_installed) return s_healthy;
		if (GetModuleHandleA("NewVegasReloaded.dll") || GetModuleHandleA("VegasShaders.dll")
			|| GetModuleHandleA("nvr.dll") || GetModuleHandleA("TESReloaded.dll")
			|| GetModuleHandleA("Shadows.dll") || GetModuleHandleA("ShadowsNVSE.dll")) {
			Log("treebend: custom tree renderer detected, trial disabled"); return false;
		}
		if (!DeviceApi::Init()) { Log("treebend: renderer unavailable"); return false; }
		//native shader manager creates missing objects before the transactional replacement
		auto getShader=(void*(__cdecl*)(unsigned))0xB55560;
		auto branch=(BranchShader*)getShader(kBranchShader);
		auto leaf=(LeafShader*)getShader(kLeafShader);
		if (!branch || !leaf) { Log("treebend: native shader set unavailable"); return false; }
		VertexShaderView* slots[34]; void* replacements[34]{};
		for (unsigned i=0;i<34;++i) slots[i]=i<30 ? branch->shaders[i] : leaf->shaders[i-30];
		bool ok=true;
		for (unsigned i=0;i<34 && ok;++i) {
			//some native slots alias the same shader object
			bool duplicate=false;
			for (unsigned j=0;j<i;++j) if (slots[j]==slots[i]) duplicate=true;
			if (!duplicate) {
				ok=DeviceApi::Replacement(slots[i] ? slots[i]->handle : nullptr,i>=30,replacements[i]);
				if (!ok) Log("treebend: live %s shader %u rejected",i>=30 ? "leaf" : "branch",i>=30 ? i-30 : i);
			}
		}
		const UInt32 hooks[]={(UInt32)CreateHook<0>,(UInt32)CreateHook<1>,(UInt32)CreateHook<2>};
		unsigned installed=0;
		for (;ok && installed<3;++installed) if (!s_factory[installed].ReplaceCall(kFactorySites[installed],hooks[installed])) { ok=false; break; }
		if (!ok) {
			while (installed) { --installed; WriteRelCall(kFactorySites[installed],s_factory[installed].GetOverwrittenAddr()); }
			for (auto replacement : replacements) DeviceApi::ReleaseShader(replacement);
			Log("treebend: shader set or factory hook rejected transactionally, disabled"); return false;
		}
		auto branchTable=(ShaderVtable*)kVtbl_SpeedTreeBranchShader;
		auto leafTable=(ShaderVtable*)kVtbl_SpeedTreeLeafShader;
		auto modelTable=(ModelVtable*)kVtbl_BSTreeModel;
		s_setup[0]=branchTable->setup; s_setup[1]=leafTable->setup; s_lod=modelTable->update;
		SafeWrite32((UInt32)&branchTable->setup,(UInt32)SetupHook<0>);
		SafeWrite32((UInt32)&leafTable->setup,(UInt32)SetupHook<1>);
		SafeWrite32((UInt32)&modelTable->update,(UInt32)LodHook);
		for (unsigned i=0;i<34;++i) Swap(slots[i],replacements[i]);
		s_installed=true; s_healthy=true;
		Log("treebend: WastelandShrub %08X ready, %u shaders, capacity %u",kWastelandShrub,s_patched.load(),kCapacity);
		return true;
	}
	bool Ready() { return s_installed && s_healthy; }
	static bool SameBound(const NiBound& a, const NiBound& b)
	{
		return a.radius==b.radius && a.center.x==b.center.x && a.center.y==b.center.y && a.center.z==b.center.z;
	}
	static bool OwnsBound(const Shape& shape)
	{
		return shape.object && shape.object->m_kWorldBound==shape.bound && shape.bound
			&& (shape.object->m_flags & NiAVObject::kNiFlag_FixedBound) && SameBound(*shape.bound,shape.envelope);
	}
	static bool Owned(const Shape& shape)
	{
		return OwnsBound(shape) && shape.object->geometryData==shape.data
			&& !std::memcmp(&shape.object->m_transformWorld,shape.transform,sizeof(NiTransform));
	}
	bool Valid(Plant* plant, NiNode* root)
	{
		if (!plant || !Ready() || root!=plant->root || plant->root->GetModel()!=plant->model) return false;
		for (unsigned i=0;i<plant->branches+plant->leaves;++i) {
			auto object=i<plant->branches ? plant->root->GetBranchLevel((UInt16)i) : plant->root->GetLeafLevel((UInt16)(i-plant->branches));
			if (object!=plant->shapes[i].object || !Owned(plant->shapes[i])) return false;
		}
		return true;
	}
	void Clear()
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		s_frame.count=s_frame.plants=0;
	}
	void Release(Plant* plant)
	{
		if (!plant) return;
		//unpublish before releasing scene references, including shapes removed by another mod
		Clear();
		for (auto& shape : plant->shapes) {
			if (OwnsBound(shape)) {
				shape.object->SetFixedBound(false);
				if (shape.object->geometryData) {
					//native UpdateWorldBound always rebuilds a zero-radius bound, including static shapes
					shape.bound->radius=0;
					shape.object->UpdateWorldBound();
				}
				else *shape.bound=shape.originalBound;
			}
			if (shape.object && shape.object->m_parent) shape.object->m_parent->UpdateUpwardPass();
			NiReplaceObject(&shape.object,nullptr);
		}
		if (plant->root) {
			if (plant->root->GetModel()==plant->model) {
				auto table=*(ModelVtable**)plant->model;
				table->update(plant->model,plant->root);
			}
			plant->root->UpdateUpwardPass();
		}
		NiReplaceObject(&plant->root,nullptr);
		*plant={};
	}
	Plant* Bind(NiNode* node)
	{
		if (!Ready() || !node || *(UInt32*)node!=kVtbl_BSTreeNode || !node->m_kWorldBound
			|| (node->m_flags & (NiAVObject::kNiFlag_Hidden|NiAVObject::kNiFlag_FixedBound))) return nullptr;
		auto root=(BSTreeNode*)node;
		if (!root->GetModel() || !root->GetBranchNode() || !root->GetLeafNode() || !root->GetBillboardNode()) return nullptr;
		Plant* plant=nullptr;
		for (auto& entry : s_plants) if (!entry.root) { plant=&entry; break; }
		if (!plant) return nullptr;
		NiTriBasedGeom* objects[kShapes]{};
		unsigned count=0, branches=0, leaves=0;
		for (unsigned kind=0;kind<2;++kind) {
			for (unsigned i=0;i<=kLevels;++i) {
				auto shape=kind ? root->GetLeafLevel((UInt16)i) : root->GetBranchLevel((UInt16)i);
				if (!shape) break;
				if (i==kLevels || !shape->geometryData || !shape->m_kWorldBound || shape->skinInstance || shape->m_controller
					|| (shape->m_flags & NiAVObject::kNiFlag_FixedBound)) return nullptr;
				//the shader positions use the tree's model space; reject replacement art with another transform
				const auto& a=shape->m_transformWorld;
				const auto& b=root->m_transformWorld;
				if (!(a.rotate==b.rotate) || a.scale!=b.scale || a.translate.x!=b.translate.x
					|| a.translate.y!=b.translate.y || a.translate.z!=b.translate.z) return nullptr;
				objects[count++]=shape;
				if (kind) ++leaves; else ++branches;
			}
		}
		if (!count) return nullptr;
		const auto& bound=*root->m_kWorldBound;
		const auto& origin=root->m_transformWorld.translate;
		float scale=root->m_transformWorld.scale;
		float x=bound.center.x-origin.x, y=bound.center.y-origin.y, z=bound.center.z-origin.z;
		float extent=bound.radius+std::sqrt(x*x+y*y+z*z);
		if (!std::isfinite(extent) || extent<=0 || extent>2000 || !std::isfinite(scale) || scale<.01f || scale>10) return nullptr;
		NiReplaceObject(&plant->root,root);
		plant->model=root->GetModel(); plant->branches=branches; plant->leaves=leaves;
		plant->radius=bound.radius*.8f/scale;
		for (unsigned i=0;i<count;++i) {
			auto& shape=plant->shapes[i];
			NiReplaceObject(&shape.object,objects[i]);
			shape.data=objects[i]->geometryData; shape.bound=objects[i]->m_kWorldBound;
			shape.originalBound=*shape.bound;
			//the sdk NiTransform assignment omits scale; capture the whole pose for change detection
			std::memcpy(shape.transform,&objects[i]->m_transformWorld,sizeof(shape.transform));
			shape.envelope.center=origin; shape.envelope.radius=extent*3;
			objects[i]->SetFixedBound(true); *shape.bound=shape.envelope;
		}
		root->GetBranchNode()->UpdateUpwardPass(); root->GetLeafNode()->UpdateUpwardPass();
		return plant;
	}
	float Radius(const Plant* plant) { return plant ? plant->radius : 0; }
	void ReadCounters(unsigned& draws, unsigned& lods)
	{
		draws=s_draws.exchange(0); lods=s_lods.exchange(0);
		if (s_uploadFailed.exchange(false)) Log("treebend: constant upload failed, trial disabled until restart");
	}
	void SetBend(Plant* plant, float amount, CreosoteBend::Vector direction)
	{
		if (!plant) return;
		plant->constants[0]=amount; plant->constants[1]=direction.x; plant->constants[2]=direction.y;
	}
	void Publish()
	{
		Frame frame;
		if (Ready()) for (const auto& plant : s_plants) if (plant.root) {
			for (const auto& shape : plant.shapes) if (shape.object) {
				auto& draw=frame.draws[frame.count++];
				draw.shape=(UInt32)shape.object; draw.data=(UInt32)shape.data;
				std::memcpy(draw.constants,plant.constants,sizeof(draw.constants));
			}
			frame.details[frame.plants++]={(UInt32)plant.root,(UInt32)plant.model,plant.branches,plant.leaves};
		}
		std::sort(frame.draws,frame.draws+frame.count,[](const Draw& a,const Draw& b){return a.shape<b.shape;});
		std::sort(frame.details,frame.details+frame.plants,[](const Detail& a,const Detail& b){return a.root<b.root;});
		std::lock_guard<std::mutex> lock(s_mutex);
		s_frame=frame;
	}
}
