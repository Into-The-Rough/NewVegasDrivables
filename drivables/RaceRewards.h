#pragma once

struct NVSESerializationInterface;

namespace Drivables::RaceRewards
{
	constexpr unsigned kRecordType = 'DRRW';
	bool IsFormula(unsigned base);
	const char* Refusal(unsigned base);
	const char* Status(unsigned base);
	bool RecordFinish(bool finished, bool dnf, unsigned place, unsigned entrants);
	unsigned Claim(unsigned base, const char** failure);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
