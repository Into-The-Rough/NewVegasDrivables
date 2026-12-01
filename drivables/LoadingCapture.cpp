#include <Windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#include "LoadingCapture.h"
#include "RenderDevice.h"
#include "Log.h"

#include <cstdio>

namespace Drivables::LoadingCapture
{
	constexpr double kFirstDelay = 0.25, kInterval = 0.75;
	constexpr unsigned kMaxPerLoad = 12;
	//LoadingMenu singleton and fields, from LoadingMenu::Update 0x789820 and MakeLoadScreenList 0x78A5A0
	constexpr UINT_PTR kLoadingMenu = 0x11DA0C0, kWelcomeScreens = 0x11A0294;
	constexpr UINT_PTR kScreenList = 464, kOtherSlideNode = 472, kSlideScreen = 476, kSwitchCount = 1464, kFlags = 546;

	static bool s_checked = false, s_enabled = false, s_loading = false;
	static char s_folder[MAX_PATH] = {};
	static char s_stamp[32] = {};
	static LARGE_INTEGER s_start = {}, s_rate = {};
	static unsigned s_taken = 0;
	static double s_next = 0;
	static UINT_PTR s_lastSlide = 0, s_lastOther = 0;
	static unsigned s_lastCount = ~0u;

	static const char* ScreenTexture(UINT_PTR screen)
	{
		//LSCR icon lives in its TESModel at +0x18, path string at +0x1C
		if (!screen) return "none";
		const char* path = *(const char**)(screen + 0x1C);
		return path ? path : "?";
	}

	static unsigned ScreenID(UINT_PTR screen) { return screen ? *(unsigned*)(screen + 0x0C) : 0; }

	static void LogMenu(UINT_PTR menu, double elapsed, const char* why)
	{
		UINT_PTR slide = *(UINT_PTR*)(menu + kSlideScreen);
		UINT_PTR node = *(UINT_PTR*)(menu + kOtherSlideNode);
		UINT_PTR other = node ? *(UINT_PTR*)node : 0;
		char list[160] = {};
		unsigned entries = 0;
		for (UINT_PTR entry = menu + kScreenList; entry && entries < 8; entry = *(UINT_PTR*)(entry + 4)) {
			UINT_PTR screen = *(UINT_PTR*)entry;
			if (!screen) break;
			char item[16];
			sprintf_s(item, "%s%08X", entries ? " " : "", ScreenID(screen));
			strcat_s(list, item);
			entries++;
		}
		Log("loading menu %.2fs %s: slide %08X %s, other %08X %s, switches %u, flags %04X, list [%s]", elapsed, why,
			ScreenID(slide), ScreenTexture(slide), ScreenID(other), ScreenTexture(other),
			*(unsigned*)(menu + kSwitchCount), *(unsigned short*)(menu + kFlags), list);
	}

	static bool Enabled()
	{
		if (s_checked) return s_enabled;
		s_checked = true;
		GetModuleFileNameA(nullptr, s_folder, MAX_PATH);
		if (char* slash = strrchr(s_folder, '\\')) *slash = 0;
		strcat_s(s_folder, "\\DrivablesCaptures");
		DWORD attributes = GetFileAttributesA(s_folder);
		s_enabled = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
		QueryPerformanceFrequency(&s_rate);
		if (s_enabled) Log("loading capture: saving loading screens to %s", s_folder);
		return s_enabled;
	}

	static bool Save(const char* path)
	{
		IDirect3DDevice9* device = (IDirect3DDevice9*)GetRenderDevice();
		if (!device) return false;
		IDirect3DSurface9* back = nullptr;
		IDirect3DSurface9* copy = nullptr;
		bool saved = false;
		if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) {
			D3DSURFACE_DESC desc = {};
			back->GetDesc(&desc);
			if (desc.MultiSampleType == D3DMULTISAMPLE_NONE
				&& SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr))
				&& SUCCEEDED(device->GetRenderTargetData(back, copy)))
				saved = SUCCEEDED(D3DXSaveSurfaceToFileA(path, D3DXIFF_JPG, copy, nullptr, nullptr));
			else if (desc.MultiSampleType != D3DMULTISAMPLE_NONE)
				Log("loading capture: back buffer is multisampled, cannot copy it");
		}
		if (copy) copy->Release();
		if (back) back->Release();
		return saved;
	}

	void OnFramePresent(bool loading)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!Enabled()) return;
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		if (*(unsigned char*)kWelcomeScreens) return;
		if (loading && !s_loading) {
			s_start = now;
			s_taken = 0;
			s_next = kFirstDelay;
			SYSTEMTIME time;
			GetLocalTime(&time);
			sprintf_s(s_stamp, "%04u%02u%02u_%02u%02u%02u", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
		}
		bool started = loading && !s_loading;
		s_loading = loading;
		if (!loading) return;
		double elapsed = double(now.QuadPart - s_start.QuadPart) / double(s_rate.QuadPart);
		if (UINT_PTR menu = *(UINT_PTR*)kLoadingMenu) {
			UINT_PTR slide = *(UINT_PTR*)(menu + kSlideScreen);
			UINT_PTR node = *(UINT_PTR*)(menu + kOtherSlideNode);
			UINT_PTR other = node ? *(UINT_PTR*)node : 0;
			unsigned count = *(unsigned*)(menu + kSwitchCount);
			if (started || slide != s_lastSlide || other != s_lastOther || count != s_lastCount)
				LogMenu(menu, elapsed, started ? "start" : "change");
			s_lastSlide = slide;
			s_lastOther = other;
			s_lastCount = count;
		}
		if (s_taken >= kMaxPerLoad) return;
		if (elapsed < s_next) return;
		s_next = elapsed + kInterval;
		char path[MAX_PATH];
		sprintf_s(path, "%s\\load_%s_%02u_%05.2fs.jpg", s_folder, s_stamp, s_taken, elapsed);
		if (Save(path)) s_taken++;
		else {
			Log("loading capture: could not save %s", path);
			s_taken = kMaxPerLoad;
		}
	}
}
