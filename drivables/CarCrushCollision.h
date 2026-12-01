#pragma once
#include "../dynamics/CarCrushField.h"
namespace Drivables::CarCrushCollisionMesh { struct Asset; }

namespace Drivables::CarCrushCollision
{
	struct State;
	State* Bind(TESObjectREFR* ref,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,const CarCrushCollisionMesh::Asset* asset=nullptr);
	bool CanPrepare(State& state,NiNode* root);
	bool Prepare(State& state,NiNode* root,NiTransform& frame);
	bool Healthy(const State& state,NiNode* root);
	void Commit(State& state);
	bool Update(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,float dt,bool allowBuild);
	void AccumulatePressure(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,
		const CarCrushField::Belt& belt,float slack,float (&weights)[CarCrushField::kCells]);
	bool Release(State*& state);
}
