#pragma once

struct NVSESerializationInterface;

namespace Drivables {
	struct Config;
}

//vehicles a worldspace's sites hold, created natively once per save rather than placed by a plugin, so another master's
//worldspace takes them without a copy of its records. NewVegasDrivables.ini [WorldSites]: name=worldspace,vehicle,x,y,z,heading.
//a site is filled the first time the player is near it, its spot loaded and out of view
namespace Drivables::WorldSites {
	constexpr unsigned kRecordType = 'DWST';
	constexpr float kCreateReach = 6000.0f;
	constexpr float kFitSearch = 250.0f;

	void Update(const Config& global, float dt);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
