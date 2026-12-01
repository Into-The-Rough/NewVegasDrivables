#pragma once

#include <cmath>

//a rider riding the other way round on the board. the pack's poses open the chest and turn the head toward the nose they
//were made for, a rider riding switch turns them the other way, down the travel over the other shoulder
namespace DeckSwitch {
	inline float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

	//radians about up that carry from onto to, both flattened square to up
	inline float Between(const float up[3], const float from[3], const float to[3])
	{
		float c[3] = {from[1] * to[2] - from[2] * to[1], from[2] * to[0] - from[0] * to[2], from[0] * to[1] - from[1] * to[0]};
		float turn = std::atan2(Dot(c, up), Dot(from, to) - Dot(from, up) * Dot(to, up));
		return std::isfinite(turn) ? turn : 0;
	}

	struct Turns {
		float chest = 0, head = 0;
	};

	//radians about a unit up that carry the chest and the head, each looking along its own facing, onto their mirrors
	//across the board's middle, the plane square to the nose. the chest swings through the side it faces, the head keeps
	//its own turn against the chest mirrored, so neither passes behind the rider. all in one frame
	inline Turns Mirror(const float up[3], const float nose[3], const float chest[3], const float head[3])
	{
		Turns out;
		float nu = Dot(nose, up), cu = Dot(chest, up), n[3], c[3];
		for (int i = 0; i < 3; i++) {
			n[i] = nose[i] - up[i] * nu;
			c[i] = chest[i] - up[i] * cu;
		}
		float nn = Dot(n, n);
		if (!(nn > 1e-8f) || !(Dot(c, c) > 1e-8f)) return out;
		//the middle plane's own line on the side the chest faces
		float along = Dot(c, n) / nn, side[3];
		for (int i = 0; i < 3; i++) side[i] = c[i] - along * n[i];
		if (!(Dot(side, side) > 1e-8f)) return out;
		out.chest = -2 * Between(up, side, c);
		out.head = out.chest - 2 * Between(up, c, head);
		if (!std::isfinite(out.chest) || !std::isfinite(out.head)) out = Turns();
		return out;
	}

	//the share of those turns a rider takes: none facing the body's way, all of them half round, none while a rail pose
	//already turns the rider to face the travel. stance is the cosine of the drawn turn, quarter the rail pose's facing
	inline float Share(float stance, float facing, float quarter)
	{
		if (!std::isfinite(stance) || !std::isfinite(facing) || !(quarter > 0)) return 0;
		float share = (1 - stance) * 0.5f * (1 - std::fmin(1.0f, std::fabs(facing) / quarter));
		return share < 0 ? 0 : (share > 1 ? 1 : share);
	}
}
