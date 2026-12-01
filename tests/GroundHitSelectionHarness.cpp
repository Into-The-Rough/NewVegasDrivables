#include "../dynamics/GroundHitSelection.h"

#include <cstdio>
#include <limits>

using namespace GroundHitSelection;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	{
		Result r;
		Consider(r, 0, 0.08f, kRejectSelf);
		Consider(r, 1, 0.11f, kRejectSelf);
		Consider(r, 2, 0.14f, kRejectSelf);
		Consider(r, 3, 0.17f, kRejectSelf);
		Consider(r, 4, 0.62f, kAccept);
		Check(r.index == 4 && r.self == 4, "all player shapes are skipped before ground");
	}
	{
		Result r;
		Consider(r, 0, 0.70f, kAccept);
		Consider(r, 1, 0.20f, kRejectActor);
		Consider(r, 2, 0.45f, kAccept);
		Check(r.index == 2 && r.actor == 1, "actor is rejected and nearest support wins");
	}
	{
		Result r;
		Consider(r, 0, 0.55f, kAccept);
		Consider(r, 1, 0.25f, kAccept);
		Consider(r, 2, 0.40f, kAccept);
		Check(r.index == 1, "unsorted hits choose the smallest fraction");
	}
	{
		Result r;
		Consider(r, 0, std::numeric_limits<float>::quiet_NaN(), kAccept);
		Consider(r, 1, -0.1f, kAccept);
		Consider(r, 2, 1.1f, kAccept);
		Consider(r, 3, 0.6f, kAccept);
		Check(r.index == 3 && r.invalid == 3, "invalid fractions fail closed");
	}
	{
		Result r;
		Consider(r, 0, 0.3f, kRejectActor);
		Consider(r, 1, 0.4f, kRejectSelf);
		Check(r.index < 0 && r.actor == 1 && r.self == 1, "no support when every hit is excluded");
	}
	{
		Result r;
		Consider(r, 0, 0.08f,
			ClassifyVisualWheelSupport(4529.23f, 4439.36f, false));
		Consider(r, 1, 0.45f,
			ClassifyVisualWheelSupport(4347.0f, 4439.36f, false));
		Check(r.index == 1 && r.aboveAxle == 1,
			"overhead top is skipped for ground below the wheel axle");
	}
	{
		Result r;
		Consider(r, 0, 0.31f,
			ClassifyVisualWheelSupport(4414.55f, 4441.70f, true));
		Consider(r, 1, 0.34f,
			ClassifyVisualWheelSupport(4347.0f, 4441.70f, false));
		Check(r.index == 1 && r.foreignVehicle == 1,
			"another vehicle cannot become visual wheel support");
	}
	Check(ClassifyVisualWheelSupport(4403.17f, 4415.44f, false) == kAccept,
		"support below the axle keeps a severe measured terrain correction");
	{
		Result r;
		Consider(r, 0, 0.2f, kRejectDynamic);
		Consider(r, 1, 0.3f, kRejectSteep);
		Consider(r, 2, 0.4f, kRejectNonRigid);
		Consider(r, 3, 0.5f, kAccept);
		Check(r.index == 3 && r.dynamic == 1 && r.steep == 1 && r.nonRigid == 1,
			"shadow-only surface rejections leave fixed support selectable");
	}

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
