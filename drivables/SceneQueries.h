#pragma once

class TESForm;
class TESObjectREFR;
class TESObjectCELL;

namespace Drivables
{
	struct GroundQueryStats
	{
		UInt32 rays = 0;
		UInt32 hits = 0;
		UInt32 accepted = 0;
		UInt32 selfRejected = 0;
		UInt32 actorRejected = 0;
		UInt32 foreignVehicleRejected = 0;
		UInt32 aboveAxleRejected = 0;
		UInt32 invalid = 0;
		UInt32 budget = 0;
		UInt32 busy = 0;
		UInt32 highWater = 0;
	};

	struct GroundContactTrace
	{
		bool valid = false;
		UInt32 frame = 0, serial = 0;
		float rayX = 0, rayY = 0;
		float rayFromZ = 0, rayToZ = 0, hitZ = 0;
		float fraction = 0;
		NiVector3 normal = {};
		UInt32 ownerRefID = 0, ownerBaseID = 0;
		UInt8* body = nullptr;
		UInt8* collidable = nullptr;
		UInt32 queryFilterInfo = 0, hitFilterInfo = 0, layer = 0;
		int material = -1;
		UInt8 collisionType = 0xFF, motionType = 0xFF, surfaceClass = 0;
		SInt32 shapeKeys[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
		UInt32 candidates = 0;
		UInt32 selfRejected = 0, actorRejected = 0;
		UInt32 foreignVehicleRejected = 0, aboveAxleRejected = 0;
		UInt32 dynamicRejected = 0, steepRejected = 0, nonRigidRejected = 0;
		UInt32 invalid = 0;
		UInt32 budget = 0, busy = 0;
	};

	struct GroundProbePolicy
	{
		bool visualWheelSupport = false;
		bool axleSupport = false;
		bool suspensionShadow = false;
		bool parkedSupport = false;
		float axleZ = 0;
		float above = 120;
		float below = 350;
		bool ignoreWater = false;
		//a vehicle surface above this is a face for the climb, not tyre support
		bool vehicleReach = false;
		float vehicleReachZ = 0;
		bool (*isVehicleRef)(TESObjectREFR*) = nullptr;
	};

}

namespace Drivables::SceneQueries
{
	struct Context
	{
		UInt8* driveBody = nullptr;
		UInt32 frame = 0;
		bool (*isVehicleBase)(TESForm*) = nullptr;
		//the up a struck face is judged against for support
		NiVector3 up = NiVector3(0, 0, 1);
		//a body this vehicle bats aside, its probes see through it
		bool (*looseBody)(UInt8* body, TESObjectREFR* owner) = nullptr;
	};

	struct GroundRequest
	{
		NiVector3 position;
		UInt32 filterInfo;
		TESObjectREFR* ignoreA = nullptr;
		TESObjectREFR* ignoreB = nullptr;
		const GroundProbePolicy* policy = nullptr;
	};

	//optional destinations preserve lazy material lookup and miss initialization
	struct GroundOutputs
	{
		float* height;
		int* material = nullptr;
		TESForm** baseForm = nullptr;
		UInt32* ownerRefID = nullptr;
		UInt8** body = nullptr;
		NiVector3* normal = nullptr;
		GroundContactTrace* trace = nullptr;
		bool* materialKnown = nullptr;
		UInt32* landTextureID = nullptr;
	};

	struct RayRequest
	{
		NiVector3 from;
		NiVector3 to;
		UInt32 filterInfo;
		bool skipDriveBody = true;
		UInt32 ignoreA = 0, ignoreB = 0;
		bool ignoreActors = false;
	};

	struct RayOutputs
	{
		float* fraction;
		UInt32* actorRefID = nullptr;
		TESObjectREFR** owner = nullptr;
		int* material = nullptr;
		UInt8** body = nullptr;
		NiVector3* normal = nullptr;
		bool* complete = nullptr;
		//the struck face is one the suspension would stand on
		bool* support = nullptr;
		UInt32* ownerRefID = nullptr;
		UInt32* landTextureID = nullptr;
	};

	bool ProbeGroundSelected(const Context& context, const GroundRequest& request,
		const GroundOutputs& output);
	bool ProbeRay(const Context& context, const RayRequest& request, const RayOutputs& output);
	bool ProbeSupportRay(const Context& context, const RayRequest& request, const RayOutputs& output);
	bool ProbeWaterHeight(const NiVector3& position, TESObjectCELL* cell, float& height);
	//the point lies inside a triangle of the loaded navmesh that stands no more than 64 over it and no more than 180 under it
	bool ProbeNavmesh(const NiVector3& position, TESObjectCELL* cell);
	void ResolveGroundTraceMaterial(GroundContactTrace& trace);
	void Reset();
	const GroundQueryStats& Stats();
	UInt32 RejectCount();
	void ResetStats();
	void ResetRejectCount();
	void RestoreTelemetry(const GroundQueryStats& stats, UInt32 rejects);
}
