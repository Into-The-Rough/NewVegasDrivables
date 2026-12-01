#include "nvse/GameAPI.h"
#include "RacePodiumDraw.h"
#include "RacePodium.h"
#include "RacePodiumPolicy.h"

namespace Drivables::RacePodiumDraw {
	using namespace NativeUI;
	using namespace RacePodiumPolicy;

	constexpr const char* kOrdinal[kPlaces] = {"1ST", "2ND", "3RD"};
	constexpr const char* kNumeral[kPlaces] = {"1", "2", "3"};

	float BoardDrop() { return RacePodiumPolicy::BoardDrop(RacePodium::Shown()); }

	//no face to show: the place's number on a plate in the board's frame
	static void Placard(ImDrawList* draw, const Canvas& canvas, const Spot& spot, float top, unsigned place, bool taken)
	{
		MenuDraw::Filled(draw, canvas.Box(spot.x, top + spot.y, spot.size, spot.size), MenuDraw::Color(0, 0, 0, (UInt8)(150 * Fade())));
		float size = spot.size * 0.62f;
		Text(draw, canvas, GameFonts::kGlowFutura, spot.x + spot.size * 0.5f, top + spot.y + (spot.size - size) * 0.5f, size,
			Hud(taken ? 0.45f : 0.2f), taken ? kNumeral[place] : "-", Align::Centre);
	}

	void Draw(ImDrawList* draw, const Canvas& canvas)
	{
		if (!RacePodium::Shown()) return;
		float top = -(kStripHeight + kStripGap);
		Panel(draw, canvas, 0, top, kBoardWidth, kStripHeight);
		Text(draw, canvas, GameFonts::kLarge, 36, top + kTilePad, 19, Hud(0.5f), "PODIUM");
		for (unsigned place = 0; place < kPlaces; ++place) {
			Spot spot = Place(place);
			const char* name = RacePodium::Name(place);
			bool taken = name && *name;
			if (void* texture = RacePodium::Texture(place)) {
				draw->AddImage((ImTextureID)(uintptr_t)texture, canvas.Point(spot.x, top + spot.y),
					canvas.Point(spot.x + spot.size, top + spot.y + spot.size), ImVec2(0, 0), ImVec2(1, 1),
					MenuDraw::Color(255, 255, 255, (UInt8)(255 * Fade())));
			} else Placard(draw, canvas, spot, top, place, taken);
			NativeUI::Frame(draw, canvas, spot.x, top + spot.y, spot.size, spot.size, place ? 0.6f : 0.92f);
			float centre = spot.x + spot.size * 0.5f, line = top + spot.y + spot.size + kNameGap;
			TextFit(draw, canvas, GameFonts::kGlowLarge, centre, line, place ? 22.0f : 26.0f, kNameWidth, Hud(taken ? 1.0f : 0.3f),
				taken ? name : "NO FINISHER", Align::Centre);
			Text(draw, canvas, GameFonts::kLarge, centre, line + kNameLine, 17, Hud(taken ? 0.55f : 0.3f), kOrdinal[place],
				Align::Centre);
		}
	}
}
