#pragma once

namespace Drivables::TreeBend::DeviceApi
{
	bool Init();
	bool Replacement(void* shader, bool leaf, void*& replacement);
	void ReleaseShader(void* shader);
	bool Upload(const float* values);
}
