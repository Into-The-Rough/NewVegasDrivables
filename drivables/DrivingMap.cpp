#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/nvse/SafeWrite.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "DrivingHudAccess.h"
#include "Log.h"
#include "nvse/GameOSDepend.h"
#include "DrivingMap.h"
#include "DrivingMapPolicy.h"
#include "HudApi.h"

namespace Drivables
{
	namespace DrivingMap
	{
		using ControlFn = SInt32(__thiscall*)(OSInputGlobals*, UInt32, UInt32);
		static CallDetour s_controls[3];
		static ControlFn s_original[3] = {};
		static bool s_installed = false;
		static bool s_pending = false;
		static bool s_open = false;
		static UInt32 s_worldID = 0;
		static UInt32 s_vehicleID = 0;

		static bool Available()
		{
			InterfaceManager* ui = InterfaceManager::GetSingleton();
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			return DrivingHudAccess::ChartVehicle() && pc && !pc->GetDead()
				&& ui && ui->currentMode == 1 && !ui->pipBoyMode
				&& !ConfigMenu::IsOpen() && !ConsoleIsOpen();
		}

		template<unsigned Site>
		static SInt32 __fastcall ReadControl(OSInputGlobals* input, void*, UInt32 control, UInt32 state)
		{
			SInt32 result = s_original[Site](input, control, state);
			if (control != eCtrlID_MenuMode || !Available()) return result;
			if (result > 0 && state == kKeyState_Pressed) s_pending = !s_pending;
			//only this gameplay consumer is masked; menu input and the native debounce still run
			return 0;
		}

		static UInt8* MapTile()
		{
			UInt8* root = HudRootTile();
			return root ? ThisCall<UInt8*>(0xA03DA0, root, "vehDrivingMap") : nullptr;
		}

		void Reset()
		{
			if (s_open) TileFloat(MapTile(), "visible", 0);
			s_pending = s_open = false;
			s_worldID = s_vehicleID = 0;
		}

		void Update()
		{
			if (!s_open && !s_pending) return;
			if (!Available() || (s_open && s_vehicleID != DrivingHudAccess::VehicleID())) {
				Reset();
				return;
			}
			if (s_pending && s_open) {
				Reset();
				Log("driving map: closed");
				return;
			}
			bool opening = s_pending;
			s_pending = false;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			TESWorldSpace* world = pc->parentCell ? pc->parentCell->worldSpace : nullptr;
			UInt8* tile = MapTile();
			if (!world || !tile) {
				if (opening) Log("driving map: unavailable (world %u, hud %u)", world != nullptr, tile != nullptr);
				Reset();
				return;
			}
			const auto* data = world->GetMapData();
			NiVector3 position = pc->position;
			world->ToMapPosition(position);
			MapPoint point;
			if (!data || data->usableDimensions.X <= 0 || data->usableDimensions.Y <= 0
				|| !Project(position.x, position.y, data->cellNWCoordinates.X, data->cellNWCoordinates.Y,
					data->cellSECoordinates.X, data->cellSECoordinates.Y, point)) {
				if (opening) Log("driving map: invalid chart bounds for %08X", world->refID);
				Reset();
				return;
			}
			if (opening || s_worldID != world->refID) {
				const char* texture = world->GetMapTexture();
				if (!texture || !*texture) {
					Log("driving map: no chart texture for %08X", world->refID);
					Reset();
					return;
				}
				TileString(tile, "filename", texture);
				TileFloat(tile, "user3", (float)data->usableDimensions.X / data->usableDimensions.Y);
				char binding[256], footer[320];
				ControlPushText(eCtrlID_MenuMode, binding);
				sprintf_s(footer, "%s close map | %s controls active", binding, DrivingHudAccess::FlyingVehicle() ? "flight" : "drive");
				TileString(tile, "string", footer);
				s_worldID = world->refID;
				s_vehicleID = DrivingHudAccess::VehicleID();
				if (opening) Log("driving map: opened world %08X texture %s", world->refID, texture);
			}
			TileFloat(tile, "user0", point.x);
			TileFloat(tile, "user1", point.y);
			TileFloat(tile, "user2", -pc->rotation.z);
			TileFloat(tile, "user4", point.inside ? 1.0f : 0);
			TileFloat(tile, "visible", 1);
			s_open = true;
		}

		void InitHooks()
		{
			if (s_installed) return;
			const UInt32 sites[] = { 0x967418, 0x967455, 0x967465 };
			const UInt32 hooks[] = { (UInt32)ReadControl<0>, (UInt32)ReadControl<1>, (UInt32)ReadControl<2> };
			for (UInt32 site : sites) {
				if (*(UInt8*)site != 0xE8) {
					Log("driving map: input hook unavailable at %08X", site);
					return;
				}
			}
			for (unsigned i = 0; i < 3; ++i) {
				if (!s_controls[i].ReplaceCall(sites[i], hooks[i])) {
					for (unsigned j = 0; j < i; ++j) WriteRelCall(sites[j], (UInt32)s_original[j]);
					Log("driving map: input hook installation rolled back");
					return;
				}
				s_original[i] = (ControlFn)s_controls[i].GetOverwrittenAddr();
			}
			s_installed = true;
			Log("driving map: control 14 chained %08X/%08X/%08X",
				(UInt32)s_original[0], (UInt32)s_original[1], (UInt32)s_original[2]);
		}
	}
}
