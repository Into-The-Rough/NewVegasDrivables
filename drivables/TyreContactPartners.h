#pragma once

class TESObjectREFR;

namespace Drivables { struct Config; }

namespace Drivables::TyreContactPartners
{
	void Publish(TESObjectREFR* vehicle, const Config& config);
	void Clear();
	bool Accepts(const void* body);
	bool TyreKey(const void* leafCdBody);
	bool Meets(const void* leafCdBody, const void* ours, const void* otherBody, bool fixed, const void* contactPoint);
	bool Ignores(const void* castShape, const void* leafCdBody, const void* otherBody);
}
