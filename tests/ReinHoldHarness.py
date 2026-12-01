"""The rein hand end pose solved from finger joints against poses the Blender fit made for the same joints."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "dynamics/ReinHold.h"

struct Case { const char* name; bool right; ReinHold::Hand hand; ReinHold::Vec3 guide; float rotate[9]; ReinHold::Vec3 translate; };
static const Case kCases[] = {
	{ "Idle L", false, { { -11.099945f, 22.774738f, 114.179695f }, { -9.361517f, 21.845379f, 109.907188f }, { -15.583248f, 22.775841f, 112.081406f }, { -14.574314f, 22.228880f, 108.576462f } }, { -17.529392f, 56.792503f, 106.178144f }, { 0.525022f, 0.115203f, -0.843256f, -0.846550f, -0.031494f, -0.531376f, -0.087774f, 0.992842f, 0.080990f }, { -13.348652f, 22.540983f, 111.492682f } },
	{ "Idle R", true, { { 16.219648f, 24.991060f, 115.993042f }, { 13.660713f, 25.076082f, 112.045273f }, { 20.188414f, 24.328466f, 113.109879f }, { 18.656755f, 25.457485f, 109.704651f } }, { 19.892127f, 57.709857f, 106.832394f }, { -0.569359f, 0.071611f, -0.818964f, -0.820272f, 0.016718f, 0.571730f, 0.054633f, 0.997292f, 0.049222f }, { 17.906535f, 25.074418f, 112.889678f } },
	{ "Sprint L", false, { { -20.007507f, 31.753502f, 100.190941f }, { -18.670763f, 35.273308f, 96.787338f }, { -22.816511f, 29.558004f, 96.756989f }, { -21.215620f, 30.881617f, 93.806053f } }, { -20.225088f, 61.602029f, 97.788320f }, { 0.827666f, -0.421144f, -0.370953f, -0.319337f, 0.190141f, -0.928370f, 0.461511f, 0.886839f, 0.022886f }, { -21.344413f, 31.623947f, 96.912157f } },
	{ "TurnLeft R", true, { { -37.149246f, 23.045187f, 118.114838f }, { -38.932804f, 20.443899f, 114.623062f }, { -35.213589f, 25.963888f, 114.616707f }, { -37.384426f, 24.802099f, 111.591141f } }, { -41.602168f, -0.008867f, 109.554599f }, { 0.124133f, -0.990883f, 0.052351f, 0.115951f, -0.037912f, -0.992531f, 0.985468f, 0.129276f, 0.110188f }, { -37.486386f, 24.015493f, 114.221430f } },
	{ "CanterRight R", true, { { 27.321857f, 17.857756f, 107.981819f }, { 24.230843f, 20.338516f, 105.445717f }, { 29.317204f, 16.422958f, 103.685005f }, { 27.188486f, 18.370165f, 101.387512f } }, { 49.860399f, 41.078895f, 98.998081f }, { -0.930922f, 0.303255f, -0.203521f, -0.313156f, -0.376041f, 0.872082f, 0.187931f, 0.875573f, 0.445031f }, { 27.661258f, 17.853583f, 104.483331f } },
	{ "TurnRight L", false, { { 37.152325f, 23.046198f, 118.114601f }, { 38.933147f, 20.443018f, 114.622826f }, { 35.219120f, 25.966518f, 114.616432f }, { 37.388668f, 24.802536f, 111.590813f } }, { 43.612277f, -1.186055f, 107.866026f }, { -0.195070f, 0.980789f, 0.000050f, 0.075350f, 0.014936f, 0.997045f, 0.977891f, 0.194497f, -0.076816f }, { 37.495155f, 24.051146f, 114.257288f } }
};

int main()
{
	float worstMove = 0, worstTurn = 0;
	for (const Case& c : kCases) {
		ReinHold::Pose pose;
		assert(ReinHold::Solve(c.right, c.hand, c.guide, pose));
		float trace = 0, move = 0;
		for (unsigned r = 0; r < 3; r++)
			for (unsigned k = 0; k < 3; k++) trace += pose.rotate[r][k] * c.rotate[r * 3 + k];
		float turn = std::acos(std::fmin(1.0f, std::fmax(-1.0f, (trace - 1) / 2))) * 57.29578f;
		//the fitted poses predate the measured seat, take it back off along the strap's own frame
		const float* seat = ReinHold::kSeat[c.right ? 1 : 0];
		ReinHold::Vec3 shift;
		for (unsigned i = 1; i < 3; i++) {
			const auto& f = ReinHold::kEnds[c.right ? 1 : 0].frame;
			for (unsigned r = 0; r < 3; r++)
				(&shift.x)[r] += seat[i - 1] * (pose.rotate[r][0] * f[0][i] + pose.rotate[r][1] * f[1][i] + pose.rotate[r][2] * f[2][i]);
		}
		ReinHold::Vec3 d = ReinHold::Sub(ReinHold::Sub(pose.translate, shift), c.translate);
		move = std::sqrt(ReinHold::Dot(d, d));
		assert(move < 0.01f && turn < 0.1f);
		worstMove = std::fmax(worstMove, move);
		worstTurn = std::fmax(worstTurn, turn);
		//the pose is a rotation
		for (unsigned a = 0; a < 3; a++)
			for (unsigned b = 0; b < 3; b++) {
				float dot = 0;
				for (unsigned r = 0; r < 3; r++) dot += pose.rotate[r][a] * pose.rotate[r][b];
				assert(std::fabs(dot - (a == b ? 1.0f : 0.0f)) < 0.001f);
			}
	}
	ReinHold::Pose pose;
	ReinHold::Hand flat;
	assert(!ReinHold::Solve(false, flat, {1, 0, 0}, pose));
	ReinHold::Hand hand = kCases[0].hand;
	ReinHold::Vec3 index = ReinHold::AddScaled(hand.indexKnuckle, ReinHold::Sub(hand.indexTip, hand.indexKnuckle), 0.5f);
	ReinHold::Vec3 little = ReinHold::AddScaled(hand.littleKnuckle, ReinHold::Sub(hand.littleTip, hand.littleKnuckle), 0.5f);
	assert(!ReinHold::Solve(false, hand, ReinHold::AddScaled(index, ReinHold::Sub(little, index), 3.0f), pose));
	hand.indexTip.x = NAN;
	assert(!ReinHold::Solve(false, hand, kCases[0].guide, pose));
	//a straight strap already clear of the neck keeps its line, a closer one is pushed square off the neck's line to the clearance
	ReinHold::Vec3 placed, neck = {0, 0, 0}, head = {0, 10, 0};
	assert(ReinHold::PlaceGuide({20, -10, 0}, {20, 30, 0}, neck, head, 0.5f, 14, placed));
	assert(std::fabs(placed.x - 20) < 1e-4f && std::fabs(placed.y - 10) < 1e-4f && std::fabs(placed.z) < 1e-4f);
	assert(ReinHold::PlaceGuide({5, -10, 3}, {5, 30, 3}, neck, head, 0.5f, 14, placed));
	assert(std::fabs(std::sqrt(placed.x * placed.x + placed.z * placed.z) - 14) < 1e-3f && std::fabs(placed.y - 10) < 1e-4f);
	assert(std::fabs(placed.x / placed.z - 5.0f / 3.0f) < 1e-3f);
	assert(ReinHold::PlaceGuide({5, 0, 3}, {5, 40, 3}, neck, head, 0.25f, 14, placed) && std::fabs(placed.y - 10) < 1e-4f);
	assert(!ReinHold::PlaceGuide({5, -10, 3}, {5, 30, 3}, neck, neck, 0.5f, 14, placed));
	assert(!ReinHold::PlaceGuide({0, -10, 0}, {0, 30, 0}, neck, head, 0.5f, 14, placed));
	std::printf("rein hold: %u fitted poses reproduced within %.4f units and %.3f degrees, degenerate hands refused, guides placed off the neck\n",
		unsigned(sizeof kCases / sizeof kCases[0]), worstMove, worstTurn);
}
'''

with TemporaryDirectory() as directory:
    source = Path(directory) / "rein_hold.cpp"
    exe = Path(directory) / "rein_hold"
    source.write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", "-I", str(root), str(source), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
