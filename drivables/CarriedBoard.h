#pragma once

class TESObjectREFR;
struct NVSEEventManagerInterface;
struct NVSESerializationInterface;

namespace Drivables::CarriedBoard {
	constexpr unsigned kRecordType = 'DSKB';
	constexpr unsigned kRecordVersion = 2;

	void Register(NVSEEventManagerInterface* events);
	bool Ready();
	void Use();
	bool Pack(TESObjectREFR* board);
	bool IsPacked(UInt32 id);
	void Update();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
