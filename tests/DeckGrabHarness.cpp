#include "../dynamics/DeckGrab.h"

#include <cstdio>
#include <initializer_list>

using namespace DeckGrab;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static Output Run(State& s, Input in, float seconds, float hz)
{
	Output out;
	in.dt = 1.0f / hz;
	for (float t = 0; t < seconds; t += in.dt) out = Advance(s, in);
	return out;
}

int main()
{
	for (float hz : {30.0f, 60.0f, 144.0f}) {
		{
			State s;
			Output out = Run(s, {true, true, false}, kArmSeconds - 0.04f, hz);
			Check(out.reach == 0 && !out.held, "a hop shorter than the arming time reaches for nothing");
			out = Run(s, {true, true, false}, 0.04f + kReachSeconds + 0.05f, hz);
			Check(out.reach == 1.0f && out.held, "the key held in the air puts the hand on the board");
			out = Run(s, {false, true, false}, kReleaseSeconds * (1.0f - kHeld) + 0.04f, hz);
			Check(!out.held && out.reach > 0, "letting go ends the grab while the arm is still coming back");
			out = Run(s, {false, true, false}, kReleaseSeconds, hz);
			Check(out.reach == 0, "and the arm is back in its clip");
		}
		{
			State s;
			Run(s, {true, true, false}, 0.5f, hz);
			Output out = Run(s, {true, false, false}, kReleaseSeconds + 0.05f, hz);
			Check(out.reach == 0 && !out.held, "the board coming down lets go with the key still held");
			out = Run(s, {true, false, false}, 1.0f, hz);
			Check(out.reach == 0, "the key on the ground reaches for nothing");
		}
		{
			State s;
			Output out = Run(s, {true, true, true}, 0.5f, hz);
			Check(out.reach == 0 && !out.held, "a flipping board is not taken");
			out = Run(s, {true, true, false}, kReachSeconds + 0.05f, hz);
			Check(out.held, "once the flip is over the hand goes down");
			out = Run(s, {true, true, true}, kReleaseSeconds + 0.05f, hz);
			Check(out.reach == 0, "a flip begun in a grab lets go");
		}
	}
	{
		State s;
		Run(s, {true, true, false}, 0.5f, 60);
		Input broken{true, true, false};
		broken.dt = 0.0f / 0.0f;
		Output out = Advance(s, broken);
		broken.dt = 5.0f;
		out = Advance(s, broken);
		broken.dt = 0;
		out = Advance(s, broken);
		Check(out.reach == 1.0f && out.held, "a frozen, broken or overlong frame changes nothing");
	}
	Check(Tuck(39.0f) == 22.0f && Tuck(17.0f) == 0 && Tuck(9.0f) == 0 && Tuck(80.0f) == kMaxTuck && Tuck(0.0f / 0.0f) == 0,
		"the body sinks until the hips squat over the deck, never rises and never sinks past its most");
	Check(Ease(0) == 0 && Ease(1) == 1 && Ease(-1) == 0 && Ease(2) == 1 && std::fabs(Ease(0.5f) - 0.5f) < 1e-6f && Ease(0.25f) < 0.25f
			&& Ease(0.0f / 0.0f) == 0,
		"the reach eases in and out and stays in range");

	{
		Vec up{0, 0, 1};
		Vec hinge{0, 0, 20};
		Vec shoulder{0, 6, 40};
		Vec edge{12, 0, 6};
		Vec axis;
		Check(BendAxis(hinge, up, edge, axis) && std::fabs(axis.y - 1.0f) < 1e-5f && std::fabs(axis.x) < 1e-5f,
			"the bend axis tips the body's up toward the point");
		Vec tipped = Turn(up, axis, 0.5f);
		Check(tipped.x > 0.4f && std::fabs(tipped.y) < 1e-5f && tipped.z < 1.0f, "a turn about it leans that way");
		Vec over{0, 0, 2};
		Check(!BendAxis(hinge, up, over, axis), "a point straight under the hinge gives no axis");

		BendAxis(hinge, up, edge, axis);
		float arm = 28.0f;
		float lean = Lean(hinge, shoulder, edge, axis, arm);
		Vec bent = Add(hinge, Turn(Sub(shoulder, hinge), axis, lean));
		Check(lean > 0.2f && lean < kMaxLean && std::fabs(Length(Sub(bent, edge)) - arm) < 0.05f,
			"the torso bends just far enough for the arm to reach");
		Check(Lean(hinge, shoulder, edge, axis, 60.0f) == 0, "an arm that already reaches bends nothing");
		Check(Lean(hinge, shoulder, edge, axis, 8.0f) == kMaxLean, "a point out of any reach takes the most bend and no more");
		Vec high{0, 6, 90};
		Check(Lean(hinge, high, edge, axis, arm) == kMaxLean, "a shoulder too high does the same");
		Check(Lean(hinge, shoulder, edge, axis, 0) == 0 && Lean(hinge, {0.0f / 0.0f, 0, 0}, edge, axis, arm) == 0,
			"no arm or a broken shoulder bends nothing");
	}

	if (failures) {
		printf("HARNESS FAIL (%d)\n", failures);
		return 1;
	}
	printf("deck grab passed\n");
	return 0;
}
