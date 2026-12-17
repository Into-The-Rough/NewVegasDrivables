#include "nvse/GameAPI.h"
#include "../nvse/GameTiles.h"
#include "Overlays.h"
#include "MenuDraw.h"
#include "NativeUI.h"
#include "HudApi.h"
#include "HordeChallengePage.h"
#include "HordePickups.h"
#include "HordeBoundary.h"
#include "HordeHudTrace.h"
#include "Balloon.h"
#include "HangGlider.h"
#include "SeatGauge.h"
#include "TrafficDraw.h"
#if DRIVABLES_RAIL
#include "TrainHud.h"
#endif

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace Drivables::Overlays
{
	using namespace MenuDraw;

	//cards sit just above whichever drivables hud panel is up, in the hud's 960-tall virtual space
	static void HintAnchor(const ImVec2& display, float& right, float& bottom)
	{
		float scale = display.y / 960.0f;
		right = display.x - 24 * scale;
		bottom = display.y * 0.78f;
		UInt8* root = HudRootTile();
		if (!root) return;
		static const char* const kPanels[] = { "vehCluster", "vehHoloFrame", "vehHoloFlight", "vehPlaneHUD", "vehVertibirdHUD" };
		auto get = [](UInt8* tile, UInt32 trait) {
			return ((float(__thiscall*)(UInt8*, UInt32))kAddr_TileGetFloat)(tile, trait);
		};
		float top = FLT_MAX, edge = 0;
		for (const char* name : kPanels) {
			UInt8* tile = HudTileChild(root, name);
			if (!tile || get(tile, kTileValue_visible) <= 0) continue;
			float y = get(tile, kTileValue_y), x = get(tile, kTileValue_x), w = get(tile, kTileValue_width);
			if (!std::isfinite(y) || !std::isfinite(x) || !std::isfinite(w) || y <= 0) continue;
			if (y < top) top = y;
			if (x + w > edge) edge = x + w;
		}
		if (top == FLT_MAX) return;
		bottom = Clamp((top - 10) * scale, display.y * 0.35f, display.y * 0.92f);
		if (edge > 0) right = (std::min)(edge * scale, display.x - 8 * scale);
	}

	//the game's HUDAlt colour, what the vanilla hud uses for bad news
	constexpr UInt8 kAltR = 255, kAltG = 67, kAltB = 42;

	static Canvas HudCanvas(const ImVec2& display)
	{
		Canvas canvas;
		canvas.scale = display.y / 960.0f;
		return canvas;
	}

	//a dark band that fades out to both sides, so glow text reads over a bright sky
	static void Band(ImDrawList* draw, const Canvas& canvas, float centre, float halfWidth, float y, float height, float alpha)
	{
		ImU32 dark = Color(0, 0, 0, (UInt8)(150 * alpha)), clear = Color(0, 0, 0, 0);
		ImVec2 a = canvas.Point(centre - halfWidth, y), m0 = canvas.Point(centre, y), m1 = canvas.Point(centre, y + height),
			b = canvas.Point(centre + halfWidth, y + height);
		draw->AddRectFilledMultiColor(a, m1, clear, dark, dark, clear);
		draw->AddRectFilledMultiColor(m0, b, dark, clear, clear, dark);
	}

	static void DrawHintCard(ImDrawList* draw, const ImVec2& display, const Hints::Card& card, bool pad, unsigned slot)
	{
		constexpr float kSize = 21, kKeySize = 19, kHeight = 46, kPad = 16, kTick = 26;
		Canvas canvas = HudCanvas(display);
		float right, bottom;
		HintAnchor(display, right, bottom);
		float a = Clamp(card.alpha, 0, 1);
		NativeUI::BeginFrame(a, NativeUI::Pointer(), pad);
		NativeUI::SetLive(false);
		float width = kPad * 2 + (card.ticked ? kTick : 0);
		for (unsigned i = 0; i < card.count; i++)
			width += card.segments[i].key ? NativeUI::TextWidth(GameFonts::kLarge, kKeySize, card.segments[i].text) + 28
				: NativeUI::TextWidth(GameFonts::kLarge, kSize, card.segments[i].text);
		float spacing = (kHeight + 10) * canvas.scale;
		float available = (std::max)(1.0f, right - kPad * canvas.scale);
		canvas.scale = (std::min)(canvas.scale, available / width);
		right /= canvas.scale;
		bottom = (bottom - slot * spacing) / canvas.scale;
		float x = right - width + (1 - a) * 28, y = bottom - kHeight;
		NativeUI::Panel(draw, canvas, x, y, width, kHeight);
		float cursor = x + kPad;
		if (card.ticked) {
			ImVec2 mark[3] = { canvas.Point(cursor, y + kHeight * 0.52f), canvas.Point(cursor + 6, y + kHeight * 0.7f),
				canvas.Point(cursor + 16, y + kHeight * 0.3f) };
			draw->AddPolyline(mark, 3, NativeUI::Hud(1), 0, 2.5f * canvas.scale);
			cursor += kTick;
		}
		for (unsigned i = 0; i < card.count; i++) {
			const Hints::Segment& segment = card.segments[i];
			if (segment.key) cursor += NativeUI::KeyCap(draw, canvas, cursor + 4, y + 8, kHeight - 16, kKeySize, segment.text) + 8;
			else cursor += NativeUI::Text(draw, canvas, GameFonts::kLarge, cursor, y + (kHeight - kSize) * 0.5f, kSize,
				NativeUI::Hud(0.9f), segment.text);
		}
	}

	static void DrawShowCard(ImDrawList* draw, const ImVec2& display, const Showtime::Card& card, bool pad)
	{
		Canvas canvas = HudCanvas(display);
		float a = Clamp(card.alpha, 0, 1);
		NativeUI::BeginFrame(a, NativeUI::Pointer(), pad);
		NativeUI::SetLive(false);
		char eyebrow[48];
		strncpy_s(eyebrow, card.eyebrow, _TRUNCATE);
		_strupr_s(eyebrow);
		float centre = display.x / canvas.scale * 0.5f, y = 96 - (1 - a) * 24;
		float width = (std::max)({ NativeUI::TextWidth(GameFonts::kLarge, 21, eyebrow),
			NativeUI::TextWidth(GameFonts::kGlowFutura, 48, card.title), NativeUI::TextWidth(GameFonts::kLarge, 22, card.body), 280.0f });
		Band(draw, canvas, centre, width * 0.5f + 150, y - 14, card.body[0] ? 150.0f : 118.0f, a);
		NativeUI::Text(draw, canvas, GameFonts::kLarge, centre, y, 21, NativeUI::Hud(0.75f), eyebrow, NativeUI::Align::Centre);
		NativeUI::Rule(draw, canvas, centre - width * 0.5f - 20, y + 34, width + 40, 0.6f);
		NativeUI::Text(draw, canvas, GameFonts::kGlowFutura, centre, y + 42, 48, NativeUI::Hud(1), card.title, NativeUI::Align::Centre);
		if (card.body[0])
			NativeUI::Text(draw, canvas, GameFonts::kLarge, centre, y + 100, 22, NativeUI::Hud(0.8f), card.body, NativeUI::Align::Centre);
	}

	static void DrawCountdown(ImDrawList* draw, const ImVec2& display, const Showtime::Big& big)
	{
		float scale = display.y / 960.0f;
		float a = Clamp(big.alpha, 0, 1);
		NativeUI::BeginFrame(a, NativeUI::Pointer(), false);
		float size = (150 + 60 * (1 - big.grow)) * scale;
		ImFont* font = BigFont();
		float width = font->CalcTextSizeA(size, FLT_MAX, 0, big.text).x;
		ImVec2 at((display.x - width) * 0.5f, display.y * 0.42f - size * 0.5f);
		draw->AddText(font, size, ImVec2(at.x + 4 * scale, at.y + 4 * scale), Color(0, 0, 0, (UInt8)(150 * a)), big.text);
		draw->AddText(font, size, at, NativeUI::Hud(1), big.text);
	}

	static void DrawBanner(ImDrawList* draw, const ImVec2& display, const Showtime::BannerView& banner, bool pad)
	{
		constexpr float kLine = 32, kDetail = 24, kNote = 20, kGap = 20;
		Canvas canvas = HudCanvas(display);
		float a = Clamp(banner.alpha, 0, 1);
		NativeUI::BeginFrame(a, NativeUI::Pointer(), pad);
		NativeUI::SetLive(false);
		float centre = display.x / canvas.scale * 0.5f, y = 230;
		float lineWidth = NativeUI::TextWidth(GameFonts::kGlowLarge, kLine, banner.line);
		float detailWidth = banner.detail[0] ? NativeUI::TextWidth(GameFonts::kLarge, kDetail, banner.detail) + kGap : 0;
		float width = (std::max)(lineWidth + detailWidth, NativeUI::TextWidth(GameFonts::kLarge, kNote, banner.note));
		Band(draw, canvas, centre, width * 0.5f + 130, y - 12, banner.note[0] ? 90.0f : 60.0f, a);
		float x = centre - (lineWidth + detailWidth) * 0.5f;
		NativeUI::Text(draw, canvas, GameFonts::kGlowLarge, x, y, kLine, NativeUI::Hud(1), banner.line);
		if (banner.detail[0]) {
			ImU32 tone = banner.tone == Showtime::Tone::Bad ? Color(kAltR, kAltG, kAltB, (UInt8)(255 * a))
				: NativeUI::Hud(banner.tone == Showtime::Tone::Good ? 1.0f : 0.7f);
			NativeUI::Text(draw, canvas, GameFonts::kLarge, x + lineWidth + kGap, y + (kLine - kDetail) * 0.5f, kDetail, tone, banner.detail);
		}
		if (banner.note[0])
			NativeUI::Text(draw, canvas, GameFonts::kLarge, centre, y + 44, kNote, NativeUI::Hud(0.7f), banner.note, NativeUI::Align::Centre);
	}

	Frame Collect()
	{
		Frame frame;
		frame.hintShown = Hints::CurrentCard(frame.hint);
		frame.alertCount = Hints::AlertCards(frame.alerts, 2);
		frame.showShown = Showtime::CurrentCard(frame.show);
		frame.bigShown = Showtime::CurrentBig(frame.big);
		frame.bannerShown = Showtime::CurrentBanner(frame.banner);
		if (!frame.Cards()) frame.awardShown = AwardNotification::CurrentCard(frame.award);
		if (!frame.Cards()) frame.affinityShown = HorseAffinityFeedback::CurrentCard(frame.affinity);
		frame.sightShown = SightView::Current() != SightView::Mode::None;
		frame.standingsShown = RaceStandings::Collect(frame.standings);
		frame.hordeShown = HordeChallenge::Active();
		if (frame.hordeShown) frame.horde = HordeChallenge::Current();
		frame.balloonShown = Balloon::GaugeVisible();
		frame.gliderShown = HangGlider::GaugeVisible();
		frame.seatShown = SeatGauge::Visible();
		frame.trafficShown = TrafficDraw::Enabled();
#if DRIVABLES_RAIL
		frame.trainShown = TrainHud::Visible();
#endif
		return frame;
	}

	void Draw(ImDrawList* draw, const ImVec2& display, const Frame& frame, bool pad)
	{
		unsigned slot = 0;
		if (frame.hordeShown) {
			NativeUI::BeginFrame(1, NativeUI::Pointer(), pad);
			NativeUI::SetLive(false);
			int start = draw->VtxBuffer.Size;
			HordeBoundary::Draw(draw,display);
			int boundary = draw->VtxBuffer.Size;
			HordePickups::Draw(draw,display);
			int pickups = draw->VtxBuffer.Size;
			HordeChallengePage::DrawHUD(draw, display, frame.horde);
			HordeHudTrace::Geometry(boundary-start, pickups-boundary, draw->VtxBuffer.Size-pickups,
				(NativeUI::Hud(1) >> IM_COL32_A_SHIFT) & 0xFF);
		}
		if (frame.sightShown) SightView::Draw(draw, display);
		if (frame.balloonShown) Balloon::DrawGauge(draw, display);
		if (frame.gliderShown) HangGlider::DrawGauge(draw, display);
		if (frame.seatShown) SeatGauge::Draw(draw, display);
		if (frame.trafficShown) TrafficDraw::Draw(draw, display);
#if DRIVABLES_RAIL
		if (frame.trainShown) TrainHud::Draw(draw, display);
#endif
		if (frame.standingsShown) RaceStandings::Draw(draw, display, frame.standings, pad);
		if (frame.hintShown) DrawHintCard(draw, display, frame.hint, frame.hint.pad, slot++);
		for (unsigned i = 0; i < frame.alertCount; i++) DrawHintCard(draw, display, frame.alerts[i], frame.alerts[i].pad, slot++);
		if (frame.showShown) DrawShowCard(draw, display, frame.show, pad);
		if (frame.bannerShown) DrawBanner(draw, display, frame.banner, pad);
		if (frame.bigShown) DrawCountdown(draw, display, frame.big);
		if (frame.awardShown) {
			AwardNotification::Draw(draw, display, frame.award, pad);
			AwardNotification::Rendered(frame.award.serial);
		}
		if (frame.affinityShown) {
			float right, bottom;
			HintAnchor(display, right, bottom);
			HorseAffinityFeedback::Draw(draw, display, frame.affinity, pad, right, bottom);
		}
	}
}
