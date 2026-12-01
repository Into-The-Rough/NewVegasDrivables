#pragma once

struct AnimData;
class TESIdleForm;

namespace HorsePivotNative
{
	constexpr float kReleaseSeconds = 2.0f / 3.0f;
	bool Active(AnimData* data, bool rider);
	bool Ready(AnimData* data);
	bool Stop(AnimData* data, TESIdleForm* form, TESIdleForm* returnTo = nullptr);
}
