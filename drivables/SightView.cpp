#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "SightView.h"
#include "Config.h"
#include "SceneApi.h"
#include "TankTurret.h"
#include "MenuDraw.h"
#include "NativeUI.h"
#include "Log.h"
#include <cmath>

namespace Drivables::SightView
{
	constexpr float kDeg = 0.0174532925f;
	constexpr float kPi = 3.14159265f;

	static Mode s_mode = Mode::None;
	static float s_reload = 1;
	static bool s_hidingArms = false, s_armsWereHidden = false;

	static float Wrap(float a)
	{
		while (a > kPi) a -= 2 * kPi;
		while (a < -kPi) a += 2 * kPi;
		return a;
	}

	static NiAVObject* Find(UInt8* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, name) : nullptr;
	}

	//the point is in the frame's own space, the camera takes it in its parent's space
	static bool PlaceCamera(NiAVObject* camera, const NiTransform& frame, float x, float y, float z)
	{
		if (!camera || !camera->m_parent || !std::isfinite(frame.scale) || std::fabs(frame.scale) <= 0.0001f)
			return false;
		const NiTransform& parent = camera->m_parent->m_transformWorld;
		if (!std::isfinite(parent.scale) || std::fabs(parent.scale) <= 0.0001f) return false;
		NiVector3 point, world, local;
		point.x = x; point.y = y; point.z = z;
		world.SetPS((frame.rotate * point.PS()) * _mm_set_ps1(frame.scale) + frame.translate.PS());
		NiTransform inverse;
		const_cast<NiTransform&>(parent).GetInverse(inverse);
		local.SetPS((inverse.rotate * world.PS()) * _mm_set_ps1(inverse.scale) + inverse.translate.PS());
		if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.z)) return false;
		camera->m_transformLocal.translate = local;
		return true;
	}

	//a periscope turns only so far in its housing, the look stays inside its arc
	static void HoldArc(PlayerCharacter* pc, const Config& c, float heading)
	{
		if (!pc || !std::isfinite(heading)) return;
		float arc = c.periscopeArc * kDeg, up = c.periscopeUp * kDeg, down = c.periscopeDown * kDeg;
		float rel = Wrap(pc->rotation.z - heading);
		float yaw = rel > arc ? arc : rel < -arc ? -arc : rel;
		float pitch = pc->rotation.x > down ? down : pc->rotation.x < -up ? -up : pc->rotation.x;
		if (yaw != rel || pitch != pc->rotation.x) SetAngleZ(pc, pitch, 0, heading + yaw);
	}

	//the driver is below the roof, neither the body nor the first-person arms belong in the view
	static void HideRider(PlayerCharacter* pc, bool hide)
	{
		NiNode* arms = pc ? pc->node1stPerson : nullptr;
		if (hide) {
			if (NiNode* body = pc ? pc->GetRefNiNode() : nullptr) body->SetHidden(true);
			if (arms) {
				if (!s_hidingArms) s_armsWereHidden = (arms->m_flags & 1) != 0;
				arms->SetHidden(true);
			}
			s_hidingArms = true;
			return;
		}
		if (s_hidingArms && arms && !s_armsWereHidden) arms->SetHidden(false);
		s_hidingArms = false;
	}

	Mode Update(bool eligible, PlayerCharacter* pc, NiAVObject* camera, TESObjectREFR* vehicle,
		const Config& c, float heading, bool aimHeld)
	{
		Mode mode = Mode::None;
		float look = pc && std::isfinite(heading) ? Wrap(pc->rotation.z - heading) / kDeg : 0;
		bool periscope = c.periscopeX != 0 || c.periscopeY != 0 || c.periscopeZ != 0;
		bool sight = HasGunSight(c);
		UInt8* hull = eligible && periscope && vehicle && camera ? GetVehicleNode(vehicle) : nullptr;
		//the hull rides on the chassis node, which carries the suspension rest, heave and lean
		NiAVObject* chassis = hull ? Find(hull, "RotControl") : nullptr;
		if (hull && !chassis) chassis = (NiAVObject*)hull;
		if (chassis) {
			NiAVObject* gun = aimHeld && sight ? Find(hull, "Gun") : nullptr;
			if (gun && PlaceCamera(camera, gun->m_transformWorld, c.gunSightX, c.gunSightY, c.gunSightZ))
				mode = Mode::Gunner;
			else if (PlaceCamera(camera, chassis->m_transformWorld, c.periscopeX, c.periscopeY, c.periscopeZ)) {
				mode = Mode::Periscope;
				HoldArc(pc, c, heading);
			}
		}
		if (mode != Mode::None) s_reload = TankTurret::ReloadFraction(c);
		HideRider(pc, mode != Mode::None);
		if (mode != s_mode)
			Log("sight view: %s, look %.0f deg off the hull heading, chassis %.1f above the hull root",
				mode == Mode::Gunner ? "gunner sight" : mode == Mode::Periscope ? "periscope" : "off", look,
				chassis ? chassis->m_transformWorld.translate.z - ((NiAVObject*)hull)->m_transformWorld.translate.z : 0.0f);
		s_mode = mode;
		return mode;
	}

	void HoldLook(PlayerCharacter* pc, const Config& c, float heading)
	{
		if (s_mode == Mode::Periscope) HoldArc(pc, c, heading);
	}

	Mode Current() { return s_mode; }

	bool HasGunSight(const Config& c) { return c.gunSightX != 0 || c.gunSightY != 0 || c.gunSightZ != 0; }

	void Reset()
	{
		HideRider(PlayerCharacter::GetSingleton(), false);
		s_mode = Mode::None;
		s_reload = 1;
	}

	void Draw(ImDrawList* draw, const ImVec2& display)
	{
		if (s_mode == Mode::None || !draw) return;
		float w = display.x, h = display.y, cover = (w > h ? w : h) * 2;
		float line = h / 720.0f > 1.5f ? h / 720.0f : 1.5f;
		ImU32 shade = MenuDraw::Color(5, 7, 6, 242);
		if (s_mode == Mode::Periscope) {
			//a wide vision block, the thick rounded stroke is the housing around it
			ImVec2 a(w * 0.07f, h * 0.24f), b(w * 0.93f, h * 0.70f);
			float r = h * 0.045f;
			draw->AddRect(ImVec2(a.x - cover / 2, a.y - cover / 2), ImVec2(b.x + cover / 2, b.y + cover / 2),
				shade, r + cover / 2, 0, cover);
			draw->AddRectFilled(a, b, MenuDraw::Color(40, 70, 60, 24), r);
			draw->AddRect(a, b, MenuDraw::Color(150, 162, 152, 80), r, 0, line * 1.5f);
			return;
		}
		ImVec2 c(w * 0.5f, h * 0.5f);
		float radius = h * 0.42f;
		draw->AddCircle(c, radius + cover / 2, shade, 128, cover);
		ImU32 ink = NativeUI::Hud(0.9f);
		float gap = radius * 0.09f, reach = radius * 0.86f;
		draw->AddLine(ImVec2(c.x - reach, c.y), ImVec2(c.x - gap, c.y), ink, line);
		draw->AddLine(ImVec2(c.x + gap, c.y), ImVec2(c.x + reach, c.y), ink, line);
		for (int i = 1; i <= 7; i++) {
			float x = gap + (reach - gap) * i / 7.0f, tick = radius * (i % 2 ? 0.02f : 0.035f);
			draw->AddLine(ImVec2(c.x - x, c.y - tick), ImVec2(c.x - x, c.y + tick), ink, line);
			draw->AddLine(ImVec2(c.x + x, c.y - tick), ImVec2(c.x + x, c.y + tick), ink, line);
		}
		//range ladder under the aim point
		draw->AddLine(ImVec2(c.x, c.y + gap), ImVec2(c.x, c.y + radius * 0.62f), ink, line);
		for (int i = 1; i <= 5; i++) {
			float y = c.y + gap + (radius * 0.62f - gap) * i / 5.0f, tick = radius * (i % 2 ? 0.03f : 0.05f);
			draw->AddLine(ImVec2(c.x - tick, y), ImVec2(c.x + tick, y), ink, line);
		}
		float chevron = radius * 0.035f;
		draw->AddLine(ImVec2(c.x - chevron, c.y + chevron), c, ink, line * 1.3f);
		draw->AddLine(c, ImVec2(c.x + chevron, c.y + chevron), ink, line * 1.3f);
		//the loader's progress runs round the lower rim, full when the gun is ready
		float start = kPi * 0.12f, sweep = kPi * 0.76f * (s_reload < 0 ? 0 : s_reload > 1 ? 1 : s_reload);
		if (sweep > 0.01f) {
			draw->PathArcTo(c, radius * 0.95f, start, start + sweep, 48);
			draw->PathStroke(s_reload >= 1 ? ink : MenuDraw::Color(226, 178, 87, 230), 0, line * 2.5f);
		}
	}
}
