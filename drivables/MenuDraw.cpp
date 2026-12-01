#include "nvse/GameAPI.h"
#include "MenuDraw.h"

#include <cfloat>

namespace Drivables::MenuDraw
{
	static ImFont* s_text = nullptr;
	static ImFont* s_big = nullptr;

	void SetFonts(ImFont* text, ImFont* big)
	{
		s_text = text;
		s_big = big;
	}

	ImFont* Font() { return s_text; }
	ImFont* BigFont() { return s_big ? s_big : s_text; }

	float TextWidth(float size, const char* text)
	{
		return s_text && text ? s_text->CalcTextSizeA(size, FLT_MAX, 0, text).x : 0;
	}

	void Text(ImDrawList* draw, const Canvas& canvas, float x, float y,
		float size, ImU32 color, const char* value)
	{
		if (!value || !*value) return;
		draw->AddText(s_text, size * canvas.scale, canvas.Point(x, y), color, value);
	}

	void TextRight(ImDrawList* draw, const Canvas& canvas, float right, float y,
		float size, ImU32 color, const char* value)
	{
		float scaledSize = size * canvas.scale;
		float width = TextWidth(scaledSize, value);
		draw->AddText(s_text, scaledSize,
			ImVec2(canvas.x + right * canvas.scale - width, canvas.y + y * canvas.scale),
			color, value);
	}
}
