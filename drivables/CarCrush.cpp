#include "internal/prefix.h"
#include "drivables/CarCrush.h"
#include "drivables/CarCrushPreparation.h"
#include "src/BuildMode.h"
#include "drivables/CarCrushContact.h"
#include "drivables/CarCrushCollision.h"
#include "drivables/CarCrushCollisionMesh.h"
#include "drivables/SceneApi.h"
#include "drivables/RideApi.h"
#include "drivables/OneBody.h"
#include "drivables/BodyDeformation.h"
#include "drivables/GlassDamageRuntime.h"
#include "drivables/VehicleGlass.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/CarCrushMesh.h"
#include "dynamics/CrushCourse.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameUI.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <cfloat>
#include <string>
#include <string_view>
#include <vector>

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::CarCrush
{
	constexpr unsigned kCapacity=16, kMaxParts=128, kCandidates=256, kPathDepth=16;
	constexpr float kDiscoveryRange=1400;
	constexpr UInt16 kNBT=0x1000;

#pragma pack(push,1)
	struct FileHeader { char magic[4]; UInt32 version; UInt32 shapeCount; char model[128]; UInt8 sha256[32]; };
	struct ShapeHeader {
		char name[64];
		UInt16 numVertices, numTriangles, numStrips, dataFlags;
		UInt8 hasColors, pad[3];
		float bound[4];
		UInt32 pointCount;
	};
#pragma pack(pop)
	static_assert(sizeof(FileHeader)==172 && sizeof(ShapeHeader)==96);

	struct ShapeView {
		ShapeHeader header{};
		UInt32 depth=0;
		UInt16 path[kPathDepth]{};
		bool hasPath=false;
		const NiVector3* positions=nullptr;
		const NiVector3* shading=nullptr;
		const NiColorAlpha* colors=nullptr;
		const NiPoint2* uv=nullptr;
		const UInt16* lengths=nullptr;
		const UInt16* points=nullptr;
		unsigned shadingCount=0;
	};
	struct Asset {
		CarCrushCollisionMesh::Asset collision;
		std::vector<UInt8> bytes;
		std::string model;
		std::string loadModel, loadMarker;
		std::vector<ShapeView> shapes;
		UInt8 sha256[32]{};
		//the installed mesh is not the baked one, every placement of it is refused for the session
		bool rejected=false;
	};
	struct Part {
		unsigned assetIndex=0;
		NiTriBasedGeom* shape=nullptr;
		NiTriBasedGeomData* original=nullptr;
		NiTriBasedGeomData* current=nullptr;
		unsigned sampleVertex=0, moved=0;
		std::vector<CarCrushMesh::Vector> rest;
		CarCrushMesh::Vector axes[3]{};
		float units=1;
	};
	struct State {
		UInt32 id=0;
		std::uintptr_t identity=0;
		NiNode* root=nullptr;
		const Asset* asset=nullptr;
		unsigned count=0;
		float nudge=0;
		float age=0;
		unsigned reports=0;
		CarCrushField::Grid field;
		NiTransform frame;
		float redrawWait=0,contactLogWait=0,missLogWait=0;
		bool dirty=false,retiring=false,pressed=false,drivable=false;
		CarCrushCollision::State* collision=nullptr;
		Part parts[kMaxParts];
	};
	//a car whose shapes are not all present (damage stage, still loading) is skipped for a while
	struct Skip { UInt32 id=0; float until=0; };
	static Skip s_skips[32];
	static float s_clock=0;
	static std::vector<Asset> s_assets;
	static State s_states[kCapacity];
	static UInt32 s_candidates[kCandidates];
	static unsigned s_count=0, s_nextCandidate=0, s_bound=0, s_rejected=0, s_full=0, s_failureLogs=0, s_successLogs=0;
	static unsigned s_lossLogs=0;
	static unsigned s_scans = 0, s_attempts = 0;
	static CarCrushPreparation::Demand s_preparation;
	static NiVector3 s_scanOrigin;
	static float s_scanWait=0, s_logWait=0;
	static bool s_ready=false, s_busy=false, s_reset=false;
	static UInt32 s_claiming=0;
	struct BusyGuard { ~BusyGuard(){s_busy=false;if(s_reset)Reset();s_claiming=0;} };
	struct ModelSample {
		UInt32 id=0, base=0;
		unsigned type=0;
		float distance=0;
		bool matched=false;
		char path[128]{};
	};
	struct ScanReport {
		unsigned gridSize=0, cells=0, attached=0, refs=0, models=0, matches=0, disabledAssets=0, outside=0;
		UInt32 interior=0;
		unsigned samples=0;
		ModelSample model[12];
	};
	static ScanReport s_scanReport;

	//form model paths are relative to Data\meshes and mixed case, the bake writes the archive path
	static std::string Normalise(const char* path)
	{
		std::string out;
		if (!path) return out;
		for (const char* c=path; *c; ++c) out.push_back(*c=='/' ? '\\' : (char)std::tolower((unsigned char)*c));
		if (!out.compare(0,7,"meshes\\")) out.erase(0,7);
		return out;
	}

	static bool Parse(Asset& asset)
	{
		const UInt8* p=asset.bytes.data();
		size_t size=asset.bytes.size();
		if (size<sizeof(FileHeader)) return false;
		FileHeader head;
		std::memcpy(&head,p,sizeof(head));
		if (std::memcmp(head.magic,"CCRS",4) || (head.version!=1 && head.version!=2) || !head.shapeCount || head.shapeCount>kMaxParts) return false;
		head.model[sizeof(head.model)-1]=0;
		asset.model=Normalise(head.model);
		std::memcpy(asset.sha256,head.sha256,sizeof(asset.sha256));
		size_t offset=sizeof(FileHeader);
		for (UInt32 s=0;s<head.shapeCount;++s) {
			if (offset+sizeof(ShapeHeader)>size) return false;
			ShapeView view;
			std::memcpy(&view.header,p+offset,sizeof(ShapeHeader));
			offset+=sizeof(ShapeHeader);
			if (head.version>=2) {
				if (offset+sizeof(view.depth)+sizeof(view.path)>size) return false;
				std::memcpy(&view.depth,p+offset,sizeof(view.depth)); offset+=sizeof(view.depth);
				std::memcpy(view.path,p+offset,sizeof(view.path)); offset+=sizeof(view.path);
				if (view.depth>kPathDepth) return false;
				view.hasPath=true;
			}
			auto& h=view.header;
			h.name[sizeof(h.name)-1]=0;
			if (!h.numVertices || !h.numTriangles || !h.pointCount || h.pointCount>65535*3
				|| (!h.numStrips && h.pointCount!=3u*h.numTriangles)) return false;
			view.shadingCount=(h.dataFlags & kNBT) ? 3u*h.numVertices : h.numVertices;
			size_t need=sizeof(NiVector3)*h.numVertices+sizeof(NiVector3)*view.shadingCount
				+(h.hasColors ? sizeof(NiColorAlpha)*h.numVertices : 0)+sizeof(NiPoint2)*h.numVertices
				+sizeof(UInt16)*h.numStrips+sizeof(UInt16)*h.pointCount;
			if (offset+need>size) return false;
			view.positions=(const NiVector3*)(p+offset); offset+=sizeof(NiVector3)*h.numVertices;
			view.shading=(const NiVector3*)(p+offset); offset+=sizeof(NiVector3)*view.shadingCount;
			if (h.hasColors) { view.colors=(const NiColorAlpha*)(p+offset); offset+=sizeof(NiColorAlpha)*h.numVertices; }
			view.uv=(const NiPoint2*)(p+offset); offset+=sizeof(NiPoint2)*h.numVertices;
			view.lengths=(const UInt16*)(p+offset); offset+=sizeof(UInt16)*h.numStrips;
			view.points=(const UInt16*)(p+offset); offset+=sizeof(UInt16)*h.pointCount;
			unsigned total=0;
			for (unsigned i=0;i<h.numStrips;++i) total+=view.lengths[i];
			if (h.numStrips && total!=h.pointCount) return false;
			for (unsigned i=0;i<h.pointCount;++i) if (view.points[i]>=h.numVertices) return false;
			for (unsigned i=0;i<4;++i) if (!std::isfinite(h.bound[i])) return false;
			asset.shapes.push_back(view);
		}
		return offset==size;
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
		char pattern[MAX_PATH];
		if (sprintf_s(pattern,"%sData\\meshes\\drivables\\effects\\carcrush\\*.ccrush",directory)<0) return false;
		WIN32_FIND_DATAA found;
		HANDLE handle=FindFirstFileA(pattern,&found);
		if (handle!=INVALID_HANDLE_VALUE) {
			do {
				char path[MAX_PATH];
				if (sprintf_s(path,"%sData\\meshes\\drivables\\effects\\carcrush\\%s",directory,found.cFileName)<0) continue;
				FILE* file=nullptr;
				fopen_s(&file,path,"rb");
				if (!file) continue;
				Asset asset;
				std::fseek(file,0,SEEK_END);
				long size=std::ftell(file);
				std::fseek(file,0,SEEK_SET);
				if (size>0 && size<64*1024*1024) {
					asset.bytes.resize((size_t)size);
					if (std::fread(asset.bytes.data(),1,(size_t)size,file)!=(size_t)size) asset.bytes.clear();
				}
				std::fclose(file);
				bool ok=!asset.bytes.empty() && Parse(asset);
				if (ok) {
					asset.loadModel="drivables\\effects\\carcrush\\";
					asset.loadModel.append(found.cFileName,std::strlen(found.cFileName)-7);
					asset.loadModel+=".load.nif";
					asset.loadMarker="DrvLoad_";
					for (UInt8 byte:asset.sha256) { char hex[3]; sprintf_s(hex,"%02x",byte); asset.loadMarker+=hex; }
					std::string collisionPath=path;
					collisionPath.replace(collisionPath.size()-7,7,".ccollision");
					CarCrushCollisionMesh::Load(asset.collision,collisionPath.c_str(),asset.model.c_str(),asset.sha256);
				}
				Log("car crush: asset %s %s (%u shapes)",found.cFileName,ok ? "ready" : "invalid",ok ? (unsigned)asset.shapes.size() : 0u);
				if (ok) s_assets.push_back(std::move(asset));
			} while (FindNextFileA(handle,&found));
			FindClose(handle);
		}
		s_ready=!s_assets.empty();
		Log("car crush: %u assets, %s, minimum height %.0f%%", (unsigned)s_assets.size(),
			s_cfgGlobal.carCrush ? "enabled" : "disabled", 100 * CarCrushMesh::kMinHeightScale);
		return s_ready;
	}

	static Asset* AssetFor(TESForm* base,bool includeRejected=false,const char** modelPath=nullptr)
	{
		if (!base) return nullptr;
		const char* path=base->GetModelPath();
		if (modelPath) *modelPath=path;
		if (!path || !*path) return nullptr;
		std::string_view key(path);
		if (key.size()>=7 && !_strnicmp(path,"meshes",6) && (path[6]=='\\' || path[6]=='/')) key.remove_prefix(7);
		for (auto& asset:s_assets) {
			if ((!includeRejected && asset.rejected) || asset.model.size()!=key.size()) continue;
			if (std::equal(key.begin(),key.end(),asset.model.begin(),[](char a,char b) {
				return (a=='/' ? '\\' : (char)std::tolower((unsigned char)a))==b;
			})) return &asset;
		}
		return nullptr;
	}
	static TESObjectREFR* Resolve(UInt32 id)
	{
		auto form=LookupForm(id);
		auto ref=form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && ref->baseForm && AssetFor(ref->baseForm) && !ref->IsDeleted() && !ref->GetDisabled()
			&& ref->GetRefNiNode() && !RideVehicleRidden(id) ? ref : nullptr;
	}
	bool Loadable(TESObjectREFR* ref)
	{
		return s_ready && ref && !ref->IsActor() && !ref->IsDeleted() && !ref->GetDisabled()
			&& !RideVehicleRidden(ref->refID) && !IsCrushed(ref->refID) && !IsClaiming(ref->refID)
			&& AssetFor(ref->baseForm);
	}
	static NiTriBasedGeom* FindShape(NiNode* root,const ShapeView& view,const char** why=nullptr)
	{
		const char* reason="ok";
		NiTriBasedGeom* found=nullptr;
		NiAVObject* object=root;
		if (view.hasPath) {
			//name lookup returns the first match, bus meshes reuse names in separate branches
			for (unsigned i=0;object && i<view.depth;++i) {
				auto node=object->GetNiNode();
				object=node && node->m_children.data && view.path[i]<node->m_children.Size() ? node->m_children[view.path[i]] : nullptr;
				//spliced presentation nodes (lean, pivots) keep the original child in slot 0
				while (object && (object->m_flags & NiAVObject::kNiFlag_IsInserted)) {
					auto inserted=object->GetNiNode();
					object=inserted && inserted->m_children.data && inserted->m_children.Size() ? inserted->m_children[0] : nullptr;
				}
			}
			if (object && (!object->GetName() || std::strcmp(object->GetName(),view.header.name))) object=nullptr;
		}
		else {
			NiFixedString key=NiFixedString::Intern(view.header.name);
			object=root->GetObjectByName(&key);
		}
		auto shape=object ? object->GetTriBasedGeom() : nullptr;
		if (!object) reason="no object of that name";
		else if (!shape) reason="not triangle geometry";
		else if (shape->skinInstance) reason="skinned";
		else if (shape->m_controller) reason="controller";
		else if (shape->m_flags & NiAVObject::kNiFlag_Hidden) reason="hidden";
		else if (shape->m_flags & NiAVObject::kNiFlag_FixedBound) reason="fixed bound";
		else {
			const auto& transform=shape->m_transformWorld;
			bool finite=std::isfinite(transform.scale) && transform.scale>=.01f && transform.scale<=10;
			for (unsigned a=0;finite && a<3;++a) {
				finite=std::isfinite((&transform.translate.x)[a]);
				for (unsigned b=0;finite && b<3;++b) finite=std::isfinite(transform.rotate.cr[a][b]);
			}
			if (finite) found=shape; else reason="transform";
		}
		if (why) *why=reason;
		return found;
	}
	static void SkipRef(UInt32 id)
	{
		Skip* slot=&s_skips[0];
		for (auto& skip:s_skips) if (skip.id==id || skip.until<=s_clock) { slot=&skip; break; }
		*slot={id,s_clock+30};
	}
	static bool Skipped(UInt32 id)
	{
		for (const auto& skip:s_skips) if (skip.id==id && skip.until>s_clock) return true;
		return false;
	}
	static bool Reject(TESObjectREFR* ref,Asset& asset,const char* shape,const char* reason,NiTriBasedGeomData* data,bool model)
	{
		if (model) asset.rejected=true;
		else SkipRef(ref->refID);
		if (model || s_failureLogs++<8) Log("car crush: %s at ref %08X base %08X shape %s reason %s flags %04X keep %02X vertices %u triangles %u strips %u",
			model ? "model disabled" : "ref skipped",ref->refID,ref->baseForm->refID,shape,reason,data ? data->dataFlags : 0,data ? data->keepFlags : 0,
			data ? data->numVertices : 0,data ? data->numTriangles : 0,data && data->GetStripsData() ? data->GetStripsData()->numStrips : 0);
		return false;
	}
	//the engine keeps whichever arrays the keep flags name, anything still resident must equal the bake
	static const char* Mismatch(NiTriBasedGeomData* data,const ShapeView& view,bool dented=false)
	{
		const auto& h=view.header;
		if (!data) return "no geometry data";
		if (data->numVertices!=h.numVertices || data->numTriangles!=h.numTriangles) return "counts";
		if (data->additionalData) return "additional data";
		if (h.numStrips) {
			auto strips=data->GetStripsData();
			if (!strips || strips->numStrips!=h.numStrips || !strips->stripLengths) return "strip counts";
			for (unsigned i=0;i<h.numStrips;++i) if (strips->stripLengths[i]!=view.lengths[i]) return "strip lengths";
			if (strips->strips && std::memcmp(strips->strips,view.points,sizeof(UInt16)*h.pointCount)) return "indices";
		}
		else {
			auto triangles=data->GetShapeData();
			if (!triangles) return "not triangle data";
			if (triangles->triangles && std::memcmp(triangles->triangles,view.points,sizeof(UInt16)*h.pointCount)) return "indices";
		}
		if ((data->dataFlags & kNBT)!=(h.dataFlags & kNBT)) return "shading flags";
		if (!dented && data->vertices && std::memcmp(data->vertices,view.positions,sizeof(NiVector3)*h.numVertices)) return "positions";
		if (!dented && data->normals && std::memcmp(data->normals,view.shading,sizeof(NiVector3)*view.shadingCount)) return "shading";
		if (!std::isfinite(data->bounds.radius) || data->bounds.radius<=0) return "bound";
		return nullptr;
	}

	struct Arrays {
		NiVector3* positions=nullptr; NiVector3* shading=nullptr; NiColorAlpha* colors=nullptr; NiPoint2* uv=nullptr;
		UInt16* lengths=nullptr; UInt16* points=nullptr;
		unsigned n=0, shadingCount=0, strips=0, pointCount=0;
		~Arrays() {
			Ni_Free(positions,n); Ni_Free(shading,shadingCount); Ni_Free(colors,n); Ni_Free(uv,n);
			Ni_Free(lengths,strips); Ni_Free(points,pointCount);
		}
		void Transfer() { positions=nullptr; shading=nullptr; colors=nullptr; uv=nullptr; lengths=nullptr; points=nullptr; }
	};
	//the engine freed this mesh's arrays after its first precache, the asset carries them
	static NiTriBasedGeomData* Build(NiTriBasedGeomData* live,const ShapeView& view,bool dented)
	{
		const auto& h=view.header;
		Arrays a;
		a.n=h.numVertices; a.shadingCount=view.shadingCount; a.strips=h.numStrips; a.pointCount=h.pointCount;
		a.positions=Ni_Alloc<NiVector3>(a.n);
		a.shading=Ni_Alloc<NiVector3>(a.shadingCount);
		a.uv=Ni_Alloc<NiPoint2>(a.n);
		if (a.strips) a.lengths=Ni_Alloc<UInt16>(a.strips);
		a.points=Ni_Alloc<UInt16>(a.pointCount);
		if (h.hasColors) a.colors=Ni_Alloc<NiColorAlpha>(a.n);
		if (!a.positions || !a.shading || !a.uv || (a.strips && !a.lengths) || !a.points || (h.hasColors && !a.colors)) return nullptr;
		std::memcpy(a.positions,dented && live->vertices ? live->vertices : view.positions,sizeof(NiVector3)*a.n);
		std::memcpy(a.shading,dented && live->normals ? live->normals : view.shading,sizeof(NiVector3)*a.shadingCount);
		std::memcpy(a.uv,view.uv,sizeof(NiPoint2)*a.n);
		if (a.strips) std::memcpy(a.lengths,view.lengths,sizeof(UInt16)*a.strips);
		std::memcpy(a.points,view.points,sizeof(UInt16)*a.pointCount);
		if (a.colors) std::memcpy(a.colors,view.colors,sizeof(NiColorAlpha)*a.n);
		NiTriBasedGeomData* data=a.strips
			? (NiTriBasedGeomData*)NiTriStripsData::Create(a.n,a.positions,a.shading,a.colors,a.uv,h.numTriangles,a.strips,a.lengths,a.points,
				h.dataFlags & NiGeometryData::eData_UVSet,h.dataFlags & kNBT)
			: NiTriShapeData::Create(a.n,a.positions,a.shading,a.colors,a.uv,h.numTriangles,(NiTriangle*)a.points,
				h.dataFlags & NiGeometryData::eData_UVSet,h.dataFlags & kNBT);
		if (!data) return nullptr;
		a.Transfer();
		//the live word lost its uv bit with the uv array, the bake carries the authored flags
		data->dataFlags=h.dataFlags;
		data->keepFlags=NiGeometryData::eKeep_All;
		data->SetConsistency(NiGeometryData::eConsistency_Mutable);
		data->bounds=live->bounds;
		return data;
	}

	static void Release(State& state)
	{
		state.retiring=true;
		if (!CarCrushCollision::Release(state.collision)) return;
		for (unsigned i=0;i<state.count;++i) {
			auto& part=state.parts[i];
			auto ref=Resolve(state.id);
			if (!state.pressed && ref && (std::uintptr_t)ref==state.identity && ref->GetRefNiNode()==state.root
				&& FindShape(state.root,state.asset->shapes[part.assetIndex])==part.shape
				&& part.shape && part.original && part.shape->geometryData==part.current) {
				part.shape->SetGeometryData(part.original);
				part.shape->UpdateWorldBound();
			}
			NiReplaceObject(&part.current,nullptr); NiReplaceObject(&part.original,nullptr); NiReplaceObject(&part.shape,nullptr);
		}
		if (state.root) state.root->UpdateUpwardPass();
		NiReplaceObject(&state.root,nullptr);
		state={};
	}
	const CarCrushCollisionMesh::Asset* ReleaseForLoading(UInt32 id, const char** model, const char** marker)
	{
		if (!model || !marker || s_busy || s_reset) return nullptr;
		*model=*marker=nullptr;
		auto ref=Resolve(id);
		if (!Loadable(ref)) return nullptr;
		auto identity=(std::uintptr_t)ref;
		auto root=ref->GetRefNiNode();
		s_busy=true; BusyGuard guard;
		for (auto& state:s_states) if (state.id==id) {
			Release(state);
			if (state.id || s_reset) return nullptr;
		}
		ref=Resolve(id);
		if (!ref || (std::uintptr_t)ref!=identity || ref->GetRefNiNode()!=root || s_reset) return nullptr;
		auto asset=AssetFor(ref->baseForm);
		if (!asset || asset->collision.bodies.empty()) return nullptr;
		bool drivable=OneBody::ProfileFormForRef(ref)!=0;
		for (const auto& view:asset->shapes) {
			if (VehicleGlass::BitForShape(view.header.name)) continue;
			auto shape=FindShape(root,view);
			if (!shape && drivable) continue;
			auto geometry=shape ? shape->geometryData : nullptr;
			auto data=geometry ? (view.header.numStrips ? (NiTriBasedGeomData*)geometry->GetStripsData() : geometry->GetShapeData()) : nullptr;
			if (Mismatch(data,view,drivable)) return nullptr;
		}
		*model=asset->loadModel.c_str(); *marker=asset->loadMarker.c_str();
		return &asset->collision;
	}

	static CarCrushMesh::Vector Read(const NiVector3& p) { return {p.x,p.y,p.z}; }
	static CarCrushMesh::Vector Rotate(const NiMatrix33& matrix,CarCrushMesh::Vector p)
	{
		return Read(NiVector3(matrix.MultiplyVector(_mm_set_ps(0,p.z,p.y,p.x))));
	}
	static CarCrushMesh::Vector Transform(const NiTransform& transform,CarCrushMesh::Vector p)
	{
		//the sdk point helper omits scale
		return CarCrushMesh::Add(Read(transform.translate),Rotate(transform.rotate,p),transform.scale);
	}
	static bool FieldIntact(State& state)
	{
		auto& world=state.frame;
		if (!std::isfinite(world.scale) || world.scale<.01f || world.scale>10) return false;
		NiTransform inverse;
		world.GetInverse(inverse);
		for (unsigned i=0;i<state.count;++i) {
			const auto& part=state.parts[i];
			auto& shapeWorld=part.shape->m_transformWorld;
			float ratio=world.scale/shapeWorld.scale;
			if (!std::isfinite(ratio) || std::fabs(ratio-part.units)>.001f*part.units) return false;
			const auto& view=state.asset->shapes[part.assetIndex];
			const auto* positions=state.drivable && part.original->vertices ? part.original->vertices : view.positions;
			auto point=Transform(inverse,Transform(shapeWorld,Read(positions[0])));
			auto delta=CarCrushMesh::Add(point,part.rest[0],-1);
			if (!BodyDent::Finite(delta) || CarCrushMesh::Dot(delta,delta)>.25f) return false;
			NiTransform shapeInverse;
			shapeWorld.GetInverse(shapeInverse);
			for (unsigned axis=0;axis<3;++axis) {
				CarCrushMesh::Vector unit{};
				if (axis==0) unit.x=1; else if (axis==1) unit.y=1; else unit.z=1;
				auto direction=Rotate(shapeInverse.rotate,Rotate(world.rotate,unit));
				if (!BodyDent::Finite(direction) || CarCrushMesh::Dot(direction,part.axes[axis])<.9999f) return false;
			}
		}
		return true;
	}
	static bool InitialiseField(State& state)
	{
		auto& world=state.frame;
		const auto& rootWorld=state.root->m_transformWorld;
		//capture gravity-aligned coordinates without rotating a fallen target
		world.rotate=NiMatrix33(1,0,0,0,1,0,0,0,1);
		world.translate=rootWorld.translate; world.scale=rootWorld.scale;
		if (!std::isfinite(world.scale) || world.scale<.01f || world.scale>10) return false;
		NiTransform inverse;
		world.GetInverse(inverse);
		auto& field=state.field;
		field=CarCrushField::Grid{};
		field.minimum={FLT_MAX,FLT_MAX,FLT_MAX}; field.maximum={-FLT_MAX,-FLT_MAX,-FLT_MAX};
		for (unsigned i=0;i<state.count;++i) {
			auto& part=state.parts[i];
			auto& shapeWorld=part.shape->m_transformWorld;
			NiTransform shapeInverse;
			shapeWorld.GetInverse(shapeInverse);
			part.units=world.scale/shapeWorld.scale;
			for (unsigned axis=0;axis<3;++axis) {
				CarCrushMesh::Vector unit{};
				if (axis==0) unit.x=1; else if (axis==1) unit.y=1; else unit.z=1;
				part.axes[axis]=Rotate(shapeInverse.rotate,Rotate(world.rotate,unit));
				if (!CarCrushMesh::Normalize(part.axes[axis])) return false;
			}
			const auto& view=state.asset->shapes[part.assetIndex];
			part.rest.resize(view.header.numVertices);
			for (unsigned v=0;v<view.header.numVertices;++v) {
				const auto* positions=state.drivable && part.original->vertices ? part.original->vertices : view.positions;
				auto point=Transform(inverse,Transform(shapeWorld,Read(positions[v])));
				if (!BodyDent::Finite(point)) return false;
				part.rest[v]=point;
				field.minimum.x=(std::min)(field.minimum.x,point.x); field.maximum.x=(std::max)(field.maximum.x,point.x);
				field.minimum.y=(std::min)(field.minimum.y,point.y); field.maximum.y=(std::max)(field.maximum.y,point.y);
				field.minimum.z=(std::min)(field.minimum.z,point.z); field.maximum.z=(std::max)(field.maximum.z,point.z);
			}
		}
		if (field.maximum.x-field.minimum.x<1 || field.maximum.y-field.minimum.y<1 || field.maximum.z-field.minimum.z<1) return false;
		const CarCrushField::Coverage coverage(field);
		for (unsigned i=0;i<state.count;++i) {
			const auto& view=state.asset->shapes[state.parts[i].assetIndex]; const auto& rest=state.parts[i].rest;
			unsigned offset=0;
			if (!view.header.numStrips) for (unsigned j=0;j<view.header.pointCount;j+=3)
					CarCrushField::Cover(field, coverage, rest[view.points[j]], rest[view.points[j + 1]], rest[view.points[j + 2]]);
			for (unsigned strip=0;strip<view.header.numStrips;++strip) {
				for (unsigned j=2;j<view.lengths[strip];++j)
					CarCrushField::Cover(field, coverage, rest[view.points[offset + j - 2]], rest[view.points[offset + j - 1]], rest[view.points[offset + j]]);
				offset+=view.lengths[strip];
			}
		}
		float initial=1-CarCrushMesh::HeightScale(field.minimum.z,field.maximum.z,state.nudge);
		for (auto& amount:field.amount) amount=initial;
		return true;
	}

	static bool Deform(State& state)
	{
		for (unsigned i=0;i<state.count;++i) {
			auto& part=state.parts[i]; auto data=part.current;
			const auto& view=state.asset->shapes[part.assetIndex];
			part.moved=0;
			float peak=0;
			for (unsigned v=0;v<data->numVertices;++v) {
				const auto& rest=part.rest[v];
				float drop=rest.z-CarCrushField::Deform(state.field,rest).z;
				const auto* positions=state.drivable && part.original->vertices ? part.original->vertices : view.positions;
				auto p=CarCrushMesh::Add(Read(positions[v]),part.axes[2],-drop*part.units);
				data->vertices[v]={p.x,p.y,p.z};
				if (drop>0) ++part.moved;
				if (drop>peak) { peak=drop; part.sampleVertex=v; }
			}
			if (!part.moved) continue;
			//a centred sphere enlarged by the largest displacement contains every displaced vertex
			data->bounds=part.original->bounds;
			data->bounds.radius+=peak*part.units;
			//0xa8ab40 rebuilds strip normals and clears all three nbt blocks
			data->CalculateNormals();
			for (unsigned v=0;v<data->numVertices;++v) {
				auto normal=Read(data->normals[v]);
				CarCrushMesh::Vector binormal{},tangent{};
				if (view.header.dataFlags & kNBT) {
					binormal=Read(view.shading[v+data->numVertices]);
					tangent=Read(view.shading[v+2*data->numVertices]);
				}
				auto sample=CarCrushField::At(state.field,part.rest[v]);
				float height=part.rest[v].z-state.field.minimum.z;
				auto gradient=CarCrushMesh::Add({},part.axes[0],height*sample.dx);
				gradient=CarCrushMesh::Add(gradient,part.axes[1],height*sample.dy);
				gradient=CarCrushMesh::Add(gradient,part.axes[2],sample.scale-1);
				if (!CarCrushMesh::FrameGradient(normal,binormal,tangent,Read(view.shading[v]),part.axes[2],gradient,sample.scale)) return false;
				data->normals[v]={normal.x,normal.y,normal.z};
				if (view.header.dataFlags & kNBT) {
					data->normals[v+data->numVertices]={binormal.x,binormal.y,binormal.z};
					data->normals[v+2*data->numVertices]={tangent.x,tangent.y,tangent.z};
				}
			}
			data->MarkAsChanged(NiGeometryData::eDirty_Vertices|NiGeometryData::eDirty_Normals);
			part.shape->UpdateWorldBound();
		}
		state.root->UpdateUpwardPass();
		state.dirty=false; state.redrawWait=.05f;
		return true;
	}

	static bool Intact(const State& state)
	{
		auto ref=Resolve(state.id);
		if (s_reset || state.retiring || !ref || (std::uintptr_t)ref!=state.identity || ref->GetRefNiNode()!=state.root) return false;
		for (unsigned i=0;i<state.count;++i) {
			const auto& part=state.parts[i];
			if (FindShape(state.root,state.asset->shapes[part.assetIndex])!=part.shape
				|| part.shape->geometryData!=(state.drivable && !state.pressed ? part.original : part.current)) return false;
		}
		return true;
	}
	static bool Claim(State& state)
	{
		if (!s_cfgGlobal.carCrushCollision || !state.collision || !Intact(state)) return false;
		if (state.pressed) return CarCrushCollision::Healthy(*state.collision,state.root);
		if (state.drivable && !OneBody::IsHull(state.id)) return false;
		if (!CarCrushCollision::CanPrepare(*state.collision,state.root)) return false;
		if (!FieldIntact(state) && !InitialiseField(state)) return false;
		if (!CarCrushCollision::Prepare(*state.collision,state.root,state.frame) || !Intact(state) || !FieldIntact(state)
			|| !CarCrushCollision::Healthy(*state.collision,state.root)) {
			SkipRef(state.id); state.retiring=true; return false;
		}
		if (state.drivable && !OneBody::CrushHull(state.id)) { state.retiring=true; return false; }
		//wreck handover is irreversible; reset during a setter must never restore its parked motion
		CarCrushCollision::Commit(*state.collision);
		state.pressed=true;
		if (state.drivable) {
			BodyDeformation::Relinquish(state.id);
			for (unsigned i=0;i<state.count;++i) {
				auto ref=Resolve(state.id);
				auto& part=state.parts[i];
				if (s_reset || !ref || (std::uintptr_t)ref!=state.identity || ref->GetRefNiNode()!=state.root
					|| FindShape(state.root,state.asset->shapes[part.assetIndex])!=part.shape || part.shape->geometryData!=part.original) {
					state.retiring=true; return false;
				}
				part.shape->SetGeometryData(part.current);
			}
		}
		if (Intact(state)) ShatterGlass(Resolve(state.id),"crush");
		bool healthy=Intact(state) && CarCrushCollision::Healthy(*state.collision,state.root);
		if (!healthy) state.retiring=true;
		Log("car crush: ownership ref %08X committed %u gravity frame generation zero",state.id,healthy ? 1u : 0u);
		return healthy;
	}
	bool TryClaim(UInt32 id)
	{
		if (!id || !s_ready || !s_cfgGlobal.carCrush || s_busy || s_reset) return false;
		s_busy=true; BusyGuard guard;
		for (auto& state:s_states) if (state.id==id) {
			s_claiming=id;
			bool claimed=Claim(state);
			if (!claimed && state.retiring) Release(state);
			return claimed;
		}
		return false;
	}

	bool IsClaiming(UInt32 id) { return id && s_claiming==id; }

	static void Press(State& state,const CarCrushField::Belt* belts,unsigned count)
	{
		if (state.nudge>0 || !state.pressed || !state.collision) return;
		const auto& world=state.frame;
		if (!std::isfinite(world.scale) || world.scale<.01f || world.scale>10
			|| !BodyDent::Finite(Read(world.translate))) return;
		for (unsigned b=0;b<count;++b) {
			const auto& belt=belts[b];
			if (belt.vehicle==state.id) continue;
			if (belt.contactOnly && belt.owner[0]!=state.id) continue;
			float weights[CarCrushField::kCells]{};
			for (unsigned i=0;i<CarCrushField::kCells;++i) {
				if (!state.field.covered[i]) continue;
				auto point=CarCrushField::Point(state.field,i);
				point.z=state.field.top[i];
				auto top=Transform(world,point);
				point.z=state.field.minimum.z;
				float bottom=Transform(world,point).z;
				weights[i]=CarCrushField::Weight(belt,top,bottom,s_cfgGlobal.carCrushContactSlack);
			}
			if (belt.owner[0]==state.id || belt.owner[1]==state.id)
				CarCrushCollision::AccumulatePressure(*state.collision,state.root,state.frame,state.field,belt,s_cfgGlobal.carCrushContactSlack,weights);
			auto next=state.field;
			if (!CarCrushField::Press(next,weights,belt.load,belt.dt,s_cfgGlobal.carCrushRate)) {
				if (state.missLogWait<=0 && (belt.owner[0]==state.id || belt.owner[1]==state.id)) {
					unsigned cells=0; float peak=0;
					for (unsigned i=0;i<CarCrushField::kCells;++i) {
						if (weights[i]>0) ++cells;
						peak=(std::max)(peak,state.field.amount[i]);
					}
					Log("car crush: pressure unchanged ref %08X vehicle %08X side %u cells %u load %.0f dt %.4f rate %.1f compression %.1f%% belt %.1f/%.1f/%.1f to %.1f/%.1f/%.1f root %.1f/%.1f/%.1f",
						state.id,belt.vehicle,belt.side,cells,belt.load,belt.dt,s_cfgGlobal.carCrushRate,100*peak,
						belt.rear.x,belt.rear.y,belt.rear.z,belt.front.x,belt.front.y,belt.front.z,
						world.translate.x,world.translate.y,world.translate.z);
					state.missLogWait=2;
				}
				continue;
			}
			if (!state.pressed || !CarCrushCollision::Healthy(*state.collision,state.root)) continue;
			state.field=next;
			state.dirty=true;
			if (state.contactLogWait<=0) {
				unsigned cells=0; float peak=0;
				for (unsigned i=0;i<CarCrushField::kCells;++i) { if (weights[i]>0) ++cells; peak=(std::max)(peak,state.field.amount[i]); }
				Log("car crush: track ref %08X vehicle %08X side %u load %.0f cells %u compression %.1f%% owners %08X/%08X",
					state.id,belt.vehicle,belt.side,belt.load,cells,100*peak,belt.owner[0],belt.owner[1]);
				state.contactLogWait=2;
			}
		}
	}

	static bool Bind(State& state,TESObjectREFR* ref,Asset& asset)
	{
		auto root=ref->GetRefNiNode();
		NiTriBasedGeom* shapes[kMaxParts]{};
		NiTriBasedGeomData* built[kMaxParts]{};
		unsigned count=0,indices[kMaxParts]{};
		bool drivable=OneBody::ProfileFormForRef(ref)!=0;
		if (drivable && !OneBody::IsHull(ref->refID)) return false;
		for (unsigned i=0;i<asset.shapes.size();++i) {
			const auto& view=asset.shapes[i];
			//glass belongs to the shatter service, including already hidden wreck panels
			if (VehicleGlass::BitForShape(view.header.name)) continue;
			const char* why=nullptr;
			auto shape=FindShape(root,view,&why);
			if (!shape) {
				if (drivable) continue;
				return Reject(ref,asset,view.header.name,why,nullptr,false);
			}
			auto geometry=shape->geometryData;
			NiTriBasedGeomData* data=geometry ? (view.header.numStrips ? (NiTriBasedGeomData*)geometry->GetStripsData() : geometry->GetShapeData()) : nullptr;
			if (const char* reason=Mismatch(data,view,drivable)) return Reject(ref,asset,view.header.name,reason,data,true);
			shapes[count]=shape; indices[count++]=i;
		}
		if (!count) return Reject(ref,asset,"","no visible rigid parts",nullptr,false);
		for (unsigned i=0;i<count;++i) {
			auto live=(NiTriBasedGeomData*)shapes[i]->geometryData;
			built[i]=Build(live,asset.shapes[indices[i]],drivable);
			if (!built[i]) {
				for (unsigned j=0;j<i;++j) NiReplaceObject(&built[j],nullptr);
				return Reject(ref,asset,asset.shapes[indices[i]].header.name,"build",live,false);
			}
			//hold the fresh object until it is published or dropped
			InterlockedIncrement(&built[i]->m_uiRefCount);
		}
		state.id=ref->refID; state.identity=(std::uintptr_t)ref; state.asset=&asset; state.count=count;
		state.drivable=drivable;
		state.nudge=(float)s_cfgGlobal.carCrushDebugNudge; state.age=0; state.reports=0;
		NiReplaceObject(&state.root,root);
		for (unsigned i=0;i<count;++i) {
			auto& part=state.parts[i];
			part.assetIndex=indices[i];
			NiReplaceObject(&part.shape,shapes[i]);
			NiReplaceObject(&part.original,(NiTriBasedGeomData*)shapes[i]->geometryData);
			NiReplaceObject(&part.current,built[i]);
			InterlockedDecrement(&built[i]->m_uiRefCount);
		}
		if (!InitialiseField(state) || (state.nudge>0 && !Deform(state))) {
			Reject(ref,asset,"","compression or shading",nullptr,false);
			Release(state);
			return false;
		}
		for (unsigned i=0;i<count;++i) {
			if (!drivable) state.parts[i].shape->SetGeometryData(state.parts[i].current);
			state.parts[i].shape->UpdateWorldBound();
		}
		root->UpdateUpwardPass();
		if (s_cfgGlobal.carCrushCollision) {
			state.collision=CarCrushCollision::Bind(ref,root,state.frame,state.field,&asset.collision);
			if (!state.collision) Log("car crush: collision unavailable ref %08X, unsupported live body or packed mesh",state.id);
		}
		return true;
	}

	static void SampleModel(TESObjectREFR* ref,const char* path,float distance,bool matched)
	{
		unsigned slot=s_scanReport.samples;
		for (unsigned i=0;i<s_scanReport.samples;++i) {
			const auto& sample=s_scanReport.model[i];
			if (sample.base==ref->baseForm->refID) {
				if (sample.distance<=distance) return;
				slot=i;
				break;
			}
		}
		if (slot==_countof(s_scanReport.model)) {
			unsigned worst=0;
			for (unsigned i=1;i<s_scanReport.samples;++i) {
				const auto& a=s_scanReport.model[worst]; const auto& b=s_scanReport.model[i];
				if ((a.matched && !b.matched) || (a.matched==b.matched && a.distance<b.distance)) worst=i;
			}
			const auto& sample=s_scanReport.model[worst];
			if ((sample.matched && !matched) || (sample.matched==matched && sample.distance<=distance)) return;
			slot=worst;
		}
		if (slot==s_scanReport.samples) ++s_scanReport.samples;
		auto& sample=s_scanReport.model[slot];
		sample.id=ref->refID; sample.base=ref->baseForm->refID; sample.type=ref->baseForm->typeID;
		sample.distance=distance; sample.matched=matched;
		strncpy_s(sample.path,path,_TRUNCATE);
	}

	static void Collect(TESObjectCELL* cell,const NiVector3& observer)
	{
		++s_scanReport.cells;
		if (!cell || !cell->IsAttached()) return;
		++s_scanReport.attached;
		ThisCall<void>(0x541AC0,cell);
		for (auto it=cell->objectList.Begin(); (bool)it; ++it) {
			auto ref=*it;
			++s_scanReport.refs;
			if (!ref || !ref->baseForm) continue;
			const char* path=nullptr;
			auto asset=AssetFor(ref->baseForm,true,&path);
			float x=ref->position.x-observer.x, y=ref->position.y-observer.y, z=ref->position.z-observer.z;
			float distance=x*x+y*y+z*z;
			if (s_cfgGlobal.carCrushDebugNudge>0) {
				if (path && *path) {
					++s_scanReport.models;
					if (s_logWait<=0 && (asset || distance<=kDiscoveryRange*kDiscoveryRange)) SampleModel(ref,path,distance,asset!=nullptr);
				}
			}
			if (!asset) continue;
			++s_scanReport.matches;
			if (asset->rejected) { ++s_scanReport.disabledAssets; continue; }
			if (distance>kDiscoveryRange*kDiscoveryRange) { ++s_scanReport.outside; continue; }
			if (s_count==kCandidates) { ++s_full; break; }
			s_candidates[s_count++]=ref->refID;
		}
		ThisCall<void>(0x541AE0,cell);
	}
	static void Scan(const NiVector3& observer)
	{
		++s_scans;
		s_count=0;
		s_scanReport={};
		auto tes=TES::GetSingleton();
		if (tes && tes->currentInterior) {
			s_scanReport.interior=tes->currentInterior->refID;
			Collect(tes->currentInterior,observer);
		}
		else if (tes && tes->gridCellArray) {
			auto grid=tes->gridCellArray;
			s_scanReport.gridSize=grid->gridSize;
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

	void BeginFrame()
	{
		if (!s_busy) s_preparation.BeginFrame();
	}

	void RequirePreparation(UInt32 id, const NiVector3& position)
	{
		if (!s_busy && !s_reset) s_preparation.Observe(id, position.x, position.y, position.z);
	}

	void Update()
	{
		if (s_busy) return;
		if (s_reset) { Reset(); return; }
		CarCrushField::Belt belts[CarCrushField::kMaxBelts];
		unsigned beltCount=CarCrushContact::Take(belts,_countof(belts));
		if (!s_ready) return;
		if (!s_cfgGlobal.carCrush) { Reset(); return; }
		s_busy=true;
		BusyGuard guard;
		auto player=PlayerCharacter::GetSingleton();
		float dt=TimeGlobal::Get()->secondsPassed;
		if (!player || !std::isfinite(dt) || dt<=0) return;
		const auto observer=player->position;
		if (!BodyDent::Finite(Read(observer))) return;
		const UInt32 observerCell=player->parentCell ? player->parentCell->refID : 0;
		if (dt>.1f) dt=.1f;
		bool wasPreparing = s_preparation.Active();
		auto ui = InterfaceManager::GetSingleton();
		bool prepare = s_preparation.Advance(observer.x, observer.y, observer.z, kDiscoveryRange, dt,
			!ui || ui->currentMode != 1, s_cfgGlobal.carCrushDebugNudge > 0);
		if (prepare && !wasPreparing) s_scanWait = 0;
		if (!prepare) s_count = s_nextCandidate = 0;
		s_scanWait-=dt; s_logWait-=dt; s_clock+=dt;
		float dx=observer.x-s_scanOrigin.x,dy=observer.y-s_scanOrigin.y,dz=observer.z-s_scanOrigin.z;
		if (prepare && (s_scanWait <= 0 || s_logWait <= 0 || dx * dx + dy * dy + dz * dz > 512 * 512)) Scan(observer);
		unsigned active=0,attempts=0;
		UInt32 ids[kCapacity]; State* free[kCapacity]; unsigned used=0,slots=0;
		for (auto& state:s_states) {
			if (s_reset) return;
			bool retire = state.id && !prepare && !state.pressed;
			if (retire) Release(state);
			if (s_reset) return;
			if (state.id && !retire) {
				auto ref=Resolve(state.id);
				bool intact=!state.retiring && ref && (std::uintptr_t)ref==state.identity && ref->GetRefNiNode()==state.root;
				const char* lost="reference/root";
				unsigned partIndex=0;
				NiGeometryData* expected=nullptr; NiGeometryData* actual=nullptr;
				for (unsigned i=0;intact && i<state.count;++i) {
					const auto& part=state.parts[i];
					partIndex=i; lost="shape";
					expected=actual=nullptr;
					intact=FindShape(state.root,state.asset->shapes[part.assetIndex])==part.shape;
					if (intact) {
						lost="geometry";
						expected=state.drivable && !state.pressed ? part.original : part.current;
						actual=part.shape->geometryData;
						intact=actual==expected;
					}
				}
				if (intact) {
					float x=ref->position.x-observer.x,y=ref->position.y-observer.y,z=ref->position.z-observer.z;
					if (!state.pressed && x*x+y*y+z*z>kDiscoveryRange*kDiscoveryRange*1.5f) { intact=false; lost="range"; }
				}
				if (!intact && !state.retiring && s_lossLogs++<8) {
					const auto& p=state.root->m_transformWorld.translate;
					Log("car crush: binding lost ref %08X reason %s part %u data %p expected %p pressed %u ref-pos %.1f/%.1f/%.1f root-pos %.1f/%.1f/%.1f",
						state.id,lost,partIndex,actual,expected,state.pressed ? 1u : 0u,
						ref ? ref->position.x : 0,ref ? ref->position.y : 0,ref ? ref->position.z : 0,p.x,p.y,p.z);
				}
				if (!intact) Release(state);
			}
			if (state.id) {
				ids[used++]=state.id; ++active;
				state.age+=dt; state.redrawWait-=dt; state.contactLogWait-=dt; state.missLogWait-=dt;
				//milestone diagnostics: did the renderer ever give the new data buffers, and is it still the data the shape draws
				if (state.nudge>0 && state.reports<3 && state.age>(float)(state.reports+1)) {
					++state.reports;
					for (unsigned i=0;i<state.count;++i) {
						auto& part=state.parts[i];
						auto current=part.current; auto original=part.original;
						Log("car crush: ref %08X part %u shape %p flags %08X data %p (installed %u) buffers new %p old %p dirty/consistency %04X moved %u sample %u z asset %.1f now %.1f root-flags %08X parent-flags %08X age %.1f",
							state.id,i,part.shape,part.shape->m_flags,part.shape->geometryData,part.shape->geometryData==current ? 1u : 0u,
							current->bufferData,original->bufferData,current->dirtyFlags,
							part.moved,part.sampleVertex,state.asset->shapes[part.assetIndex].positions[part.sampleVertex].z,
							current->vertices ? current->vertices[part.sampleVertex].z : -999.f,state.root->m_flags,
							part.shape->m_parent ? part.shape->m_parent->m_flags : 0,state.age);
					}
				}
			}
			else free[slots++]=&state;
		}
		std::sort(ids,ids+used);
		unsigned next=0;
		for (unsigned scanned=0;scanned<s_count && attempts<2 && next<slots && !s_reset;++scanned) {
			UInt32 id=s_candidates[s_nextCandidate++%s_count];
			if (std::binary_search(ids,ids+used,id) || Skipped(id)) continue;
			auto ref=Resolve(id);
			if (!ref) continue;
			float x=ref->position.x-observer.x,y=ref->position.y-observer.y,z=ref->position.z-observer.z;
			if (x*x+y*y+z*z>kDiscoveryRange*kDiscoveryRange) continue;
			++attempts;
			++s_attempts;
			auto& state=*free[next];
			UInt32 baseID = ref->baseForm->refID;
			auto began = std::chrono::steady_clock::time_point{};
			if constexpr (BuildMode::Developer) began = std::chrono::steady_clock::now();
			bool bound = Bind(state, ref, *AssetFor(ref->baseForm));
			if (s_reset) return;
			if (!bound) {
				++s_rejected;
				continue;
			}
			float bindMs = 0;
			if constexpr (BuildMode::Developer) bindMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
			++s_bound; ++next; ++active;
			if (s_successLogs++ < 8 || bindMs >= 2) Log("car crush: bound ref %08X base %08X model %s shapes %u nudge %.0f ms %.3f timed %u",
				id, baseID, state.asset->model.c_str(), state.count, state.nudge, bindMs, BuildMode::Developer ? 1u : 0u);
			ids[used++]=id; std::sort(ids,ids+used);
		}
		unsigned redraws=0;
		static unsigned nextRedraw=0;
		for (auto& state:s_states) if (state.id && state.pressed && !state.retiring && !s_reset && (beltCount || state.dirty)) {
			if (!FieldIntact(state)) {
				Log("car crush: ref %08X released, relative shape transform changed",state.id);
				SkipRef(state.id); Release(state);
			}
			else Press(state,belts,beltCount);
		}
		for (unsigned n=0;n<kCapacity && redraws<2 && !s_reset;++n) {
			auto& state=s_states[nextRedraw++%kCapacity];
			if (!state.id || state.retiring || !state.dirty || state.redrawWait>0) continue;
			++redraws;
			if (!Deform(state)) {
				Log("car crush: ref %08X stopped, invalid shading",state.id);
				SkipRef(state.id); Release(state);
			}
		}
		if (s_logWait<=0) {
			Log("car crush: nearby %u active %u bound %u rejected %u full %u belts %u redraws %u preparation %u requests %u requester %08X overflow %u scans %u attempts %u",
				s_count, active, s_bound, s_rejected, s_full, beltCount, redraws, prepare ? 1u : 0u, s_preparation.nearby, s_preparation.first,
				s_preparation.overflow ? 1u : 0u, s_scans, s_attempts);
			if (s_cfgGlobal.carCrushDebugNudge>0) {
				Log("car crush: scan player %.1f/%.1f/%.1f cell %08X interior %08X grid %u cells %u attached %u refs %u models %u matches %u disabled-assets %u outside %u",
					observer.x,observer.y,observer.z,observerCell,
					s_scanReport.interior,s_scanReport.gridSize,s_scanReport.cells,s_scanReport.attached,s_scanReport.refs,s_scanReport.models,
					s_scanReport.matches,s_scanReport.disabledAssets,s_scanReport.outside);
				for (unsigned i=0;i<s_scanReport.samples;++i) {
					const auto& sample=s_scanReport.model[i];
					Log("car crush: scan model ref %08X base %08X type %u distance %.1f matched %u path %s",sample.id,sample.base,
						sample.type,std::sqrt(sample.distance),sample.matched ? 1u : 0u,sample.path);
				}
			}
			s_bound = s_rejected = s_full = s_lossLogs = s_scans = s_attempts = 0;
			s_logWait = 5;
		}
		bool rebuilt=false;
		static unsigned nextCollision=0;
		for (unsigned n=0;n<kCapacity && !s_reset;++n) {
			auto& state=s_states[(nextCollision+n)%kCapacity];
			if (!state.id || state.retiring || !state.collision) continue;
			if (!s_cfgGlobal.carCrushCollision) CarCrushCollision::Release(state.collision);
			else rebuilt|=CarCrushCollision::Update(*state.collision,state.root,state.frame,state.field,dt,!rebuilt && !state.dirty);
		}
		nextCollision=(nextCollision+1)%kCapacity;
	}
	bool IsCrushed(UInt32 id)
	{
		for (const auto& state:s_states) if (state.id==id && state.pressed && !state.retiring) return true;
		return false;
	}
	float Flattened(UInt32 id)
	{
		for (const auto& state:s_states) if (state.id==id && state.pressed && !state.retiring && state.root) {
			NiVector3 length(state.root->m_transformWorld.rotate.MultiplyVector(_mm_set_ps(0,0,0,1)));
			return ::CrushCourse::TrackSpan(state.field,CarCrushField::kColumns,length.x,length.y);
		}
		return 0;
	}
	bool IsReady(UInt32 id)
	{
		if (!id || !s_ready || !s_cfgGlobal.carCrush || !s_cfgGlobal.carCrushCollision || s_reset) return false;
		for (const auto& state:s_states) if (state.id==id && state.collision)
			return Intact(state) && (!state.pressed || CarCrushCollision::Healthy(*state.collision,state.root));
		return false;
	}
	bool IsBound(UInt32 id)
	{
		if (!id || !s_cfgGlobal.carCrush || s_reset) return false;
		for (const auto& state:s_states) if (state.id==id && state.pressed && state.collision)
			return Intact(state) && CarCrushCollision::Healthy(*state.collision,state.root);
		return false;
	}

	unsigned CopyBound(UInt32* out,unsigned capacity)
	{
		unsigned count=0;
		if (!s_cfgGlobal.carCrush || s_reset) return 0;
		for (const auto& state:s_states) if (count<capacity && state.id && state.pressed && state.collision
			&& Intact(state) && CarCrushCollision::Healthy(*state.collision,state.root)) out[count++]=state.id;
		return count;
	}

	bool NearBound(const NiVector3& point,float range)
	{
		if (!s_cfgGlobal.carCrush || s_reset) return false;
		for (const auto& state:s_states) if (state.id && !state.retiring) {
			const auto& p=state.root->m_transformWorld.translate;
			float x=p.x-point.x,y=p.y-point.y,z=p.z-point.z;
			if (x*x+y*y+z*z<range*range) return true;
		}
		return false;
	}
	void Reset()
	{
		s_preparation.Reset();
		if (s_busy) { s_reset=true; return; }
		s_busy=true;
		CarCrushContact::Reset();
		bool pending=false;
		for (auto& state:s_states) if (state.id) Release(state);
		for (const auto& state:s_states) pending|=state.id!=0;
		s_count=s_nextCandidate=0;
		s_bound = s_rejected = s_full = s_failureLogs = s_successLogs = s_lossLogs = s_scans = s_attempts = 0;
		s_scanWait=s_logWait=0; s_reset=pending; s_busy=false;
	}
}
