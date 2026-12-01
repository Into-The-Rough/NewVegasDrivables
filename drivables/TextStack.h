#pragma once
#include <cmath>

//lines of text on screen that would lie over one another: a new line moves down under those drawn before it
namespace Drivables::TextStack {
	struct Line {
		float x, y;
	};

	//the height a line wanted at x, y is drawn at among count lines drawn already, each row tall and span wide
	inline float Under(float x, float y, const Line* drawn, unsigned count, float row, float span)
	{
		for (bool moved = true; moved;) {
			moved = false;
			for (unsigned k = 0; k < count; ++k) {
				//compared with the very height it moves to, a sum rounded down stands under it all the same
				const float under = drawn[k].y + row;
				if (y < under && y > drawn[k].y - row && std::fabs(x - drawn[k].x) < span) {
					y = under;
					moved = true;
				}
			}
		}
		return y;
	}
}
