#pragma once
namespace Drivables::CarCrushCollisionMesh { struct Asset; }

namespace Drivables::CarCrush
{
	bool Init();
	void BeginFrame();
	void RequirePreparation(UInt32 id, const NiVector3& position);
	void Update();
	void Reset();
	bool IsBound(UInt32 id);
	unsigned CopyBound(UInt32* out,unsigned capacity);
	bool IsReady(UInt32 id);
	bool TryClaim(UInt32 id);
	bool IsClaiming(UInt32 id);
	bool IsCrushed(UInt32 id);
	bool Loadable(TESObjectREFR* ref);
	const CarCrushCollisionMesh::Asset* ReleaseForLoading(UInt32 id, const char** model, const char** marker);
	//how far a pressed track runs across a pressed car, as a share of its length or width, 0 for a car not pressed
	float Flattened(UInt32 id);
	bool NearBound(const NiVector3& point,float range);
}
