#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameSound.h"
#include "nvse/GameTasks.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/EventReference.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/HudApi.h"
#include "drivables/RideControls.h"
#include "drivables/Hints.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/NativeUI.h"
#include "drivables/Log.h"
#include "drivables/PluginFiles.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/VehicleReference.h"
#include "drivables/TempParticle.h"
#include "drivables/VehicleServicePolicy.h"
#include "drivables/BoardPlacement.h"
#include "drivables/OneBody.h"
#include "audio/LoopApi.h"
#include "audio/CueApi.h"
#include "dynamics/GliderDynamics.h"
#include "dynamics/ThermalField.h"
#include "drivables/HangGlider.h"
#include "nvse/GameUI.h"
#include "drivables/PlayerDriveInput.h"
#include "drivables/VehicleIntroduction.h"
#include "drivables/VehicleServiceAccess.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/VehicleGarage.h"
#include "drivables/VehicleAccess.h"
#include <optional>
#include <cmath>
#include <cstdio>

namespace Drivables::HangGlider {
	constexpr unsigned kMemorySlots = 8;
	constexpr unsigned kDropQueueCap = 8;
	constexpr unsigned kStreamerSegments = 6;
	constexpr float kGroundedGap = 52.0f;
	constexpr float kStreamerAimTime = 0.14f;
	constexpr float kStreamerSag = 1.6f;

	static const char* const kWindLoop = "Data\\Sound\\fx\\drivables\\chute\\freefall_wind_lp.wav";
	static const char* const kStrainLoop = "Data\\Sound\\fx\\drivables\\smallplane\\strain_lp.wav";
	static const char* const kCreaks = "Data\\Sound\\fx\\drivables\\balloon\\creak\\";
	static const char* const kTouchdown = "Data\\Sound\\fx\\drivables\\smallplane\\touchdown.wav";
	static const char* const kBumps = "Data\\Sound\\fx\\drivables\\balloon\\basket_bump\\";
	static const char* const kDust = "drivables\\effects\\horse_hoof_dust_fast.nif";
	static const char* const kLinks[kStreamerSegments] = {
		"##Streamer", "##Streamer1", "##Streamer2", "##Streamer3", "##Streamer4", "##Streamer5"};

	struct Memory {
		UInt32 hull = 0;
		GliderDynamics::State state;
		float airX = 0, airY = 0, airZ = 0;
		float wobblePhase = 0;
		float pitchWobble = 0, rollWobble = 0;
		float nearestDist = 1e9f;
		float nearestDirX = 0, nearestDirY = 0;
		const char* nearestLabel = nullptr;
	};

	struct StreamerState {
		float aimX = 0, aimY = 0, aimZ = -1;
		float widthX = 1, widthY = 0, widthZ = 0;
		float flutter = 0;
		bool aimed = false;
	};

	struct View {
		bool valid = false;
		bool heightValid = false;
		bool grounded = true;
		bool stalled = false;
		bool braking = false;
		float height = 0; //m AGL
		float airspeed = 0; //m/s
		float vario = 0; //m/s
		float thermalLift = 0; //m/s
		float thermalCore = 0; //0..1
		float integrity = 1.0f;
		float nearestDist = 1e9f;
		float nearestDirX = 0, nearestDirY = 0;
		const char* nearestLabel = nullptr;
	};

	struct PendingDrop {
		UInt32 tokenID = 0;
		uintptr_t tokenAddress = 0;
		UInt32 cellID = 0;
		bool ride = false;
	};

	struct Touchdown {
		bool pending = false;
		float sink = 0;
		float speed = 0;
	};

	static Memory s_memory[kMemorySlots];
	static unsigned s_memoryCursor = 0;
	static UInt32 s_hullID = 0;
	static float s_pitchIn = 0, s_rollIn = 0;
	static bool s_launchHeld = false, s_launchPrev = false, s_launchEdge = false, s_brakeHeld = false;
	static float s_time = 0, s_creakWait = 3.5f, s_dustWait = 0, s_logWait = 0;
	static UInt8 s_damageStage = 0;
	static Sound s_windSound, s_strainSound;
	static StreamerState s_streamer;
	static Touchdown s_touchdown;
	static View s_view;

	struct GaugeKeys {
		char launch[72] = {};
		char pitch[128] = {};
		char lift[128] = {};
		float refresh = 0;
		bool pad = false;

		void Update(float dt)
		{
			using RideControls::Action;
			refresh -= dt;
			if (refresh > 0 && pad == RideControls::PadUsedLast()) return;
			pad = RideControls::PadUsedLast();
			refresh = 0.5f;
			char dive[48], back[48], jump[48], brake[48];
			Hints::KeyLabel(Action::MoveForward, dive, pad);
			Hints::KeyLabel(Action::MoveBack, back, pad);
			Hints::KeyLabel(Action::Jump, jump, pad);
			Hints::KeyLabel(Action::Crouch, brake, pad);
			sprintf_s(launch, "HOLD %s TO LAUNCH", jump);
			sprintf_s(pitch, "%s DIVE    %s PULL UP", dive, back);
			sprintf_s(lift, "%s LIFT    %s AIRBRAKE", jump, brake);
		}
	};

	static GaugeKeys s_keys;
	static bool s_dustTried = false, s_dustReady = false;

	static UInt32 s_prefix = 0, s_mainThread = 0, s_epoch = 0;
	static bool s_dropInstalled = false;
	static PendingDrop s_drops[kDropQueueCap];
	static unsigned s_dropCount = 0;

	static Memory* Recall(UInt32 hull)
	{
		for (Memory& m : s_memory)
			if (hull && m.hull == hull) return &m;
		return nullptr;
	}

	static Memory& Remember(UInt32 hull, float heading, bool airborne, float speed)
	{
		if (Memory* m = Recall(hull)) return *m;
		Memory& m = s_memory[s_memoryCursor++ % kMemorySlots];
		m = Memory();
		m.hull = hull;
		GliderDynamics::Begin(m.state, heading, airborne, speed);
		return m;
	}

	static void Wind(const GliderDynamics::Params& p, float& x, float& y)
	{
		x = y = 0;
		Sky* sky = Sky::Get();
		if (!sky) return;
		float speed = sky->windSpeed, direction = sky->windDirection;
		if (!std::isfinite(speed) || !std::isfinite(direction)) return;
		speed = GliderDynamics::Clamp(speed, 0.0f, 1.0f) * p.windDrift;
		x = std::sin(direction) * speed;
		y = std::cos(direction) * speed;
	}

	static float LiveGameHour()
	{
		if (Sky* sky = Sky::Get()) {
			if (std::isfinite(sky->gameHour)) return sky->gameHour;
		}
		return 13.0f;
	}

	static float Integrity(UInt32 hullID)
	{
		TESForm* form = hullID ? LookupForm(hullID) : nullptr;
		if (!form || !form->GetIsReference()) return 1.0f;
		float base = VehicleBaseHealth((TESObjectREFR*)form);
		float current = VehicleCurrentHealth((TESObjectREFR*)form);
		return base > 0 && std::isfinite(current) ? GliderDynamics::Clamp(current / base, 0.0f, 1.0f) : 1.0f;
	}

	static NiAVObject* FindNode(NiAVObject* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	static void UpdateStreamer(NiNode* root, float airX, float airY, float airZ, float dt)
	{
		NiAVObject* streamer = FindNode(root, "##Streamer");
		if (!streamer || !streamer->m_parent) return;
		if (!std::isfinite(airX) || !std::isfinite(airY) || !std::isfinite(airZ)) airX = airY = airZ = 0;
		float wx = airX, wy = airY, wz = airZ - kStreamerSag;
		float wl = std::sqrt(wx * wx + wy * wy + wz * wz);
		if (wl > 1e-4f) wx /= wl, wy /= wl, wz /= wl;
		else wx = 0, wy = 0, wz = -1;

		float k = s_streamer.aimed ? 1.0f - std::exp(-dt / kStreamerAimTime) : 1.0f;
		float ax = s_streamer.aimX + (wx - s_streamer.aimX) * k;
		float ay = s_streamer.aimY + (wy - s_streamer.aimY) * k;
		float az = s_streamer.aimZ + (wz - s_streamer.aimZ) * k;
		float al = std::sqrt(ax * ax + ay * ay + az * az);
		if (al > 1e-4f) ax /= al, ay /= al, az /= al;
		else ax = wx, ay = wy, az = wz;
		s_streamer.aimX = ax;
		s_streamer.aimY = ay;
		s_streamer.aimZ = az;
		s_streamer.aimed = true;

		//transform aim and world up into streamer parent's local frame (transpose of parent rotate)
		const NiMatrix33& f = streamer->m_parent->m_transformWorld.rotate;
		float dx = f.cr[0][0] * ax + f.cr[1][0] * ay + f.cr[2][0] * az;
		float dy = f.cr[0][1] * ax + f.cr[1][1] * ay + f.cr[2][1] * az;
		float dz = f.cr[0][2] * ax + f.cr[1][2] * ay + f.cr[2][2] * az;
		float ux = f.cr[2][0], uy = f.cr[2][1], uz = f.cr[2][2];

		//width = normalize(down x up), orthogonalized against down
		float wdx = dy * uz - dz * uy, wdy = dz * ux - dx * uz, wdz = dx * uy - dy * ux;
		float wdl = std::sqrt(wdx * wdx + wdy * wdy + wdz * wdz);
		if (wdl > 1e-4f) wdx /= wdl, wdy /= wdl, wdz /= wdl;
		else wdx = s_streamer.widthX, wdy = s_streamer.widthY, wdz = s_streamer.widthZ;
		//re-orthogonalize: z = -down, y = z x width, width = y x z
		float zx = -dx, zy = -dy, zz = -dz;
		float yx = zy * wdz - zz * wdy, yy = zz * wdx - zx * wdz, yz = zx * wdy - zy * wdx;
		float yl = std::sqrt(yx * yx + yy * yy + yz * yz);
		if (yl > 1e-4f) yx /= yl, yy /= yl, yz /= yl;
		else yx = 0, yy = 1, yz = 0;
		wdx = yy * zz - yz * zy;
		wdy = yz * zx - yx * zz;
		wdz = yx * zy - yy * zx;
		s_streamer.widthX = wdx;
		s_streamer.widthY = wdy;
		s_streamer.widthZ = wdz;

		NiMatrix33& r = streamer->m_transformLocal.rotate;
		r.cr[0][0] = wdx;
		r.cr[0][1] = yx;
		r.cr[0][2] = zx;
		r.cr[1][0] = wdy;
		r.cr[1][1] = yy;
		r.cr[1][2] = zy;
		r.cr[2][0] = wdz;
		r.cr[2][1] = yz;
		r.cr[2][2] = zz;

		float speed = std::sqrt(airX * airX + airY * airY + airZ * airZ);
		float amp = 0.08f + 0.06f * (speed < 12.0f ? speed / 3.0f : 4.0f);
		s_streamer.flutter = std::fmod(s_streamer.flutter + dt * (6.0f + 1.8f * speed), 6.2831853f * 64.0f);
		NiAVObject* link = streamer;
		for (unsigned i = 1; i < kStreamerSegments; ++i) {
			link = FindNode(link, kLinks[i]);
			if (!link) break;
			float bend = amp * (0.35f + 0.65f * (float)i / (float)(kStreamerSegments - 1)) * std::sin(s_streamer.flutter - (float)i * 1.15f);
			float c = std::cos(bend), s = std::sin(bend);
			NiMatrix33& m = link->m_transformLocal.rotate;
			m.cr[0][0] = 1;
			m.cr[0][1] = 0;
			m.cr[0][2] = 0;
			m.cr[1][0] = 0;
			m.cr[1][1] = c;
			m.cr[1][2] = -s;
			m.cr[2][0] = 0;
			m.cr[2][1] = s;
			m.cr[2][2] = c;
		}
		NiUpdateData update;
		streamer->UpdateDownwardPass(update, 0);
	}

	static void ResetStreamer(NiNode* root)
	{
		NiAVObject* streamer = FindNode(root, "##Streamer");
		if (!streamer) return;
		NiAVObject* link = streamer;
		for (unsigned i = 0; i < kStreamerSegments; ++i) {
			if (i) link = FindNode(link, kLinks[i]);
			if (!link) break;
			NiMatrix33& m = link->m_transformLocal.rotate;
			m.cr[0][0] = 1;
			m.cr[0][1] = 0;
			m.cr[0][2] = 0;
			m.cr[1][0] = 0;
			m.cr[1][1] = 1;
			m.cr[1][2] = 0;
			m.cr[2][0] = 0;
			m.cr[2][1] = 0;
			m.cr[2][2] = 1;
		}
		NiUpdateData update;
		streamer->UpdateDownwardPass(update, 0);
	}

	static void EnsureDustLoaded()
	{
		if (s_dustTried) return;
		s_dustTried = true;
		ModelLoader* loader = ModelLoader::GetSingleton();
		s_dustReady = loader && loader->LoadModel(kDust, 0, true, false, false) != nullptr;
	}

	static void SpawnTouchdownFx(TESObjectREFR* hull, NiNode* root, const Touchdown& touch)
	{
		float hit = touch.sink + touch.speed * 0.15f;
		if (hit < 0.6f) return;
		PlayAttachedVehicleSound(hit > 2.6f ? kTouchdown : kBumps,
			GliderDynamics::Clamp(0.35f + hit / 5.0f * 0.55f, 0.35f, 0.95f));
		Log("hang_glider: touchdown %08X sink %.2f speed %.2f", hull->refID, touch.sink, touch.speed);
		EnsureDustLoaded();
		if (!s_dustReady || !hull->parentCell || hit < 1.2f) return;
		const NiMatrix33& r = root->m_transformWorld.rotate;
		const NiVector3& o = root->m_transformWorld.translate;
		float scale = GliderDynamics::Clamp(hit / 3.5f, 0.6f, 1.5f) * 1.4f;
		for (float fy : {-44.0f, 44.0f}) {
			TempParticle::Point at = {
				o.x + r.cr[0][0] * 46.0f + r.cr[0][1] * fy,
				o.y + r.cr[1][0] * 46.0f + r.cr[1][1] * fy,
				o.z + 4.0f};
			TempParticle::Matrix up = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
			TempParticle::Spawn(hull->parentCell, kDust, up, at, 1.0f, scale);
		}
	}

	static void SpawnThermalDust(TESObjectREFR* hull, float coreShare, float dt)
	{
		if (coreShare < 0.30f || !hull || !hull->parentCell) return;
		s_dustWait -= dt;
		if (s_dustWait > 0.0f) return;
		s_dustWait = 0.55f - 0.30f * coreShare;
		EnsureDustLoaded();
		if (!s_dustReady) return;
		float ang = (float)(rand() % 628) * 0.01f;
		float rad = 140.0f + (float)(rand() % 280);
		TempParticle::Point at = {
			hull->position.x + std::cos(ang) * rad,
			hull->position.y + std::sin(ang) * rad,
			hull->position.z - 60.0f + (float)(rand() % 180)};
		TempParticle::Matrix up = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
		TempParticle::Spawn(hull->parentCell, kDust, up, at, 1.4f, 1.8f + coreShare * 1.4f);
	}

	static void UpdateSounds(float airspeed, bool grounded, float bank, float coreShare, float dt)
	{
		float windShare = grounded ? 0.0f : GliderDynamics::Clamp((airspeed - 5.0f) / 18.0f, 0.0f, 1.0f);
		bool windAudible = windShare > 0.03f;
		if (windAudible && s_windSound.soundKey == 0xFFFFFFFF) StartLoopFile(&s_windSound, kWindLoop, 0);
		if (s_windSound.soundKey != 0xFFFFFFFF) {
			if (windAudible) {
				SetLoopVolDb(s_windSound, -22.0f + 16.0f * windShare + 3.0f * coreShare);
				SetLoopPitchPct(s_windSound, 82.0f + 38.0f * windShare + 8.0f * coreShare);
			} else StopLoopHandle(s_windSound);
		}

		float load = grounded ? 0.0f : GliderDynamics::Clamp((airspeed - 15.0f) / 11.0f + std::fabs(bank) * 0.55f - 0.25f, 0.0f, 1.0f);
		bool strainAudible = load > 0.08f;
		if (strainAudible && s_strainSound.soundKey == 0xFFFFFFFF) StartLoopFile(&s_strainSound, kStrainLoop, 0);
		if (s_strainSound.soundKey != 0xFFFFFFFF) {
			if (strainAudible) {
				SetLoopVolDb(s_strainSound, -26.0f + 16.0f * load);
				SetLoopPitchPct(s_strainSound, 90.0f + 22.0f * load);
			} else StopLoopHandle(s_strainSound);
		}

		s_creakWait -= dt;
		if (s_creakWait <= 0.0f) {
			s_creakWait = 4.5f + (float)(rand() % 65) * 0.1f;
			if (!grounded && (coreShare > 0.25f || std::fabs(bank) > 0.35f))
				PlayAttachedVehicleSound(kCreaks, 0.35f + 0.25f * coreShare);
		}
	}

	struct PendingAction {
		VehicleReference glider;
		unsigned frames;

		explicit PendingAction(TESObjectREFR* hull) : glider(hull), frames(0) {}
	};

	static std::optional<PendingAction> s_action;

	static void RunAction()
	{
		if (!s_action || SaveLoadWindowOpen()) return;
		auto* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConfigMenu::IsOpen() || ConsoleIsOpen()) return;
		auto* pc = PlayerCharacter::GetSingleton();
		const VehicleReference glider = s_action->glider;
		auto* hull = glider.Get();
		if (!pc || pc->GetDead() || !pc->parentCell || !pc->parentCell->worldSpace || !hull || hull->GetDisabled()
			|| s_playerSession.driving || s_playerSession.transition.phase || ++s_action->frames > 180
			|| (hull->parentCell && hull->parentCell->worldSpace != pc->parentCell->worldSpace)) {
			s_action.reset();
			return;
		}
		if (!hull->parentCell || !hull->parentCell->IsAttached() || !hull->GetRefNiNode() || !OneBody::ReadyForDrive(glider.id)) return;
		s_action.reset();
		const auto& a = hull->position;
		const auto& b = pc->position;
		if (!hull->parentCell || !hull->parentCell->IsAttached()
			|| !(std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) <= 220.0f)
			|| !VehicleAccess::IsRetained(glider.id)) return;
		const Config* profile = ProfileForVehicle(hull);
		if (!profile || VehicleAccess::MountRefusal(glider.id) || VehicleGarage::Occupied(glider.id)
			|| MountWaterBlocked(hull, *profile, pc)) return;
		if (!VehicleIntroduction::Defer(hull, VehicleIntroduction::Action::Board)
			&& glider.Get() == hull && !hull->GetDisabled() && !VehicleGarage::Occupied(glider.id)
			&& !SaveLoadWindowOpen() && !s_playerSession.driving && !s_playerSession.transition.phase)
			ServiceBeginMount(hull);
	}

	static void OnDropCallback(void*, void* parameters)
	{
		if (!s_dropInstalled || !s_prefix || GetCurrentThreadId() != s_mainThread || SaveLoadWindowOpen()) return;
		auto** args = static_cast<void**>(parameters);
		auto* pc = PlayerCharacter::GetSingleton();
		if (!pc || !args || args[0] != pc || !pc->parentCell) return;
		auto* token = EventReference(args[1]);
		if (!token || !token->baseForm || token->baseForm->refID != (s_prefix | kPackItemBase)) return;
		if (!token->IsCreated() && (token->refID & 0xFF000000) != s_prefix) return;
		if (s_dropCount >= kDropQueueCap) return;
		for (unsigned i = 0; i < s_dropCount; ++i)
			if (s_drops[i].tokenID == token->refID) return;
		Log("hang_glider: drop %08X cell %08X", token->refID, pc->parentCell->refID);
		s_drops[s_dropCount++] = {token->refID, (uintptr_t)token, pc->parentCell->refID, BoardPlacement::ForwardHeld()};
	}

	static void DrainPackDrops()
	{
		if (!s_dropCount || SaveLoadWindowOpen() || !s_prefix) return;
		UInt32 epoch = s_epoch;
		PendingDrop queued[kDropQueueCap];
		unsigned count = s_dropCount;
		for (unsigned i = 0; i < count; ++i) queued[i] = s_drops[i];
		s_dropCount = 0;

		TESForm* gliderForm = LookupForm(s_prefix | kVehicleBase);
		TESForm* packForm = LookupForm(s_prefix | kPackItemBase);
		if (!gliderForm || !packForm) return;

		for (unsigned i = 0; i < count; ++i) {
			if (epoch != s_epoch || SaveLoadWindowOpen()) return;
			const PendingDrop& drop = queued[i];
			auto pack = [&]() -> TESObjectREFR* {
				TESForm* form = LookupForm(drop.tokenID);
				if (!form || (uintptr_t)form != drop.tokenAddress || !form->GetIsReference()) return nullptr;
				auto* ref = (TESObjectREFR*)form;
				//placed packs keep the sdk's taken bit on the ground, pickup sets deleted
				if (ref->baseForm != packForm || ref->IsDeleted() || (ref->IsCreated() && ref->IsTaken())
					|| ref->GetDisabled() || !ref->parentCell) return nullptr;
				auto* player = PlayerCharacter::GetSingleton();
				if (!player || !player->parentCell || player->parentCell->refID != drop.cellID) return nullptr;
				if (ref->parentCell != player->parentCell
					&& (!player->parentCell->worldSpace || ref->parentCell->worldSpace != player->parentCell->worldSpace)) return nullptr;
				//pip-boy drops can land across an exterior cell edge
				constexpr float kMaxDropDistance = 512.0f;
				const auto& a = ref->position;
				const auto& b = player->position;
				return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) <= kMaxDropDistance ? ref : nullptr;
			};
			auto* token = pack();
			auto* pc = PlayerCharacter::GetSingleton();
			if (!token || !pc) {
				Log("hang_glider: pack %08X no longer available in cell %08X", drop.tokenID, drop.cellID);
				continue;
			}
			int quantity = token->extraDataList.GetCount();
			if (quantity <= 0) continue;
			if (!pc->parentCell->worldSpace || quantity != 1) {
				bool indoors = !pc->parentCell->worldSpace;
				//the sdk labels player pickupobject as doactivate
				pc->DoActivate(token, quantity, false);
				if (epoch == s_epoch) CornerMessage(indoors ? "Unfold the glider outdoors."
															: "Drop one glider at a time.");
				continue;
			}

			float yaw = pc->rotation.z;
			float dx = std::sin(yaw) * 120.0f, dy = std::cos(yaw) * 120.0f;
			auto* spawned = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, pc, gliderForm, 1, 0, 0, 0.0f);
			if (epoch != s_epoch || SaveLoadWindowOpen()) return;
			if (!spawned || spawned->baseForm != gliderForm || !spawned->IsCreated()) {
				Log("hang_glider: spawn failed for pack %08X", drop.tokenID);
				CornerMessage("Glider stuck. Pick up and retry.");
				continue;
			}
			VehicleReference glider(spawned);
			auto place = [&]() {
				pc = PlayerCharacter::GetSingleton();
				if (!pc || !pack()) return false;
				auto* space = pc->parentCell->worldSpace;
				float x = pc->position.x + dx, y = pc->position.y + dy;
				MoveToRefRaw(spawned, pc, dx, dy, 18.0f);
				if (epoch != s_epoch || SaveLoadWindowOpen()) return false;
				spawned = glider.Get();
				if (!spawned || !spawned->parentCell || spawned->parentCell->worldSpace != space
					|| !(std::fabs(spawned->position.x - x) < 1 && std::fabs(spawned->position.y - y) < 1)) return false;
				SetAngleZ(spawned, 0, 0, yaw - VehicleServicePolicy::kDirectHullHeadingOffset);
				if (epoch != s_epoch || SaveLoadWindowOpen()) return false;
				spawned = glider.Get();
				if (!spawned || !OneBody::EnsureHull(spawned)) return false;
				spawned = glider.Get();
				if (!spawned || spawned->GetDisabled()) return false;
				if (spawned->GetRefNiNode()) {
					NiVector3 position = spawned->position;
					OneBody::Relocate(spawned, position, yaw);
				}
				if (epoch != s_epoch || SaveLoadWindowOpen() || !glider.Get()) return false;
				OneBody::SettleWhenConfigured(glider.id);
				if (epoch != s_epoch || SaveLoadWindowOpen()) return false;
				spawned = glider.Get();
				token = pack();
				return spawned && !spawned->GetDisabled() && spawned->parentCell && spawned->parentCell->worldSpace == space
					&& token && token->extraDataList.GetCount() == 1;
			};
			bool placed = place();
			if (placed) {
				VehicleAccess::Mounted(glider.id);
				if (epoch != s_epoch || SaveLoadWindowOpen()) return;
				token = pack();
				placed = glider.Get() && VehicleAccess::IsRetained(glider.id) && token && token->extraDataList.GetCount() == 1;
			}
			if (epoch != s_epoch || SaveLoadWindowOpen()) return;
			bool consumed = false;
			if (placed) {
				if (token->IsCreated()) {
					DeleteTemporaryReference(token);
					consumed = true;
				} else {
					//the engine can return the original placed pickup on drop
					VehicleReference pickup(token);
					ThisCall<void>(kAddr_RefrDisable, token);
					if (epoch != s_epoch || SaveLoadWindowOpen()) return;
					token = pickup.Get();
					consumed = token && token->GetDisabled();
					if (consumed && !glider.Get()) {
						ThisCall<UInt8>(0x573F40, token);
						return;
					}
				}
			}
			if (!consumed) {
				Log("hang_glider: %s failed for pack %08X", placed ? "disable" : "placement", drop.tokenID);
				if (glider.Get()) VehicleAccess::Forget(glider.id);
				if (glider.Get()) OneBody::ForgetHull(glider.id);
				if (auto* orphan = glider.Get()) SafeDeleteSpawnedRef(orphan);
				if (epoch != s_epoch || SaveLoadWindowOpen()) return;
				if (pack()) CornerMessage("Glider stuck. Pick up and retry.");
				continue;
			}
			if (epoch != s_epoch || SaveLoadWindowOpen() || !glider.Get()) return;
			Log("hang_glider: unfolded %08X from pack %08X (ride=%u)", glider.id, drop.tokenID, drop.ride ? 1u : 0u);
			if (drop.ride && !s_playerSession.driving && !s_action) s_action.emplace(glider.Get());
		}
	}

	void Register(NVSEEventManagerInterface* events)
	{
		if (s_dropInstalled || !events) return;
		UInt8 index = PluginFiles::FullIndex("New Vegas Drivables.esm");
		if (index == 0xFF) return;
		s_prefix = static_cast<UInt32>(index) << 24;
		s_mainThread = GetCurrentThreadId();
		s_dropInstalled = events->SetNativeEventHandler("ondrop", OnDropCallback);
		Log("hang_glider: pack drop deployment %s (prefix %02X)", s_dropInstalled ? "ready" : "unavailable", index);
	}

	void Command(VehicleSessionState& bank, const FlightPlanner::Snapshot& snap, FlightPlanner::Command& cmd, float dt)
	{
		if (!IsHangGlider(bank.cfg) || !std::isfinite(dt) || dt <= 0.0f
			|| cmd.mode == FlightPlanner::kStartOverlap || cmd.mode == FlightPlanner::kAwaitingBody) return;

		const GliderDynamics::Params& p = bank.cfg.gliderParams;
		const FlightPlanner::State& st = bank.flight;
		bool supported = st.supportEverSeen && st.supportContactValid && std::isfinite(st.supportGap);
		bool groundedNow = supported && st.supportGap < kGroundedGap;
		float horizSpeed = std::hypot(snap.velocity.x, snap.velocity.y);
		Memory& m = Remember(bank.vehRefID, snap.yaw, !groundedNow, horizSpeed);
		bool pilot = &bank == &s_playerSession && s_hullID == bank.vehRefID;

		float windX = 0, windY = 0;
		Wind(p, windX, windY);
		float gap = supported ? st.supportGap : m.state.gap;
		ThermalField::Sample therm = ThermalField::Evaluate(
			snap.position.x, snap.position.y, gap, LiveGameHour(), windX, windY, s_time);
		m.nearestDist = therm.nearestDist;
		m.nearestDirX = therm.nearestDirX;
		m.nearestDirY = therm.nearestDirY;
		m.nearestLabel = therm.nearestLabel;

		GliderDynamics::Input in;
		in.dt = dt;
		in.pitchInput = pilot ? s_pitchIn : 0.0f;
		in.rollInput = pilot ? s_rollIn : 0.0f;
		in.launch = pilot && s_launchHeld;
		in.launchPressed = pilot && s_launchEdge;
		if (pilot) s_launchEdge = false;
		in.brake = pilot && s_brakeHeld;
		in.integrity = Integrity(bank.vehRefID);
		in.gap = supported ? st.supportGap : 0.0f;
		in.gapValid = supported;
		in.grounded = groundedNow;
		in.heading = snap.yaw;
		in.measuredX = snap.velocity.x;
		in.measuredY = snap.velocity.y;
		in.measuredZ = snap.velocity.z;
		in.windX = windX;
		in.windY = windY;
		in.thermalLift = therm.liftMS;
		in.thermalCore = therm.coreShare;
		in.turbulence = therm.turbulence;

		bool wasGrounded = m.state.grounded;
		GliderDynamics::Step(m.state, p, in);

		//gentle low-frequency thermal breath, zero high-frequency jitter
		m.wobblePhase = std::fmod(m.wobblePhase + dt * (2.2f + 1.5f * m.state.turbulence), 6.2831853f * 32.0f);
		float gustAmp = m.state.grounded ? 0.0f : (0.008f + 0.022f * m.state.turbulence);
		m.pitchWobble = std::sin(m.wobblePhase) * gustAmp * 0.5f;
		m.rollWobble = std::sin(m.wobblePhase * 1.3f + 1.1f) * gustAmp;

		float wShare = GliderDynamics::WindShare(p, m.state.gap);
		m.airX = windX * wShare - m.state.vx;
		m.airY = windY * wShare - m.state.vy;
		m.airZ = m.state.thermalLift - m.state.vz;

		if (pilot && m.state.grounded && !wasGrounded) {
			s_touchdown.pending = true;
			s_touchdown.sink = snap.velocity.z < 0.0f ? -snap.velocity.z : 0.0f;
			s_touchdown.speed = std::hypot(m.state.vx, m.state.vy);
		}

		//havok broadphase world ceiling guard (world AABB max z at +0x328)
		UInt8* world = (UInt8*)snap.tokens.world;
		float top = world ? *(float*)(world + 0x328) * 7.0f : 0.0f;
		if (world && std::isfinite(top) && snap.position.z > top - 400.0f && m.state.vz > 0.0f) m.state.vz = 0.0f;

		cmd.linearVelocity = {m.state.vx, m.state.vy, m.state.vz + GliderDynamics::kGravity * dt};
		//OneBody ResolveAuthoritativeYaw takes anticlockwise body Z rate and negates it for clockwise heading
		cmd.yawRate = -m.state.yawRate;
		cmd.verticalAccel = m.state.thermalLift;
		bank.hoverVertCmd = m.state.vz;

		if (!pilot) return;
		s_view.valid = true;
		s_view.heightValid = supported;
		s_view.grounded = m.state.grounded;
		s_view.stalled = m.state.stalled;
		s_view.braking = in.brake;
		s_view.height = m.state.gap / GliderDynamics::kUnitsPerMetre;
		s_view.airspeed = m.state.airspeed;
		s_view.vario = m.state.vario;
		s_view.thermalLift = m.state.thermalLift;
		s_view.thermalCore = m.state.thermalCore;
		s_view.integrity = in.integrity;
		s_view.nearestDist = m.nearestDist;
		s_view.nearestDirX = m.nearestDirX;
		s_view.nearestDirY = m.nearestDirY;
		s_view.nearestLabel = m.nearestLabel;

		s_logWait -= dt;
		if (s_logWait <= 0.0f) {
			s_logWait = 1.5f;
			Log("hang_glider: %08X ias %.1f vario %+.2f therm %+.2f core %.2f bank %.2f pitch %.2f gap %.0f%s gnd %u",
				bank.vehRefID, m.state.airspeed, m.state.vario, m.state.thermalLift, m.state.thermalCore,
				m.state.bank, m.state.pitch, m.state.gap, supported ? "" : "?", m.state.grounded ? 1u : 0u);
		}
	}

	bool Coast(UInt32 hullID, const Config& config, bool airborne, float dt, float& vx, float& vy, float& vz)
	{
		Memory* m = IsHangGlider(config) ? Recall(hullID) : nullptr;
		if (!m || !std::isfinite(dt) || dt <= 0.0f) return false;
		GliderDynamics::Input in;
		in.dt = dt;
		in.integrity = Integrity(hullID);
		in.grounded = !airborne;
		in.heading = m->state.heading;
		in.measuredX = vx;
		in.measuredY = vy;
		in.measuredZ = vz;
		Wind(config.gliderParams, in.windX, in.windY);
		GliderDynamics::Step(m->state, config.gliderParams, in);
		vx = m->state.vx;
		vy = m->state.vy;
		vz = m->state.vz;
		return true;
	}

	bool Pose(UInt32 hullID, float& pitch, float& roll)
	{
		const Memory* m = Recall(hullID);
		if (!m || !m->state.valid) return false;
		pitch = m->state.pitch + m->pitchWobble;
		roll = m->state.bank + m->rollWobble;
		return true;
	}

	UInt32 Piloted() { return s_hullID; }

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0.0f) return;
		s_time += dt;
		DrainPackDrops();
		RunAction();

		const VehicleSessionState& session = s_playerSession;
		if (!session.driving || !IsHangGlider(session.cfg)) {
			if (s_hullID) Release();
			return;
		}
		TESForm* form = LookupForm(session.vehRefID);
		TESObjectREFR* hull = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		NiNode* root = hull && hull->parentCell ? hull->GetRefNiNode() : nullptr;
		if (!root || !pc) return;

		if (s_hullID != hull->refID) {
			Release();
			s_hullID = hull->refID;
			s_damageStage = 0;
			s_keys = {};
			s_view = View();
		}

		auto* ui = InterfaceManager::GetSingleton();
		bool control = ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !session.aiDriving && !session.transition.phase && !ConfigMenu::IsOpen() && !ConsoleIsOpen();
		if (control) s_keys.Update(dt);
		auto axis = [control](RideControls::Action positive, RideControls::Action negative, int stick) {
			if (!control) return 0.0f;
			float keys = float(RideControls::KeyboardHeld(positive)) - float(RideControls::KeyboardHeld(negative));
			return keys != 0 ? keys : ShapePadAxis(stick / (stick < 0 ? 32768.0f : 32767.0f));
		};
		const auto& pad = RideControls::Pad();
		s_pitchIn = axis(RideControls::Action::MoveForward, RideControls::Action::MoveBack, pad.leftY);
		s_rollIn = axis(RideControls::Action::MoveRight, RideControls::Action::MoveLeft, pad.leftX);
		bool launchNow = control && RideControls::Held(RideControls::Action::Jump);
		if (!control) s_launchEdge = false;
		if (launchNow && !s_launchPrev) s_launchEdge = true;
		s_launchPrev = launchNow;
		s_launchHeld = launchNow;
		s_brakeHeld = control && RideControls::Held(RideControls::Action::Crouch);

		if (Memory* m = Recall(hull->refID)) {
			UpdateStreamer(root, m->airX, m->airY, m->airZ, dt);
			UpdateSounds(m->state.airspeed, m->state.grounded, m->state.bank, m->state.thermalCore, dt);
			if (!m->state.grounded) SpawnThermalDust(hull, m->state.thermalCore, dt);
		}

		if (s_view.valid) {
			UInt8 stage = s_view.integrity <= 0.30f ? 2 : s_view.integrity <= 0.65f ? 1
																					: 0;
			if (stage > s_damageStage) {
				CornerMessage(stage == 2 ? "The sail is shredded. Glide performance critical." : "The sail canvas is torn.");
				s_damageStage = stage;
			} else if (stage < s_damageStage) s_damageStage = stage;
		}

		if (s_touchdown.pending) {
			s_touchdown.pending = false;
			SpawnTouchdownFx(hull, root, s_touchdown);
		}
	}

	bool GaugeVisible()
	{
		return s_hullID && s_view.valid && s_playerSession.driving && IsHangGlider(s_playerSession.cfg)
			&& !s_playerSession.transition.phase;
	}

	static const char* CompassTag(float dx, float dy)
	{
		static const char* const kDirs[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
		float ang = std::atan2(dx, dy);
		if (ang < 0.0f) ang += 6.2831853f;
		int idx = (int)std::floor((ang + 0.3926991f) / 0.7853982f) & 7;
		return kDirs[idx];
	}

	void DrawGauge(ImDrawList* draw, const ImVec2& display)
	{
		using namespace NativeUI;
		if (!draw || !GaugeVisible()) return;
		BeginFrame(1, Pointer(), false);
		SetLive(false);
		Canvas canvas;
		canvas.scale = display.y / 960.0f;
		float right = display.x / canvas.scale - 40.0f;
		float x = right - 260.0f, y = 320.0f;
		Frame(draw, canvas, x, y, 260.0f, 244.0f, 0.75f);
		char line[64];
		float row = y + 12.0f;
		auto put = [&](const char* label, const char* value, float alpha) {
			Text(draw, canvas, GameFonts::kLarge, x + 14.0f, row, 17, Hud(0.6f * alpha), label);
			Text(draw, canvas, GameFonts::kLarge, right - 14.0f, row, 19, Hud(alpha), value, Align::Right);
			row += 29.0f;
		};
		if (s_view.heightValid) sprintf_s(line, "%.0f m", s_view.height);
		else strcpy_s(line, "HIGH");
		put("ALTITUDE", line, 1.0f);

		sprintf_s(line, "%.0f km/h", s_view.airspeed * 3.6f);
		put("AIRSPEED", line, 1.0f);

		sprintf_s(line, "%+.1f m/s", s_view.vario);
		put(s_view.vario >= 0 ? "CLIMB" : "DESCENT", line, s_view.vario > 0.25f ? 1.0f : 0.8f);

		if (s_view.thermalCore > 0.30f) {
			sprintf_s(line, "+%.1f m/s", s_view.thermalLift);
		} else if (s_view.nearestDist < 22000.0f) {
			sprintf_s(line, "%s %.0f m", CompassTag(s_view.nearestDirX, s_view.nearestDirY), s_view.nearestDist / 70.0f);
		} else {
			strcpy_s(line, "CALM");
		}
		const char* column = s_view.thermalCore > 0.30f && s_view.nearestLabel ? s_view.nearestLabel : "THERMAL";
		put(column, line, s_view.thermalCore > 0.2f ? 1.0f : 0.75f);

		sprintf_s(line, "%.0f%%", s_view.integrity * 100.0f);
		put("SAIL", line, s_view.integrity > 0.65f ? 0.75f : 1.0f);

		const char* state = s_view.grounded ? s_keys.launch
			: s_view.braking                ? "AIRBRAKE"
			: s_view.thermalCore > 0.30f    ? "CIRCLE FOR LIFT"
			: s_view.vario > 0.4f           ? "CLIMBING"
											: "SOARING";
		TextFit(draw, canvas, GameFonts::kGlowLarge, x + 130.0f, row - 2.0f, 18, 240,
			Hud(s_view.thermalCore > 0.28f || s_view.vario > 0.4f ? 1.0f : 0.7f), state, Align::Centre);
		TextFit(draw, canvas, GameFonts::kLarge, x + 130.0f, row + 24.0f, 15, 240, Hud(0.75f), s_keys.pitch, Align::Centre);
		TextFit(draw, canvas, GameFonts::kLarge, x + 130.0f, row + 44.0f, 15, 240, Hud(0.75f), s_keys.lift, Align::Centre);
	}

	void Release()
	{
		TESForm* form = s_hullID ? LookupForm(s_hullID) : nullptr;
		if (form && form->GetIsReference())
			if (NiNode* root = ((TESObjectREFR*)form)->GetRefNiNode()) ResetStreamer(root);
		StopLoopHandle(s_windSound);
		StopLoopHandle(s_strainSound);
		s_hullID = 0;
		s_pitchIn = s_rollIn = 0.0f;
		s_launchHeld = s_launchPrev = s_launchEdge = s_brakeHeld = false;
		s_streamer = StreamerState();
		s_touchdown = Touchdown();
		s_view = View();
	}

	void Reset()
	{
		s_epoch++;
		s_action.reset();
		s_dropCount = 0;
		s_windSound = Sound();
		s_strainSound = Sound();
		for (Memory& m : s_memory) m = Memory();
		s_memoryCursor = 0;
		s_hullID = 0;
		s_pitchIn = s_rollIn = 0.0f;
		s_launchHeld = s_launchPrev = s_launchEdge = s_brakeHeld = false;
		s_streamer = StreamerState();
		s_touchdown = Touchdown();
		s_view = View();
		s_damageStage = 0;
		s_creakWait = 3.5f;
		s_dustWait = 0.0f;
		s_logWait = 0.0f;
	}
}
