#include "nvse/GameAPI.h"
#include "NativeUI.h"
#include "GameTextures.h"

#include <cstdio>
#include <cstring>

namespace Drivables::NativeUI
{
	using namespace MenuDraw;

	//Setting uHUDColor:Interface, packed R<<24 | G<<16 | B<<8 | A, what the game's HUD colour option writes
	constexpr UInt32 kHudColorSetting = 0x11D8AD4;
	constexpr UInt32 kHudColorDefault = 0xFFB642FF;

	constexpr char kPanel[] = "interface\\shared\\background\\large.dds";
	constexpr char kLineH[] = "interface\\shared\\line\\glow_line_horizontal.dds";
	constexpr char kLineV[] = "interface\\shared\\line\\glow_line_vertical.dds";
	constexpr char kCornerUL[] = "interface\\shared\\line\\glow_corner_up_left.dds";
	constexpr char kCornerUR[] = "interface\\shared\\line\\glow_corner_up_right.dds";
	constexpr char kCornerDL[] = "interface\\shared\\line\\glow_corner_down_left.dds";
	constexpr char kCornerDR[] = "interface\\shared\\line\\glow_corner_down_right.dds";
	constexpr char kScale[] = "interface\\shared\\meter\\scale_horiz.dds";
	constexpr char kMarker[] = "interface\\shared\\scrollbar\\glow_vert_marker_middle.dds";
	constexpr char kDecrease[] = "interface\\shared\\arrow\\adjust_decrease.dds";
	constexpr char kIncrease[] = "interface\\shared\\arrow\\adjust_increase.dds";
	constexpr char kFrameIdle[] = "interface\\shared\\button\\frame_idle.dds";
	constexpr char kFrameOver[] = "interface\\shared\\button\\frame_over.dds";
	constexpr char kCursor[] = "interface\\icons\\misc\\glow_cursor.dds";

	constexpr float kGlowSize = 32;
	//centre of the solid 3 px core in glow_line_horizontal/vertical.dds
	constexpr float kLineCentre = 14.5f;
	//core centres of each glow_corner_*.dds, the column of its vertical arm and the row of its horizontal arm
	struct CornerCentre { float column, row; };
	constexpr CornerCentre kUL = { 13, 11.5f }, kUR = { 20.5f, 13 }, kDL = { 11.5f, 19 }, kDR = { 19, 20.5f };
	//scale_horiz.dds ticks stop at 452 of 512
	constexpr float kScaleEnd = 452.0f / 512.0f;
	//frame_*.dds draws its box in the top 35 of 64 rows
	constexpr float kFrameEnd = 35.0f / 64.0f;
	constexpr float kFrameBorder = 6;
	//glow_cursor.dds tip
	constexpr float kCursorTip = 9;

	static float s_fade = 1;
	static Pointer s_pointer;
	static bool s_live = true;
	static bool s_padGlyphs = false;
	static UInt32 s_hud = kHudColorDefault;

	//InterfaceManager::PlayMenuSound, static cdecl taking the MENU_SOUNDS id
	constexpr UInt32 kPlayMenuSound = 0x717280;

	void Play(Sound sound)
	{
		CdeclCall<void>(kPlayMenuSound, (UInt32)sound);
	}

	void SetDevice(void* device)
	{
		GameFonts::SetDevice(device);
		GameTextures::SetDevice(device);
	}

	void Release()
	{
		GameFonts::Release();
		GameTextures::Release();
	}

	void BeginFrame(float fade, const Pointer& pointer, bool padGlyphs)
	{
		s_fade = Clamp(fade, 0, 1);
		s_pointer = pointer;
		s_live = true;
		s_padGlyphs = padGlyphs;
		UInt32 packed = *(const UInt32*)(kHudColorSetting + 4);
		s_hud = packed ? packed : kHudColorDefault;
	}

	void SetLive(bool live) { s_live = live; }
	bool PadGlyphs() { return s_padGlyphs; }
	float Fade() { return s_fade; }
	UInt32 HudRGB() { return s_hud >> 8; }

	ImU32 Hud(float alpha)
	{
		float a = Clamp(alpha, 0, 1) * s_fade;
		return Color((UInt8)(s_hud >> 24), (UInt8)(s_hud >> 16), (UInt8)(s_hud >> 8), (UInt8)(255 * a));
	}

	static ImU32 White(float alpha)
	{
		return Color(255, 255, 255, (UInt8)(255 * Clamp(alpha, 0, 1) * s_fade));
	}

	bool Hovered(const Rect& screen)
	{
		return s_live && !s_padGlyphs && screen.Contains(s_pointer.x, s_pointer.y);
	}

	bool Clicked(const Rect& screen)
	{
		return Hovered(screen) && s_pointer.pressed;
	}

	const Pointer& CurrentPointer() { return s_pointer; }

	static bool GameFace(Face face)
	{
		return GameFonts::Ready(face);
	}

	float TextWidth(Face face, float size, const char* text)
	{
		if (!text) return 0;
		return GameFace(face) ? GameFonts::Width(face, size, text) : MenuDraw::TextWidth(size, text);
	}

	float Text(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size, ImU32 color,
		const char* text, Align align)
	{
		if (!text || !*text) return 0;
		float width = TextWidth(face, size, text);
		if (align == Align::Right) x -= width;
		else if (align == Align::Centre) x -= width * 0.5f;
		ImVec2 at = canvas.Point(x, y);
		if (GameFace(face)) GameFonts::Draw(draw, face, at.x, at.y + GameFonts::CapCentre(face, size * canvas.scale),
			size * canvas.scale, color, text);
		else draw->AddText(Font(), size * canvas.scale, at, color, text);
		return width;
	}

	float TextFit(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size, float width,
		ImU32 color, const char* text, Align align)
	{
		float natural = TextWidth(face, size, text);
		float fitted = natural > width && natural > 0 ? size * width / natural : size;
		return Text(draw, canvas, face, x, y + (size - fitted) * 0.5f, fitted, color, text, align);
	}

	unsigned TextWrapped(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size,
		float lineHeight, float width, ImU32 color, const char* text)
	{
		if (!text || !*text) return 0;
		ImVec2 at = canvas.Point(x, y);
		if (GameFace(face))
			return GameFonts::DrawWrapped(draw, face, at.x, at.y + GameFonts::CapCentre(face, size * canvas.scale),
				size * canvas.scale, lineHeight * canvas.scale,
				width * canvas.scale, color, text);
		draw->AddText(Font(), size * canvas.scale, at, color, text, nullptr, width * canvas.scale);
		return 1;
	}

	void Image(ImDrawList* draw, const Rect& screen, const char* texture, ImU32 color, ImVec2 uv0, ImVec2 uv1)
	{
		GameTextures::Texture image = GameTextures::Get(texture);
		if (!image) return;
		draw->AddImage(image.id, ImVec2(screen.x, screen.y), ImVec2(screen.x + screen.w, screen.y + screen.h),
			uv0, uv1, color);
	}

	//border is in texture pixels, drawn at the same size in canvas units
	static void NineSlice(ImDrawList* draw, const Canvas& canvas, const char* texture, float x, float y, float w,
		float h, float border, float vEnd, ImU32 color)
	{
		GameTextures::Texture image = GameTextures::Get(texture);
		if (!image) return;
		float bu = border / image.width, bv = border / image.height;
		float xs[4] = { x, x + border, x + w - border, x + w };
		float ys[4] = { y, y + border, y + h - border, y + h };
		float us[4] = { 0, bu, 1 - bu, 1 };
		float vs[4] = { 0, bv, vEnd - bv, vEnd };
		for (int j = 0; j < 3; j++)
			for (int i = 0; i < 3; i++)
				draw->AddImage(image.id, canvas.Point(xs[i], ys[j]), canvas.Point(xs[i + 1], ys[j + 1]),
					ImVec2(us[i], vs[j]), ImVec2(us[i + 1], vs[j + 1]), color);
	}

	void Backdrop(ImDrawList* draw, const ImVec2& display, float alpha)
	{
		draw->AddRectFilled(ImVec2(0, 0), display, Color(0, 0, 0, (UInt8)(255 * Clamp(alpha, 0, 1) * s_fade)));
	}

	void Frame(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h, float alpha)
	{
		ImU32 color = Hud(alpha);
		float r = x + w, b = y + h;
		//each corner placed so its arms' cores land on the frame edges, the straight lines fill between the arms
		Image(draw, canvas.Box(x - kUL.column, y - kUL.row, kGlowSize, kGlowSize), kCornerUL, color);
		Image(draw, canvas.Box(r - kUR.column, y - kUR.row, kGlowSize, kGlowSize), kCornerUR, color);
		Image(draw, canvas.Box(x - kDL.column, b - kDL.row, kGlowSize, kGlowSize), kCornerDL, color);
		Image(draw, canvas.Box(r - kDR.column, b - kDR.row, kGlowSize, kGlowSize), kCornerDR, color);
		float topFrom = x - kUL.column + kGlowSize, topTo = r - kUR.column;
		float bottomFrom = x - kDL.column + kGlowSize, bottomTo = r - kDR.column;
		float leftFrom = y - kUL.row + kGlowSize, leftTo = b - kDL.row;
		float rightFrom = y - kUR.row + kGlowSize, rightTo = b - kDR.row;
		Image(draw, canvas.Box(topFrom, y - kLineCentre, topTo - topFrom, kGlowSize), kLineH, color);
		Image(draw, canvas.Box(bottomFrom, b - kLineCentre, bottomTo - bottomFrom, kGlowSize), kLineH, color);
		Image(draw, canvas.Box(x - kLineCentre, leftFrom, kGlowSize, leftTo - leftFrom), kLineV, color);
		Image(draw, canvas.Box(r - kLineCentre, rightFrom, kGlowSize, rightTo - rightFrom), kLineV, color);
	}

	void Panel(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h)
	{
		Rect box = canvas.Box(x, y, w, h);
		Filled(draw, box, Color(0, 0, 0, (UInt8)(235 * s_fade)));
		Image(draw, box, kPanel, White(0.96f));
		Frame(draw, canvas, x, y, w, h);
	}

	void Rule(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float alpha)
	{
		Image(draw, canvas.Box(x, y - kLineCentre, w, kGlowSize), kLineH, Hud(alpha));
	}

	void RuleVertical(ImDrawList* draw, const Canvas& canvas, float x, float y, float h, float alpha)
	{
		Image(draw, canvas.Box(x - kLineCentre, y, kGlowSize, h), kLineV, Hud(alpha));
	}

	void Highlight(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h, bool focused)
	{
		Rect box = canvas.Box(x, y, w, h);
		Filled(draw, box, Hud(focused ? 0.13f : 0.07f));
		if (focused) Outline(draw, box, Hud(0.9f), 0, 2 * canvas.scale);
	}

	int Tabs(ImDrawList* draw, const Canvas& canvas, Face face, float x, float y, float size, float right,
		const char* const* labels, UInt32 count, UInt32 selected, bool focused)
	{
		int clicked = -1;
		float gap = size * 1.3f, total = 0;
		for (UInt32 i = 0; i < count; i++) total += TextWidth(face, size, labels[i]) + (i ? gap : 0);
		//narrow the gaps first, then the text, so every tab stays visible
		float width = right - x, textSize = size;
		if (total > width && count > 1) {
			float text = total - gap * (count - 1);
			gap = (width - text) / (count - 1);
			if (gap < size * 0.5f) {
				gap = size * 0.5f;
				textSize = size * (width - gap * (count - 1)) / text;
			}
		}
		float at = x;
		for (UInt32 i = 0; i < count; i++) {
			float w = TextWidth(face, textSize, labels[i]);
			Rect hit = canvas.Box(at - 8, y - 6, w + 16, textSize + 12);
			bool chosen = i == selected;
			if (chosen) Highlight(draw, canvas, at - 9, y - 5, w + 18, textSize + 10, focused);
			else if (Hovered(hit)) Filled(draw, hit, Hud(0.06f));
			Text(draw, canvas, face, at, y, textSize, Hud(chosen ? 1.0f : 0.55f), labels[i]);
			if (Clicked(hit)) clicked = (int)i;
			at += w + gap;
		}
		return clicked;
	}

	void Slider(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float t, bool focused)
	{
		t = Clamp(t, 0, 1);
		Image(draw, canvas.Box(x, y, w, 26), kScale, Hud(focused ? 0.75f : 0.4f), ImVec2(0, 0), ImVec2(kScaleEnd, 1));
		Filled(draw, canvas.Box(x, y + 22, w * t, 4), Hud(focused ? 0.8f : 0.4f));
		Image(draw, canvas.Box(x + w * t - 16, y - 6, 32, 36), kMarker, Hud(focused ? 1.0f : 0.6f));
	}

	int SliderArrows(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, bool focused)
	{
		Rect left = canvas.Box(x - 44, y - 7, 40, 40), right = canvas.Box(x + w + 4, y - 7, 40, 40);
		bool overLeft = Hovered(left), overRight = Hovered(right);
		Image(draw, left, kDecrease, Hud(focused || overLeft ? 1.0f : 0.45f));
		Image(draw, right, kIncrease, Hud(focused || overRight ? 1.0f : 0.45f));
		if (Clicked(left)) return -1;
		if (Clicked(right)) return 1;
		return 0;
	}

	void Scrollbar(ImDrawList* draw, const Canvas& canvas, float x, float y, float h,
		UInt32 first, UInt32 visible, UInt32 total)
	{
		if (total <= visible || !total) return;
		Filled(draw, canvas.Box(x - 1, y, 2, h), Hud(0.25f));
		float thumb = h * visible / total;
		if (thumb < 30) thumb = 30;
		float top = y + (h - thumb) * first / (total - visible);
		Image(draw, canvas.Box(x - 16, top, 32, thumb), kMarker, Hud(0.95f));
	}

	float KeyCap(ImDrawList* draw, const Canvas& canvas, float x, float y, float h, float size, const char* key, float alpha)
	{
		float width = TextWidth(GameFonts::kLarge, size, key) + 20;
		NineSlice(draw, canvas, kFrameIdle, x, y, width, h, kFrameBorder, kFrameEnd, Hud(alpha * 0.8f));
		Text(draw, canvas, GameFonts::kLarge, x + 10, y + (h - size) * 0.5f, size, Hud(alpha), key);
		return width;
	}

	int Prompts(ImDrawList* draw, const Canvas& canvas, float right, float y, const Prompt* prompts, UInt32 count,
		int focused)
	{
		constexpr float kSize = 24, kKeySize = 20, kGap = 34;
		int clicked = -1;
		float at = right;
		for (UInt32 n = count; n-- > 0;) {
			const Prompt& prompt = prompts[n];
			const char* key = s_padGlyphs ? prompt.pad : prompt.key;
			float alpha = prompt.enabled ? 1.0f : 0.35f;
			float labelWidth = TextWidth(GameFonts::kGlowLarge, kSize, prompt.label);
			float keyWidth = 0;
			if (key && *key) keyWidth = s_padGlyphs ? 40 : TextWidth(GameFonts::kLarge, kKeySize, key) + 20;
			float start = at - labelWidth - (keyWidth ? keyWidth + 8 : 0);
			Rect hit = canvas.Box(start - 6, y - 8, at - start + 12, 44);
			bool over = prompt.enabled && Hovered(hit);
			if ((int)n == focused) Highlight(draw, canvas, start - 6, y - 8, at - start + 12, 44);
			else if (over) Filled(draw, hit, Hud(0.08f));
			if (keyWidth) {
				if (s_padGlyphs) {
					char path[96];
					sprintf_s(path, "interface\\shared\\button\\glow_general_button_%s.dds", key);
					Image(draw, canvas.Box(start - 6, y - 10, 48, 48), path, Hud(alpha));
				}
				else KeyCap(draw, canvas, start, y - 2, 34, kKeySize, key, alpha);
			}
			Text(draw, canvas, GameFonts::kGlowLarge, at - labelWidth, y, kSize, Hud(alpha), prompt.label);
			if (prompt.enabled && Clicked(hit)) clicked = (int)n;
			at = start - kGap;
		}
		return clicked;
	}

	bool Button(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, float h, const char* label,
		bool enabled, bool focused)
	{
		Rect box = canvas.Box(x, y, w, h);
		bool over = enabled && Hovered(box);
		float alpha = enabled ? 1.0f : 0.35f;
		NineSlice(draw, canvas, over || focused ? kFrameOver : kFrameIdle, x, y, w, h, kFrameBorder, kFrameEnd,
			Hud(alpha * (over || focused ? 1.0f : 0.7f)));
		float size = h * 0.62f;
		TextFit(draw, canvas, GameFonts::kGlowLarge, x + w * 0.5f, y + (h - size) * 0.5f, size, w - 16, Hud(alpha),
			label, Align::Centre);
		return enabled && Clicked(box);
	}

	void Cursor(ImDrawList* draw, float x, float y, float scale)
	{
		if (s_padGlyphs) return;
		GameTextures::Texture image = GameTextures::Get(kCursor);
		if (image) {
			float s = scale * 1.1f;
			draw->AddImage(image.id, ImVec2(x - kCursorTip * s, y - kCursorTip * s),
				ImVec2(x + (image.width - kCursorTip) * s, y + (image.height - kCursorTip) * s),
				ImVec2(0, 0), ImVec2(1, 1), Hud(1));
			return;
		}
		ImVec2 points[3] = { ImVec2(x, y), ImVec2(x + 9 * scale, y + 22 * scale), ImVec2(x + 14 * scale, y + 13 * scale) };
		draw->AddTriangleFilled(points[0], points[1], points[2], Hud(1));
	}
}
