#pragma once

//full-screen effect passes painted onto the finished frame after the vanilla
//image space chain, compiled from Data\Shaders\NewVegasDrivables at runtime so the
//look tunes from disk without a rebuild
namespace PostFx
{
	//Main::Render 0x8706B0 hands the 3d frame to one of two frame functions,
	//thiscall with two stack args, at 0x87074B and 0x87075E. when either returns
	//the post chain has written the finished picture to the back buffer and the ui
	//has not drawn yet. the detours are installed by the thermal module, which
	//owns the game headers
	constexpr unsigned kFrameSiteCount = 2;
	extern const unsigned kFrameSites[kFrameSiteCount];
	typedef int(__fastcall* FrameHookFn)(void*, void*, void*, int);
	FrameHookFn SiteHook(unsigned site);
	void SetOriginal(unsigned site, unsigned addr);
	//loads the thermal effect on the live device, false when d3dx or the file is missing
	bool Prepare();
	bool Ready();
	//the engine headers and d3d9 define different views of this com interface
	void CaptureHeat(void* texture);
	void SetThermal(bool active, bool blackHot, float flash, float pulse);
	//drops on the glass in front of the eye: wet 0 none to 1, seconds and run are the caller's clocks,
	//air 0 still to 1 blown, trail -1 to 1 is the side of a running drop its track lies on and how long
	void SetGlassRain(float wet, float seconds, float run, float air, float trail);
	//back buffer size, false before the device exists
	bool ScreenSize(unsigned* width, unsigned* height);
}
