#pragma once
namespace Drivables::BucketLoaderProbe { struct WakeTarget; }
namespace Drivables::BucketLoaderLoads
{
	bool Supports(TESObjectREFR* ref);
	bool Prepared(TESObjectREFR* ref);
	bool Wake(const BucketLoaderProbe::WakeTarget& target);
	void Reset();
}
