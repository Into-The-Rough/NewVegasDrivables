#pragma once

#include <cmath>

//who stands on the podium, where each place sits above the results board and how a head is framed
namespace Drivables::RacePodiumPolicy {
	constexpr unsigned kPlaces = 3, kField = 8, kNameSize = 48;

	struct Finisher {
		unsigned driver = 0;
		float time = 0;
		bool player = false;
		char name[kNameSize] = {};
	};

	struct Field {
		Finisher rows[kField];
		unsigned count = 0;

		void Clear() { count = 0; }

		//a racer carried on away from the player keeps its place and has no body to photograph
		void Offer(unsigned driver, const char* name, bool player, bool finished, bool remote, float time)
		{
			if (!finished || !std::isfinite(time) || count >= kField) return;
			Finisher& row = rows[count++];
			row = {};
			row.driver = remote || player ? 0 : driver;
			row.time = time;
			row.player = player;
			for (unsigned i = 0; name && i < kNameSize - 1 && name[i]; ++i) row.name[i] = name[i];
		}

		//the board's order for finished racers: finish time, then entry order
		unsigned Podium(Finisher* out) const
		{
			bool used[kField] = {};
			unsigned places = 0;
			for (; places < kPlaces; ++places) {
				unsigned best = kField;
				for (unsigned i = 0; i < count; ++i)
					if (!used[i] && (best == kField || rows[i].time < rows[best].time)) best = i;
				if (best == kField) break;
				used[best] = true;
				out[places] = rows[best];
			}
			return places;
		}
	};

	//board canvas units, the strip sits above the board's top edge
	constexpr float kBoardWidth = 1240, kBoardHeight = 740, kCanvasHeight = 1000;
	constexpr float kStripHeight = 226, kStripGap = 8, kTilePad = 12;
	constexpr float kWinnerSize = 148, kRunnerSize = 116, kSpread = 330;
	constexpr float kNameGap = 6, kNameLine = 28, kNameWidth = 300;

	struct Spot {
		float x = 0, y = 0, size = 0;
	};

	//winner in the middle and largest, second on its left, third on its right, all standing on one line
	inline Spot Place(unsigned place)
	{
		float size = place ? kRunnerSize : kWinnerSize;
		float centre = kBoardWidth * 0.5f + (place == 1 ? -kSpread : place == 2 ? kSpread
																				: 0);
		return {centre - size * 0.5f, kTilePad + kWinnerSize - size, size};
	}

	//the board moves down by this so the strip and the board stay centred together
	inline float BoardDrop(bool shown) { return shown ? (kStripHeight + kStripGap) * 0.5f : 0; }

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	struct Shot {
		Vec eye, direction, up, right;
		float halfTan = 0, nearPlane = 0, farPlane = 0;
	};

	//game units from the head joint, which sits where the neck meets the skull
	constexpr float kFaceForward = 4, kFaceUp = 3, kFrameHalf = 15, kHalfTan = 0.2f;
	//what the planes keep: the head, and no more of the seat behind it than a headrest
	constexpr float kNearReach = 22, kFarReach = 40;

	//level with the head and square to the shoulders, yaw stands in when the shoulders give no width
	inline bool Frame(const Vec& head, const Vec& leftShoulder, const Vec& rightShoulder, bool shoulders, float yaw, Shot& shot)
	{
		float ax = rightShoulder.x - leftShoulder.x, ay = rightShoulder.y - leftShoulder.y;
		float width = shoulders ? std::sqrt(ax * ax + ay * ay) : 0;
		if (!(width > 1) || !std::isfinite(width)) {
			if (!std::isfinite(yaw)) return false;
			ax = std::cos(yaw);
			ay = -std::sin(yaw);
			width = 1;
		}
		if (!std::isfinite(head.x) || !std::isfinite(head.y) || !std::isfinite(head.z)) return false;
		ax /= width;
		ay /= width;
		//up cross the subject's right
		Vec forward = {-ay, ax, 0};
		float distance = kFrameHalf / kHalfTan;
		Vec target = {head.x + forward.x * kFaceForward, head.y + forward.y * kFaceForward, head.z + kFaceUp};
		shot.eye = {target.x + forward.x * distance, target.y + forward.y * distance, target.z};
		shot.direction = {-forward.x, -forward.y, 0};
		shot.up = {0, 0, 1};
		//direction cross up
		shot.right = {shot.direction.y, -shot.direction.x, 0};
		shot.halfTan = kHalfTan;
		shot.nearPlane = distance - kNearReach;
		shot.farPlane = distance + kFarReach;
		return true;
	}

	constexpr float kDrawnShare = 0.2f, kVariedShare = 0.05f;

	//a capture whose middle is still the cleared colour, or one flat colour, is no portrait
	inline bool Drawn(const unsigned* pixels, unsigned width, unsigned height, unsigned pitch, unsigned clear)
	{
		if (!pixels || width < 4 || height < 4) return false;
		unsigned drawn = 0, varied = 0, total = 0;
		unsigned first = *(const unsigned*)((const unsigned char*)pixels + (height / 4) * pitch + (width / 4) * 4) & 0xFFFFFF;
		for (unsigned y = height / 4; y < height - height / 4; ++y) {
			const unsigned* row = (const unsigned*)((const unsigned char*)pixels + y * pitch);
			for (unsigned x = width / 4; x < width - width / 4; ++x, ++total) {
				unsigned colour = row[x] & 0xFFFFFF;
				drawn += colour != (clear & 0xFFFFFF);
				varied += colour != first;
			}
		}
		return drawn >= total * kDrawnShare && varied >= total * kVariedShare;
	}
}
