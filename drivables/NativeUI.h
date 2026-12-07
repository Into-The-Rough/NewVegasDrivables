#pragma once

#include "MenuDraw.h"
#include "GameFonts.h"

//vanilla-looking drawing for the F10 pages: game fonts, interface\shared textures, the player's HUD colour
namespace Drivables::NativeUI
{
	using MenuDraw::Canvas;
	using MenuDraw::Rect;
	using GameFonts::Face;

	enum class Align : UInt8 { Left, Centre, Right };

	struct Pointer
	{
		float x = -1, y = -1;
		bool down = false, pressed = false;
	};

	struct Prompt
	{
		const char* pad;
		const char* key;
		const char* label;
		bool enabled = true;
	};

	//InterfaceManager::PlayMenuSound ids
	enum class Sound : UInt32 { Ok = 1, Cancel = 2, PrevNext = 3, Focus = 4, MenuMode = 36 };
	void Play(Sound sound);

	void SetDevice(void* device);
	void Release();
	void BeginFrame(float fade, const Pointer& pointer, bool padGlyphs);
	//false while a modal sits over the content being drawn
	void SetLive(bool live);
	bool PadGlyphs();

	UInt32 HudRGB();
	ImU32 Hud(float alpha = 1);
	float Fade();

	bool Hovered(const Rect& screen);
	bool Clicked(const Rect& screen);
	//the pointer as BeginFrame got it, for a drag that outlives the hover
	const Pointer& CurrentPointer();

	float TextWidth(Face face, float size, const char* text);
	float Text(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size, ImU32 color,
		const char* text, Align align = Align::Left);
	//shrinks the size until the text fits the width
	float TextFit(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size, float width,
		ImU32 color, const char* text, Align align = Align::Left);
	unsigned TextWrapped(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size,
		float lineHeight, float width, ImU32 color, const char* text);

	void Image(ImDrawList* draw, const Rect& screen, const char* texture, ImU32 color,
		ImVec2 uv0 = ImVec2(0, 0), ImVec2 uv1 = ImVec2(1, 1));
	void Backdrop(ImDrawList* draw, const ImVec2& display, float alpha);
	void Panel(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h);
	void Frame(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h, float alpha = 0.92f);
	void Rule(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float alpha = 0.45f);
	void RuleVertical(ImDrawList* draw, const Canvas& canvas, float x, float y, float h, float alpha = 0.35f);
	//the Pip-Boy list highlight
	void Highlight(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h, bool focused = true);
	//returns the tab the pointer clicked, or -1
	int Tabs(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size, float right,
		const char* const* labels, UInt32 count, UInt32 selected, bool focused = true);
	void Slider(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float t, bool focused);
	//returns -1 or +1 when an arrow is clicked
	int SliderArrows(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, bool focused);
	void Scrollbar(ImDrawList* draw, const Canvas& canvas, float x, float y, float h,
		UInt32 first, UInt32 visible, UInt32 total);
	//right-aligned button row, returns the clicked prompt or -1
	int Prompts(ImDrawList* draw, const Canvas& canvas, float right, float y, const Prompt* prompts, UInt32 count,
		int focused = -1);
	//a key name in the vanilla button frame, returns its width
	float KeyCap(ImDrawList* draw, const Canvas& canvas, float x, float y, float h, float size, const char* key, float alpha = 1);
	bool Button(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h, const char* label,
		bool enabled = true, bool focused = false);
	void Cursor(ImDrawList* draw, float x, float y, float scale);
}
