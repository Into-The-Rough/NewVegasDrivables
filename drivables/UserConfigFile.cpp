#include "UserConfigFile.h"
#include "Log.h"
#include <Windows.h>
#include <string>

namespace Drivables::UserConfigFile
{
	bool Replace(const char* temporary, const char* path)
	{
		const std::string backup = std::string(path) + ".pre-addons.bak";
		if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES
			&& GetFileAttributesA(backup.c_str()) == INVALID_FILE_ATTRIBUTES
			&& !CopyFileA(path, backup.c_str(), TRUE)) {
			Log("config: cannot preserve %s before migration, error %u", path, GetLastError());
			return false;
		}
		if (MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
		Log("config: cannot replace %s, error %u", path, GetLastError());
		return false;
	}
}
