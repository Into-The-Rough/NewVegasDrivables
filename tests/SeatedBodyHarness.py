#!/usr/bin/env python3
"""A real-body passenger lands where the passenger clone does, and the root-hold rule refuses a clip that cannot hold it."""
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

FIXTURE = r'''
#include "drivables/SeatedBodyPolicy.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace Drivables::SeatedBodyPolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static float Rand(float lo, float hi)
{
	return lo + (hi - lo) * (float)std::rand() / (float)RAND_MAX;
}

//gamebryo NiMatrix3::MakeZRotation, the same call builds the clone's seat node and the body's target
static void ZRotation(float angle, float out[3][3])
{
	float s = std::sin(angle), c = std::cos(angle);
	float m[3][3] = {{c, s, 0}, {-s, c, 0}, {0, 0, 1}};
	for (int r = 0; r < 3; r++)
		for (int k = 0; k < 3; k++) out[r][k] = m[r][k];
}

static Transform RandomRotation(float scale)
{
	float a[3][3], b[3][3], c[3][3];
	ZRotation(Rand(-3.1f, 3.1f), a);
	float x = Rand(-0.4f, 0.4f), y = Rand(-0.4f, 0.4f);
	float rx[3][3] = {{1, 0, 0}, {0, std::cos(x), std::sin(x)}, {0, -std::sin(x), std::cos(x)}};
	float ry[3][3] = {{std::cos(y), 0, -std::sin(y)}, {0, 1, 0}, {std::sin(y), 0, std::cos(y)}};
	for (int r = 0; r < 3; r++)
		for (int k = 0; k < 3; k++) {
			b[r][k] = 0;
			for (int j = 0; j < 3; j++) b[r][k] += a[r][j] * rx[j][k];
		}
	for (int r = 0; r < 3; r++)
		for (int k = 0; k < 3; k++) {
			c[r][k] = 0;
			for (int j = 0; j < 3; j++) c[r][k] += b[r][j] * ry[j][k];
		}
	Transform t;
	for (int r = 0; r < 3; r++) {
		for (int k = 0; k < 3; k++) t.rotate[r][k] = c[r][k];
		t.translate[r] = Rand(-5000, 5000);
	}
	t.scale = scale;
	return t;
}

static Transform Inverse(const Transform& t)
{
	Transform out;
	for (int r = 0; r < 3; r++)
		for (int k = 0; k < 3; k++) out.rotate[r][k] = t.rotate[k][r];
	for (int r = 0; r < 3; r++) {
		float v = 0;
		for (int k = 0; k < 3; k++) v += out.rotate[r][k] * t.translate[k];
		out.translate[r] = -v / t.scale;
	}
	out.scale = 1 / t.scale;
	return out;
}

static float Error(const Transform& a, const Transform& b)
{
	float worst = 0;
	for (int r = 0; r < 3; r++) {
		worst = std::fmax(worst, std::fabs(a.translate[r] - b.translate[r]) * 0.01f);
		for (int k = 0; k < 3; k++) worst = std::fmax(worst, std::fabs(a.rotate[r][k] - b.rotate[r][k]));
	}
	return worst;
}

int main()
{
	std::srand(58);
	float worst = 0, roundTrip = 0;
	for (int i = 0; i < 2000; i++) {
		Transform frame = RandomRotation(i % 3 ? 1.0f : Rand(0.8f, 1.2f));
		float seatLocal[3] = {Rand(-320, 120), Rand(-120, 120), Rand(-20, 60)};
		float yawDegrees = Rand(-180, 180);
		float yaw[3][3];
		ZRotation(1.5707963268f + yawDegrees * 0.01745329252f, yaw);

		//the clone: a seat node under RotControl, the clone root at identity, its pivot normalised against its parent in clone space
		Transform seatNode;
		for (int r = 0; r < 3; r++) {
			seatNode.translate[r] = seatLocal[r];
			for (int k = 0; k < 3; k++) seatNode.rotate[r][k] = yaw[r][k];
		}
		Transform seatWorld = Compose(frame, seatNode);
		Transform cloneParent = RandomRotation(1.0f);
		Transform clonePivot = Compose(Compose(seatWorld, cloneParent), Inverse(cloneParent));

		//the body: its own root and skeleton chain anywhere, the pivot written against the parent's world transform
		Transform bodyParent = Compose(RandomRotation(Rand(0.9f, 1.1f)), RandomRotation(1.0f));
		Transform target = SeatTarget(frame, seatLocal, yaw);
		Transform bodyPivot = Compose(bodyParent, PivotLocal(bodyParent, target));

		worst = std::fmax(worst, Error(bodyPivot, clonePivot));
		roundTrip = std::fmax(roundTrip, Error(target, seatWorld));
	}
	std::printf("worst pivot error %.6f, target error %.6f\n", worst, roundTrip);
	Check(roundTrip < 1e-4f, "the seat target is the clone's seat node in the world");
	Check(worst < 1e-3f, "the body pivot lands on the clone's pivot for the same seat");

	Transform identity;
	float zero[3] = {0, 0, 0};
	Transform flat = SeatTarget(identity, zero, identity.rotate);
	Check(Error(flat, identity) < 1e-6f, "a seat at the frame origin with no yaw is the frame");

	Check(RootDecision(false, 35, true, 10) == Root::Wait, "no decision before the seat clip plays");
	Check(RootDecision(true, 35, false, 0.5f) == Root::Wait, "a clip still blending in waits");
	Check(RootDecision(true, 35, true, 0.5f) == Root::Hold, "a clip owning the root holds it");
	Check(RootDecision(true, 0, true, 0.5f) == Root::Refuse, "a priority-zero NonAccum block is refused");
	Check(RootDecision(true, -1, false, 0.1f) == Root::Refuse, "a clip without NonAccum is refused");
	Check(RootDecision(true, 35, false, kRootHoldSeconds) == Root::Refuse,
		"a clip that never takes the root is refused once the hold time is out");

	Check(!Ghosted(true, false), "an open cab shows its occupants, no ghost");
	Check(Ghosted(false, false), "a closed cab ghosts like its driver");
	Check(Ghosted(true, true), "an enclosed cabin ghosts even when open");
	Check(Seats(false, false), "an open or a closed car seats a real body");
	Check(!Seats(true, false), "an exposed rider vehicle is not seated yet");
	Check(!Seats(false, true), "an enclosed cabin is not seated yet");

	Occupant person;
	Check(CopyReason(person) == Copy::None, "a humanoid in an open or closed car sits as its body");
	Occupant o = person;
	o.exposedRider = true;
	Check(CopyReason(o) == Copy::ExposedRider, "an exposed rider pairing keeps the copy");
	o = person;
	o.enclosedCabin = true;
	Check(CopyReason(o) == Copy::EnclosedCabin, "an enclosed cabin keeps the copy");
	o = person;
	o.enclosedSeat = true;
	Check(CopyReason(o) == Copy::EnclosedSeat, "an enclosed seat keeps the copy");
	o = person;
	o.creatureSeat = true;
	Check(CopyReason(o) == Copy::CreatureSeat, "a creature seat keeps the copy");
	o = person;
	o.character = false;
	Check(CopyReason(o) == Copy::NotCharacter, "a creature keeps the copy");
	o = person;
	o.floating = true;
	Check(CopyReason(o) == Copy::Floating, "a floating passenger keeps the copy");
	o = person;
	o.knockRefusal = false;
	Check(CopyReason(o) == Copy::NoKnockRefusal, "without the knockdown refusal a body could be thrown out, the copy stays");
	Check(Seats(false, false) == (CopyReason(person) == Copy::None), "the copy rule agrees with the ride rule");
	for (int c = 0; c <= (int)Copy::IdleRefused; c++) Check(Name((Copy)c) && *Name((Copy)c), "every reason has a name");
	Check(!Stranded(true, true, false, true), "a body in its ride's cell is left where it is");
	Check(!Stranded(true, false, false, true), "a body a cell over in its ride's worldspace is carried by its teleport, never moved");
	Check(Stranded(false, false, false, false), "a body with no cell is moved to its ride");
	Check(Stranded(true, false, true, false), "a body in another interior is moved to its ride");
	Check(Stranded(true, false, false, false), "a body in another worldspace is moved to its ride");
	return failures ? 1 : 0;
}
'''


def flat(path):
	return re.sub(r"\s+", " ", (ROOT / path).read_text(encoding="utf-8"))


def production():
	body = flat("drivables/SeatedBody.cpp")
	clone = flat("drivables/SeatClone.cpp")
	yaw = "1.5707963268f + seatYawOffset * 0.01745329252f"
	assert yaw in clone, "the clone seat yaw moved"
	assert "1.5707963268f + pose.yaw * 0.01745329252f" in body, "the body seat yaw differs from the clone's"
	assert "SeatedBodyPolicy::PivotLocal(FromWorld(parent), SeatedBodyPolicy::SeatTarget(FromWorld(frame), seatLocal, seatYaw))" in body
	assert 'FindObject((NiAVObject*)vehicleRoot, "RotControl")' in body, "the body seat is not framed by RotControl"
	assert "SeatedRootPose::Ready(sequence, nonAccum)" in body, "the root hold no longer asks the seat clip"
	assert "SeatedBodyPolicy::Ghosted(HasExposedOccupants(session.cfg), HasEnclosedCabin(session.cfg))" in body
	update = body[body.index("void Update(Pose& pose, Actor* actor, TESObjectREFR* vehicle"):body.index("void Present(Pose& pose")]
	assert update.index("SeatedBodyPolicy::Stranded(own != nullptr, own == ride,") < update.index("MoveToRef(actor, vehicle, 0, 0, capsuleZ);"), \
		"the engine's move fades a body in and resets its animation, only a stranded body is moved to its ride"
	assert "actor->parentCell != vehicle->parentCell" not in update, "a body a cell over from its ride is moved again"
	present = body[body.index("void Present(Pose& pose, Actor* actor, TESObjectREFR* vehicle, bool fitShort)"):body.index("void End(Pose& pose")]
	hide = present.index("if (!pose.rootHeld && !(root->m_flags & NiAVObject::kNiFlag_Hidden)) { root->SetHidden(true); pose.rootHidden = true; }")
	assert present.index("pose.rootHidden = false; }") < hide < present.index("if (pose.rootHeld && pose.rootHidden) { root->SetHidden(firstPerson); pose.rootHidden = false; }"), \
		"a body shows only once its seat clip holds the root, a new root starts unowned"
	assert "pose.seatScale.Apply(pose.pivot, fitShort && actor->GetActorType() != 0);" in present, \
		"the short fit scales the seated pivot and leaves creatures at their own size"
	end = body[body.index("void End(Pose& pose"):body.index("void Suspend(Pose& pose")]
	assert "pose.seatScale.Release();" in end, \
		"a body leaving its seat gets its own scale back"
	assert "if (pose.rootHidden) root->SetHidden(pose.player && !((PlayerCharacter*)actor)->IsThirdPerson());" in end and "pose.rootHidden = false;" in end, \
		"a released body is never left hidden, the player's stays hidden only while the engine hides it in first person"
	assert "bool firstPerson = pose.player && !((PlayerCharacter*)actor)->IsThirdPerson();" in present
	companion = flat("drivables/CompanionPassenger.cpp")
	assign = companion[companion.index("static void AssignPassenger("):companion.index("static bool CompanionSeat(")]
	assert "occupant.knockRefusal = HorseFalls::KnockRefusalReady();" in assign
	assert "SeatOccupancy::Seat(s_companionVehicleRefID, slot, actorID, SeatOccupancy::kCompanion, cfg, seat, driverSeat, idleID, copy == SeatedBodyPolicy::Copy::None);" in assign
	falls = flat("drivables/HorseFalls.cpp")
	eligible = falls[falls.index("static bool Eligible("):]
	refusal = eligible.index("SeatOccupancy::IsSeatedOccupant(actor->refID)) return false;")
	assert refusal < eligible.index("original(actor)"), "a seated occupant reaches the native knockdown check"
	seats = flat("drivables/SeatOccupancy.cpp")
	assert "kFlags_NoKnockdowns" not in seats[seats.index("static void ReleaseBodyOccupant("):seats.index("static void ReleasePassenger(")]
	drivables = flat("Drivables.cpp")
	closed = drivables[drivables.index("static void AiSessionClosed() {"):]
	assert closed.index('SeatOccupancy::ReleaseVehicle(s_vehRefID, true, "ride ended");') < closed.index("AiNpcEnd(true);")
	assert "AiNpcSeatFrame(veh, dt); if (!resumeRide()) return false; SeatOccupancy::UpdateVehicle(s_vehRefID, dt);" in drivables
	print("PASS production wiring: clone yaw, RotControl frame, root hold, ghost rule, knock refusal, release before the driver")


def main():
	production()
	with tempfile.TemporaryDirectory() as work:
		cpp = Path(work) / "seated_body.cpp"
		exe = Path(work) / "seated_body"
		cpp.write_text(FIXTURE)
		subprocess.run(["g++", "-std=c++17", "-fsanitize=address,undefined", "-g", "-I", str(ROOT), str(cpp),
			"-o", str(exe)], check=True)
		subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
	main()
