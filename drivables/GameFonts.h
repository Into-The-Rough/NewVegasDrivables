#pragma once

#include "../third_party/imgui/imgui.h"

namespace Drivables::GameFonts
{
	//the game's font numbers, sFontFile_1 to sFontFile_8
	enum Face : unsigned
	{
		kGlowLarge = 1,
		kLarge = 2,
		kGlowMedium = 3,
		kDialogue = 4,
		kFixed = 5,
		kGlowDialogue = 6,
		kBaked = 7,
		kGlowFutura = 8,
	};

	void SetDevice(void* device);
	void Release();
	//false until the face's glyphs and textures are loaded, callers fall back to their own font
	bool Ready(Face face);
	//size is the line height in pixels
	//moves text down so its capitals sit in the middle of the line box, the glyphs leave descender room below
	float CapCentre(Face face, float size);
	float Width(Face face, float size, const char* text, const char* end = nullptr);
	float Draw(ImDrawList* draw, Face face, float x, float y, float size, ImU32 color, const char* text,
		const char* end = nullptr);
	//word wrap at width, returns the number of lines drawn
	unsigned DrawWrapped(ImDrawList* draw, Face face, float x, float y, float size, float lineHeight,
		float width, ImU32 color, const char* text);
	unsigned CountLines(Face face, float size, float width, const char* text);
}
