#pragma once
#include "CrowdTypes.h"

class NiNode;

//the far crowd: one sprite batch per baked sheet, plus a batch of soft shadows on the ground
namespace Drivables::CrowdSprites
{
	bool Prepare();
	bool Attach(NiNode* parent);
	void Begin();
	void Draw(const Spectator& s);
	void Shadow(const NiVector3& position, float scale);
	void End();
	void Clear();
}
