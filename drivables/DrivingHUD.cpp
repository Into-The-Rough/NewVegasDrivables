#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/GameTiles.h"
#include "nvse/nvse/SafeWrite.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "DrivingHudAccess.h"
#include "HudApi.h"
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
			return config.boat || config.fixedWing || IsVtolAircraft(config) || config.drivingNativeCompass != 0;
		}

		static UInt32 s_drivingHUDRestore = 0;
		static bool s_drivingHUDHidden = false;

		bool HidesHitPoints()
		{
			return s_drivingHUDHidden && !DrivingCompass::active;
		}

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
			DrivingJVO::Restore();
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

		void Refresh(const Config& config)
		{
			if (!s_drivingHUDHidden) return;
			Restore();
			Hide(config);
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

	namespace DrivingJVO {
		using RenderMainFn = UInt32(__thiscall*)(void*);
		static CallDetour s_render;
		static RenderMainFn s_renderMain = nullptr;
		static bool s_promoted = false;
		static bool s_syncing = false;
		static bool s_masked = false;
		static UInt32 s_visibleTrait = kTileTraitMissing;

		static bool WantsVisible(HUDMainMenu* hud)
		{
			if (!DrivingHUD::HidesHitPoints() || !hud || !hud->tile) return false;
			InterfaceManager* ui = InterfaceManager::GetSingleton();
			if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen())
				return false;
			return hud->state == HUDMainMenu::kNormal
				|| hud->state == HUDMainMenu::kPlayerDisabledControls
				|| hud->state == HUDMainMenu::kAiming
				|| hud->state == HUDMainMenu::kVanityCam;
		}

		//the hud xml registers _JVOVisible when it loads, so look again whenever the driving mask goes up
		static bool ResolveTrait()
		{
			bool masked = DrivingHUD::HidesHitPoints();
			if (masked && !s_masked && s_visibleTrait == kTileTraitMissing)
				s_visibleTrait = TileTraitID("_JVOVisible");
			s_masked = masked;
			return s_visibleTrait != kTileTraitMissing;
		}

		//jvo xml treats _JVOVisible == -1 as visible regardless of vanilla hud tile state
		static void Sync(bool forceRestore = false)
		{
			if (s_syncing || !ResolveTrait()) return;
			s_syncing = true;
			bool wasPromoted = s_promoted;
			HUDMainMenu* hud = HUDMainMenu::Get();
			bool want = !forceRestore && WantsVisible(hud);
			float current = 0;
			if (want || s_promoted) {
				if (!want && !forceRestore && hud && hud->state == HUDMainMenu::kAimingScope) {
					s_promoted = false;
					s_syncing = false;
					return;
				}
				UInt8* jvo = hud && hud->tile ? HudTileChild((UInt8*)hud->tile, "JVO") : nullptr;
				if (!jvo || !TileGetFloat(jvo, s_visibleTrait, current)) {
					s_promoted = false;
				} else if (want) {
					if (current == 1.0f) {
						TileFloat(jvo, s_visibleTrait, -1.0f);
						s_promoted = true;
					} else if (current != -1.0f) {
						s_promoted = false;
					}
				} else {
					if (current == -1.0f)
						TileFloat(jvo, s_visibleTrait, 1.0f);
					s_promoted = false;
				}
			}
			if (s_promoted != wasPromoted)
				Log("hud: driving jvo %s state %u prev %.0f", s_promoted ? "shown" : "restored",
					hud ? hud->state : 0, current);
			s_syncing = false;
		}

		static UInt32 __fastcall RenderHook(void* self, void*)
		{
			Sync(false);
			return s_renderMain(self);
		}

		void Restore() { Sync(true); }

		void InitHooks()
		{
			if (s_renderMain) return;
			//0x86EDE8 = call sub_86FF70 (Main::Render) in TESMain::OnIdle, before threaded ui update 0x713F00
			if (s_render.ReplaceCall(0x86EDE8, (UInt32)RenderHook)) {
				s_renderMain = (RenderMainFn)s_render.GetOverwrittenAddr();
				Log("hud: driving jvo render hook chained %08X", s_render.GetOverwrittenAddr());
			} else Log("hud: driving jvo render hook unavailable");
		}
	}
}
