#pragma once

namespace Drivables { struct Config; }

namespace Drivables::GarageLiveries
{
	struct Row { UInt32 formID = 0; const char* name = ""; };
	//the liveries a profile owns, as garage rows under their own names
	unsigned Rows(const Config& config, UInt32 profileForm, const char* baseName, Row* out, unsigned capacity);
}
