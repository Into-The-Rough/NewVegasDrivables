#pragma once
#include "../nvse/GameOSDepend.h"
#include "RideControlsPolicy.h"
#include <cstdio>
#include <cstring>

namespace Drivables
{
	//Interface::GetControlPushTextFor, with a pad in use it returns the button's texture
	//name, which only renders inside xml image tiles, so plain text gets the button label
	inline void ControlPushText(unsigned control, char (&text)[256])
	{
		text[0]=0;
		((void(__cdecl*)(unsigned,char*,bool))0x7039B0)(control,text,false);
		bool texture = false;
		for (const char* c = text; c[0] && c[1] && c[2] && c[3] && !texture; c++)
			texture = c[0] == '.' && (c[1] | 32) == 'd' && (c[2] | 32) == 'd' && (c[3] | 32) == 's';
		if (!texture || control >= 28) return;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		const char* label = RideControls::PadButtonLabel(input ? input->controllerBinds[control] : RideControls::kPadNone);
		snprintf(text, sizeof(text), "%s", label);
	}
	//the pause or main menu: StartMenu singleton 0x11DAAC0 with its shown flag
	inline bool StartMenuOpen()
	{
		return ((bool(__cdecl*)())0x4A4040)();
	}
	//Interface::IsConsoleVisible, the main loop caches it at 0x11DEA2E
	inline bool ConsoleVisible()
	{
		return ((UInt8(__cdecl*)())0x703D50)() != 0;
	}
	//the console or the pause menu has the keyboard, so no key should act on the world
	inline bool ConsoleIsOpen()
	{
		return ConsoleVisible() || StartMenuOpen();
	}
}
