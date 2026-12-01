#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "Config.h"
#include "OneBody.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "PostFx.h"
#include "ThermalView.h"
#include "Log.h"
#include "CrashMarker.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables
{
	extern Config s_cfgGlobal;
	Config* ProfileForForm(UInt32 baseFormID);
	UInt8* HudRootTile();
	bool IsUnoccupiedCoasting(UInt32 refID);
	UInt8* HudTileChild(UInt8* tile, const char* name);
	void TileString(UInt8* tile, const char* trait, const char* s);
	void TileFloat(UInt8* tile, const char* trait, float v);
}

//a thrown rider gets a floating hud marker over the ride they left, projected onto
//the screen every frame the way a visual objective is, until they walk back to it
namespace Drivables::CrashMarker
{
	constexpr float kReachDistance = 80.0f;
	constexpr float kLifetime = 600.0f;
	constexpr float kHoverHeight = 70.0f;
	constexpr float kHudHeight = 960.0f;	//virtual ui height, width follows the aspect
	constexpr float kHalf = 14.0f, kLabelRoom = 90.0f; //icon half size and room for the range text
	//in the order of Cause
	constexpr float kTints[][3] = {{245, 193, 111}, {140, 225, 170}, {150, 205, 245}};
	constexpr const char* kCauses[] = {"crash", "delivery", "locate"};

	static UInt32 s_target = 0;
	static Cause s_cause = kCrash;
	static char s_icon[96] = "Interface\\Icons\\Misc\\glow_cursor.dds";

	//one silhouette per vehicle class, the tile tints it
	static void PickIcon(TESObjectREFR* ref)
	{
		UInt32 profileID = ref->IsActor() ? (ref->baseForm ? ref->baseForm->refID : 0)
										  : OneBody::ProfileFormForRef(ref);
		Config* c = profileID ? ProfileForForm(profileID) : nullptr;
		if (!c) {
			strcpy_s(s_icon, "Interface\\Icons\\Misc\\glow_cursor.dds");
			return;
		}
		const char* name = c->livingMount                    ? "horse"
			: c->trailer                                     ? "trailer"
			: c->balloon                                     ? "balloon"
			: c->fixedWing || UsesRotorcraftPresentation(*c) ? "plane"
			: c->boat                                        ? "boat"
			: c->tracked                                     ? "tracked"
			: c->hopper                                      ? "hopper"
			: c->motorcycle || c->hoverBike                  ? "motorcycle"
			: c->bicycle                                     ? "bicycle"
			: c->deckPropulsion                              ? "deck"
															 : "wheel";
		sprintf_s(s_icon, "drivables\\interface\\markers\\%s.dds", name);
	}
	static float s_age = 0;
	static bool s_shown = false;
	static bool s_departed = false;	//reach only counts once the player has left the ride
	static int s_metresShown = -1;

	static TESObjectREFR* Resolve(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || (!form->IsActor() && form->typeID != kFormType_TESObjectREFR)) return nullptr;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		return !ref->IsDeleted() && ref->parentCell ? ref : nullptr;
	}

	static UInt8* MarkerTile()
	{
		return HudTileChild(HudRootTile(), "vehCrashMarker");
	}

	static void Tint(UInt8* tile)
	{
		const float* rgb = kTints[s_cause];
		const char* parts[2] = {"crashIcon", "crashRange"};
		for (const char* part : parts) {
			UInt8* child = HudTileChild(tile, part);
			if (!child) continue;
			TileFloat(child, "red", rgb[0]);
			TileFloat(child, "green", rgb[1]);
			TileFloat(child, "blue", rgb[2]);
		}
		if (UInt8* icon = HudTileChild(tile, "crashIcon")) TileString(icon, "filename", s_icon);
	}

	static void Show(bool show)
	{
		if (s_shown == show) return;
		s_shown = show;
		UInt8* tile = MarkerTile();
		if (!tile) return;
		if (show) Tint(tile);
		TileFloat(tile, "visible", show ? 1.0f : 0);
	}

	static void Clear(const char* why)
	{
		if (!s_target) return;
		Log("crash marker: cleared %08X, %s", s_target, why);
		s_target = 0;
		s_age = 0;
		s_metresShown = -1;
		s_departed = false;
		Show(false);
	}

	bool Place(UInt32 refID, Cause cause)
	{
		bool enabled = cause == kLocate || (cause == kDelivery ? s_cfgGlobal.deliveryMarkerSeconds > 0 : s_cfgGlobal.crashMarker);
		TESObjectREFR* ref = Resolve(refID);
		if (!enabled || !ref) return false;
		Show(false);
		PickIcon(ref);
		s_target = refID;
		s_cause = cause;
		s_age = 0;
		s_metresShown = -1;
		s_departed = false;
		Log("crash marker: placed on %08X, %s, %s", refID, kCauses[cause], s_icon);
		return true;
	}

	void Update(float dt)
	{
		if (!s_target) return;
		if (std::isfinite(dt) && dt > 0) s_age += dt;
		TESObjectREFR* ref = Resolve(s_target);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!ref) { Clear("ride gone"); return; }
		//a located vehicle is one of several owned, only mounting that one ends the search
		UInt32 ridden = GetPlayerVehicle();
		if (s_cause == kLocate ? ridden == s_target : ridden != 0) {
			Clear("remounted");
			return;
		}
		if (s_cause == kLocate && ref->GetDisabled()) {
			Clear("stored");
			return;
		}
		if (s_age > (s_cause == kDelivery ? s_cfgGlobal.deliveryMarkerSeconds : kLifetime)) {
			Clear("expired");
			return;
		}
		if (!pc || !pc->parentCell) { Show(false); return; }
		bool sameSpace = ref->parentCell == pc->parentCell
			|| (!ref->parentCell->IsInterior() && !pc->parentCell->IsInterior()
				&& ref->parentCell->worldSpace == pc->parentCell->worldSpace);
		if (!sameSpace) { Show(false); return; }
		float dx = ref->position.x - pc->position.x;
		float dy = ref->position.y - pc->position.y;
		float dz = ref->position.z - pc->position.z;
		float distance = sqrtf(dx * dx + dy * dy + dz * dz);
		if (!s_departed && distance >= kReachDistance) {
			s_departed = true;
			Log("crash marker: player left %08X, %.0f units", s_target, distance);
		}
		//a delivered vehicle keeps its marker until it is mounted, the walk back is the crash case
		if (s_cause == kCrash && s_departed && distance < kReachDistance && !pc->GetHasKnockedState()
			&& !IsUnoccupiedCoasting(s_target)) {
			Clear("reached");
			return;
		}
		if (s_cause != kLocate && s_cfgGlobal.crashMarkerRange > 0 && distance > s_cfgGlobal.crashMarkerRange) {
			Show(false);
			return;
		}
		UInt8* tile = MarkerTile();
		if (!tile) return;
		NiVector3 above = ref->position;
		above.z += kHoverHeight;
		float sx, sy;
		bool ahead = false;
		unsigned w = 0, h = 0;
		if (!ThermalView::WorldToView(above, &sx, &sy, &ahead) || !PostFx::ScreenSize(&w, &h) || !h) {
			Show(false);
			return;
		}
		float width = kHudHeight * (float)w / (float)h;
		float x = sx * width, y = sy * kHudHeight;
		float edge = s_cfgGlobal.crashMarkerEdge;
		float left = edge, right = width - edge - kLabelRoom, top = edge, bottom = kHudHeight - edge;
		if (!ahead || x < left || x > right || y < top || y > bottom) {
			//off screen: slide out from the centre along the way to it until it meets the inset edge
			float cx = (left + right) * 0.5f, cy = (top + bottom) * 0.5f;
			float dx = x - cx, dy = y - cy;
			if (std::fabs(dx) < 1 && std::fabs(dy) < 1) dy = 1;
			float reach = (std::min)(std::fabs(dx) > 0 ? (right - cx) / std::fabs(dx) : 1e9f,
				std::fabs(dy) > 0 ? (bottom - cy) / std::fabs(dy) : 1e9f);
			x = cx + dx * reach;
			y = cy + dy * reach;
		}
		Show(true);
		TileFloat(tile, "x", x - kHalf);
		TileFloat(tile, "y", y - kHalf);
		int metres = (int)(distance / 70.0f + 0.5f);
		if (metres != s_metresShown) {
			s_metresShown = metres;
			char text[16];
			sprintf_s(text, "%dm", metres);
			TileString(HudTileChild(tile, "crashRange"), "string", text);
		}
	}

	void Reset()
	{
		Clear("reset");
	}
}
