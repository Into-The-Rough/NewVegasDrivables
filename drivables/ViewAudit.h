#pragma once

struct NVSEInterface;

namespace Drivables::ViewAudit
{
	void Init(const NVSEInterface* nvse);
	void OnPostLoad();
	void Update();
	bool Active();
}
