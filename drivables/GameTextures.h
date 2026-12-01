#pragma once

#include "../third_party/imgui/imgui.h"

namespace Drivables::GameTextures
{
	struct Texture
	{
		ImTextureID id = 0;
		float width = 0, height = 0;
		explicit operator bool() const { return id != 0; }
	};

	void SetDevice(void* device);
	void Release();
	//path under Textures\, a missing file is remembered and returns an empty texture
	Texture Get(const char* path);
}
