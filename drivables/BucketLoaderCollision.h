#pragma once
class bhkShape;
class hkpShape;
class hkpRigidBody;
struct NiTransform;

namespace Drivables::BucketLoaderCollision
{
	bhkShape* Build(hkpShape* chassis, hkpShape* const parts[3], const NiTransform relative[3]);
	bool Replace(hkpRigidBody* body, bhkShape* shape);
	void Release(bhkShape* shape);
}
