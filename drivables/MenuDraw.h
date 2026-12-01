#pragma once

#include "../third_party/imgui/imgui.h"

namespace Drivables::MenuDraw
{
	struct Rect
	{
		float x, y, w, h;

		bool Contains(float px, float py) const
		{
			return px >= x && py >= y && px < x + w && py < y + h;
		}
	};

	struct Canvas
	{
		float x = 0, y = 0, scale = 1;

		ImVec2 Point(float px, float py) const
		{
			return ImVec2(x + px * scale, y + py * scale);
		}

		Rect Box(float px, float py, float w, float h) const
		{
			return { x + px * scale, y + py * scale, w * scale, h * scale };
		}
	};

	inline ImU32 Color(UInt8 r, UInt8 g, UInt8 b, UInt8 a = 255)
	{
		return IM_COL32(r, g, b, a);
	}

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}

	inline void Filled(ImDrawList* draw, const Rect& rect, ImU32 color, float rounding = 0)
	{
		draw->AddRectFilled(ImVec2(rect.x, rect.y),
			ImVec2(rect.x + rect.w, rect.y + rect.h), color, rounding);
	}

	inline void Outline(ImDrawList* draw, const Rect& rect, ImU32 color,
		float rounding = 0, float thickness = 1)
	{
		draw->AddRect(ImVec2(rect.x, rect.y), ImVec2(rect.x + rect.w, rect.y + rect.h),
			color, rounding, 0, thickness);
	}

	void SetFonts(ImFont* text, ImFont* big);
	ImFont* Font();
	ImFont* BigFont();
	float TextWidth(float size, const char* text);
	void Text(ImDrawList* draw, const Canvas& canvas, float x, float y,
		float size, ImU32 color, const char* value);
	void TextRight(ImDrawList* draw, const Canvas& canvas, float right, float y,
		float size, ImU32 color, const char* value);
}
