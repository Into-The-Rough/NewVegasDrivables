#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "TempParticle.h"
#include <cstddef>

namespace Drivables::TempParticle
{
	struct ParticleView { unsigned char prefix[0x18]; NiAVObject* node; };
	static_assert(offsetof(ParticleView, node) == 0x18, "BSTempEffectParticle::Init node");

	bool Spawn(TESObjectCELL* cell, const char* path, Matrix rotation, Point point, float lifetime, float scale,
		NiAVObject* follow)
	{
		constexpr unsigned kEffectsChild = 4, kReuseOrClone = 3;
		if (!cell || !ThisCall<NiNode*>(0x456FC0, cell, kEffectsChild)) return false;
		//0x689210 consumes 9+3 trivial stack floats; the engine owns even failed effects
		auto effect = CdeclCall<ParticleView*>(0x689210, cell, lifetime, path,
			rotation, point, scale, kReuseOrClone, follow);
		return effect && effect->node;
	}
}
