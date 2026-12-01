#pragma once

namespace Drivables::HorseCoatMaterial
{
	int Coat(UInt32 refID);
	bool Apply(UInt32 refID, const char* diffuse, const char* normal, float wet);
	bool Current(UInt32 refID);
	bool Audit(UInt32 refID);
	void Clear(UInt32 refID);
	void Reset();
}
