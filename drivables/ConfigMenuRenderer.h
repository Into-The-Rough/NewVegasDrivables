#pragma once

struct ImDrawData;

namespace Drivables::ConfigMenuRenderer
{
	bool Init(void* device, const unsigned char* pixels,
		int width, int height, void*& textureID);
	void Release();
	void ReleaseStateBlock();
	bool GetDisplaySize(void* device, float& width, float& height);
	bool Render(ImDrawData* data, void* device);
	//inside a draw callback: hand the device back to the engine, then record what it left
	void RestoreEngineState();
	void CaptureEngineState();
}
