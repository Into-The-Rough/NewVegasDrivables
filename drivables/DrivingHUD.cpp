#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/GameTiles.h"
#include "nvse/nvse/SafeWrite.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "DrivingHudAccess.h"
#include "Log.h"
#include "Config.h"
#include "DrivingHUD.h"
#include "RideTransitionAccess.h"

namespace Drivables
{
	namespace DrivingCompass
	{
		using SetVisibleFn = UInt32(__thiscall*)(Tile*, UInt32, SInt32);
		static CallDetour s_visibility;
		static SetVisibleFn s_setVisible = nullptr;
		static bool active = false;

		static UInt32 __fastcall SetHitPointsVisible(Tile* tile, void*, UInt32 trait, SInt32 value)
		{
			HUDMainMenu* hud = HUDMainMenu::Get();
			//disabled movement hides this group before overrides; the native compass belongs to it
			if (active && hud && tile == hud->tile118 && trait == kTileValue_visible
				&& hud->state == HUDMainMenu::kPlayerDisabledControls
				&& (hud->visibilityOverrides & HUDMainMenu::kHitPoints)) {
				hud->visibilityFlags |= HUDMainMenu::kHitPoints;
				value = HUDMainMenu::kHitPoints;
			}
			return s_setVisible(tile, trait, value);
		}

		void InitHooks()
		{
			if (s_setVisible) return;
			if (s_visibility.ReplaceCall(0x771D6D, (UInt32)SetHitPointsVisible)) {
				s_setVisible = (SetVisibleFn)s_visibility.GetOverwrittenAddr();
				Log("hud: driving compass visibility chained %08X", s_visibility.GetOverwrittenAddr());
			}
			else Log("hud: driving compass visibility hook unavailable");
		}
	}

	namespace DrivingHUD
	{
		constexpr UInt32 kDrivingHUDMask = HUDMainMenu::kActionPoints | HUDMainMenu::kHitPoints
			| HUDMainMenu::kRadiationMeter | HUDMainMenu::kEnemyHealth | HUDMainMenu::kSneakMeter
			| HUDMainMenu::kInfo | HUDMainMenu::kHotkeys
			| HUDMainMenu::kBreathMeter | HUDMainMenu::kExplosivePositioning
			| HUDMainMenu::kCrippledLimbIndicator | HUDMainMenu::kHardcoreMode;

		bool KeepsNativeCompass(const Config& config)
		{
			return config.boat || config.fixedWing || IsVtolAircraft(config);
		}

		static UInt32 s_drivingHUDRestore = 0;
		static bool s_drivingHUDHidden = false;

		void Hide(const Config& config)
		{
			if (s_drivingHUDHidden) return;
			HUDMainMenu* hud = HUDMainMenu::Get();
			if (!hud) return;
			DrivingCompass::active = KeepsNativeCompass(config);
			UInt32 mask = DrivingCompass::active ? kDrivingHUDMask & ~HUDMainMenu::kHitPoints : kDrivingHUDMask;
			if (config.bicycle && !config.motorcycle) mask &= ~HUDMainMenu::kActionPoints;
			if (RideTransitionAccess::DefaultConfig().riderLimbs && (config.driveLegs > 0
				|| config.driveArms > 0 || config.steerArms > 0 || config.mountLegs > 0))
				mask &= ~HUDMainMenu::kCrippledLimbIndicator;
			s_drivingHUDRestore = hud->visibilityOverrides & mask;
			hud->visibilityOverrides &= ~mask;
			s_drivingHUDHidden = true;
			HUDMainMenu::UpdateVisibilityState();
			Log("hud: driving mask %05X restore %05X", mask, s_drivingHUDRestore);
		}

		void Restore()
		{
			DrivingCompass::active = false;
			if (!s_drivingHUDHidden) return;
			HUDMainMenu* hud = HUDMainMenu::Get();
			UInt32 restore = s_drivingHUDRestore;
			s_drivingHUDRestore = 0;
			s_drivingHUDHidden = false;
			if (!hud) return;
			hud->visibilityOverrides |= restore;
			HUDMainMenu::UpdateVisibilityState();
			Log("hud: driving mask restored %05X", restore);
		}
	}

	namespace BicycleHUD
	{
		using ControlsDisabledFn = bool(__thiscall*)(PlayerCharacter*, UInt32);
		static CallDetour s_recalculate, s_override;
		static ControlsDisabledFn s_recalculateOriginal = nullptr, s_overrideOriginal = nullptr;
		static bool s_ready = false, s_wanted = false, s_missing = false;
		static Tile* s_root = nullptr;

		static bool WantsHUD()
		{
			if (!DrivingHudAccess::BicycleMovementOwned() && !DrivingHudAccess::PassengerSeated()) return false;
			InterfaceManager* ui = InterfaceManager::GetSingleton();
			return ui && ui->currentMode == 1 && !ConsoleIsOpen() && !ConfigMenu::IsOpen();
		}

		template<bool Override> static bool __fastcall ControlsDisabled(PlayerCharacter* player, void*, UInt32 flags)
		{
			ControlsDisabledFn original = Override ? s_overrideOriginal : s_recalculateOriginal;
			bool disabled = original(player, flags);
			//only the hud's walking-control queries ignore the restriction owned by the bicycle or a passenger seat
			if (disabled && s_ready && flags == PlayerCharacter::kControlFlag_Movement
				&& player == PlayerCharacter::GetSingleton() && WantsHUD()) return false;
			return disabled;
		}

		void InitHooks()
		{
			if (s_ready) return;
			if (!s_recalculateOriginal && s_recalculate.ReplaceCall(0x771836, (UInt32)ControlsDisabled<false>))
				s_recalculateOriginal = (ControlsDisabledFn)s_recalculate.GetOverwrittenAddr();
			if (!s_overrideOriginal && s_override.ReplaceCall(0x771902, (UInt32)ControlsDisabled<true>))
				s_overrideOriginal = (ControlsDisabledFn)s_override.GetOverwrittenAddr();
			//a partial install only forwards to its captured original
			s_ready = s_recalculateOriginal && s_overrideOriginal;
			Log("hud: bicycle visibility hooks %u recalculate %08X override %08X", s_ready,
				(UInt32)s_recalculateOriginal, (UInt32)s_overrideOriginal);
		}

		void Update()
		{
			if (!s_ready) return;
			HUDMainMenu* hud = HUDMainMenu::Get();
			Tile* root = hud ? hud->tile : nullptr;
			bool wanted = WantsHUD();
			bool missing = wanted && hud && hud->state == HUDMainMenu::kPlayerDisabledControls;
			bool refresh = wanted != s_wanted || (wanted && root != s_root) || (missing && !s_missing);
			s_wanted = wanted; s_root = root; s_missing = missing;
			if (!refresh || !hud) return;
			Log("hud: bicycle visibility refresh active %u state %u flags %05X overrides %05X", wanted,
				hud->state, hud->visibilityFlags, hud->visibilityOverrides);
			HUDMainMenu::UpdateVisibilityState();
		}
	}
}
