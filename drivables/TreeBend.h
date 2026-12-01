#pragma once

#include "dynamics/CreosoteBend.h"

namespace Drivables::TreeBend
{
	constexpr unsigned kWastelandShrub=0x0001C487;
	struct Plant;
	bool Init();
	bool Ready();
	Plant* Bind(NiNode* root);
	bool Valid(Plant* plant, NiNode* root);
	float Radius(const Plant* plant);
	void SetBend(Plant* plant, float amount, CreosoteBend::Vector direction);
	void Release(Plant* plant);
	void Publish();
	void Clear();
	void ReadCounters(unsigned& draws, unsigned& lods);
}
