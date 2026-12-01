#pragma once

class TESObjectREFR;
struct hkCdBody;

namespace Drivables::RaceActorCollision
{
	void Bind(unsigned vehicle, unsigned hull);
	void Forget(unsigned vehicle);
	void Reset();
	bool Ignores(unsigned vehicle, TESObjectREFR* other);
	bool IgnorePair(const hkCdBody* first, const hkCdBody* second);
}
