#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "SceneQueries.h"
#include "SceneApi.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/SuspensionContactShadow.h"
#include "VehicleWater.h"
#include <cmath>
#include <cstring>
#include <cstddef>
#include <cfloat>

namespace Drivables::SceneQueries
{
	constexpr UInt32 kAddr_PickDataCtor = 0x4A3C20;
	constexpr UInt32 kAddr_PickSetFrom = 0x4A3DA0;
	constexpr UInt32 kAddr_PickSetTo = 0x4A3EB0;
	constexpr UInt32 kAddr_PickSetFilter = 0x4A3F70;
	constexpr UInt32 kAddr_AllRayHitCollectorCtor = 0x4A3A70;
	constexpr UInt32 kAddr_PickSetCollector = 0x4A3FB0;
	constexpr UInt32 kAddr_TESCastPick = 0x458420;				//thiscall(TES*, pickData*), rootCollidable +0x80, frac +0x40, budget +0xAC
	constexpr UInt32 kAddr_AllRayHitCollectorReset = 0x4A3B70;
	constexpr unsigned kHavokMaterialCount = 36;
	constexpr UInt32 kAddr_GetLandMaterial = 0x457880;			//thiscall(TES*, NiVector3*)
	constexpr UInt32 kAddr_GetShapeMaterial = 0xC84F10;			//thiscall(bhkShape, shapeKey)

	static GroundQueryStats s_groundQueryStats;
	static UInt32 s_groundProbeRejects = 0;

	struct alignas(16) GroundRayHit
	{
		hkVector4 normal;
		float fraction;
		UInt32 unk14[3];
		SInt32 shapeKeys[8];
		UInt32 unk40[4];
		hkCdBody* rootCdBody;
		UInt32 unk54[3];
	};
	static_assert(sizeof(GroundRayHit) == 0x60);
	static_assert(offsetof(GroundRayHit, fraction) == 0x10);
	static_assert(offsetof(GroundRayHit, shapeKeys) == 0x20);
	static_assert(offsetof(GroundRayHit, rootCdBody) == 0x50);

	struct alignas(16) AllRayHitCollectorView
	{
		UInt32 vtable;
		float earlyOutFraction;
		UInt32 unk08[2];
		GroundRayHit* data;
		SInt32 count;
		UInt32 capacity;
		UInt32 unk1C;
	};
	static_assert(sizeof(AllRayHitCollectorView) == 0x20);
	static_assert(offsetof(AllRayHitCollectorView, data) == 0x10);
	static_assert(offsetof(AllRayHitCollectorView, count) == 0x14);
	static_assert(offsetof(AllRayHitCollectorView, capacity) == 0x18);


	//hkpAllRayHitCollector is an INPLACE collector, its ctor points the hit array at
	//this+0x20 and addRayHit writes 0x60-byte records there. a bare 0x20 view made that
	//buffer whatever followed in .bss and every probe sprayed records over plugin statics
	constexpr UInt32 kGroundCollectorInplace = 64;
	alignas(16) static UInt8 s_groundCollectorMem[0x20 + 0x60 * kGroundCollectorInplace];
	static auto& s_groundCollector = *(AllRayHitCollectorView*)s_groundCollectorMem;
	static bool s_groundCollectorReady = false;
	static bool s_groundQueryBusy = false;
	static UInt32 s_groundTraceSerial = 0;
	constexpr UInt32 kHkArrayCapacityMask = 0x3FFFFFFF;
	constexpr SInt32 kGroundHitSanityLimit = 4096;

	static void PrepareGroundCollector()
	{
		if (!s_groundCollectorReady) {
			((void(__thiscall*)(AllRayHitCollectorView*))kAddr_AllRayHitCollectorCtor)(
				&s_groundCollector);
			s_groundCollectorReady = true;
		} else {
			((void(__thiscall*)(AllRayHitCollectorView*))kAddr_AllRayHitCollectorReset)(
				&s_groundCollector);
		}
		if ((s_groundCollector.capacity & kHkArrayCapacityMask) > kGroundCollectorInplace
			&& s_groundCollector.data == (GroundRayHit*)(s_groundCollectorMem + 0x20))
			s_groundCollector.capacity = kGroundCollectorInplace
				| (s_groundCollector.capacity & ~kHkArrayCapacityMask);
	}

	void Reset()
	{
		if (s_groundCollectorReady && !s_groundQueryBusy)
			((void(__thiscall*)(AllRayHitCollectorView*))kAddr_AllRayHitCollectorReset)(
				&s_groundCollector);
		s_groundQueryStats = GroundQueryStats();
		s_groundProbeRejects = 0;
	}

	static int PickMaterialFromResult(UInt8* tes, hkCdBody* collidable,
		const SInt32* shapeKeys,
		float hitX, float hitY, float hitZ, bool* known = nullptr, UInt32* landTextureID = nullptr)
	{
		if (known) *known = false;
		if (landTextureID) *landTextureID = 0;
		UInt32 cfi = *(UInt32*)((UInt8*)collidable + 0x1C);
		if ((cfi >> 16) == 1) {
			NiVector3 hitPos = { hitX, hitY, hitZ };
			if (known || landTextureID) {
				//0x457880 uses this same lookup, then substitutes dirt for a missing texture
				auto texture = ThisCall<TESLandTexture*>(0x457720, tes, &hitPos);
				if (!texture) return known ? -1 : 2;
				if (known) *known = texture->materialType < kHavokMaterialCount;
				if (landTextureID) *landTextureID = texture->refID;
				return texture->materialType;
			}
			return (int)((UInt32(__thiscall*)(UInt8*, NiVector3*))kAddr_GetLandMaterial)(tes, &hitPos);
		}
		UInt8* shape = *(UInt8**)collidable;
		UInt8* bhkWrap = shape ? *(UInt8**)(shape + 8) : nullptr;
		SInt32 shapeKey = -1;
		for (int i = 0; i < 8; i++) {
			SInt32 k = shapeKeys[i];
			if (k == -1) break;
			shapeKey = k;
		}
		if (!bhkWrap) return 2;
		int material = (int)((UInt32(__thiscall*)(UInt8*, SInt32))kAddr_GetShapeMaterial)(bhkWrap, shapeKey);
		if (known) *known = material >= 0 && material < kHavokMaterialCount;
		return material;
	}

	void ResolveGroundTraceMaterial(GroundContactTrace& trace)
	{
		if (!trace.valid || !trace.collidable || trace.material >= 0) return;
		UInt8* tes = (UInt8*)TES::GetSingleton();
		if (!tes) return;
		trace.material = PickMaterialFromResult(tes, (hkCdBody*)trace.collidable,
			trace.shapeKeys, trace.rayX, trace.rayY, trace.hitZ);
	}

	static SuspensionContactShadow::SurfaceClass ClassifySurface(hkCdBody* cdBody, float normalZ)
	{
		hkpWorldObject* worldObject = cdBody->GetWorldObj();
		bool rigid = worldObject && worldObject->collisionType == 1;
		UInt8 motion = rigid ? ((hkpRigidBody*)worldObject)->motion.type : 0xFF;
		bool fixed = motion == hkpMotion::kMotionType_FixedRigid;
		UInt32 layer = worldObject ? worldObject->layerType & 0x7F : 0xFF;
		return SuspensionContactShadow::ClassifySupport(normalZ, rigid, fixed,
			layer == LAYER_TERRAIN || layer == LAYER_GROUND);
	}

	//the face turned toward the ray origin is one the suspension would stand on
	static bool StruckFaceSupports(hkCdBody* cdBody, const NiVector3& up, float nx, float ny, float nz,
		float dx, float dy, float dz)
	{
		float length = sqrtf(nx * nx + ny * ny + nz * nz);
		if (dx * nx + dy * ny + dz * nz > 0) length = -length;
		if (!std::isfinite(length) || fabsf(length) < 0.001f) return false;
		SuspensionContactShadow::SurfaceClass surface = ClassifySurface(cdBody,
			(up.x * nx + up.y * ny + up.z * nz) / length);
		return surface == SuspensionContactShadow::kLandscapeSupport
			|| surface == SuspensionContactShadow::kStaticSupport;
	}

	static GroundHitSelection::Rejection ClassifyGroundHit(const Context& context, hkCdBody* cdBody,
		TESObjectREFR* owner, TESObjectREFR* ignoreA, TESObjectREFR* ignoreB)
	{
		UInt8* worldObj = (UInt8*)cdBody - 0x10;
		if (worldObj == context.driveBody || (owner && (owner == ignoreA || owner == ignoreB)))
			return GroundHitSelection::kRejectSelf;
		UInt32 layer = *(UInt32*)((UInt8*)cdBody + 0x1C) & 0x7F;
		if (layer == LAYER_BIPED || layer == LAYER_DEADBIP || layer == LAYER_CHARCONTROLLER
			|| (owner && owner->IsActor()))
			return GroundHitSelection::kRejectActor;
		if (context.looseBody && context.looseBody(worldObj, owner))
			return GroundHitSelection::kRejectDynamic;
		return GroundHitSelection::kAccept;
	}

	static GroundHitSelection::Rejection ClassifyShadowSupport(hkCdBody* cdBody,
		const hkVector4& normal, float hitZ, float axleZ,
		SuspensionContactShadow::SurfaceClass* surfaceOut)
	{
		using namespace SuspensionContactShadow;
		if (surfaceOut) *surfaceOut = kInvalid;
		if (!cdBody || !Finite(hitZ) || !Finite(axleZ) || hitZ > axleZ)
			return GroundHitSelection::kRejectAboveAxle;
		float normalLength = sqrtf(normal.x * normal.x + normal.y * normal.y
			+ normal.z * normal.z);
		if (!Finite(normalLength) || normalLength < 0.001f)
			return GroundHitSelection::kRejectNonRigid;
		SuspensionContactShadow::SurfaceClass surface = ClassifySurface(cdBody, normal.z / normalLength);
		if (surfaceOut) *surfaceOut = surface;
		if (surface == kDynamicObstacle) return GroundHitSelection::kRejectDynamic;
		if (surface == kSteepObstacle) return GroundHitSelection::kRejectSteep;
		if (surface == kInvalid) return GroundHitSelection::kRejectNonRigid;
		return GroundHitSelection::kAccept;
	}

	bool ProbeGroundSelected(const Context& context, const GroundRequest& request,
		const GroundOutputs& output)
	{
		float x = request.position.x, y = request.position.y, z = request.position.z;
		UInt32 filterInfo = request.filterInfo;
		const auto* policy = request.policy;
		auto* ignoreA = request.ignoreA;
		auto* ignoreB = request.ignoreB;
		auto* outZ = output.height;
		auto* outMaterial = output.material;
		auto* outBaseForm = output.baseForm;
		auto* outOwnerRefID = output.ownerRefID;
		auto* outHkBody = output.body;
		auto* outNormal = output.normal;
		auto* outTrace = output.trace;
		float above = policy ? policy->above : 120.0f;
		float below = policy ? policy->below : 350.0f;
		if (output.materialKnown) *output.materialKnown = false;
		if (output.landTextureID) *output.landTextureID = 0;
		if (outBaseForm) *outBaseForm = nullptr;
		if (outOwnerRefID) *outOwnerRefID = 0;
		if (outHkBody) *outHkBody = nullptr;
		if (outNormal) *outNormal = { 0, 0, 0 };
		if (outTrace) {
			*outTrace = GroundContactTrace();
			outTrace->frame = context.frame;
			outTrace->serial = ++s_groundTraceSerial;
			outTrace->rayX = x;
			outTrace->rayY = y;
			outTrace->rayFromZ = z + above;
			outTrace->rayToZ = z - below;
			outTrace->queryFilterInfo = filterInfo;
		}
		UInt8* tes = (UInt8*)TES::GetSingleton();
		if (!tes || !outZ) {
			if (outTrace) outTrace->invalid = 1;
			return false;
		}
		if (s_groundQueryBusy) {
			s_groundQueryStats.busy++;
			if (outTrace) outTrace->busy = 1;
			return false;
		}
		s_groundQueryBusy = true;
		s_groundQueryStats.rays++;
		PrepareGroundCollector();
		NiVector3 from = { x, y, z + above };
		NiVector3 to = { x, y, z - below };
		bhkPickData pick;
		((void(__thiscall*)(bhkPickData*))kAddr_PickDataCtor)(&pick);
		((void(__thiscall*)(bhkPickData*, NiVector3*))kAddr_PickSetFrom)(&pick, &from);
		((void(__thiscall*)(bhkPickData*, NiVector3*))kAddr_PickSetTo)(&pick, &to);
		((void(__thiscall*)(bhkPickData*, UInt32))kAddr_PickSetFilter)(&pick, filterInfo);
		((void(__thiscall*)(bhkPickData*, AllRayHitCollectorView*))kAddr_PickSetCollector)(
			&pick, &s_groundCollector);
		((void*(__thiscall*)(UInt8*, bhkPickData*))kAddr_TESCastPick)(tes, &pick);

		bool result = false;
		do {
			if (pick.budgetExceeded) {
				s_groundQueryStats.budget++;
				if (outTrace) outTrace->budget = 1;
				break;
			}
			SInt32 count = s_groundCollector.count;
			UInt32 capacity = s_groundCollector.capacity & kHkArrayCapacityMask;
			if (outTrace && count > 0) outTrace->candidates = count;
			if (count < 0 || count > kGroundHitSanityLimit || (UInt32)count > capacity
				|| (count && !s_groundCollector.data)) {
				s_groundQueryStats.invalid++;
				if (outTrace) outTrace->invalid = 1;
				break;
			}
			s_groundQueryStats.hits += count;
			if ((UInt32)count > s_groundQueryStats.highWater)
				s_groundQueryStats.highWater = count;
			GroundHitSelection::Result selected;
			for (SInt32 i = 0; i < count; i++) {
				GroundRayHit& hit = s_groundCollector.data[i];
				if (!hit.rootCdBody) {
					selected.invalid++;
					continue;
				}
				TESObjectREFR* owner = HkWorldObjGetParentRef((UInt8*)hit.rootCdBody - 0x10);
				GroundHitSelection::Rejection rejection = ClassifyGroundHit(
					context, hit.rootCdBody, owner, ignoreA, ignoreB);
				if (rejection == GroundHitSelection::kAccept && policy && policy->ignoreWater
					&& (hit.rootCdBody->GetWorldObj()->layerType & 0x7F) == LAYER_WATER)
					rejection = GroundHitSelection::kRejectNonRigid;
				if (rejection == GroundHitSelection::kAccept && policy
					&& (policy->visualWheelSupport || policy->parkedSupport || policy->axleSupport)) {
					float hitZ = from.z + (to.z - from.z) * hit.fraction;
					bool foreignVehicle = (policy->visualWheelSupport || policy->parkedSupport) && owner && owner->baseForm
						&& context.isVehicleBase && context.isVehicleBase(owner->baseForm);
					rejection = GroundHitSelection::ClassifyVisualWheelSupport(
						hitZ, policy->axleZ, foreignVehicle);
				}
				if (rejection == GroundHitSelection::kAccept && policy && policy->vehicleReach
					&& policy->isVehicleRef && owner) {
					float hitZ = from.z + (to.z - from.z) * hit.fraction;
					if (!(hitZ <= policy->vehicleReachZ) && policy->isVehicleRef(owner))
						rejection = GroundHitSelection::kRejectAboveAxle;
				}
				if (rejection == GroundHitSelection::kAccept && policy
					&& (policy->suspensionShadow || policy->parkedSupport)) {
					float hitZ = from.z + (to.z - from.z) * hit.fraction;
					rejection = ClassifyShadowSupport(hit.rootCdBody, hit.normal,
						hitZ, policy->axleZ, nullptr);
				}
				GroundHitSelection::Consider(selected, i, hit.fraction,
					rejection);
			}
			s_groundQueryStats.selfRejected += selected.self;
			s_groundQueryStats.actorRejected += selected.actor;
			s_groundQueryStats.foreignVehicleRejected += selected.foreignVehicle;
			s_groundQueryStats.aboveAxleRejected += selected.aboveAxle;
			s_groundQueryStats.invalid += selected.invalid;
			if (outTrace) {
				outTrace->selfRejected = selected.self;
				outTrace->actorRejected = selected.actor;
				outTrace->foreignVehicleRejected = selected.foreignVehicle;
				outTrace->aboveAxleRejected = selected.aboveAxle;
				outTrace->dynamicRejected = selected.dynamic;
				outTrace->steepRejected = selected.steep;
				outTrace->nonRigidRejected = selected.nonRigid;
				outTrace->invalid = selected.invalid;
			}
			s_groundProbeRejects += selected.self + selected.actor
				+ selected.foreignVehicle + selected.aboveAxle
				+ selected.dynamic + selected.steep + selected.nonRigid;
			if (selected.index < 0) break;

			GroundRayHit hit;
			memcpy(&hit, &s_groundCollector.data[selected.index], sizeof(hit));
			TESObjectREFR* owner = HkWorldObjGetParentRef((UInt8*)hit.rootCdBody - 0x10);
			if (outBaseForm && owner) *outBaseForm = owner->baseForm;
			if (outOwnerRefID && owner) *outOwnerRefID = owner->refID;
			if (outHkBody) *outHkBody = (UInt8*)hit.rootCdBody - 0x10;
			if (outNormal) {
				outNormal->x = hit.normal.x;
				outNormal->y = hit.normal.y;
				outNormal->z = hit.normal.z;
			}
			*outZ = from.z + (to.z - from.z) * hit.fraction;
			int material = -1;
			if (outMaterial || output.materialKnown || output.landTextureID)
				material = PickMaterialFromResult(tes, hit.rootCdBody,
					hit.shapeKeys, x, y, *outZ, output.materialKnown, output.landTextureID);
			if (outMaterial) *outMaterial = material;
			if (outTrace) {
				outTrace->valid = true;
				outTrace->hitZ = *outZ;
				outTrace->fraction = hit.fraction;
				outTrace->normal.x = hit.normal.x;
				outTrace->normal.y = hit.normal.y;
				outTrace->normal.z = hit.normal.z;
				outTrace->ownerRefID = owner ? owner->refID : 0;
				outTrace->ownerBaseID = owner && owner->baseForm
					? owner->baseForm->refID : 0;
				outTrace->body = (UInt8*)hit.rootCdBody - 0x10;
				outTrace->collidable = (UInt8*)hit.rootCdBody;
				outTrace->hitFilterInfo = *(UInt32*)((UInt8*)hit.rootCdBody + 0x1C);
				outTrace->layer = outTrace->hitFilterInfo & 0x7F;
				outTrace->material = material;
				hkpWorldObject* hitWorld = hit.rootCdBody->GetWorldObj();
				outTrace->collisionType = hitWorld ? hitWorld->collisionType : 0xFF;
				outTrace->motionType = hitWorld && hitWorld->collisionType == 1
					? ((hkpRigidBody*)hitWorld)->motion.type : 0xFF;
				if (policy && policy->suspensionShadow) {
					SuspensionContactShadow::SurfaceClass surface;
					ClassifyShadowSupport(hit.rootCdBody, hit.normal, *outZ,
						policy->axleZ, &surface);
					outTrace->surfaceClass = (UInt8)surface;
				}
				memcpy(outTrace->shapeKeys, hit.shapeKeys, sizeof(hit.shapeKeys));
			}
			s_groundQueryStats.accepted++;
			result = true;
		} while (false);
		s_groundQueryBusy = false;
		return result;
	}

	static bool PickSupportRay(UInt8* tes, const Context& context, const RayRequest& request,
		bhkPickData& pick)
	{
		if (s_groundQueryBusy) {
			s_groundQueryStats.busy++;
			return false;
		}
		s_groundQueryBusy = true;
		struct Guard {
			~Guard() { s_groundQueryBusy = false; }
		} guard;
		PrepareGroundCollector();
		//native all-hit casting keeps thin surfaces immediately behind an excluded hull
		((void(__thiscall*)(bhkPickData*, AllRayHitCollectorView*))kAddr_PickSetCollector)(
			&pick, &s_groundCollector);
		((void*(__thiscall*)(UInt8*, bhkPickData*))kAddr_TESCastPick)(tes, &pick);
		if (pick.budgetExceeded) return true;
		SInt32 count = s_groundCollector.count;
		UInt32 capacity = s_groundCollector.capacity & kHkArrayCapacityMask;
		if (count < 0 || count > kGroundHitSanityLimit || (UInt32)count > capacity
			|| (count && !s_groundCollector.data)) {
			s_groundQueryStats.invalid++;
			return false;
		}
		pick.rootCollidable = nullptr;
		pick.fraction = 1;
		for (SInt32 i = 0; i < count; ++i) {
			const GroundRayHit& hit = s_groundCollector.data[i];
			if (!hit.rootCdBody || !std::isfinite(hit.fraction) || hit.fraction < 0 || hit.fraction > 1) {
				s_groundQueryStats.invalid++;
				continue;
			}
			if (pick.rootCollidable && hit.fraction >= pick.fraction) continue;
			UInt8* body = (UInt8*)hit.rootCdBody - 0x10;
			if (request.skipDriveBody && body == context.driveBody) continue;
			TESObjectREFR* owner = HkWorldObjGetParentRef(body);
			if (owner && ((request.ignoreActors && owner->IsActor()) || (owner->refID && (owner->refID == request.ignoreA || owner->refID == request.ignoreB)))) continue;
			if (context.looseBody && context.looseBody(body, owner)) continue;
			pick.rootCollidable = hit.rootCdBody;
			pick.fraction = hit.fraction;
			pick.normal = hit.normal;
			memcpy(pick.shapeKeys, hit.shapeKeys, sizeof(pick.shapeKeys));
		}
		return true;
	}

	//a cast continues past the drive body and each loose body it meets, at most this often
	constexpr int kRayPasses = 8;

	static bool ProbeRayPass(const Context& context, const RayRequest& request,
		const RayOutputs& output, int passes, bool supportRay = false)
	{
		float x0 = request.from.x, y0 = request.from.y, z0 = request.from.z;
		float x1 = request.to.x, y1 = request.to.y, z1 = request.to.z;
		UInt32 filterInfo = request.filterInfo;
		bool skipDriveBody = request.skipDriveBody;
		auto* outFrac = output.fraction;
		auto* outActorRefID = output.actorRefID;
		auto* outOwner = output.owner;
		auto* outMaterial = output.material;
		auto* outHkBody = output.body;
		auto* outNormal = output.normal;
		auto* outComplete = output.complete;
		auto* outSupport = output.support;
		auto* outOwnerRefID = output.ownerRefID;
		if (outOwnerRefID) *outOwnerRefID = 0;
		if (output.landTextureID) *output.landTextureID = 0;
		if (outComplete) *outComplete = false;
		if (outSupport) *outSupport = false;
		if (outActorRefID) *outActorRefID = 0;
		if (outOwner) *outOwner = nullptr;
		if (outMaterial) *outMaterial = -1;
		if (outHkBody) *outHkBody = nullptr;
		if (outNormal) *outNormal = { 0, 0, 0 };
		UInt8* tes = (UInt8*)TES::GetSingleton();
		if (!tes) return false;
		bhkPickData pick;
		((void(__thiscall*)(bhkPickData*))kAddr_PickDataCtor)(&pick);
		for (int i = 0; i < 8; i++)
			pick.shapeKeys[i] = -1;
		NiVector3 from = { x0, y0, z0 };
		NiVector3 to = { x1, y1, z1 };
		((void(__thiscall*)(bhkPickData*, NiVector3*))kAddr_PickSetFrom)(&pick, &from);
		((void(__thiscall*)(bhkPickData*, NiVector3*))kAddr_PickSetTo)(&pick, &to);
		((void(__thiscall*)(bhkPickData*, UInt32))kAddr_PickSetFilter)(&pick, filterInfo);
		UInt8* pickedNode = nullptr;
		if (supportRay) {
			if (!PickSupportRay(tes, context, request, pick)) return false;
		} else {
			pickedNode = ((UInt8 * (__thiscall*)(UInt8*, bhkPickData*))
					kAddr_TESCastPick)(tes, &pick);
		}
		if (pick.budgetExceeded) {
			s_groundQueryStats.budget++;
			return false;
		}
		if (outComplete) *outComplete = true;
		UInt8* collidable = (UInt8*)pick.rootCollidable;
		if (!collidable) return false;
		//the drive proxy hull occludes every probe from inside the vehicle, which parked the
		//car on top of its own invisible collision. continue the cast past it
		bool pass = !supportRay && skipDriveBody && context.driveBody && collidable - 0x10 == context.driveBody;
		if (!supportRay && !pass && (request.ignoreA || request.ignoreB || request.ignoreActors)) {
			TESObjectREFR* owner = ((hkCdBody*)collidable)->GetParentRef();
			if (!owner && pickedNode) owner = CdeclCall<TESObjectREFR*>(0x56F930, pickedNode);
			pass = owner && ((request.ignoreActors && owner->IsActor()) || (owner->refID && (owner->refID == request.ignoreA || owner->refID == request.ignoreB)));
		}
		if (!supportRay && !pass && context.looseBody)
			pass = context.looseBody(collidable - 0x10, HkWorldObjGetParentRef(collidable - 0x10));
		if (pass) {
			float f = pick.fraction;
			if (!std::isfinite(f) || f < 0 || passes <= 1) {
				if (outComplete) *outComplete = false;
				return false;
			}
			//a skipped body at the ray's end leaves nothing further to strike
			if (f > 0.98f) return false;
			float nf = f + 0.01f;
			float sx = x0 + (x1 - x0) * nf, sy = y0 + (y1 - y0) * nf, sz = z0 + (z1 - z0) * nf;
			if (!ProbeRayPass(context, {{sx, sy, sz}, request.to, filterInfo, skipDriveBody, request.ignoreA, request.ignoreB, request.ignoreActors}, output, passes - 1))
				return false;
			*outFrac = nf + (1.0f - nf) * *outFrac;
			return true;
		}
		*outFrac = pick.fraction;
		if (outHkBody) *outHkBody = collidable - 0x10;
		if (outNormal) {
			outNormal->x = pick.normal.x;
			outNormal->y = pick.normal.y;
			outNormal->z = pick.normal.z;
		}
		if (outSupport)
			*outSupport = StruckFaceSupports((hkCdBody*)collidable, context.up,
				pick.normal.x, pick.normal.y, pick.normal.z,
				x1 - x0, y1 - y0, z1 - z0);
		if (outActorRefID || outOwner || outOwnerRefID) {
			TESObjectREFR* owner = HkWorldObjGetParentRef(collidable - 0x10);
			if (!owner && pickedNode) owner = SceneNodeGetParentRef(pickedNode);
			if (outOwner) *outOwner = owner;
			if (outOwnerRefID && owner) *outOwnerRefID = owner->refID;
			if (outActorRefID && owner && owner->IsActor()) *outActorRefID = owner->refID;
		}
		if (outMaterial || output.landTextureID) {
			float frac = *outFrac;
			int material = PickMaterialFromResult(tes, (hkCdBody*)collidable, pick.shapeKeys,
				x0 + (x1 - x0) * frac, y0 + (y1 - y0) * frac, z0 + (z1 - z0) * frac,
				nullptr, output.landTextureID);
			if (outMaterial) *outMaterial = material;
		}
		return true;
	}

	bool ProbeRay(const Context& context, const RayRequest& request, const RayOutputs& output)
	{
		return ProbeRayPass(context, request, output, kRayPasses);
	}

	bool ProbeSupportRay(const Context& context, const RayRequest& request, const RayOutputs& output)
	{
		return ProbeRayPass(context, request, output, 1, true);
	}

	bool ProbeWaterHeight(const NiVector3& position, TESObjectCELL* cell, float& height)
	{
		height = -FLT_MAX;
		if (!cell || !std::isfinite(position.x) || !std::isfinite(position.y)
			|| !std::isfinite(position.z)) return false;
		if (cell->worldSpace) cell = cell->worldSpace->GetCellAtPos(position.PS());
		TES* tes = TES::GetSingleton();
		if (!tes || !cell || cell->loadingStage != TESObjectCELL::kState_Attached) return false;
		height = ThisCall<float>(0x45CBC0, tes, &position, cell);
		return VehicleWater::ValidWaterHeight(height);
	}

	bool ProbeNavmesh(const NiVector3& position, TESObjectCELL* cell)
	{
		if (!cell || !std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) return false;
		NiVector3 point = position;
		float floor = 0;
		//0x6D97B0 cdecl(point, cell, worldspace, height out), with a worldspace the cell is the point's own
		return CdeclCall<bool>(0x6D97B0, &point, cell, cell->worldSpace, &floor);
	}

	const GroundQueryStats& Stats() { return s_groundQueryStats; }
	UInt32 RejectCount() { return s_groundProbeRejects; }
	void ResetStats() { s_groundQueryStats = {}; }
	void ResetRejectCount() { s_groundProbeRejects = 0; }
	void RestoreTelemetry(const GroundQueryStats& stats, UInt32 rejects)
	{
		s_groundQueryStats = stats;
		s_groundProbeRejects = rejects;
	}
}
