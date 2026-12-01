#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "DeckCameraDiagnostics.h"
#include "drivables/SceneApi.h"
#include "drivables/SceneQueries.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::DeckCameraDiagnostics
{
	constexpr UInt32 kCameraProbeLayer = 37;
	constexpr UInt32 kCollisionGroupMask = 0xFFFF0000;

	void Update(PlayerCharacter* pc, TESObjectREFR* veh, const Frame& frame)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		static bool s_probePrevFlight = false;
		static UInt8 s_probeMode = 1;
		static UInt32 s_probeMenu = 0;
		static bool s_probeCamLow = false;
		static bool s_probeCamBuried = false;
		static bool s_probeFovBad = false;
		static bool s_probeBasisBad = false;
		bool probeFlight = frame.flight;
		bool probeOpened = probeFlight && !s_probePrevFlight;
		s_probePrevFlight = probeFlight;
		{
			InterfaceManager* probeIntfc = InterfaceManager::GetSingleton();
			UInt8 mode = probeIntfc ? (UInt8)probeIntfc->currentMode : 99;
			Menu* topMenu = probeIntfc ? probeIntfc->activeMenu : nullptr;
			UInt32 menuID = topMenu ? topMenu->id : 0;
			float minGnd = frame.ground[0];
			for (int w = 1; w < 4; w++) if (frame.ground[w] < minGnd) minGnd = frame.ground[w];
			bool camLow = frame.cameraValid
				&& frame.cameraWorld.z < minGnd + 2.0f;
			//the trailing camera can sit inside the ramp the board just left,
			//probe the surface at the camera's own xy, not the board's
			float camGnd = -100000.0f;
			bool camBuried = false;
			if (frame.cameraValid) {
				UInt32 wfi = 0;
				((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)((Actor*)pc, &wfi);
				wfi = (wfi & kCollisionGroupMask) | kCameraProbeLayer;
				float gz = 0;
				if (SceneQueries::ProbeGroundSelected(frame.queryContext(),
					{ frame.cameraWorld, wfi, veh, nullptr, nullptr }, { &gz })) {
					camGnd = gz;
					camBuried = frame.cameraWorld.z < gz - 2.0f;
				}
			}
			float fov = pc->worldFOV;
			const NiMatrix33& cr = frame.cameraRotation;
			float basis = sqrtf(cr.cr[0][0] * cr.cr[0][0]
				+ cr.cr[0][1] * cr.cr[0][1] + cr.cr[0][2] * cr.cr[0][2]);
			bool fovBad = fov < 20.0f || fov > 150.0f;
			bool basisBad = frame.cameraValid && (basis < 0.7f || basis > 1.4f);
			if (probeOpened || mode != s_probeMode || menuID != s_probeMenu
				|| camLow != s_probeCamLow || camBuried != s_probeCamBuried
				|| fovBad != s_probeFovBad || basisBad != s_probeBasisBad) {
				Log("blackprobe: %s mode %u menu %u camZ %.1f gnd %.1f camGnd %.1f low %d buried %d fov %.1f basis %.2f flight %d",
					probeOpened ? "open" : "trip", mode, menuID,
					frame.cameraWorld.z, minGnd, camGnd,
					camLow ? 1 : 0, camBuried ? 1 : 0, fov, basis,
					probeFlight ? 1 : 0);
				s_probeMode = mode;
				s_probeMenu = menuID;
				s_probeCamLow = camLow;
				s_probeCamBuried = camBuried;
				s_probeFovBad = fovBad;
				s_probeBasisBad = basisBad;
			}
		}
	}
}
