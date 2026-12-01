#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "drivables/RiderArmIK.h"
#include "drivables/BicycleHandPoseData.h"
#include "drivables/TandemStoker.h"
#include "drivables/Config.h"
#include "dynamics/CycleContact.h"
#include "dynamics/RiderIK.h"
#include <cmath>
#include <cstring>

namespace Drivables {
	UInt32 DrivablesFrame();
}

namespace Drivables::TandemStoker {
	//the player's bar elbows hang back, out and down from the shoulder
	constexpr float kElbowForward = -2.0f, kElbowOut = 10.0f, kElbowUp = -24.0f;
	//the captain's wrist sits this far back along the forearm and up from the grip it closes over
	constexpr float kWristBack = 5.0f, kWristUp = 2.5f;

	static struct {
		NiNode* root = nullptr;
		bool missing = false;
	} s_logged;

	static NiAVObject* Find(NiAVObject* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, name) : nullptr;
	}

	static NiVector3 Add(const NiVector3& a, const NiVector3& b, float scale)
	{
		return {a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale};
	}

	static NiVector3 Column(const NiMatrix33& m, int column)
	{
		return {m.cr[0][column], m.cr[1][column], m.cr[2][column]};
	}

	static RiderIK::Vec3 ToIK(const NiVector3& v) { return {v.x, v.y, v.z}; }

	static NiVector3 FromIK(const RiderIK::Vec3& v) { return {v.x, v.y, v.z}; }

	static float SolveLeg(NiAVObject* root, bool left, NiAVObject* pedal, float crank, const NiVector3& forward,
		const NiVector3& up, const NiVector3& outward)
	{
		const char* side = left ? "L" : "R";
		char name[32];
		NiAVObject* bones[4];
		const char* const parts[4] = {"Thigh", "Calf", "Foot", "Toe0"};
		for (int i = 0; i < 4; i++) {
			snprintf(name, sizeof(name), "Bip01 %s %s", side, parts[i]);
			if (!(bones[i] = Find(root, name))) return 999.0f;
		}
		NiAVObject *thigh = bones[0], *calf = bones[1], *foot = bones[2], *toe = bones[3];
		CycleContact::Foot contact = CycleContact::Sample(crank, left);
		NiVector3 target = Add(pedal->m_transformWorld.translate, up, contact.up);
		target = Add(target, forward, -contact.back);
		RiderIK::TwoBone solve;
		RiderIK::Vec3 hip = ToIK(thigh->m_transformWorld.translate);
		if (!RiderIK::SolveTwoBone(hip, ToIK(calf->m_transformWorld.translate), ToIK(foot->m_transformWorld.translate),
				ToIK(target), RiderIK::LegPole(hip, ToIK(forward), ToIK(up), ToIK(outward)), ToIK(forward), solve)
			|| !AimBicycleRiderNode(nullptr, thigh, calf->m_transformWorld.translate, FromIK(solve.joint))
			|| !AimBicycleRiderNode(nullptr, calf, foot->m_transformWorld.translate, target))
			return 999.0f;
		//the foot level on the platform, toe forward, as the captain's
		NiVector3 at = foot->m_transformWorld.translate, toeAt = toe->m_transformWorld.translate;
		float length = sqrtf((toeAt.x - at.x) * (toeAt.x - at.x) + (toeAt.y - at.y) * (toeAt.y - at.y) + (toeAt.z - at.z) * (toeAt.z - at.z));
		NiVector3 flat = Add(Add(NiVector3(0, 0, 0), forward, contact.forward), up, -contact.down);
		flat = Add(flat, outward, CycleContact::kToeOut);
		float flatLength = sqrtf(flat.x * flat.x + flat.y * flat.y + flat.z * flat.z);
		if (length > 0.1f && flatLength > 0.001f)
			AimBicycleRiderNode(nullptr, foot, toeAt, Add(at, flat, length / flatLength));
		NiVector3 reached = foot->m_transformWorld.translate;
		return sqrtf((reached.x - target.x) * (reached.x - target.x) + (reached.y - target.y) * (reached.y - target.y)
			+ (reached.z - target.z) * (reached.z - target.z));
	}

	static float SolveArm(NiAVObject* root, bool left, NiAVObject* grip, const NiVector3& forward, const NiVector3& up,
		const NiVector3& outward)
	{
		const char* side = left ? "L" : "R";
		char name[32];
		NiAVObject* bones[3];
		const char* const parts[3] = {"UpperArm", "Forearm", "Hand"};
		for (int i = 0; i < 3; i++) {
			snprintf(name, sizeof(name), "Bip01 %s %s", side, parts[i]);
			if (!(bones[i] = Find(root, name))) return 999.0f;
		}
		NiVector3 pole = Add(Add(Add(bones[0]->m_transformWorld.translate, forward, kElbowForward), outward, kElbowOut), up, kElbowUp);
		NiVector3 at = grip->m_transformWorld.translate, elbow = bones[1]->m_transformWorld.translate;
		NiVector3 along = {at.x - elbow.x, at.y - elbow.y, at.z - elbow.z};
		float length = sqrtf(along.x * along.x + along.y * along.y + along.z * along.z);
		NiVector3 target = length > 0.1f ? Add(Add(at, along, -kWristBack / length), up, kWristUp) : at;
		float miss = 999.0f;
		if (!SolveRiderArm(bones[0], bones[1], bones[2], target, pole, outward, nullptr, miss)) return 999.0f;
		return miss;
	}

	//the whole torso folds forward about the lower spine, the axis across the ride
	static void Fold(NiAVObject* root, const NiVector3& forward, const NiVector3& up, float degrees)
	{
		NiAVObject* spine = Find(root, "Bip01 Spine");
		if (!spine || !spine->m_parent || degrees == 0) return;
		NiVector3 k = {forward.y * up.z - forward.z * up.y, forward.z * up.x - forward.x * up.z, forward.x * up.y - forward.y * up.x};
		float length = sqrtf(k.x * k.x + k.y * k.y + k.z * k.z);
		if (length < 0.001f) return;
		k = {k.x / length, k.y / length, k.z / length};
		//about forward x up a positive turn sits the torso back, so the fold turns the other way
		float a = -degrees * 0.0174532925f, c = cosf(a), s = sinf(a), t = 1 - c;
		float turn[3][3] = {{c + k.x * k.x * t, k.x * k.y * t - k.z * s, k.x * k.z * t + k.y * s},
			{k.y * k.x * t + k.z * s, c + k.y * k.y * t, k.y * k.z * t - k.x * s},
			{k.z * k.x * t - k.y * s, k.z * k.y * t + k.x * s, c + k.z * k.z * t}};
		const NiMatrix33& world = spine->m_transformWorld.rotate;
		const NiMatrix33& parent = spine->m_parent->m_transformWorld.rotate;
		float folded[3][3];
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++)
				folded[row][col] = turn[row][0] * world.cr[0][col] + turn[row][1] * world.cr[1][col] + turn[row][2] * world.cr[2][col];
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++)
				spine->m_transformLocal.rotate.cr[row][col] = parent.cr[0][row] * folded[0][col] + parent.cr[1][row] * folded[1][col]
					+ parent.cr[2][row] * folded[2][col];
		UpdateSceneObject((UInt8*)spine);
	}

	static void CloseFists(NiAVObject* root)
	{
		NiAVObject* hands[2] = {Find(root, "Bip01 L Hand"), Find(root, "Bip01 R Hand")};
		for (UInt32 i = 0; i < BicycleHandPose::kBoneCount; i++)
			if (NiAVObject* bone = Find(root, BicycleHandPose::kBones[i].name))
				memcpy(&bone->m_transformLocal.rotate, BicycleHandPose::kBones[i].rotation, sizeof(NiMatrix33));
		for (NiAVObject* hand : hands)
			if (hand) UpdateSceneObject((UInt8*)hand);
	}

#if DRIVABLES_BUILD_MODE == 0
	struct Frame {
		NiVector3 origin, forward, left, up;
		NiVector3 In(const NiVector3& p) const
		{
			NiVector3 d = {p.x - origin.x, p.y - origin.y, p.z - origin.z};
			return {d.x * forward.x + d.y * forward.y + d.z * forward.z, d.x * left.x + d.y * left.y + d.z * left.z,
				d.x * up.x + d.y * up.y + d.z * up.z};
		}
	};

	static float Gap(NiAVObject* a, NiAVObject* b)
	{
		if (!a || !b) return -1;
		NiVector3 p = a->m_transformWorld.translate, q = b->m_transformWorld.translate;
		return sqrtf((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z));
	}

	//dev diagnostic: where a rider's pelvis sits in the ride's frame, which way its hips face and how far its hands and feet are from their sockets
	static void TraceRider(const char* who, NiAVObject* root, const Frame& frame, NiAVObject* vehicleRoot, const char* prefix)
	{
		NiAVObject* pelvis = Find(root, "Bip01 Pelvis");
		NiAVObject* thighs[2] = {Find(root, "Bip01 L Thigh"), Find(root, "Bip01 R Thigh")};
		if (!pelvis || !thighs[0] || !thighs[1]) return;
		NiVector3 at = frame.In(pelvis->m_transformWorld.translate);
		NiVector3 l = frame.In(thighs[0]->m_transformWorld.translate), r = frame.In(thighs[1]->m_transformWorld.translate);
		//the hips' left side crossed with up is the way they face, 0 along the ride, 90 to its left
		float facing = atan2f(r.x - l.x, l.y - r.y) * 57.29578f;
		char name[32];
		NiAVObject* sockets[4];
		const char* const kinds[4] = {"GripL", "GripR", "PedalL", "PedalR"};
		for (int i = 0; i < 4; i++) {
			snprintf(name, sizeof(name), "%s%s", prefix, kinds[i]);
			sockets[i] = Find(vehicleRoot, name);
		}
		Log("tandem fit %s: pelvis fwd %.1f side %.1f up %.1f, hips face %.0f deg, hands %.1f/%.1f from the grips, feet %.1f/%.1f from the pedals",
			who, at.x, at.y, at.z, facing, Gap(Find(root, "Bip01 L Hand"), sockets[0]), Gap(Find(root, "Bip01 R Hand"), sockets[1]),
			Gap(Find(root, "Bip01 L Foot"), sockets[2]), Gap(Find(root, "Bip01 R Foot"), sockets[3]));
	}

	static void Trace(NiNode* seatRoot, NiAVObject* vehicleRoot, NiAVObject* frameNode)
	{
		static DWORD s_next = 0;
		DWORD now = GetTickCount();
		if ((int)(now - s_next) < 0) return;
		s_next = now + 2000;
		const NiMatrix33& basis = frameNode->m_transformWorld.rotate;
		Frame frame = {frameNode->m_transformWorld.translate, Column(basis, 0), Column(basis, 1), Column(basis, 2)};
		TraceRider("stoker", seatRoot, frame, vehicleRoot, "Stoker");
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (NiNode* player = pc ? pc->GetRefNiNode() : nullptr) TraceRider("captain", player, frame, vehicleRoot, "Bicycle");
	}
#endif

	void Present(NiNode* seatRoot, TESObjectREFR* vehicle, const Config& cfg)
	{
		UInt8* vehicleRoot = vehicle ? GetVehicleNode(vehicle) : nullptr;
		if (!seatRoot || !vehicleRoot) return;
		//the copy's clip runs once a frame and the fold turns from it, so one pose a frame
		static UInt32 s_posedFrame = 0;
		static NiNode* s_posedRoot = nullptr;
		if (s_posedFrame == DrivablesFrame() && s_posedRoot == seatRoot) return;
		s_posedFrame = DrivablesFrame();
		s_posedRoot = seatRoot;
		NiAVObject* frame = Find((NiAVObject*)vehicleRoot, "RotControl");
		NiAVObject* crank = Find((NiAVObject*)vehicleRoot, "StokerCrank");
		NiAVObject* pedals[2] = {Find((NiAVObject*)vehicleRoot, "StokerPedalL"), Find((NiAVObject*)vehicleRoot, "StokerPedalR")};
		NiAVObject* grips[2] = {Find((NiAVObject*)vehicleRoot, "StokerGripL"), Find((NiAVObject*)vehicleRoot, "StokerGripR")};
		if (!frame || !crank || !pedals[0] || !pedals[1] || !grips[0] || !grips[1]) {
			if (!s_logged.missing) Log("tandem stoker: %08X has no stoker crank, pedals or grips", vehicle->refID);
			s_logged.missing = true;
			return;
		}
		//the frame's x is the ride's forward, y its left, z its up
		const NiMatrix33& basis = frame->m_transformWorld.rotate;
		NiVector3 forward = Column(basis, 0), left = Column(basis, 1), up = Column(basis, 2);
		NiVector3 right = {-left.x, -left.y, -left.z};
		//the crank turns about its y, SetNodeAxisRot writes cos at [0][0] and sin at [0][2]
		const NiMatrix33& turn = crank->m_transformLocal.rotate;
		float angle = atan2f(turn.cr[0][2], turn.cr[0][0]);
		float legL = SolveLeg(seatRoot, true, pedals[0], angle, forward, up, left);
		float legR = SolveLeg(seatRoot, false, pedals[1], angle, forward, up, right);
		Fold(seatRoot, forward, up, cfg.stokerAnimLean);
		float armL = SolveArm(seatRoot, true, grips[0], forward, up, left);
		float armR = SolveArm(seatRoot, false, grips[1], forward, up, right);
		CloseFists(seatRoot);
#if DRIVABLES_BUILD_MODE == 0
		Trace(seatRoot, (NiAVObject*)vehicleRoot, frame);
#endif
		if (s_logged.root != seatRoot) {
			s_logged.root = seatRoot;
			s_logged.missing = false;
			NiAVObject* pelvis = Find(seatRoot, "Bip01 Pelvis");
			NiVector3 p = pelvis ? pelvis->m_transformWorld.translate : NiVector3(0, 0, 0);
			NiVector3 f = frame->m_transformWorld.translate;
			NiVector3 d = {p.x - f.x, p.y - f.y, p.z - f.z};
			Log("tandem stoker: posed on %08X, pelvis fwd %.1f up %.1f in the frame, misses legs %.2f/%.2f arms %.2f/%.2f",
				vehicle->refID, d.x * forward.x + d.y * forward.y + d.z * forward.z, d.x * up.x + d.y * up.y + d.z * up.z,
				legL, legR, armL, armR);
		}
	}
}
