#pragma once

struct NiVector3;
namespace Drivables { struct Config; }

namespace Drivables::DeliveryCue
{
	const char* Select(const Config& profile);
	void Play(const char* cue, unsigned vehicle, const NiVector3& at);
}
