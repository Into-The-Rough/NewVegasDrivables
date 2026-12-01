#pragma once
#include <cstdint>
struct NVSESerializationInterface;
class TESObjectREFR;

namespace Drivables::HorseCoat
{
	struct View {
		bool enabled = false, sampled = false;
		float dirt = 0, wet = 0, sweat = 0;
	};
	View Inspect(unsigned refID, TESObjectREFR* current);
	using BrushToken = std::uint64_t;
	float Dirt(unsigned refID);
	BrushToken BeginBrush(unsigned refID);
	float CompleteBrush(BrushToken token, bool completed);
	void Observe(unsigned refID);
	void Exertion(unsigned refID, float effort, float dt);
	void Support(unsigned refID, bool dusty, float ground, float water);
	void Update(float dt, bool playing, bool enabled);
	void ResetVisuals();
	void Forget(unsigned refID);
	void Save(NVSESerializationInterface* ser);
	bool LoadRecord(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void PrepareLoad();
	void ClearPersistent(bool loadingSave);
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
}
