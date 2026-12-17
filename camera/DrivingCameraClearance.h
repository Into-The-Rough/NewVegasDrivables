#pragma once

class NiAVObject;
class NiCamera;
class PlayerCharacter;
class hkpWorldObject;
struct NiVector3;

namespace Drivables::DrivingCameraClearance
{
	enum Status : unsigned
	{
		Inactive, Clear, Retracted, Holding, MissingAnchor, MissingQuery,
		UnsupportedFrustum,
		InvalidQuery,
		StartBlocked,
		ExternalCollisionPolicy,
		Fallback
	};

	struct Sample
	{
		Status status = Inactive;
		unsigned owner = 0, frame = 0, queries = 0;
		float desired = 0, published = 0, sphereRadius = 0, nearRadius = 0;
		float fraction = 1;
		unsigned hitRef = 0, nativeHitRef = 0;
		float requested = 0, nativeDistance = 0;
	};

	bool InitHooks();
	void Reset();
	void HorseExit(unsigned horseID);
	//ignored bodies are the ridden craft's own: the sweep passes through them to whatever lies beyond
	void Apply(PlayerCharacter* player, NiAVObject* camera, NiCamera* view,
		unsigned owner, unsigned frame, float dt,
		const hkpWorldObject* const* ignore = nullptr, unsigned ignoreCount = 0);
	const Sample& Read();
	//engine sweep hits on the ridden craft stepped past since load
	unsigned EngineSteps();
	unsigned ActorSkips();
	bool HorseExitPath(PlayerCharacter* player, unsigned horse, const NiVector3& previous, const NiVector3& desired, const NiVector3& native);
	bool HandoffPath(PlayerCharacter* player, const NiVector3& from, const NiVector3& to);
}
