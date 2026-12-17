#include "nvse/GameAPI.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "HorseJogLanding.h"
#include "HorseCareAccess.h"
#include "HorseCommandMenu.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "ExitClearance.h"
#include "ExitClearancePolicy.h"
#include "LivingMount.h"
#include "Log.h"
#include "RideControls.h"
#include "VehicleRefApi.h"
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace Drivables::HorseJogLanding {
	constexpr float kLane = 224.f;
	constexpr float kMaxTravel = kLane - ExitClearancePolicy::kCapsuleRadius;

	struct Landing {
		UInt32 cell = 0, start = 0;
		NiVector3 origin{};
		float yaw = 0;
		const BSAnimGroupSequence* sequence = nullptr;
		float previous = 0, foot[2] = {};
		unsigned planted = 0;
		bool active = false;
	};

	static Landing s_landing;
	static unsigned s_epoch;

	void Reset()
	{
		++s_epoch;
		s_landing = {};
	}

	static bool AtLanding(PlayerCharacter* player, const NiVector3& at)
	{
		return player && player->parentCell && !player->GetDead()
			&& std::hypot(player->position.x - at.x, player->position.y - at.y) < 8.f
			&& std::fabs(player->position.z - at.z) < 8.f;
	}

	void Begin(PlayerCharacter* player, unsigned horseID, const NiVector3& landing, const NiVector3& velocity)
	{
		Reset();
		if (!AtLanding(player, landing)) return;
		float speed = std::hypot(velocity.x, velocity.y);
		float yaw = player->rotation.z;
		if (!std::isfinite(speed) || !(speed > .01f) || !std::isfinite(yaw)
			|| (velocity.x * std::sin(yaw) + velocity.y * std::cos(yaw)) < .96f * speed) return;
		auto* horse = ResolveVehicleRef(horseID);
		if (!horse || horse->parentCell != player->parentCell) return;
		UInt32 cell = player->parentCell->refID;
		unsigned epoch = s_epoch;
		if (!ExitClearance::HorseLane(horse, landing, yaw, kLane) || s_epoch != epoch) return;
		player = PlayerCharacter::GetSingleton();
		if (!AtLanding(player, landing) || player->parentCell->refID != cell || HorseCareDriving()) return;
		s_landing.origin = player->position;
		s_landing.cell = cell;
		s_landing.yaw = yaw;
		s_landing.start = GetTickCount();
		s_landing.active = true;
		Log("horse jog landing: %08X armed", horseID);
	}

	static bool Footfall(const char* text, const char* marker, size_t length)
	{
		return text && !_strnicmp(text, marker, length)
			&& (text[length] == '\0' || text[length] == '\r' || text[length] == '\n');
	}

	static bool GaitFinished(PlayerCharacter* player)
	{
		auto* data = player->IsThirdPerson() ? nullptr : player->animData1stPerson;
		if (!data || !data->animSequence[AnimData::kSequence_Movement])
			data = player->baseProcess ? player->baseProcess->GetAnimData() : nullptr;
		auto* seq = data ? data->animSequence[AnimData::kSequence_Movement] : nullptr;
		if (!seq || !seq->animGroup || (seq->animGroup->groupIndex & 0xFF) != LivingMount::kFastForwardGroup
			|| seq->cycleType != NiControllerSequence::kCycle_Loop || !std::isfinite(seq->lastScaledTime)
			|| seq->lastScaledTime < seq->beginKeyTime || seq->lastScaledTime > seq->endKeyTime)
			return s_landing.sequence != nullptr;
		float now = seq->lastScaledTime;
		if (s_landing.sequence != seq) {
			s_landing.sequence = seq;
			s_landing.previous = now;
			s_landing.foot[0] = s_landing.foot[1] = -1;
			auto* keys = seq->textKeyData;
			if (!keys || !keys->m_pKeys || keys->m_uiNumKeys > 64) return false;
			for (unsigned i = 0; i < keys->m_uiNumKeys; ++i) {
				auto& key = keys->m_pKeys[i];
				const char* name = key.m_kText.Get();
				if (Footfall(name, "Enum: Left", sizeof("Enum: Left") - 1)) s_landing.foot[0] = key.m_fTime;
				if (Footfall(name, "Enum: Right", sizeof("Enum: Right") - 1)) s_landing.foot[1] = key.m_fTime;
			}
			return false;
		}
		float before = s_landing.previous;
		s_landing.previous = now;
		if (before > now && before - now < (seq->endKeyTime - seq->beginKeyTime) * .5f) return false;
		for (unsigned i = 0; i < 2; ++i) {
			float foot = s_landing.foot[i];
			if (foot < seq->beginKeyTime || foot > seq->endKeyTime) continue;
			if (now >= before ? (before < foot && foot <= now) : (foot > before || foot <= now))
				s_landing.planted |= 1u << i;
		}
		return s_landing.planted == 3;
	}

	static bool Interrupted(bool gamepad, bool alwaysRun)
	{
		for (auto control : {eCtrlID_Left, eCtrlID_Right, eCtrlID_Backward, eCtrlID_Jump,
				 eCtrlID_Crouch, eCtrlID_AlwaysRun, eCtrlID_AutoMove})
			if (RideControls::ControlHeld(control)) return true;
		for (auto control : {eCtrlID_Activate, eCtrlID_Attack, eCtrlID_AimBlock, eCtrlID_ReadyItem})
			if (RideControls::ControlState(control, kKeyState_Pressed)) return true;
		if (!gamepad) return alwaysRun && RideControls::ControlHeld(eCtrlID_Run);
		const auto& pad = RideControls::Pad();
		return std::abs(int(pad.leftX)) > RideControls::kStickThreshold
			|| std::abs(int(pad.leftY)) > RideControls::kStickThreshold;
	}

	void Inject(OSInputGlobals* input)
	{
		if (!s_landing.active) return;
		auto* player = PlayerCharacter::GetSingleton();
		auto* ui = InterfaceManager::GetSingleton();
		if (!input || !player || !ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen()
			|| ConfigMenu::IsOpen() || HorseCommandMenu::IsOpen() || HorseCareDriving() || HorseCareMounting()
			|| !player->parentCell || player->parentCell->refID != s_landing.cell || !player->actorMover
			|| !player->baseProcess || player->GetDead() || player->GetHasKnockedState()
			|| (player->pcControlFlags & PlayerCharacter::kControlFlag_Movement)
			|| GetTickCount() - s_landing.start >= 950) {
			Reset();
			return;
		}
		constexpr unsigned unsafe = ActorMover::kMoveFlag_Sneaking | ActorMover::kMoveFlag_Jump
			| ActorMover::kMoveFlag_Fall | ActorMover::kMoveFlag_Flying | ActorMover::kMoveFlag_Swimming;
		bool gamepad = *(const UInt8*)0x11F35C8 != 0;
		float x = player->position.x - s_landing.origin.x, y = player->position.y - s_landing.origin.y;
		float forward = x * std::sin(s_landing.yaw) + y * std::cos(s_landing.yaw);
		float side = x * std::cos(s_landing.yaw) - y * std::sin(s_landing.yaw);
		if ((player->actorMover->GetMovementFlags() & unsafe) || Interrupted(gamepad, player->alwaysRun)
			|| !(forward >= -3.f && forward < kMaxTravel && std::fabs(side) < 14.f)
			|| !(std::fabs(player->position.z - s_landing.origin.z) < 34.f)
			|| !(std::cos(player->rotation.z - s_landing.yaw) > .98f) || GaitFinished(player)) {
			Log("horse jog landing: released after %lu ms travel %.1f plant mask %u",
				GetTickCount() - s_landing.start, forward, s_landing.planted);
			Reset();
			return;
		}
		input->ForceControl(eCtrlID_Forward);
		if (!gamepad && !player->alwaysRun) input->ForceControl(eCtrlID_Run);
	}
}
