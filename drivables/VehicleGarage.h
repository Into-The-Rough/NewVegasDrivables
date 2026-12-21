#pragma once

#include <cstdint>

struct NVSESerializationInterface;

namespace Drivables::VehicleGarage {
	bool Occupied(uint32_t id);
	constexpr uint32_t kRecordType = 'DRVG';
	constexpr uint32_t kCapacity = 4096;
	enum class Status : uint8_t {
		World,
		Stored,
		Unavailable
	};

	struct Row {
		uint32_t id = 0, base = 0;
		Status status = Status::World;
	};

	void Configure(bool autoStore);
	bool Track(uint32_t refID);
	bool StoreAward(uint32_t refID);
	bool IsStored(uint32_t refID);
	bool TracksCargo(uint32_t refID);
	//owned, switched on and drawn or loading nearby, so it is pointed at rather than retrieved
	bool Parked(uint32_t refID);
	uint32_t GetOwnedRows(Row* rows, uint32_t capacity);
	uint32_t Revision();
	const char* Refusal(uint32_t refID);
	bool Retrieve(uint32_t refID, const char*& failure);
	const char* SendRefusal(uint32_t refID);
	bool SendToGarage(uint32_t refID, const char*& failure);
	//every owned ride parked in the world that nobody is using, the count sent
	uint32_t SendAllToGarage();
	uint32_t ScrapBonus(uint32_t refID);
	const char* CrushRefusal(uint32_t refID);
	const char* ScrapRefusal(uint32_t refID);
	//deletes the ride and drops its garage row, its boot goes with it
	bool Scrap(uint32_t refID, const char*& failure, bool requireDeletion = false);
	void Update(float dt);
	void Forget(uint32_t refID);
	void MarkDestroyed(uint32_t refID);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, uint32_t version, uint32_t length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
