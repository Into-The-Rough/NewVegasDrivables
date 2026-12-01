#include "nvse/GameAPI.h"
#include "drivables/RideContinuation.h"
#include "drivables/IdleCleanup.h"
#include "nvse/GameForms.h"
#include "nvse/GameData.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/DeckAnim.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "src/BuildMode.h"
#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace DeckAnim
{
	using namespace DeckPolicy;

	struct Entry
	{
		UInt8 group;
		bool loop;
		const char* path;
		//a one-shot's own length, the engine holds its last frame on the channel after it
		float seconds = 0;
	};

	//paths relative to the pack root, sequence names match file names, loop and
	//clamp behaviour lives in the kf itself. of a group's variants the ones that throw the body about least are kept
	static const Entry kEntries[] = {
		{kGStand, true, "Idles\\SpecialIdle_DrvSk_Stand_Idle.kf"},
		{kGGesture, true, "Idles\\SpecialIdle_DrvSk_Stand_Gesture_Idle_V1.kf"},
		{kGGesture, true, "Idles\\SpecialIdle_DrvSk_Stand_Gesture_Idle_V2.kf"},
		{kGGesture, true, "Idles\\SpecialIdle_DrvSk_Stand_Gesture_Idle_V3.kf"},
		{kGRide, true, "Ride\\SpecialIdle_DrvSk_Stand_Ride_Idle.kf"},
		{kGPushR, true, "Ride\\Movement\\SpecialIdle_DrvSk_Stand_Ride_Forward_Right_leg.kf"},
		{kGCrouch, true, "Ride\\SpecialIdle_DrvSk_Crouch_Ride_Idle.kf"},
		{kGToCrouch, false, "Ride\\SpecialIdle_DrvSk_Stand_Ride_To_Crouch.kf", 0.97f},
		{kGFromCrouch, false, "Ride\\SpecialIdle_DrvSk_Crouch_RIde_To_Stand.kf", 0.97f},
		{kGDrag, true, "Ride\\Drag\\SpecialIdle_DrvSk_Stand_Drag_V1.kf"},
		{kGStopStand, false, "Ride\\Stop\\SpecialIdle_DrvSk_Stand_Ride_To_Stop.kf", 0.97f},
		{kGStopCrouch, false, "Ride\\Stop\\SpecialIdle_DrvSk_Crouch_Ride_To_Stop.kf", 1.27f},
		{kGBalance, true, "Ride\\SpecialIdle_DrvSk_Stand_Ride_Balance.kf"},
		{kGJumpStart, false, "Jump\\StartJump\\SpecialIdle_DrvSk_Jump_Start_V_.kf", 0.53f},
		{kGAirNormal, true, "Jump\\InAir\\Normal\\SpecialIdle_DrvSk_InAir_Jump_Normal_Pose_V1.kf"},
		{kGAirNormal, true, "Jump\\InAir\\Normal\\SpecialIdle_DrvSk_InAir_Jump_Normal_Pose_V3.kf"},
		{kGAirNormal, true, "Jump\\InAir\\Normal\\SpecialIdle_DrvSk_InAir_Jump_Normal_Pose_V4.kf"},
		{kGAirNormal, true, "Jump\\InAir\\Normal\\SpecialIdle_DrvSk_InAir_Jump_Normal_Pose_V5.kf"},
		{kGAirNormal, true, "Jump\\InAir\\Normal\\SpecialIdle_DrvSk_InAir_Jump_Normal_Pose_V7.kf"},
		{kGAirFlip, true, "Jump\\InAir\\Flip\\SpecialIdle_DrvSk_InAir_Jump_Flip_Pose_V1.kf"},
		{kGAirFlip, true, "Jump\\InAir\\Flip\\SpecialIdle_DrvSk_InAir_Jump_Flip_Pose_V2.kf"},
		{kGAirFlip, true, "Jump\\InAir\\Flip\\SpecialIdle_DrvSk_InAir_Jump_Flip_Pose_V3.kf"},
		{kGAirRoll, true, "Jump\\InAir\\Roll\\SpecialIdle_DrvSk_InAir_Jump_Roll_Pose_V3.kf"},
		{kGAirRoll, true, "Jump\\InAir\\Roll\\SpecialIdle_DrvSk_InAir_Jump_Roll_Pose_V4.kf"},
		{kGAirRoll, true, "Jump\\InAir\\Roll\\SpecialIdle_DrvSk_InAir_Jump_Roll_Pose_V5.kf"},
		{kGAirRoll, true, "Jump\\InAir\\Roll\\SpecialIdle_DrvSk_InAir_Jump_Roll_Pose_V8.kf"},
		{kGLandTouch, false, "Jump\\Land\\SpecialIdle_DrvSk_Jump_Land.kf", 0.60f},
		{kGLandSoft, false, "Jump\\Land\\SpecialIdle_DrvSk_Soft_Land_V1.kf", 1.00f},
		{kGLandHard, false, "Jump\\Land\\SpecialIdle_DrvSk_Hard_Land_V1.kf", 1.17f},
		{kGGrind, true, "Rail\\RIde\\Stand\\SpecialIdle_DrvSk_Stand_Ride_Rail_Idle_V3.kf"},
		{kGGrindCrouch, true, "Rail\\RIde\\Crouch\\SpecialIdle_DrvSk_Crouch_Ride_Rail_Idle_V3.kf"},
		{kGGrindLeanL, true, "Rail\\RIde\\Turn\\SpecialIdle_DrvSk_Stand_Ride_Rail_Turn_Left.kf"},
		{kGGrindLeanR, true, "Rail\\RIde\\Turn\\SpecialIdle_DrvSk_Stand_Ride_Rail_Turn_Right.kf"},
		{kGGrindCrouchLeanL, true, "Rail\\RIde\\Turn\\SpecialIdle_DrvSk_Crouch_Ride_Rail_Turn_Left.kf"},
		{kGGrindCrouchLeanR, true, "Rail\\RIde\\Turn\\SpecialIdle_DrvSk_Crouch_Ride_Rail_Turn_Right.kf"},
	};
	constexpr UInt32 kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);
	static const char* kPackRoot = "characters\\_male\\idleanims\\drivables\\skateboard_pack\\";

	static const char* kStateNames[] = {
		"none", "stand", "gesture", "startride", "ride", "push",
		"turnL", "turnR", "crouch", "tocrouch", "fromcrouch",
		"drag", "stop", "balance", "jumpstart", "air", "land", "grind"};

	static bool s_built = false;
	static bool s_buildOk = false;
	static TESIdleForm* s_forms[kEntryCount];
	static Rider s_player;
	static_assert(kGroupCount <= 32, "rider cursor table");

	bool Active(const Rider& r) { return r.active; }
	bool Active() { return s_player.active; }
	float RiderDrop(const Rider& r) { return r.active ? r.footLevel : 0; }
	float RiderDrop() { return RiderDrop(s_player); }
	float RiderFacing(const Rider& r) { return r.active ? r.facing : 0; }
	float RiderFacing() { return RiderFacing(s_player); }
	float RiderCalm(const Rider& r) { return r.active ? r.calm : 0; }
	float RiderCalm() { return RiderCalm(s_player); }
	unsigned SeatLoopForm()
	{
		return s_player.active && s_player.currentLoop && s_player.current
			&& s_player.machine.state != kSAir ? s_player.current->refID : 0;
	}

	static UInt32 GroupCount(UInt8 group)
	{
		UInt32 n = 0;
		for (UInt32 i = 0; i < kEntryCount; i++)
			if (kEntries[i].group == group && s_forms[i]) n++;
		return n;
	}

	static Available Have()
	{
		Available have;
		for (UInt32 g = 0; g < kGroupCount; g++) {
			UInt32 n = GroupCount((UInt8)g);
			have.count[g] = n > 255 ? 255 : (UInt8)n;
		}
		return have;
	}

	static TESIdleForm* PickForm(Rider& r, UInt8 group, const Entry*& entry)
	{
		UInt32 count = GroupCount(group);
		if (!count) return nullptr;
		UInt32 want = r.cursor[group]++ % count;
		UInt32 seen = 0;
		for (UInt32 i = 0; i < kEntryCount; i++) {
			if (kEntries[i].group != group || !s_forms[i]) continue;
			if (seen++ == want) {
				entry = &kEntries[i];
				return s_forms[i];
			}
		}
		return nullptr;
	}

	static bool IsOurs(TESIdleForm* form)
	{
		if (!form) return false;
		for (UInt32 i = 0; i < kEntryCount; i++)
			if (s_forms[i] == form) return true;
		return false;
	}

	static UInt8 GroupOf(TESIdleForm* form)
	{
		for (UInt32 i = 0; i < kEntryCount; i++)
			if (form && s_forms[i] == form) return kEntries[i].group;
		return kNoGroup;
	}

	bool RiderInStance()
	{
		const Rider& r = s_player;
		return r.active && r.seenActive && r.machine.state == kSRide && r.machine.stateTime > 0.8f && GroupOf(r.current) == kGRide;
	}

	static void BuildForms(TESIdleForm* templateIdle)
	{
		s_built = true;
		UInt32 made = 0, missing = 0;
		char buf[512];
		for (UInt32 i = 0; i < kEntryCount; i++) {
			snprintf(buf, sizeof(buf), "Data\\meshes\\%s%s", kPackRoot, kEntries[i].path);
			if (GetFileAttributesA(buf) == INVALID_FILE_ATTRIBUTES) {
				missing++;
				Log("deckanim: missing %s", buf);
				continue;
			}
			//0x465110 = CreateFormInstance, the esp body idle donates group flags and data
			TESIdleForm* form = (TESIdleForm*)((TESForm*(__cdecl*)(UInt8))0x465110)(kFormType_TESIdleForm);
			if (!form) continue;
			form->CopyFrom(templateIdle);
			DataHandler::GetSingleton()->DoAddForm(form);
			snprintf(buf, sizeof(buf), "%s%s", kPackRoot, kEntries[i].path);
			form->anim.SetModelPath(buf);
			//the engine ends a special idle after loopMin..loopMax cycles, the
			//template's counts dropped every clip to vanilla for a beat each loop
			form->data.loopMin = 255;
			form->data.loopMax = 255;
			form->parent = nullptr;
			form->previous = nullptr;
			form->children = nullptr;
			s_forms[i] = form;
			made++;
		}
		//every state the machine can enter must resolve to at least one form
		s_buildOk = made > 0
			&& GroupCount(kGStand) && GroupCount(kGRide)
			&& GroupCount(kGAirNormal) && GroupCount(kGLandSoft) && GroupCount(kGLandHard);
		Log("deckanim: built %u idle forms (%u missing), %s", made, missing,
			s_buildOk ? "pack usable" : "pack unusable, falling back");
	}

	static AnimData* BodyAnimData(Actor* actor)
	{
		if (!actor || !actor->baseProcess) return nullptr;
		AnimData* animData = actor->baseProcess->GetAnimData();
		//a freshly spawned rider reaches here before its skeleton streams in, and
		//PlayIdle on a rootless actor is an engine crash, the machine waits for the 3d
		if (!animData || !animData->nSceneRoot) return nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (actor == (Actor*)pc && animData == pc->animData1stPerson) return nullptr;
		return animData;
	}

	//the policy has already moved the machine, this plays the clip it asked for
	static void Play(Rider& r, AnimData* animData, UInt8 before, UInt8 state, UInt8 group, const Signals& in)
	{
		const Entry* entry = nullptr;
		TESIdleForm* form = PickForm(r, group, entry);
		if (!form) return;
		Log("deckanim: %s -> %s at %.1f m/s kick %d brake %d steer %+.0f crouch %d air %d across %d (%s)",
			kStateNames[before], kStateNames[state], in.speedMS, in.kicking ? 1 : 0, in.brake ? 1 : 0,
			in.steer, in.crouch ? 1 : 0, in.airborne ? 1 : 0, (int)in.railAcross,
			form->anim.nifPath.m_data ? form->anim.nifPath.m_data : "?");
		r.current = form;
		r.currentLoop = entry->loop;
		r.requests = 1;
		r.retry = 0.25f;
		r.seenActive = false;
		r.oneshotCap = entry->seconds;
		animData->PlayIdle(form);
	}

	//the engine accumulates each update's delta at the sequence frequency
	static void PacePush(const Rider& r, AnimData* animData, float rate)
	{
		if (GroupOf(r.current) != kGPushR) return;
		BSAnimGroupSequence* sequence = animData->animSequence[AnimData::kSequence_SpecialIdle];
		if (!sequence || sequence != animData->idleAnim->agSequence) return;
		sequence->frequency = kPushStroke / PushStroke(rate);
	}

	static void Done(Rider& r)
	{
		Log("deckanim: %s ended after %.2fs", kStateNames[r.machine.state], r.machine.stateTime);
		Finish(r.machine);
		r.current = nullptr;
	}

	void NotifyJump(Rider& r, bool flip, float flightSeconds)
	{
		if (!r.active) return;
		DeckPolicy::NotifyJump(r.machine, Have(), flip, flightSeconds);
		Log("deckanim: jump flip %d flight %.2fs group %u", flip ? 1 : 0, flightSeconds,
			r.machine.airGroup);
	}

	void NotifyLanding(Rider& r, float severity)
	{
		if (!r.active) return;
		if (DeckPolicy::NotifyLanding(r.machine, Have(), severity))
			Log("deckanim: landing severity %.2f group %u", severity, r.machine.landGroup);
	}

	//the player's head and pelvis inside the rider's scene root, through their local transforms so no world update
	//order enters it, a line a second in a developer build
	struct BoneTrace {
		bool primed = false;
		float position[3] = {}, step[3] = {}, rotation[3][3] = {};
		float path = 0, peak = 0, jerk = 0, turn = 0, turnPeak = 0;
	};
	struct HeadTrace {
		NiNode* root = nullptr;
		BoneTrace head, pelvis;
		bool neckPrimed = false;
		float neck[3][3] = {}, neckTurn = 0, neckPeak = 0, seconds = 0;
		unsigned frames = 0;
	};
	static HeadTrace s_head;

	static float TurnDegrees(const float a[3][3], const float b[3][3])
	{
		float trace = 0;
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) trace += a[i][j] * b[i][j];
		float cosine = (trace - 1.0f) * 0.5f;
		if (cosine > 1.0f) cosine = 1.0f;
		else if (cosine < -1.0f) cosine = -1.0f;
		return acosf(cosine) * 57.29578f;
	}

	static bool InRoot(NiAVObject* node, NiNode* root, float rotation[3][3], float position[3])
	{
		float r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, t[3] = {};
		for (unsigned depth = 0; node && node != root; node = node->m_parent, depth++) {
			if (depth > 64) return false;
			const auto& local = node->m_transformLocal;
			const float offset[3] = {local.translate.x, local.translate.y, local.translate.z};
			float nr[3][3], nt[3];
			for (int i = 0; i < 3; i++) {
				nt[i] = offset[i];
				for (int j = 0; j < 3; j++) {
					nt[i] += local.scale * local.rotate.cr[i][j] * t[j];
					nr[i][j] = 0;
					for (int k = 0; k < 3; k++) nr[i][j] += local.rotate.cr[i][k] * r[k][j];
				}
			}
			memcpy(r, nr, sizeof(r));
			memcpy(t, nt, sizeof(t));
		}
		if (!node) return false;
		memcpy(rotation, r, sizeof(r));
		memcpy(position, t, sizeof(t));
		return true;
	}

	static void Observe(BoneTrace& bone, const float rotation[3][3], const float position[3])
	{
		if (bone.primed) {
			float step[3] = {position[0] - bone.position[0], position[1] - bone.position[1], position[2] - bone.position[2]};
			float moved = sqrtf(step[0] * step[0] + step[1] * step[1] + step[2] * step[2]);
			float change[3] = {step[0] - bone.step[0], step[1] - bone.step[1], step[2] - bone.step[2]};
			bone.path += moved;
			if (moved > bone.peak) bone.peak = moved;
			bone.jerk += sqrtf(change[0] * change[0] + change[1] * change[1] + change[2] * change[2]);
			float turn = TurnDegrees(bone.rotation, rotation);
			bone.turn += turn;
			if (turn > bone.turnPeak) bone.turnPeak = turn;
			memcpy(bone.step, step, sizeof(step));
		}
		memcpy(bone.position, position, sizeof(bone.position));
		memcpy(bone.rotation, rotation, sizeof(bone.rotation));
		bone.primed = true;
	}

	static void TraceHead(const Rider& r, AnimData* animData, float dt)
	{
		NiNode* root = animData->nSceneRoot;
		auto find = [root](const char* name) {
			return (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) Drivables::kAddr_GetObjectByName)((UInt8*)root, name);
		};
		float headRot[3][3], headPos[3], pelvisRot[3][3], pelvisPos[3];
		if (!(dt > 0) || !InRoot(find("Bip01 Head"), root, headRot, headPos)
			|| !InRoot(find("Bip01 Pelvis"), root, pelvisRot, pelvisPos)) return;
		if (s_head.root != root) {
			s_head = HeadTrace();
			s_head.root = root;
		}
		Observe(s_head.head, headRot, headPos);
		Observe(s_head.pelvis, pelvisRot, pelvisPos);
		float neck[3][3];
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) {
				neck[i][j] = 0;
				for (int k = 0; k < 3; k++) neck[i][j] += pelvisRot[k][i] * headRot[k][j];
			}
		if (s_head.neckPrimed) {
			float turn = TurnDegrees(s_head.neck, neck);
			s_head.neckTurn += turn;
			if (turn > s_head.neckPeak) s_head.neckPeak = turn;
		}
		memcpy(s_head.neck, neck, sizeof(neck));
		s_head.neckPrimed = true;
		s_head.frames++;
		s_head.seconds += dt;
		if (s_head.seconds < 1.0f) return;
		const BoneTrace& h = s_head.head;
		const BoneTrace& p = s_head.pelvis;
		Log("deck head: %s %.2fs | head %.1f units most %.2f jerk %.1f, turns %.1f deg most %.2f | pelvis %.1f units most %.2f jerk %.1f, turns %.1f deg most %.2f | head on pelvis turns %.1f deg most %.2f | %u frames",
			kStateNames[r.machine.state], r.machine.stateTime, h.path, h.peak, h.jerk, h.turn, h.turnPeak, p.path, p.peak,
			p.jerk, p.turn, p.turnPeak, s_head.neckTurn, s_head.neckPeak, s_head.frames);
		NiNode* keep = s_head.root;
		BoneTrace head = s_head.head, pelvis = s_head.pelvis;
		head.path = head.peak = head.jerk = head.turn = head.turnPeak = 0;
		pelvis.path = pelvis.peak = pelvis.jerk = pelvis.turn = pelvis.turnPeak = 0;
		float neckKeep[3][3];
		memcpy(neckKeep, s_head.neck, sizeof(neckKeep));
		s_head = HeadTrace();
		s_head.root = keep;
		s_head.head = head;
		s_head.pelvis = pelvis;
		memcpy(s_head.neck, neckKeep, sizeof(neckKeep));
		s_head.neckPrimed = true;
	}

	bool Begin(Rider& r, Actor* actor, TESIdleForm* templateIdle)
	{
		(void)actor;
		if (!templateIdle) return false;
		if (!s_built) BuildForms(templateIdle);
		if (!s_buildOk) return false;
		r.active = true;
		r.machine = Machine();
		r.current = nullptr;
		r.footLevel = 0;
		r.facing = 0;
		r.calm = 0;
		return true;
	}

	void End(Rider& r, Actor* actor)
	{
		if (!r.active) return;
		r.active = false;
		AnimData* animData = BodyAnimData(actor);
		if (IdleCleanup::Owns(animData, IsOurs)) {
			auto continuation = Drivables::RideContinuation::Capture(actor, animData);
			IdleCleanup::Release(animData, IsOurs);
			if (!Drivables::RideContinuation::Current(continuation)) return;
		}
		r.machine.state = kSNone;
		r.current = nullptr;
		Log("deckanim: pack ended");
	}

	void Update(Rider& r, Actor* actor, const Signals& in, float dt)
	{
		if (!r.active) return;
		AnimData* animData = BodyAnimData(actor);
		if (!animData) return;
		Advance(r.machine, dt);
		r.footLevel = FollowFootLevel(r.footLevel, GroupOf(r.current), dt);
		r.facing = FollowFacing(r.facing, GroupOf(r.current), r.machine.railAcross, dt);
		r.calm = FollowCalm(r.calm, GroupOf(r.current), dt);

		//maintain the running request before deciding anew
		bool playingOurs = animData->idleAnim && animData->idleAnim->idleForm == r.current
			&& r.current;
		if (playingOurs) {
			r.seenActive = true;
			r.retry = 0;
			PacePush(r, animData, in.pushRate);
		}
		else if (r.current) {
			//dev diagnostic: name whatever took the slot, and
			//tell a replacement apart from our own clip simply ending
			static float s_thiefLog = 0;
			s_thiefLog -= dt;
			if (s_thiefLog <= 0) {
				s_thiefLog = 2.0f;
				TESIdleForm* other = animData->idleAnim ? animData->idleAnim->idleForm : nullptr;
				Log("%s: slot %s, holder %08X (%s)", "deckanim",
					animData->idleAnim ? "taken" : "empty",
					other ? other->refID : 0,
					other && other->anim.nifPath.m_data ? other->anim.nifPath.m_data : "none");
			}
			if (r.currentLoop) {
				if (r.seenActive || r.requests < 4) {
					r.retry -= dt;
					if (r.retry <= 0) {
						auto continuation = Drivables::RideContinuation::Capture(actor, animData);
						animData->PlayIdle(r.current);
						if (!Drivables::RideContinuation::Current(continuation)) return;
						r.requests++;
						r.retry = r.seenActive ? 0.05f : 0.25f;
					}
				}
			}
			else if (r.seenActive || r.requests >= 4 || r.machine.stateTime > r.oneshotCap) {
				Done(r);
			}
			else {
				r.retry -= dt;
				if (r.retry <= 0) {
					auto continuation = Drivables::RideContinuation::Capture(actor, animData);
					animData->PlayIdle(r.current);
					if (!Drivables::RideContinuation::Current(continuation)) return;
					r.requests++;
					r.retry = 0.25f;
				}
			}
		}
		if (r.current && !r.currentLoop && r.machine.stateTime > r.oneshotCap && r.seenActive)
			Done(r);

		UInt8 before = r.machine.state;
		Decision d = Step(r.machine, in, dt, Have(), r.seenActive, GroupOf(r.current));
		if (d.request) Play(r, animData, before, d.state, d.group, in);
		if constexpr (Drivables::BuildMode::Developer)
			if (&r == &s_player) TraceHead(r, animData, dt);
	}

	bool Begin(PlayerCharacter* pc, TESIdleForm* templateIdle)
	{
		return Begin(s_player, (Actor*)pc, templateIdle);
	}
	void Update(PlayerCharacter* pc, const Signals& in, float dt)
	{
		Update(s_player, (Actor*)pc, in, dt);
	}
	void NotifyJump(bool flip, float flightSeconds) { NotifyJump(s_player, flip, flightSeconds); }
	void NotifyLanding(float severity) { NotifyLanding(s_player, severity); }
	void End(PlayerCharacter* pc) { End(s_player, (Actor*)pc); }
}
