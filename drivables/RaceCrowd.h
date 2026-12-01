#pragma once

//spectators lining a loaded race course, drawn as one sprite batch
namespace Drivables::RaceCrowd
{
	void Prepare();
	void Update(float dt);
	void ReloadSettings(const char* path);
	void Clear();
}
