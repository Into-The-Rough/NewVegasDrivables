#include <cmath>
#include <cstdint>

struct hkVector4 { float x = 0, y = 0, z = 0, w = 0; };

struct hkpRigidBody {
	struct {
		struct {
			struct { hkVector4 translation; } transform;
		} motionState;

		hkVector4 linVelocity, angVelocity;
		unsigned writes = 0;

		void SetLinearVelocity(hkVector4* value)
		{
			linVelocity = *value;
			++writes;
		}

		void SetAngularVelocity(hkVector4* value)
		{
			angVelocity = *value;
			++writes;
		}
	} motion;
};
struct NiAVObject;
static hkpRigidBody pauseBody, replacementBody;
static void* s_hkBody = &pauseBody;
static bool pausePhysics = false, pauseHull = true;
static unsigned pauseWorld = 1;

static bool HkActive() { return pausePhysics; }
static unsigned pauseForgets = 0;

namespace Drivables {
	namespace OneBody {
		bool IsHull(unsigned) { return pauseHull; }
	}

	unsigned SpawnedActorWorld() { return pauseWorld; }

	void HkForgetRates() { ++pauseForgets; }

	unsigned char* HkResolveBody(TESObjectREFR*, unsigned char** wrapper, NiAVObject** root)
	{
		*wrapper = nullptr;
		*root = nullptr;
		return static_cast<unsigned char*>(s_hkBody);
	}
}
