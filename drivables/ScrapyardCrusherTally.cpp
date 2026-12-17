#include "nvse/PluginAPI.h"
#include "ScrapyardCrusherTally.h"

namespace Drivables::ScrapyardCrusherTally {
	static UInt32 s_crushed;

	UInt32 Add(UInt32 crushed)
	{
		s_crushed += crushed;
		return s_crushed;
	}

	void Clear()
	{
		s_crushed = 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_crushed && ser->OpenRecord('DRCR', 1)) ser->WriteRecord32(s_crushed);
	}

	void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length)
	{
		if (version == 1 && length == 4) s_crushed = ser->ReadRecord32();
	}
}
