#include <Windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#include "MenuCapture.h"
#include "Log.h"

#include <cstdio>

namespace Drivables::MenuCapture
{
	static bool s_requested = false;

	void Request() { s_requested = true; }

	static bool Save(IDirect3DDevice9* device, const char* path)
	{
		IDirect3DSurface9* back = nullptr;
		IDirect3DSurface9* resolved = nullptr;
		IDirect3DSurface9* copy = nullptr;
		bool saved = false;
		if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) {
			D3DSURFACE_DESC desc = {};
			back->GetDesc(&desc);
			IDirect3DSurface9* source = back;
			//a multisampled back buffer has to be resolved before it can be read
			if (desc.MultiSampleType != D3DMULTISAMPLE_NONE
				&& SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0,
					FALSE, &resolved, nullptr))
				&& SUCCEEDED(device->StretchRect(back, nullptr, resolved, nullptr, D3DTEXF_NONE)))
				source = resolved;
			if (source != back || desc.MultiSampleType == D3DMULTISAMPLE_NONE) {
				if (SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr))
					&& SUCCEEDED(device->GetRenderTargetData(source, copy)))
					saved = SUCCEEDED(D3DXSaveSurfaceToFileA(path, D3DXIFF_PNG, copy, nullptr, nullptr));
			}
		}
		if (copy) copy->Release();
		if (resolved) resolved->Release();
		if (back) back->Release();
		return saved;
	}

	void AfterDraw(void* device)
	{
#if DRIVABLES_BUILD_MODE == 2
		return;
#endif
		if (!s_requested || !device) return;
		s_requested = false;
		char path[MAX_PATH];
		GetModuleFileNameA(nullptr, path, MAX_PATH);
		if (char* slash = strrchr(path, '\\')) *slash = 0;
		SYSTEMTIME time;
		GetLocalTime(&time);
		char name[64];
		sprintf_s(name, "\\ScreenShot_F10_%04u%02u%02u_%02u%02u%02u.png", time.wYear, time.wMonth, time.wDay,
			time.wHour, time.wMinute, time.wSecond);
		strcat_s(path, name);
		if (Save((IDirect3DDevice9*)device, path)) Log("menu capture: saved %s", path);
		else Log("menu capture: could not save %s", path);
	}
}
