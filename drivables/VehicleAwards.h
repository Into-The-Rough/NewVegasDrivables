#pragma once
#include <cstdint>
struct NVSESerializationInterface;

namespace Drivables::VehicleAwards {
	constexpr uint32_t kRecordType = 'DVAW';

	enum Notice : uint8_t {
		Formula = 7,
		HoverBike,
		B29,
		Alien
	};

	void Bind(uint32_t modIndex, uint32_t khanRewardLocal = 0xDCA);
	void Update(float dt);
	void Notify(Notice notice);
	void NotifyGift(uint32_t refID);
	void RecordFinish(const char* courseName, bool motorcycle, bool finished, bool dnf, bool estimated,
		uint32_t place, uint32_t entrants);
	bool Handles(uint32_t base);
	bool Available(uint32_t base);
	const char* Refusal(uint32_t base);
	const char* Status(uint32_t base);
	uint32_t Claim(uint32_t base, const char** failure);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, uint32_t version, uint32_t length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
