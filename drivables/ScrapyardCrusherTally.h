#pragma once

struct NVSESerializationInterface;

namespace Drivables::ScrapyardCrusherTally {
	UInt32 Add(UInt32 crushed);
	void Clear();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length);
}
