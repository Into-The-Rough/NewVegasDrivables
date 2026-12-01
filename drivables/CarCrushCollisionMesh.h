#pragma once
#include "dynamics/CarCrushField.h"
#include "internal/CarCrushHavok.h"
#include <vector>

namespace Drivables::CarCrushCollisionMesh
{
	struct Source {
		UInt32 depth=0;
		UInt16 path[16]{};
		std::vector<NiVector3> vertices;
		std::vector<CarCrushHavok::Triangle> triangles;
		std::vector<CarCrushHavok::Subshape> subshapes;
	};
	struct Asset { std::vector<Source> bodies; };
	struct State;
	bool Load(Asset& asset,const char* path,const char* model,const UInt8* digest);
	State* Bind(TESObjectREFR* ref,NiNode* root,const Asset& asset);
	bool CanPrepare(State& state,NiNode* root);
	bool Prepare(State& state,NiNode* root,NiTransform& frame);
	bool Healthy(const State& state,NiNode* root);
	void Commit(State& state);
	bool CountBodies(NiAVObject* root,unsigned& count);
	NiAVObject* Find(NiNode* root,const Source& source);
	bool Update(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,float dt,bool allowBuild);
	void AccumulatePressure(State& state,NiNode* root,NiTransform& frame,const CarCrushField::Grid& field,
		const CarCrushField::Belt& belt,float slack,float (&weights)[CarCrushField::kCells]);
	bool Release(State*& state);
}
