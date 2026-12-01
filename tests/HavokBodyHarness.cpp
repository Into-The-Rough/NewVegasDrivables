#include "../dynamics/HavokBody.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace HavokBody;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tol = 0.001f)
{
	return std::fabs(a - b) <= tol;
}

static void ConfigureHighwaymanWrench(SuspensionForceInput& input,
	float framesPerSecond = 75.0f)
{
	const float dt = 1.0f / framesPerSecond;
	input.limitAngularResponse = true;
	input.inverseInertia[0] = 1.0f / 110384.71f;
	input.inverseInertia[4] = 1.0f / 556508.31f;
	input.inverseInertia[8] = 1.0f / 612316.0f;
	input.forward[0] = 1.0f;
	input.left[1] = 1.0f;
	input.angularImpulseScale = dt * kMetresToGame * kVelScale;
	input.leverScale = 1.0f;
	input.deltaTime = dt;
	input.maximumAngularAcceleration = 120.0f * 0.0174532925f;
	input.maximumAngularSpeed = 90.0f * 0.0174532925f;
}

static bool AngularWrenchSafe(const SuspensionForceInput& input,
	const SuspensionForceResult& result)
{
	float predicted = std::sqrt(result.predictedRollRate * result.predictedRollRate
		+ result.predictedPitchRate * result.predictedPitchRate);
	float current = std::sqrt(result.currentRollRate * result.currentRollRate
		+ result.currentPitchRate * result.currentPitchRate);
	float speedLimit = current > input.maximumAngularSpeed
		? current : input.maximumAngularSpeed;
	return result.valid && result.appliedAngularDelta
		<= input.maximumAngularAcceleration * input.deltaTime + 0.00001f
		&& predicted <= speedLimit + 0.00001f;
}

int main()
{
	//identity: nose = world +x = east = heading pi/2, up clean
	{
		float m[9] = { 1,0,0, 0,1,0, 0,0,1 };
		Frame f = FrameFromMatrix(m);
		Check(Near(f.fwdX, 1) && Near(f.fwdY, 0), "identity nose east");
		Check(Near(f.heading, 1.5707963f), "identity heading 90");
		Check(Near(f.leftX, 0) && Near(f.leftY, 1), "identity left north");
		Check(Near(f.upDot, 1), "identity upright");
	}
	{
		Check(Near(WheelGroundTravelCorrection(0.1f, -1.8f, 14.0f, 1.0f), 0)
			&& Near(WheelGroundTravelCorrection(0, -1.8f, 14.0f, 1.0f), 0),
			"grounded wheel leaves clear tyre alone");
		Check(Near(WheelGroundTravelCorrection(-10.18f, -1.8f, 14.0f, 1.0f),
			10.18f), "grounded wheel fills measured clearance");
		Check(Near(WheelGroundTravelCorrection(-10.0f, 3.0f, 4.0f, 1.0f), 1.0f),
			"grounded wheel respects authored travel");
		Check(Near(WheelGroundTravelCorrection(-10.0f, -3.0f, 14.0f, 0.5f),
			17.0f), "grounded wheel accounts for bank angle");
		Check(Near(WheelGroundTravelCorrection(-10.0f, 4.0f, 4.0f, 1.0f), 0)
			&& Near(WheelGroundTravelCorrection(-10.0f, 0, 14.0f, 0.2f), 0)
			&& Near(WheelGroundTravelCorrection(std::nanf(""), 0, 14.0f, 1.0f), 0),
			"grounded wheel correction fails closed");
		WheelSupportOffset uprightLeft = WheelCylinderSupportOffset(
			0, 1, 0, 35.0f, 11.0f, 1.0f, 1.0f);
		WheelSupportOffset uprightRight = WheelCylinderSupportOffset(
			0, 1, 0, 35.0f, 11.0f, 1.0f, -1.0f);
		Check(uprightLeft.valid && uprightRight.valid
			&& Near(uprightLeft.y, 11.0f) && Near(uprightRight.y, -11.0f)
			&& Near(uprightLeft.z, -35.0f) && Near(uprightRight.z, -35.0f),
			"upright cylinder samples both tyre edges");
		WheelSupportOffset rolled = WheelCylinderSupportOffset(
			0, 0.6f, 0.8f, 35.0f, 11.0f, 2.0f, -1.0f);
		Check(rolled.valid && Near(rolled.z, -59.6f)
			&& Near(WheelCylinderVerticalDepth(0.8f, 35.0f, 11.0f, 2.0f), 59.6f),
			"rolled scaled cylinder includes tyre width in its lowest point");
		WheelSupportOffset rolledCentre = WheelCylinderSupportOffset(
			0, 0.6f, 0.8f, 35.0f, 11.0f, 2.0f, 0);
		Check(rolledCentre.valid && Near(rolledCentre.x, 0)
			&& Near(rolledCentre.y, 56.0f) && Near(rolledCentre.z, -42.0f),
			"rolled cylinder centre query follows transformed mid-tread support");
		float supportZ = 500.0f + rolled.z;
		Check(Near(supportZ - 441.4f - 1.0f, -2.0f),
			"logged support hit and safety reconstruct clearance");
		Check(Near(WheelPresentationCorrection(-2.5f, 1.0f, 12.0f), 2.5f)
			&& Near(WheelPresentationCorrection(-20.0f, 0.5f, 12.0f), 24.0f)
			&& Near(WheelPresentationCorrection(1.0f, 1.0f, 12.0f), 0),
			"residual correction is per-wheel and world-space bounded");
		Check(Near(WheelPresentationWorldBudget(11.0f, 0, 11.0f, 1.0f, 14.0f), 0)
			&& Near(WheelPresentationWorldBudget(4.0f, 3.0f, 11.0f, 1.0f, 14.0f), 4.0f)
			&& Near(WheelPresentationWorldBudget(4.0f, 0, 11.0f, 0.5f, 14.0f), 3.5f)
			&& Near(WheelPresentationWorldBudget(4.0f, 0, 11.0f, 1.0f, 2.0f), 2.0f)
			&& Near(WheelPresentationWorldBudget(std::nanf(""), 0, 11.0f, 1.0f, 14.0f), 0)
			&& Near(WheelPresentationWorldBudget(4.0f, 0, 11.0f, 0.2f, 14.0f), 0),
			"presentation budget cannot escape the wheel well");
		float firstBudget = WheelPresentationWorldBudget(4.0f, 0, 11.0f, 1.0f, 14.0f);
		float firstLift = WheelPresentationCorrection(-8.0f, 1.0f, firstBudget);
		float secondBudget = WheelPresentationWorldBudget(4.0f + firstLift, 0,
			11.0f, 1.0f, 14.0f - firstLift);
		float finalLift = firstLift
			+ WheelPresentationCorrection(-7.0f, 1.0f, secondBudget);
		Check(Near(finalLift, 7.0f) && 4.0f + finalLift <= 11.0f,
			"same-frame recheck cannot exceed wheel-well travel");
		WheelGapTelemetry gap;
		bool gapEvent = false;
		for (int frame = 0; frame < 56; frame++)
			gapEvent = gapEvent || AdvanceWheelGapTelemetry(
				gap, 9.9f, 1.0f, true, 1.0f / 75.0f);
		Check(!gapEvent && !gap.reported,
			"supported wheel gap ignores a sub-threshold hold");
		Check(AdvanceWheelGapTelemetry(gap, 9.9f, 1.0f, true, 1.0f / 75.0f)
			&& gap.reported && gap.held >= kWheelGapReportHold,
			"supported wheel gap reports after a sustained hold");
		Check(!AdvanceWheelGapTelemetry(gap, 9.9f, 1.0f, true, 1.0f / 75.0f),
			"supported wheel gap reports once per episode");
		Check(!AdvanceWheelGapTelemetry(gap, 9.9f, 0.5f, true, 1.0f / 75.0f)
			&& !gap.reported && Near(gap.held, 0),
			"unsupported wheel resets the gap episode");
		for (int frame = 0; frame < 56; frame++)
			AdvanceWheelGapTelemetry(gap, 9.9f, 1.0f, true, 1.0f / 75.0f);
		Check(AdvanceWheelGapTelemetry(gap, 9.9f, 1.0f, true, 1.0f / 75.0f),
			"cleared wheel gap rearms the diagnostic");
		Check(!AdvanceWheelGapTelemetry(gap, 2.9f, 1.0f, true, 1.0f / 75.0f)
			&& !AdvanceWheelGapTelemetry(gap, 9.9f, 1.0f, false, 1.0f / 75.0f),
			"small and ineligible wheel gaps stay silent");
		WheelClipTelemetry clip;
		WheelClipTelemetry completed;
		for (unsigned int frame = 0; frame < 7; frame++)
			Check(AdvanceWheelClipTelemetry(clip, -2.0f, 1.0f, true, 0.015f,
				100 + frame, 0x1234, 17, 2, 3, &completed)
				== kWheelClipTelemetryNone,
				"visible clip waits for the sustained hold");
		Check(AdvanceWheelClipTelemetry(clip, -2.0f, 1.0f, true, 0.015f,
			107, 0x1234, 17, 2, 3, &completed)
			== kWheelClipTelemetrySustained && clip.reported && clip.frames == 8
			&& clip.worstFrame == 107 && clip.worstOwner == 0x1234
			&& clip.worstLayer == 17 && clip.worstMaterial == 2
			&& clip.worstSample == 3 && Near(clip.worst, -2.0f)
			&& Near(WheelClipAveragePenetration(clip), 2.0f),
			"visible clip reports with its worst surface identity");
		Check(AdvanceWheelClipTelemetry(clip, -0.5f, 1.0f, true, 0.015f,
			108, 0x5678, 1, 0, 1, &completed) == kWheelClipTelemetryNone
			&& clip.active && clip.reported,
			"visible clip hysteresis keeps one continuous episode");
		Check(AdvanceWheelClipTelemetry(clip, 0.0f, 1.0f, true, 0.015f,
			109, 0, 0, -1, -1, &completed) == kWheelClipTelemetryEnded
			&& completed.reported && completed.frames == 9
			&& Near(completed.worst, -2.0f) && !clip.active,
			"visible clip reports its completed duration once");
		Check(AdvanceWheelClipTelemetry(clip, 0.0f, 1.0f, true, 0.015f,
			110, 0, 0, -1, -1, &completed) == kWheelClipTelemetryNone,
			"cleared visible clip does not repeat its end");
		Check(AdvanceWheelClipTelemetry(clip, -8.0f, 1.0f, true, 0.2f,
			200, 0, 1, 0, 0, &completed) == kWheelClipTelemetryNone
			&& clip.frames == 1,
			"one stalled frame cannot become a sustained visible clip");
		Check(AdvanceWheelClipTelemetry(clip, 0.0f, 1.0f, true, 0.015f,
			201, 0, 0, -1, -1, &completed) == kWheelClipTelemetryNone,
			"unreported visible clip pulse clears silently");
		for (unsigned int frame = 0; frame < 4; frame++)
			AdvanceWheelClipTelemetry(clip, frame == 1 ? -3.0f : -1.5f,
				1.0f, true, 0.04f, 300 + frame, frame == 1 ? 0xABCD : 0x1111,
				frame == 1 ? 4 : 17, frame == 1 ? 9 : 2,
				frame == 1 ? 2 : 3, &completed);
		Check(clip.reported && Near(clip.worst, -3.0f)
			&& clip.worstFrame == 301 && clip.worstOwner == 0xABCD
			&& clip.worstLayer == 4 && clip.worstMaterial == 9
			&& clip.worstSample == 2,
			"visible clip retains the deepest frame rather than the report frame");
		Check(AdvanceWheelClipTelemetry(clip, -3.0f, 0.84f, true, 0.015f,
			304, 0, 0, -1, -1, &completed) == kWheelClipTelemetryEnded
			&& completed.minSupport >= kWheelClipReportSupport,
			"unsupported contact ends a sustained visible clip");
		float repeatedLift = 0;
		float repeatedClearance[kWheelPresentationRechecks] = { -4.0f, -2.0f, -0.5f, -0.25f };
		for (int i = 0; i < kWheelPresentationRechecks; i++) {
			float budget = WheelPresentationWorldBudget(4.0f + repeatedLift, 0,
				11.0f, 1.0f, 12.0f - repeatedLift);
			repeatedLift += WheelPresentationCorrection(repeatedClearance[i], 1.0f,
				budget);
		}
		Check(Near(repeatedLift, 6.75f) && 4.0f + repeatedLift <= 11.0f,
			"bounded residual rechecks converge inside wheel-well travel");
		Check(Near(WheelCircleDepth(35.0f, 0), 35.0f)
			&& Near(WheelCircleDepth(35.0f, 28.0f), 21.0f),
			"tyre footprint follows the circular tread");
		Check(Near(WheelContactHalfWidth(35.0f, 21.0f), 28.0f)
			&& Near(WheelContactHalfWidth(35.0f, 35.0f), 0)
			&& Near(WheelContactHalfWidth(35.0f, -1.0f), 35.0f),
			"tyre contact width locates a rising edge");
		Check(Near(WheelFootprintClearance(135.0f, 114.5f, 35.0f, 28.0f), -0.5f)
			&& Near(WheelFootprintClearance(135.0f, 100.0f, 35.0f, 0, 0.4f), -0.4f),
			"tyre footprint reports edge and safety penetration");
		Check(Near(CaptureMountRigDrop(-1.0f, 4.6f, true), 4.6f)
			&& Near(CaptureMountRigDrop(4.6f, 44.3f, true), 4.6f),
			"parked rig datum captures once");
		Check(Near(CaptureMountRigDrop(-1.0f, -20.0f, true), -1.0f)
			&& Near(CaptureMountRigDrop(-1.0f, 44.3f, false), -1.0f)
			&& Near(CaptureMountRigDrop(-1.0f, 240.0f, true), 200.0f),
			"parked rig datum rejects motion and stays bounded");
		Check(Near(BumpStopPresentationLift(-24.86f, true, false, false), 24.86f)
			&& Near(BumpStopPresentationLift(-80.0f, true, false, false), 45.0f),
			"bump stop carries only residual penetration");
		Check(Near(BumpStopPresentationLift(2.0f, true, false, false), 0)
			&& Near(BumpStopPresentationLift(-5.0f, false, false, false), 0)
			&& Near(BumpStopPresentationLift(-5.0f, true, true, false), 0)
			&& Near(BumpStopPresentationLift(-5.0f, true, false, true), 0),
			"bump stop leaves clear unsupported and airborne poses alone");
	}
	//body yawed so its x axis points north: columns x->(0,1,0), y->(-1,0,0)
	{
		float m[9] = { 0,-1,0, 1,0,0, 0,0,1 };
		Frame f = FrameFromMatrix(m);
		Check(Near(f.fwdX, 0) && Near(f.fwdY, 1), "yawed nose north");
		Check(Near(f.heading, 0), "yawed heading 0");
		Check(Near(f.leftX, -1) && Near(f.leftY, 0), "yawed left west");
	}
	//rolled 90 about x: left axis vertical, falls back to nose perpendicular, up flat
	{
		float m[9] = { 1,0,0, 0,0,-1, 0,1,0 };
		Frame f = FrameFromMatrix(m);
		Check(Near(f.fwdX, 1) && Near(f.fwdY, 0), "rolled nose kept");
		Check(Near(f.leftX, 0) && Near(f.leftY, 1), "rolled left fallback");
		Check(Near(f.upDot, 0), "rolled up flat");
	}
	//nan matrix returns the safe default
	{
		float m[9] = { 1,0,0, 0,1,0, 0,0,1 };
		m[4] = std::nanf("");
		Frame f = FrameFromMatrix(m);
		Check(Near(f.fwdY, 1) && Near(f.heading, 0), "nan matrix default");
	}
	//a ride lying nose-down has no horizontal forward axis, so mount righting
	//recovers its heading from the still-horizontal left axis
	{
		float m[9] = { 0,-1,0, 0,0,-1, 1,0,0 };
		Check(Near(MountHeadingFromMatrix(m, 2.0f), 0),
			"mount heading survives a vertical nose");
		m[4] = std::nanf("");
		Check(Near(MountHeadingFromMatrix(m, 2.0f), 2.0f),
			"mount heading rejects a corrupt matrix");
		Check(MountRightingNeeded(0.0f) && MountRightingNeeded(0.89f)
			&& !MountRightingNeeded(0.9f) && !MountRightingNeeded(1.0f)
			&& !MountRightingNeeded(std::nanf("")),
			"mount righting only rescues a tipped body");
		Check(MountRighted(0.9f, 1.0f) && !MountRighted(0.89f, 1.0f)
				&& MountRighted(0.87f, 0.87f) && MountRighted(0.845f, 0.87f) && !MountRighted(0.83f, 0.87f)
				&& MountRighted(0.9f, std::nanf("")) && !MountRighted(0.89f, std::nanf(""))
				&& !MountRighted(std::nanf(""), 0.87f) && MountRighted(0.68f, 0.70f),
			"mount righted means standing on the fitted ground, flat ground keeps the old threshold");
	}
	//parked model axes are y forward; identity lean maps the proxy x axis north
	{
		float root[9] = { 1,0,0, 0,1,0, 0,0,1 };
		float lean[9] = { 1,0,0, 0,1,0, 0,0,1 };
		float body[9];
		BodyMatrixFromLean(root, lean, body);
		Check(Near(body[0], 0) && Near(body[1], -1) && Near(body[3], 1)
			&& Near(body[4], 0) && Near(body[8], 1), "parked axis correction");
		Rotation q = RotationFromMatrix(body);
		float roundTrip[9];
		MatrixFromRotation(q, roundTrip);
		bool same = true;
		for (int i = 0; i < 9; i++) same = same && Near(body[i], roundTrip[i]);
		Check(same, "parked rotation round trip");
	}
	//full side pose survives matrix-quaternion conversion
	{
		float side[9] = { 0,-1,0, 0,0,-1, 1,0,0 };
		Rotation q = RotationFromMatrix(side);
		float roundTrip[9];
		MatrixFromRotation(q, roundTrip);
		bool same = true;
		for (int i = 0; i < 9; i++) same = same && Near(side[i], roundTrip[i]);
		Check(same, "side rotation round trip");
	}
	//all three 180-degree branches cover upside-down and either side
	{
		const float rotations[3][9] = {
			{ 1,0,0, 0,-1,0, 0,0,-1 },
			{ -1,0,0, 0,1,0, 0,0,-1 },
			{ -1,0,0, 0,-1,0, 0,0,1 }
		};
		bool same = true;
		for (int r = 0; r < 3; r++) {
			Rotation q = RotationFromMatrix(rotations[r]);
			float roundTrip[9];
			MatrixFromRotation(q, roundTrip);
			for (int i = 0; i < 9; i++) same = same && Near(rotations[r][i], roundTrip[i]);
		}
		Check(same, "half-turn rotation branches");
	}
	//mount handoff keeps a small mass/frequency-scaled compression
	{
		Check(Near(MountCompression(1200.0f, 1.8f), 1.0f), "mount compression baseline");
		Check(Near(MountCompression(4800.0f, 1.8f), 0.5f), "mount compression mass scale");
		Check(Near(MountCompression(1200.0f, 3.6f), 0.5f), "mount compression frequency scale");
		Check(Near(MountVisualBlend(0, 0.45f), 0)
			&& Near(MountVisualBlend(0.225f, 0.45f), 0.5f)
			&& Near(MountVisualBlend(0.45f, 0.45f), 1.0f)
			&& Near(MountVisualBlend(1.0f, 0), 1.0f),
			"mount visual blend");
		Check(Near(MountTargetZ(100.0f, 1.0f, 0, 0.65f), 100.0f)
			&& Near(MountTargetZ(100.0f, 1.0f, 0.325f, 0.65f), 99.5f)
			&& Near(MountTargetZ(100.0f, 1.0f, 0.65f, 0.65f), 99.0f),
			"mount compression blend");
		Check(ResolveMountSettle(true, true, 0.64f, 0.2f, 0.65f, 1.25f)
			== kMountSettleNone
			&& ResolveMountSettle(true, true, 0.65f, 0.19f, 0.65f, 1.25f)
				== kMountSettleNone
			&& ResolveMountSettle(true, true, 0.65f, 0.2f, 0.65f, 1.25f)
				== kMountSettleCapture,
			"mount wheel baseline waits for settle");
		Check(ResolveMountSettle(false, true, 1.25f, 0.4f, 0.65f, 1.25f)
			== kMountSettleCancel
			&& ResolveMountSettle(true, false, 1.25f, 0, 0.65f, 1.25f)
				== kMountSettleCancel
			&& ResolveMountSettle(true, true, std::nanf(""), 0.2f, 0.65f, 1.25f)
				== kMountSettleCancel,
			"mount wheel baseline rejects an unsafe capture");
		Check(Near(MountWheelTarget(20, 28, 18, 1, true), 20)
			&& Near(MountWheelTarget(20, 28, 28, 1, false), 20)
			&& Near(MountWheelTarget(20, 28, 22, 1, false), 26)
			&& Near(MountWheelTarget(20, 28, 33, 1, false), 15),
			"mount wheel baseline preserves full travel");
		Check(Near(MountWheelTarget(20, 28, std::nanf(""), 1, false), 20),
			"mount wheel baseline rejects invalid travel");
		float highwaymanRear = MountWheelTarget(-9.0f, 40.0f, 58.0f,
			1.6f, false);
		float hotrodFront = MountWheelTarget(-7.75f, 40.0f, 58.0f,
			1.6f, false);
		Check(Near(highwaymanRear, -37.8f)
			&& Near(ClampWheelPresentationFloor(highwaymanRear, -8.0f), -8.0f)
			&& Near(ClampWheelPresentationFloor(hotrodFront, -4.7f), -4.7f)
			&& Near(ClampWheelPresentationFloor(5.0f, -8.0f), 5.0f),
			"authored wheel floor bounds measured mount presentation");
		Check(Near(MountWheelBaseline(-8.39f, -4.7f), -4.7f)
			&& Near(MountWheelBaseline(-8.39f, -8.0f), -8.0f)
			&& Near(MountWheelBaseline(-14.916f, -19.8f), -14.916f),
			"mount wheel baseline preserves the authored resting floor");
		float rustyFront = MountWheelBaseline(-8.39f, -4.7f);
		Check(Near(MountWheelTarget(rustyFront, 40, 40, 0.1f, false), -4.7f)
			&& Near(MountWheelTarget(rustyFront, 40, 30, 0.1f, false), -3.7f),
			"low travel gain moves from the resting floor");
		Check(Near(MountRigDrop(-28.0f, 0, false), 0),
			"invalid parked datum rejects measured rig drop");
		Check(Near(MountRigDrop(7.5f, 0, true), 7.5f)
			&& Near(MountRigDrop(80.0f, 0, true), 45.0f),
			"valid parked datum keeps bounded rig drop");
	}
	//parked capture tolerates suspension breathing but rejects real motion
	{
		Check(RestingMotion(0.99f, 0.039f), "resting suspension motion accepted");
		Check(!RestingMotion(1.0f, 0.01f) && !RestingMotion(0.1f, 0.04f),
			"moving parked capture rejected");
	}
	//physical rollovers reject a transient, recover at rest or timeout, and cancel upright
	{
		PhysicalRolloverState transient;
		PhysicalRolloverEvent event = kPhysicalRolloverNone;
		for (int i = 0; i < 30; i++)
			event = AdvancePhysicalRollover(transient, 0.4f, 4.0f, 1.0f, true, false,
				1.0f / 75.0f, 1.35f);
		Check(event == kPhysicalRolloverNone && !transient.active,
			"rollover transient rejected");
		PhysicalRolloverState resting;
		float began = 0, ready = 0;
		for (int i = 0; i < 400 && ready == 0; i++) {
			float time = (i + 1) / 75.0f;
			event = AdvancePhysicalRollover(resting, -0.9f, 0.2f, 0.1f, true, false,
				1.0f / 75.0f, 1.35f);
			if (event == kPhysicalRolloverBegan) began = time;
			if (event == kPhysicalRolloverReady) ready = time;
		}
		Check(began >= 0.55f && began < 0.57f && ready >= 2.50f && ready < 2.53f,
			"resting rollover ready");
		PhysicalRolloverState moving;
		float timeout = 0;
		for (int i = 0; i < 600 && timeout == 0; i++) {
			float time = (i + 1) / 75.0f;
			event = AdvancePhysicalRollover(moving, -0.9f, 4.0f, 2.0f, true, false,
				1.0f / 75.0f, 1.35f);
			if (event == kPhysicalRolloverReady) timeout = time;
		}
		Check(timeout >= 6.55f && timeout < 6.58f, "moving rollover timeout");
		PhysicalRolloverState recovered;
		for (int i = 0; i < 45; i++)
			AdvancePhysicalRollover(recovered, -0.9f, 2.0f, 1.0f, true, false,
				1.0f / 75.0f, 1.35f);
		Check(recovered.active, "rollover episode entered");
		for (int i = 0; i < 68; i++)
			event = AdvancePhysicalRollover(recovered, 0.95f, 0.2f, 0.1f, true, false,
				1.0f / 75.0f, 1.35f);
		Check(event == kPhysicalRolloverEnded && !recovered.active,
			"natural upright cancels rollover");
		PhysicalRolloverState blur;
		blur.active = true;
		Check(PermitPhysicalRolloverBlur(blur)
			&& !PermitPhysicalRolloverBlur(blur), "rollover blur fires once");
		PhysicalRolloverState ordinary;
		Check(PermitPhysicalRolloverBlur(ordinary)
			&& PermitPhysicalRolloverBlur(ordinary), "ordinary impact blur unaffected");
		PhysicalRolloverState falling;
		for (int i = 0; i < 500; i++)
			event = AdvancePhysicalRollover(falling, -0.9f, 0.2f, 0.1f, false, false,
				1.0f / 75.0f, 1.35f);
		Check(event == kPhysicalRolloverNone && falling.active,
			"airborne rollover timeout inhibited");
		PhysicalRolloverState flipping;
		for (int i = 0; i < 300; i++)
			event = AdvancePhysicalRollover(flipping, -0.9f, 12.0f, 3.0f, false, true,
				1.0f / 75.0f, 1.35f);
		Check(event == kPhysicalRolloverNone && !flipping.active && flipping.tippedTime == 0,
			"tilt in clear air never enters rollover");
		float landed = 0;
		for (int i = 0; i < 100 && landed == 0; i++) {
			event = AdvancePhysicalRollover(flipping, -0.9f, 6.0f, 2.0f, true, false,
				1.0f / 75.0f, 1.35f);
			if (event == kPhysicalRolloverBegan) landed = (i + 1) / 75.0f;
		}
		Check(landed >= 0.55f && landed < 0.57f,
			"inverted touchdown enters rollover after the usual dwell");
		PhysicalRolloverState blurKept;
		blurKept.blurSpent = true;
		AdvancePhysicalRollover(blurKept, -0.9f, 12.0f, 3.0f, false, true, 1.0f / 75.0f, 1.35f);
		Check(blurKept.blurSpent, "clear-air tilt keeps the spent blur");
	}
	//a crest reads its road rise from the touched face, not the wheel plane past the edge
	{
		float rise = 0;
		Check(ContactRiseSpeed(-0.36f, 0, 0.93f, 26.0f, 0, rise) && Near(rise, 10.06f, 0.05f),
			"climbing face rises under forward travel");
		Check(ContactRiseSpeed(0.36f, 0, -0.93f, 26.0f, 0, rise) && Near(rise, 10.06f, 0.05f),
			"a downward reported normal is flipped to the face's upper side");
		Check(ContactRiseSpeed(0.5f, 0, 0.866f, 23.5f, 0, rise) && Near(rise, -13.57f, 0.05f),
			"a descending face falls under forward travel");
		Check(!ContactRiseSpeed(1.0f, 0, 0.0f, 20.0f, 0, rise) && !ContactRiseSpeed(NAN, 0, 1, 20, 0, rise),
			"vertical and non-finite faces give no rise");
		GroundKickInput lip;
		lip.previousVz = 14.04f; lip.currentVz = 14.64f; lip.maximumDelta = 3.0f; lip.maximumUpSpeed = 2.25f;
		lip.upDot = 0.93f; lip.minimumSupport = 1.0f; lip.contactAge = 0.013f; lip.contactNormalZ = 0.89f;
		lip.previousValid = true;
		lip.roadRiseSpeed = 5.63f;
		bool planeClamps = LimitGroundKick(lip).clamped;
		ContactRiseSpeed(-0.46f, 0, 0.89f, 26.5f, 0, rise);
		lip.roadRiseSpeed = rise > 5.63f ? rise : 5.63f;
		Check(planeClamps && !LimitGroundKick(lip).clamped,
			"lip climb kept when the touched face supplies the rise");
		lip.currentVz = lip.roadRiseSpeed + 6.0f;
		lip.previousVz = lip.roadRiseSpeed;
		Check(LimitGroundKick(lip).clamped, "a real kick above the climbing face is still limited");
	}
	//1 m/s forward on a north-facing 400 kg body
	{
		float m[9] = { 0,-1,0, 1,0,0, 0,0,1 };
		Frame f = FrameFromMatrix(m);
		float imp[3];
		DeltaToImpulse(f, 1.0f, 0, 400.0f, imp);
		Check(Near(imp[0], 0, 0.01f) && Near(imp[1], 70.0f * 0.0699219f * 400.0f, 0.5f),
			"delta impulse magnitude");
		DeltaToImpulse(f, 0, 1.0f, 400.0f, imp);
		Check(Near(imp[0], -70.0f * 0.0699219f * 400.0f, 0.5f) && Near(imp[1], 0, 0.01f),
			"left delta impulse");
		Check(HasPlanarVelocityDelta(0.000001f, 0)
			&& HasAngularVelocityDelta(-0.000001f), "sub-frame deltas preserved");
		Check(!HasPlanarVelocityDelta(0, 0)
			&& !HasAngularVelocityDelta(0), "zero deltas skipped");
		Check(!HasPlanarVelocityDelta(std::nanf(""), 0)
			&& !HasAngularVelocityDelta(std::nanf("")), "invalid deltas rejected");
		float bodyYaw = 0, headingYaw = 0;
		Check(ResolveAuthoritativeYaw(0.6f, bodyYaw, headingYaw)
			&& Near(bodyYaw, 0.6f) && Near(headingYaw, -0.6f),
			"flight yaw preserves body sign and flips heading sign");
		Check(!ResolveAuthoritativeYaw(std::nanf(""), bodyYaw, headingYaw)
			&& bodyYaw == 0 && headingYaw == 0,
			"invalid flight yaw fails closed");
		float linearSpeed = 0, angularSpeed = 0;
		float publishScale = kVelScale * kMetresToGame * 2.0f;
		Check(MotionSpeeds(0.25f * publishScale, 0, 0,
			0, 0, 0.15f, publishScale, linearSpeed, angularSpeed)
			&& Near(linearSpeed, 0.25f) && Near(angularSpeed, 0.15f),
			"body motion converted to coast speeds");
		Check(!MotionSpeeds(0, 0, 0, 0, 0, 0, 0,
			linearSpeed, angularSpeed), "invalid motion scale rejected");
	}
	//newton seconds convert and cap
	{
		float imp = SuspensionImpulse(9810.0f, 1.0f / 60.0f, 1000.0f);
		Check(Near(imp, 9810.0f / 60.0f * 70.0f * 0.0699219f, 1.0f), "suspension impulse");
		float capped = SuspensionImpulse(1e9f, 1.0f / 60.0f, 1000.0f);
		float cap = 1000.0f * 4.0f * 9.81f / 60.0f * 70.0f * 0.0699219f;
		Check(Near(capped, cap, 1.0f), "suspension cap");
		Check(SuspensionImpulse(-50.0f, 0.016f, 1000.0f) == 0, "negative force rejected");
		Check(SuspensionImpulse(std::nanf(""), 0.016f, 1000.0f) == 0, "nan force rejected");
	}
	//supported chassis contacts are bounded, while intentional and genuinely rising paths pass
	{
		GroundKickInput input;
		input.previousVz = -2.4f;
		input.currentVz = 1.11f;
		input.maximumDelta = 1.75f;
		input.maximumUpSpeed = 2.25f;
		input.upDot = 1.0f;
		input.minimumSupport = 1.0f;
		input.contactAge = 0;
		input.contactNormalZ = 0.892f;
		input.previousValid = true;
		GroundKickResult limited = LimitGroundKick(input);
		Check(limited.clamped && Near(limited.velocity, -0.65f),
			"flat-road launch delta clamped");
		input.previousVz = 1.8f;
		input.currentVz = 4.9f;
		limited = LimitGroundKick(input);
		Check(limited.clamped && Near(limited.velocity, 2.25f),
			"supported upward speed clamped");
		input.roadRiseSpeed = 5.0f;
		limited = LimitGroundKick(input);
		Check(!limited.clamped && Near(limited.velocity, 4.9f),
			"rising road carrier preserved");
		input.roadRiseSpeed = 0;
		input.ramp = true;
		limited = LimitGroundKick(input);
		Check(!limited.clamped, "confirmed ramp preserved");
		input.ramp = false;
		input.jump = true;
		limited = LimitGroundKick(input);
		Check(!limited.clamped, "explicit jump preserved");
		input.jump = false;
		input.flight = true;
		limited = LimitGroundKick(input);
		Check(!limited.clamped, "airborne landing path preserved");
		input.flight = false;
		input.landingResponse = true;
		limited = LimitGroundKick(input);
		Check(!limited.clamped, "ordinary landing response remains exempt");
		input.boundLandingResponse = true;
		limited = LimitGroundKick(input);
		Check(limited.clamped && Near(limited.velocity, 2.25f),
			"bump-stop landing response shares the upward-speed bound");
		input.landingResponse = false;
		input.boundLandingResponse = false;
		input.minimumSupport = 0.5f;
		limited = LimitGroundKick(input);
		Check(!limited.clamped, "partial support takeoff preserved");
		input.minimumSupport = 1.0f;
		input.contactNormalZ = 0.2f;
		limited = LimitGroundKick(input);
		Check(!limited.clamped, "wall contact preserved");
		input.contactNormalZ = 0.9f;
		input.maximumDelta = 0;
		limited = LimitGroundKick(input);
		Check(!limited.clamped, "zero limit disables guard");
	}
	{
		//old rusty frame 3723, the dominant solved hull contact before the legacy guard
		const float scale = 9.7891f;
		const float r[] = {(38603.703f - 38592.30f) / 7, (-4564.403f + 4753.17f) / 7,
			(5378.406f - 5430.37f) / 7};
		const float n[] = {-.19021f, -.74099f, .64401f};
		const float w[] = {3.796f, .190f, 1.176f};
		auto normalSpeed = [&](float vz) {
			return ((35.973f + w[1] * r[2] - w[2] * r[1]) * n[0]
					   + (82.336f + w[2] * r[0] - w[0] * r[2]) * n[1]
					   + (vz * scale + w[0] * r[1] - w[1] * r[0]) * n[2])
				/ scale;
		};
		GroundKickInput input;
		input.previousVz = -2.82f;
		input.currentVz = 29.948f / scale;
		input.roadRiseSpeed = .03f;
		input.maximumDelta = 1.75f;
		input.maximumUpSpeed = 2.25f;
		input.upDot = .99f;
		input.minimumSupport = 1;
		input.contactAge = .013f;
		input.contactNormalZ = .996f;
		input.previousValid = true;
		auto legacy = LimitGroundKick(input);
		Check(normalSpeed(input.currentVz) > .1f && normalSpeed(legacy.velocity) < -2.5f,
			"logged vertical-only guard reopens a separating hull contact");
		input.maximumDelta = input.maximumUpSpeed = 0;
		auto physical = LimitGroundKick(input);
		Check(!physical.clamped && Near(physical.velocity, input.currentVz)
				&& normalSpeed(physical.velocity) > .1f,
			"disabled guard retains the coupled collision response");
	}
	//one rigid plane owns the four visual-travel constraints
	{
		CoupledBodyTargetInput input;
		const float x[4] = { 1, 1, -1, -1 };
		const float y[4] = { 1, -1, 1, -1 };
		for (int w = 0; w < 4; w++) {
			input.targetCompression[w] = 4.0f;
			input.droop[w] = 2.0f;
			input.bodyTravelGain[w] = 1.0f;
			input.planeX[w] = x[w];
			input.planeY[w] = y[w];
		}
		CoupledBodyTargetResult quiet = SolveCoupledBodyTarget(input);
		Check(quiet.valid && quiet.feasible && !quiet.active
			&& Near(quiet.heave, 0),
			"coupled body remains idle while every wheel fits its envelope");
		for (int w = 0; w < 4; w++) input.rawCompression[w] = 7.0f;
		CoupledBodyTargetResult heave = SolveCoupledBodyTarget(input);
		Check(heave.valid && heave.feasible && heave.active
			&& Near(heave.heave, 3.0f) && Near(heave.pitch, 0)
			&& Near(heave.roll, 0),
			"symmetric overflow becomes one chassis-heave target");
		for (int w = 0; w < 4; w++) input.bodyTravelGain[w] = 0.5f;
		CoupledBodyTargetResult oblique = SolveCoupledBodyTarget(input);
		Check(oblique.valid && oblique.feasible && Near(oblique.heave, 6.0f),
			"body correction includes contact-normal and suspension-axis gain");
		for (int w = 0; w < 4; w++) input.bodyTravelGain[w] = 1.0f;
		input.rawCompression[0] = input.rawCompression[2] = 7.0f;
		input.rawCompression[1] = input.rawCompression[3] = 0;
		CoupledBodyTargetResult left = SolveCoupledBodyTarget(input);
		Check(left.valid && left.feasible && left.active
			&& Near(left.corner[0], 3.0f) && Near(left.corner[2], 3.0f)
			&& Near(left.corner[1], 0) && Near(left.corner[3], 0),
			"same-side overflow becomes one heave-roll plane");
		const float recordedDepth[4] = { 8.413f, 5.135f, 13.914f, 10.642f };
		const float recordedStart[4] = { 4.25f, 4.25f, 3.5f, 3.5f };
		for (int w = 0; w < 4; w++) {
			input.rawCompression[w] = recordedStart[w] + recordedDepth[w];
			input.targetCompression[w] = recordedStart[w];
			input.droop[w] = 2.5f;
		}
		CoupledBodyTargetResult recorded = SolveCoupledBodyTarget(input);
		bool recordedFits = recorded.valid && recorded.feasible && recorded.active;
		for (int w = 0; w < 4; w++) {
			float compression = input.rawCompression[w] - recorded.corner[w];
			recordedFits = recordedFits
				&& compression <= input.targetCompression[w] + 0.001f
				&& compression >= -input.droop[w] - 0.001f;
		}
		Check(recordedFits,
			"recorded Old Rusty overflow resolves as one feasible body plane");
		input.rawCompression[0] = input.rawCompression[3] = 20.0f;
		input.rawCompression[1] = input.rawCompression[2] = -20.0f;
		for (int w = 0; w < 4; w++) {
			input.targetCompression[w] = 4.0f;
			input.droop[w] = 2.0f;
		}
		CoupledBodyTargetResult warp = SolveCoupledBodyTarget(input);
		Check(warp.valid && warp.active && !warp.feasible,
			"impossible diagonal terrain is reported instead of actuated");
		float support[4] = { 1, 1, 1, 1 };
		Check(CoupledBodyForceEligible(recorded, support),
			"feasible four-contact body target owns one actuator pass");
		support[2] = 0.84f;
		Check(!CoupledBodyForceEligible(recorded, support)
			&& !CoupledBodyForceEligible(warp, support),
			"partial or impossible targets cannot actuate the coupled body");
	}
	//the coupled overflow cannot buy a large upward velocity in one frame
	{
		CoupledBumpRiseInput input;
		input.requestedForce = 20000.0f;
		input.positiveCornerTravel = 5.0f;
		input.bodyMass = 1500.0f;
		input.currentVerticalSpeed = 0;
		input.angularFrequency = 11.0f;
		input.deltaTime = 1.0f / 75.0f;
		input.maximumRiseSpeed = 1.0f;
		input.maximumAcceleration = 9.81f;
		CoupledBumpRiseResult limited = LimitCoupledBumpRise(input);
		Check(limited.valid && limited.limited && limited.scale > 0
			&& limited.scale < 1.0f
			&& limited.requestedDelta * limited.scale
			<= input.maximumAcceleration * input.deltaTime + 0.0001f,
			"coupled bump rise is acceleration-bounded");
		input.currentVerticalSpeed = 2.0f;
		CoupledBumpRiseResult rising = LimitCoupledBumpRise(input);
		Check(rising.valid && rising.limited && Near(rising.scale, 0),
			"coupled bump adds no energy above its rise-speed target");
		bool frameRateSafe = true;
		const float rates[4] = { 30.0f, 60.0f, 75.0f, 120.0f };
		for (int i = 0; i < 4; i++) {
			input.currentVerticalSpeed = -1.0f;
			input.deltaTime = 1.0f / rates[i];
			CoupledBumpRiseResult frame = LimitCoupledBumpRise(input);
			if (!frame.valid || frame.requestedDelta * frame.scale
				> input.maximumAcceleration * input.deltaTime + 0.0001f)
				frameRateSafe = false;
		}
		Check(frameRateSafe,
			"coupled bump rise remains bounded from 30 through 120 Hz");
		input.requestedForce = 0;
		Check(Near(LimitCoupledBumpRise(input).scale, 1.0f),
			"inactive coupled bump leaves the force path unchanged");
	}
	//the bump stop is force-based: depth changes force, never a separation-speed target
	{
		BumpStopInput input;
		input.visualCompression = 5.5f;
		input.physicalCompression = 18.0f;
		input.cornerMass = 400.0f;
		input.angularFrequency = 6.2831853f * 2.1f;
		input.dampingRatio = 0.42f;
		input.support = 1.0f;
		input.compression = 5.5f;
		input.compressionRate = 3.0f;
		BumpStopResult boundary = SolveBumpStop(input);
		Check(boundary.valid && !boundary.active && Near(boundary.depth, 0)
			&& Near(boundary.springForce, 0) && Near(boundary.dampingForce, 0),
			"bump force is continuous from zero at the wheel-well boundary");
		input.compressionRate = 0;
		input.compression = 11.75f;
		BumpStopResult halfway = SolveBumpStop(input);
		input.compression = 18.0f;
		BumpStopResult full = SolveBumpStop(input);
		Check(halfway.valid && full.valid && halfway.active && full.active
			&& Near(full.springForce, halfway.springForce * 4.0f, 0.5f),
			"bump spring rises quadratically with penetration depth");
		const float inwardDepth[3] = { 0.5f, 6.25f, 12.5f };
		const float inwardRate[3] = { 0.0f, 1.0f, 3.0f };
		bool additive = true;
		for (int d = 0; d < 3; d++) {
			for (int r = 0; r < 3; r++) {
				input.compression = input.visualCompression + inwardDepth[d];
				input.compressionRate = inwardRate[r];
				BumpStopResult progressive = SolveBumpStop(input);
				SuspensionCornerForceInput forceInput;
				forceInput.compressionM = input.compression / 70.0f;
				forceInput.compressionRate = input.compressionRate;
				forceInput.cornerMass = input.cornerMass;
				forceInput.angularFrequency = input.angularFrequency;
				forceInput.dampingRatio = input.dampingRatio;
				forceInput.support = input.support;
				forceInput.bumpForce = progressive.force;
				SuspensionCornerForceResult combined =
					SolveSuspensionCornerForce(forceInput);
				float physical = combined.preloadForce + combined.springForce
					+ combined.dampingForce;
				if (!progressive.valid || !combined.valid
					|| combined.force + 0.5f < physical)
					additive = false;
			}
		}
		Check(additive,
			"bump response stays additive to the full physical spring curve");
		input.visualCompression = 2.25f;
		input.compression = 7.105f;
		input.compressionRate = 0;
		BumpStopResult stuckBump = SolveBumpStop(input);
		SuspensionCornerForceInput fullInput;
		fullInput.compressionM = input.compression / 70.0f;
		fullInput.cornerMass = input.cornerMass;
		fullInput.angularFrequency = input.angularFrequency;
		fullInput.dampingRatio = input.dampingRatio;
		fullInput.support = 1.0f;
		fullInput.bumpForce = stuckBump.force;
		SuspensionCornerForceResult fullSpring =
			SolveSuspensionCornerForce(fullInput);
		fullInput.compressionM = input.visualCompression / 70.0f;
		SuspensionCornerForceResult softenedSpring =
			SolveSuspensionCornerForce(fullInput);
		Check(stuckBump.valid && fullSpring.valid && softenedSpring.valid
			&& fullSpring.force > softenedSpring.force + 4000.0f,
			"recorded stuck corner retains physical spring authority past the arch limit");
		input.visualCompression = 5.5f;
		input.compression = 14.555f;
		input.compressionRate = 1.0f;
		BumpStopResult inward = SolveBumpStop(input);
		input.compressionRate = -1.0f;
		BumpStopResult outward = SolveBumpStop(input);
		Check(inward.valid && outward.valid && inward.force > inward.springForce
			&& outward.force < outward.springForce && outward.force >= 0,
			"signed damping resists motion without ever pulling the chassis down");
		input.compression = 1000.0f;
		input.compressionRate = 0;
		BumpStopResult extreme = SolveBumpStop(input);
		Check(extreme.valid && extreme.rangeLimited
			&& Near(extreme.force, full.force, 0.5f),
			"penetration beyond physical travel cannot increase bump stiffness");
		input.compression = std::nanf("");
		Check(!SolveBumpStop(input).valid, "invalid bump-stop input fails closed");
	}
	//the recorded 9.055-unit RL landing is bounded with one corner and no coupling
	{
		const float capG = 2.2f;
		BumpStopInput bumpInput;
		bumpInput.compression = 5.5f + 9.055f;
		bumpInput.visualCompression = 5.5f;
		bumpInput.physicalCompression = 18.0f;
		bumpInput.compressionRate = 3.0f;
		bumpInput.cornerMass = 400.0f;
		bumpInput.angularFrequency = 6.2831853f * 2.1f;
		bumpInput.dampingRatio = 0.42f;
		bumpInput.support = 1.0f;
		BumpStopResult bump = SolveBumpStop(bumpInput);
		SuspensionForceInput force;
		for (int w = 0; w < 4; w++) force.cornerMass[w] = 400.0f;
		force.bodyMass = 1600.0f;
		force.capG = capG;
		force.leverX[2] = -119.504f / 7.0f;
		force.leverY[2] = 67.201f / 7.0f;
		ConfigureHighwaymanWrench(force);
		SuspensionCornerForceInput cornerInput;
		cornerInput.compressionM = bumpInput.compression / 70.0f;
		cornerInput.compressionRate = bumpInput.compressionRate;
		cornerInput.cornerMass = bumpInput.cornerMass;
		cornerInput.angularFrequency = bumpInput.angularFrequency;
		cornerInput.dampingRatio = bumpInput.dampingRatio;
		cornerInput.support = bumpInput.support;
		cornerInput.bumpForce = bump.force;
		SuspensionCornerForceResult corner =
			SolveSuspensionCornerForce(cornerInput);
		force.force[2] = corner.force;
		SuspensionForceResult bounded = BoundSuspensionForces(force);
		float cornerLimit = 400.0f * capG * 9.81f;
		Check(bump.valid && bounded.valid && bounded.cornerLimited
			&& bounded.angularLimited && bounded.applied[2] <= cornerLimit + 0.5f
			&& AngularWrenchSafe(force, bounded)
			&& bounded.totalForce <= bounded.bodyLimit + 0.5f,
			"single-corner deep landing stays inside G, body and angular budgets");
		const float depths[4] = { 0.5f, 2.0f, 9.055f, 60.0f };
		bool depthBounded = true;
		for (int i = 0; i < 4; i++) {
			bumpInput.compression = bumpInput.visualCompression + depths[i];
			BumpStopResult depthBump = SolveBumpStop(bumpInput);
			cornerInput.compressionM = bumpInput.compression / 70.0f;
			cornerInput.bumpForce = depthBump.force;
			SuspensionCornerForceResult depthCorner =
				SolveSuspensionCornerForce(cornerInput);
			force.force[2] = depthCorner.force;
			SuspensionForceResult depthForce = BoundSuspensionForces(force);
			if (!depthBump.valid || !depthCorner.valid || !depthForce.valid
				|| depthForce.totalForce > depthForce.bodyLimit + 0.5f
				|| depthForce.applied[2] > cornerLimit + 0.5f
				|| !AngularWrenchSafe(force, depthForce))
				depthBounded = false;
		}
		Check(depthBounded,
			"single-corner response remains G-bounded across penetration depth");
		float rejectedBias = 9.055f / 70.0f * 0.35f / (1.0f / 75.0f);
		Check(rejectedBias > 3.0f
			&& bounded.totalForce / force.bodyMass / 75.0f < 0.2f,
			"recorded Baumgarte launch magnitude is absent from the force response");
		const float rates[4] = { 30.0f, 60.0f, 75.0f, 120.0f };
		bool rateBounded = true;
		for (int i = 0; i < 4; i++) {
			SuspensionForceInput rateInput = force;
			ConfigureHighwaymanWrench(rateInput, rates[i]);
			SuspensionForceResult rateResult = BoundSuspensionForces(rateInput);
			float dv = rateResult.totalForce / rateInput.bodyMass / rates[i];
			float limit = capG * 9.81f / rates[i];
			if (dv > limit + 0.0001f || !AngularWrenchSafe(rateInput, rateResult))
				rateBounded = false;
		}
		Check(rateBounded,
			"single-corner depth stays inside linear and angular budgets at every frame rate");
	}
	//four corners resolve as one 6-dof wrench with one body-wide force budget
	{
		SuspensionForceInput force;
		force.bodyMass = 1600.0f;
		force.capG = 2.2f;
		ConfigureHighwaymanWrench(force);
		const float x[4] = { 119.504f, 119.504f, -119.504f, -119.504f };
		const float y[4] = { 67.201f, -67.201f, 67.201f, -67.201f };
		const float depth[4] = { 6.689f, 2.597f, 9.055f, 0.0f };
		for (int w = 0; w < 4; w++) {
			float visual = w < 2 ? 2.25f : 5.5f;
			BumpStopInput input;
			input.compression = visual + depth[w];
			input.visualCompression = visual;
			input.physicalCompression = 18.0f;
			input.cornerMass = 400.0f;
			input.angularFrequency = 6.2831853f * 2.1f;
			input.dampingRatio = 0.42f;
			input.support = 1.0f;
			BumpStopResult bump = SolveBumpStop(input);
			SuspensionCornerForceInput cornerInput;
			cornerInput.compressionM = input.compression / 70.0f;
			cornerInput.cornerMass = input.cornerMass;
			cornerInput.angularFrequency = input.angularFrequency;
			cornerInput.dampingRatio = input.dampingRatio;
			cornerInput.support = input.support;
			cornerInput.bumpForce = bump.force;
			SuspensionCornerForceResult corner =
				SolveSuspensionCornerForce(cornerInput);
			force.force[w] = corner.force;
			force.cornerMass[w] = 400.0f;
			force.leverX[w] = x[w] / 7.0f;
			force.leverY[w] = y[w] / 7.0f;
		}
		SuspensionForceResult coupled = BoundSuspensionForces(force);
		float dt = 1.0f / 75.0f;
		float vz = coupled.totalForce / force.bodyMass * dt;
		Check(coupled.valid && coupled.cornerLimited
			&& coupled.totalForce <= force.bodyMass * force.capG * 9.81f + 0.5f
			&& std::isfinite(vz) && AngularWrenchSafe(force, coupled),
			"frame 8926 depths produce one finite fully bounded 6-dof wrench");
		SuspensionForceInput overMass = force;
		for (int w = 0; w < 4; w++) {
			overMass.cornerMass[w] = 500.0f;
			overMass.force[w] = 1.0e6f;
		}
		SuspensionForceResult bodyBounded = BoundSuspensionForces(overMass);
		Check(bodyBounded.valid && bodyBounded.cornerLimited && bodyBounded.bodyLimited
			&& Near(bodyBounded.totalForce, bodyBounded.bodyLimit, 0.5f),
			"body budget closes a corner-mass sum above the rigid-body mass");
		SuspensionForceInput symmetric = force;
		for (int w = 0; w < 4; w++) symmetric.force[w] = 10000.0f;
		SuspensionForceResult balanced = BoundSuspensionForces(symmetric);
		Check(balanced.valid && Near(balanced.torqueX, 0, 0.5f)
			&& Near(balanced.torqueY, 0, 0.5f),
			"symmetric four-corner load cannot pump roll or pitch");
	}
	//recorded same-side landing cannot turn its vertical load into an angular launch
	{
		SuspensionForceInput force;
		force.bodyMass = 1600.0f;
		force.capG = 2.2f;
		ConfigureHighwaymanWrench(force);
		const float x[4] = { 119.504f, 119.504f, -119.504f, -119.504f };
		const float y[4] = { 67.201f, -67.201f, 67.201f, -67.201f };
		for (int w = 0; w < 4; w++) {
			force.cornerMass[w] = 400.0f;
			force.leverX[w] = x[w] / 7.0f;
			force.leverY[w] = y[w] / 7.0f;
		}
		force.force[0] = 11348.0f;
		force.force[2] = 19656.0f;
		SuspensionForceResult bounded = BoundSuspensionForces(force);
		float ratio0 = bounded.applied[0] / (400.0f * 2.2f * 9.81f);
		float ratio2 = bounded.applied[2] / (400.0f * 2.2f * 9.81f);
		Check(bounded.valid && bounded.cornerLimited && bounded.angularLimited
			&& bounded.angularScale < 1.0f && Near(ratio0, ratio2, 0.0001f)
			&& AngularWrenchSafe(force, bounded),
			"recorded same-side landing is uniformly scaled as one safe wrench");

		SuspensionForceInput preserved = force;
		preserved.preserveHeave = true;
		for (int w = 0; w < 4; w++) preserved.support[w] = 1.0f;
		SuspensionForceResult heave = BoundSuspensionForces(preserved);
		Check(heave.valid && heave.angularLimited && heave.heavePreserved
			&& Near(heave.totalForce, 2.0f * 400.0f * 2.2f * 9.81f, 0.5f)
			&& heave.applied[1] > 0 && heave.applied[3] > 0
			&& AngularWrenchSafe(preserved, heave),
			"coupled angular limiting redistributes force without deleting heave");
		preserved.support[3] = 0;
		SuspensionForceResult partial = BoundSuspensionForces(preserved);
		Check(partial.valid && !partial.heavePreserved
			&& Near(partial.applied[1], 0) && Near(partial.applied[3], 0),
			"partial contact cannot receive redistributed suspension force");

		SuspensionForceInput speed = force;
		SuspensionForceResult seed = BoundSuspensionForces(speed);
		float directionLength = std::sqrt(seed.requestedDeltaRoll * seed.requestedDeltaRoll
			+ seed.requestedDeltaPitch * seed.requestedDeltaPitch);
		float nearLimit = 89.0f * 0.0174532925f;
		speed.angularVelocity[0] = seed.requestedDeltaRoll / directionLength * nearLimit;
		speed.angularVelocity[1] = seed.requestedDeltaPitch / directionLength * nearLimit;
		SuspensionForceResult speedBounded = BoundSuspensionForces(speed);
		Check(directionLength > 0 && speedBounded.valid && speedBounded.angularLimited
			&& AngularWrenchSafe(speed, speedBounded),
			"suspension torque cannot push existing roll-pitch motion through its speed cap");

		SuspensionForceInput braking = force;
		float overLimit = 100.0f * 0.0174532925f;
		braking.angularVelocity[0] = -seed.requestedDeltaRoll / directionLength * overLimit;
		braking.angularVelocity[1] = -seed.requestedDeltaPitch / directionLength * overLimit;
		SuspensionForceResult brakingResult = BoundSuspensionForces(braking);
		Check(brakingResult.valid && brakingResult.totalForce > 0
			&& brakingResult.predictedRollRate * brakingResult.predictedRollRate
				+ brakingResult.predictedPitchRate * brakingResult.predictedPitchRate
			< brakingResult.currentRollRate * brakingResult.currentRollRate
				+ brakingResult.currentPitchRate * brakingResult.currentPitchRate
			&& AngularWrenchSafe(braking, brakingResult),
			"an over-limit body still accepts suspension torque that brakes its rotation");

		SuspensionForceInput invalid = force;
		invalid.inverseInertia[0] = std::nanf("");
		SuspensionForceResult rejected = BoundSuspensionForces(invalid);
		Check(!rejected.valid && Near(rejected.totalForce, 0),
			"invalid runtime inertia fails closed without a suspension impulse");
		invalid = force;
		for (int i = 0; i < 9; i++) invalid.inverseInertia[i] = 0;
		rejected = BoundSuspensionForces(invalid);
		Check(!rejected.valid && Near(rejected.totalForce, 0),
			"zero runtime inverse inertia also fails closed");
	}
	//the recorded stuck pose keeps the driven axle unloaded but commands one bounded recovery wrench
	{
		const float compression[4] = { 7.10f, 0.84f, -6.72f, -6.04f };
		const float visual[4] = { 2.25f, 2.25f, 5.5f, 5.5f };
		const float support[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
		const float x[4] = { 119.504f, 119.504f, -119.504f, -119.504f };
		const float y[4] = { 67.201f, -67.201f, 67.201f, -67.201f };
		SuspensionForceInput force;
		SuspensionForceInput softened;
		force.bodyMass = softened.bodyMass = 1600.0f;
		force.capG = softened.capG = 2.2f;
		ConfigureHighwaymanWrench(force);
		ConfigureHighwaymanWrench(softened);
		for (int w = 0; w < 4; w++) {
			BumpStopInput bumpInput;
			bumpInput.compression = compression[w];
			bumpInput.visualCompression = visual[w];
			bumpInput.physicalCompression = 18.0f;
			bumpInput.cornerMass = 400.0f;
			bumpInput.angularFrequency = 6.2831853f * 2.1f;
			bumpInput.dampingRatio = 0.42f;
			bumpInput.support = support[w];
			BumpStopResult bump = SolveBumpStop(bumpInput);
			SuspensionCornerForceInput cornerInput;
			cornerInput.compressionM = compression[w] / 70.0f;
			cornerInput.cornerMass = 400.0f;
			cornerInput.angularFrequency = bumpInput.angularFrequency;
			cornerInput.dampingRatio = bumpInput.dampingRatio;
			cornerInput.support = support[w];
			cornerInput.bumpForce = bump.force;
			SuspensionCornerForceResult corner =
				SolveSuspensionCornerForce(cornerInput);
			force.force[w] = corner.force;
			cornerInput.compressionM = (compression[w] < visual[w]
				? compression[w] : visual[w]) / 70.0f;
			SuspensionCornerForceResult oldCorner =
				SolveSuspensionCornerForce(cornerInput);
			softened.force[w] = oldCorner.force;
			force.cornerMass[w] = softened.cornerMass[w] = 400.0f;
			force.leverX[w] = softened.leverX[w] = x[w] / 7.0f;
			force.leverY[w] = softened.leverY[w] = y[w] / 7.0f;
		}
		SuspensionForceResult recovered = BoundSuspensionForces(force);
		SuspensionForceResult old = BoundSuspensionForces(softened);
		bool frameRecovered = recovered.valid && old.valid
			&& recovered.requestedTorqueY < old.requestedTorqueY - 10000.0f
			&& Near(recovered.applied[2], 0, 0.5f)
			&& Near(recovered.applied[3], 0, 0.5f)
			&& recovered.totalForce <= recovered.bodyLimit + 0.5f
			&& AngularWrenchSafe(force, recovered)
			&& AngularWrenchSafe(softened, old);
		if (!frameRecovered)
			printf("frame 1327 recovered %.2f/%.2f old %.2f/%.2f limit %.2f\n",
				recovered.totalForce, recovered.torqueY,
				old.totalForce, old.torqueY, recovered.bodyLimit);
		Check(frameRecovered,
			"frame 1327 exposes the requested recovery moment but bounds the applied wrench");
	}
	//lever through identity and through yaw
	{
		float m[9] = { 1,0,0, 0,1,0, 0,0,1 };
		float rx, ry;
		LeverWorld(m, 140.0f, 0, &rx, &ry);
		Check(Near(rx, 20.0f) && Near(ry, 0), "lever identity");
		float y[9] = { 0,-1,0, 1,0,0, 0,0,1 };
		LeverWorld(y, 140.0f, 0, &rx, &ry);
		Check(Near(rx, 0) && Near(ry, 20.0f), "lever yawed");
	}
	{
		SnagGeometry g;
		g.centerHit = g.leadHit = g.exitHit = true;
		g.centerRise = 8.0f;
		g.leadRise = 1.0f;
		g.exitRise = 0;
		Check(ClassifySnag(g, false) == kSnagBelly, "belly snag classified");
		g.centerRise = 1.0f;
		g.leadRise = 6.0f;
		Check(ClassifySnag(g, true) == kSnagStep, "step snag classified");
		Check(ClassifySnag(g, false) == kSnagNone, "unconfirmed step rejected");
		g.leadRise = 1.0f;
		Check(ClassifySnag(g, false) == kSnagSeam, "seam snag classified");
		g.centerObject = true;
		Check(ClassifySnag(g, false) == kSnagNone, "object snag rejected");
		g.centerObject = false;
		g.exitRise = 30.0f;
		Check(ClassifySnag(g, false) == kSnagNone, "undriveable rise rejected");
	}
	{
		Check(Near(DrivenAxleSlip(-0.25f, 0.85f), 0.85f),
			"driven axle slip is normalized and unsigned");
		Check(SnagMotionEligible(0.02f, 0.99f, 1.0f, 0.45f),
			"low speed full slip qualifies for snag recovery");
		Check(!SnagMotionEligible(0.02f, 0.30f, 1.0f, 0.45f),
			"low driven slip rejects snag recovery");
		Check(!SnagMotionEligible(1.01f, 1.0f, 1.0f, 0.45f)
			&& !SnagMotionEligible(-1.01f, 1.0f, 1.0f, 0.45f),
			"forward and reverse speed use the same snag limit");
	}
	{
		bool grounded[4] = { true, true, true, true };
		float support[4] = { 1, 1, 1, 1 };
		float excess[4] = {};
		Check(ResolveSnagSupportMode(grounded, support, excess, false)
			== kSnagSupportFull, "ordinary snag recovery retains full support");
		grounded[2] = grounded[3] = false;
		support[2] = support[3] = 0;
		excess[2] = 1.86f;
		excess[3] = 5.32f;
		Check(ResolveSnagSupportMode(grounded, support, excess, true)
			== kSnagSupportHighCentre,
			"recorded front-supported rear-unreachable pose qualifies");
		Check(ResolveSnagSupportMode(grounded, support, excess, false)
			== kSnagSupportNone, "partial support recovery is independently gated");
		excess[2] = 0.49f;
		Check(ResolveSnagSupportMode(grounded, support, excess, true)
			== kSnagSupportNone, "marginal rear reach does not trigger recovery");
		excess[2] = 1.86f;
		support[2] = 0.06f;
		Check(ResolveSnagSupportMode(grounded, support, excess, true)
			== kSnagSupportNone, "a load-bearing rear corner blocks partial recovery");
		support[2] = 0;
		grounded[1] = false;
		support[1] = 0;
		Check(ResolveSnagSupportMode(grounded, support, excess, true)
			== kSnagSupportNone, "one front corner cannot anchor recovery");
		Check(HighCentreMotionEligible(0.02f, 1.0f)
			&& !HighCentreMotionEligible(1.01f, 1.0f)
			&& !HighCentreMotionEligible(std::nanf(""), 1.0f),
			"high-centre recovery still requires finite near-rest motion");
	}
	{
		bool grounded[4] = { true, true, true, true };
		float support[4] = { 1, 1, 1, 1 };
		float excess[4] = {};
		unsigned mask = 0;
		Check(ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 2, &mask)
			== kSnagSupportNone && mask == 0, "a car on four loaded wheels is not beached");
		grounded[0] = grounded[2] = false;
		support[0] = support[2] = 0;
		Check(ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 2, &mask)
			== kSnagSupportBeached && mask == 0x5,
			"two wheels with no ground in reach beach the car whichever corners they are");
		grounded[2] = true;
		excess[2] = 0.3f;
		Check(ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 2, &mask)
			== kSnagSupportNone && mask == 0x1, "ground just past droop within the excess is not hanging");
		excess[2] = 4.0f;
		Check(ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 2, &mask)
			== kSnagSupportBeached && mask == 0x5, "ground beyond the travel by the excess hangs the wheel");
		support[2] = 0.06f;
		Check(ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 2)
			== kSnagSupportNone, "a wheel carrying load is not hanging");
		support[2] = std::nanf("");
		Check(ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 2)
			== kSnagSupportNone, "non-finite support never hangs a wheel");
		support[2] = 0;
		Check(ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 3)
			== kSnagSupportNone && ResolveBeachedSupport(grounded, support, excess, 0.05f, 0.5f, 0)
			== kSnagSupportNone, "wheel count is a tunable with a sane range");
		Check(ResolveSnagSupportMode(grounded, support, excess, false) == kSnagSupportNone,
			"the snag support modes are untouched by beached wheels");

		float stalled = 0;
		bool fired = false;
		for (int i = 0; i < 44; i++) fired = BeachedReady(0, 1.0f / 30, 1.5f, stalled) || fired;
		Check(!fired, "beached waits the full stall time");
		fired = BeachedReady(0, 1.0f / 30, 1.5f, stalled);
		fired = BeachedReady(0, 1.0f / 30, 1.5f, stalled) || fired;
		Check(fired, "beached fires after the stall time");
		stalled = 0;
		for (int i = 0; i < 60; i++) fired = BeachedReady(kBeachedGateTouch, 1.0f / 30, 1.5f, stalled);
		Check(!fired && stalled >= 1.5f, "a stale touch holds the fire but keeps the stall clock");
		Check(BeachedReady(0, 1.0f / 30, 1.5f, stalled), "a fresh touch fires a held stall at once");
		Check(!BeachedReady(kBeachedGateInput, 1.0f / 30, 1.5f, stalled) && stalled == 0,
			"any other gate resets the stall clock");
		stalled = 2;
		Check(!BeachedReady(0, 0.5f, 1.5f, stalled) && stalled == 0, "a long frame resets the stall clock");

		float x = 0, y = 0;
		Check(BeachedSlideDirection(0, 1, -1, 0, 1, 0, 0, 0.5f, &x, &y) && Near(x, 0) && Near(y, 1),
			"no touch point slides straight along the throttle");
		Check(BeachedSlideDirection(0, 1, -1, 0, -1, 0, 0, 0.5f, &x, &y) && Near(x, 0) && Near(y, -1),
			"reverse throttle slides backwards");
		Check(BeachedSlideDirection(0, 1, -1, 0, 1, 40, 0, 0.5f, &x, &y)
			&& x > 0.4f && y > 0.85f && Near(x * x + y * y, 1),
			"a contact on the left bends the slide right, unit length");
		Check(BeachedSlideDirection(0, 1, -1, 0, 1, 0, -40, 0.5f, &x, &y) && Near(x, 0) && Near(y, 1),
			"a contact dead ahead or behind adds no sideways bend");
		Check(BeachedSlideDirection(0, 1, -1, 0, 1, 0.5f, 0, 0.5f, &x, &y) && Near(x, 0),
			"a contact under the centre adds no sideways bend");
		Check(!BeachedSlideDirection(0, 1, -1, 0, 0, 40, 0, 0.5f, &x, &y)
			&& !BeachedSlideDirection(std::nanf(""), 1, -1, 0, 1, 0, 0, 0.5f, &x, &y),
			"no direction or a broken frame gives no slide");

		Check(Near(BeachedVelocityDelta(0.6f, 0, 3.0f, 0.02f), 0.06f), "beached slide acceleration capped");
		Check(Near(BeachedVelocityDelta(0.38f, 0.35f, 3.0f, 0.02f), 0.03f), "beached lift stops at its target");
		Check(BeachedVelocityDelta(0.38f, 0.5f, 3.0f, 0.02f) == 0
			&& BeachedVelocityDelta(0.38f, 0, 3.0f, 0.2f) == 0
			&& BeachedVelocityDelta(0.38f, std::nanf(""), 3.0f, 0.02f) == 0,
			"beached push never brakes, never runs on a long frame or bad input");
	}
	{
		Check(Near(SnagLiftDelta(kSnagBelly, 0.02f, 0), 0.06f),
			"snag lift acceleration capped");
		Check(SnagLiftDelta(kSnagStep, 0.02f, 0.31f) == 0,
			"snag lift target capped");
		Check(SnagLiftDelta(kSnagBelly, 0.2f, 0) == 0,
			"snag lift long frame rejected");
		float imp = VerticalDeltaToImpulse(0.05f, 1600.0f);
		Check(Near(imp, 0.05f * 1600.0f * 70.0f * 0.0699219f, 0.1f),
			"snag lift impulse conversion");
		Check(VerticalDeltaToImpulse(-1.0f, 1600.0f) == 0,
			"negative snag lift rejected");
	}
	printf(failures ? "HARNESS FAIL (%d)\n" : "HARNESS PASS\n", failures);
	return failures ? 1 : 0;
}
