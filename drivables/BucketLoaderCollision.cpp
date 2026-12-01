#ifndef BUCKET_LOADER_COLLISION_TEST
#include "internal/prefix.h"
#include "internal/BucketLoaderHavok.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#endif
#include "BucketLoaderCollision.h"
#include <cmath>

namespace Drivables::BucketLoaderCollision
{
	constexpr UInt32 kBorrowedArray = 0x80000000;
	void Release(bhkShape* shape) { NiReleaseObject(shape); }

	bhkShape* Build(hkpShape* chassis, hkpShape* const parts[3], const NiTransform relative[3])
	{
		if (!chassis || !chassis->shape) return nullptr;
		for (unsigned i = 0; i < 3; ++i) {
			if (!parts[i] || !parts[i]->shape || std::fabs(relative[i].scale - 1) > .001f) return nullptr;
			const float* values = (const float*)&relative[i];
			for (unsigned j = 0; j < sizeof(NiTransform) / sizeof(float); ++j)
				if (!std::isfinite(values[j])) return nullptr;
		}
		bhkShape* transformed[3] = {};
		struct Guard { bhkShape** parts; ~Guard() { for (unsigned i = 0; i < 3; ++i) Release(parts[i]); } } guard{ transformed };
		hkpShape* children[4] = { chassis };
		for (unsigned i = 0; i < 3; ++i) {
			NiReplaceObject(&transformed[i], CdeclCall<bhkShape*>(0xC8C090));
			if (!transformed[i]) return nullptr;
			BucketLoaderHavok::TransformInfo info = {};
			info.child = parts[i];
			info.material = parts[i]->shape->materialType;
			transformed[i]->materialType = info.material;
			for (unsigned col = 0; col < 3; ++col)
				for (unsigned row = 0; row < 3; ++row)
					info.transform.rotation.cr[col][row] = relative[i].rotate.cr[row][col];
			info.transform.translation = hkVector4(relative[i].translate.x / kGameUnitsPerHavok,
				relative[i].translate.y / kGameUnitsPerHavok, relative[i].translate.z / kGameUnitsPerHavok, 0);
			//native init owns the aligned havok allocation and retains both child shape and wrapper
			ThisCall<void>(0xC8C5B0, transformed[i], &info);
			children[i + 1] = (hkpShape*)transformed[i]->refObject;
			if (!children[i + 1]) return nullptr;
		}
		bhkShape* result = nullptr;
		NiReplaceObject(&result, CdeclCall<bhkShape*>(0xC8AE60));
		if (!result) return nullptr;
		BucketLoaderHavok::ListInfo info = {};
		info.material = chassis->shape->materialType;
		result->materialType = info.material;
		info.children = children;
		info.count = 4;
		info.capacity = info.filterCapacity = kBorrowedArray;
		//init copies this borrowed array; its native link owns the child wrappers
		ThisCall<void>(0xC8B090, result, &info);
		if (result->refObject) return result;
		Release(result);
		return nullptr;
	}

	bool Replace(hkpRigidBody* body, bhkShape* shape)
	{
		if (!body || !body->pWorld || body->pWorld->criticalOperationsLockCount || !shape
			|| !shape->refObject || !body->cdBody.shape || !body->cdBody.shape->shape) return false;
		if (body->cdBody.shape == shape->refObject) return true;
		bhkShape* previous = body->cdBody.shape->shape;
		bhkShape* owned = nullptr;
		//setshape changes havok references only; balance bhkworldobject::link's wrapper ownership
		NiReplaceObject(&owned, shape);
		body->SetShape((hkpShape*)shape->refObject);
		Release(previous);
		return true;
	}
}
