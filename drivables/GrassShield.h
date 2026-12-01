#pragma once

namespace GrassMask { struct Volume; struct Profile; }

namespace Drivables::GrassShield
{
	bool Init();
	void Update();
	void Reset();
	unsigned CopyVolumes(GrassMask::Volume* volumes, unsigned capacity);
	unsigned CopyFittedVolumes(const GrassMask::Profile& profile, GrassMask::Volume* volumes, unsigned capacity);
	bool FitVolume(unsigned refID, const GrassMask::Profile& profile, GrassMask::Volume& volume);
}
