#include "../internal/prefix.h"
#include "../camera/CameraTransitionMotion.h"
#include <cstdio>
#include <limits>

namespace CameraCollisionTest
{
	struct Actor
	{
		NiVector3 position = { 54382.9f, 151578.8f, 4666.1f };
		bool IsThirdPerson() const { return true; }
	};

	struct PlayerCharacter : Actor
	{
		static PlayerCharacter* GetSingleton();
	};

	static PlayerCharacter player;
	static bool present = true, hit = false;
	static float hitFraction = 1;
	static UInt32 hitActor = 0, probeCalls = 0;
	PlayerCharacter* PlayerCharacter::GetSingleton() { return present ? &player : nullptr; }

	static UInt32* __fastcall FilterInfo(Actor*, void*, UInt32* out)
	{
		*out = 0;
		return out;
	}
	static const UInt32 kAddr_GetActorFilterInfo = reinterpret_cast<UInt32>(&FilterInfo);

	static bool ProbeRay(float, float, float, float, float, float, UInt32,
		float* fraction, UInt32* actor)
	{
		probeCalls++;
		*fraction = hitFraction;
		*actor = hitActor;
		return hit;
	}

	//extracted from drivecamera.cpp at test time; only engine queries above are mocked
#include <CameraTransitionCollisionOffset.inc>

	static int failures = 0;
	static void Check(bool pass, const char* name)
	{
		std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
		if (!pass) failures++;
	}
	static bool Zero(const NiVector3& value)
	{
		return value.x == 0 && value.y == 0 && value.z == 0;
	}

	static int Run()
	{
		NiVector3 desired = { player.position.x + 300, player.position.y, player.position.z + 60 };
		Check(Zero(CameraTransitionCollisionOffset(desired, 0)), "entry start explicitly returns zero");
		Check(Zero(CameraTransitionCollisionOffset(desired, 0.12f)), "entry envelope boundary returns zero");
		Check(Zero(CameraTransitionCollisionOffset(desired, 1)), "handoff endpoint returns zero");
		present = false;
		Check(Zero(CameraTransitionCollisionOffset(desired, 0.5f)), "missing player returns zero");
		present = true;
		Check(Zero(CameraTransitionCollisionOffset(player.position, 0.5f)), "short ray returns zero");
		NiVector3 invalid = desired;
		invalid.x = std::numeric_limits<float>::quiet_NaN();
		Check(Zero(CameraTransitionCollisionOffset(invalid, 0.5f)), "invalid distance returns zero");
		Check(probeCalls == 0, "skipped queries never call the ray probe");
		bool clear = true;
		for (int i = 0; i < 100; i++) {
			NiVector3 offset = CameraTransitionCollisionOffset(desired, 0.5f);
			clear &= Zero(offset);
		}
		Check(clear, "clear-path mount never adds world coordinates as correction");
		Check(Zero(CameraTransitionCollisionOffset(desired, 0.5f)), "ray miss returns zero");
		hit = true;
		hitFraction = 0.5f;
		hitActor = 42;
		Check(Zero(CameraTransitionCollisionOffset(desired, 0.5f)), "actor hit returns zero");
		hitActor = 0;
		hitFraction = 0.99f;
		Check(Zero(CameraTransitionCollisionOffset(desired, 0.5f)), "near-end hit returns zero");
		hitFraction = 0.5f;
		NiVector3 offset = CameraTransitionCollisionOffset(desired, 0.5f);
		Check(std::fabs(offset.x + 134.5f) < 0.01f && offset.y == 0 && offset.z == 0,
			"obstruction returns a relative offset, not a world position");
		CameraTransitionMotion::CollisionCorrection<NiVector3> correction;
		Check(Zero(correction.offset), "native vector correction starts at zero");
		correction.Update(offset, 1.0f / 60);
		Check(correction.offset.x < 0 && correction.offset.x >= -6.001f,
			"native vector exit correction advances within its speed limit");
		correction = {};
		Check(Zero(correction.offset), "native vector correction resets to zero");
		return failures ? 1 : 0;
	}
}

int main() { return CameraCollisionTest::Run(); }
