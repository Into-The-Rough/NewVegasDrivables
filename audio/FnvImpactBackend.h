#pragma once

#include "VehicleImpactMixer.h"

namespace VehicleImpact
{
	void SetLogger(void (*sink)(const char* message));
	bool LoadImpactConfig(const char* iniPath);
	bool Enabled();

	void FrameBegin(float dt);
	void SubmitContact(const Contact& contact);
	void FramePresent();
	void Teardown();
}
