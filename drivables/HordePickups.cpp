#include "HordeBoundary.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "HordePickups.h"
#include "HordePickupPolicy.h"
#include "../audio/CueApi.h"
#include "../dynamics/DynamicsCore.h"
#include "Horde.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Traffic.h"
#include "ThermalView.h"
#include "MenuDraw.h"
#include "NativeUI.h"
#include "GameTextures.h"
#include "Log.h"
#include "../third_party/imgui/imgui.h"
#include <windows.h>
#include <random>

namespace Drivables { void CornerMessage(const char* message); }

namespace Drivables::HordePickups
{
	using namespace HordePickupPolicy;
	static State s_state;
	static unsigned s_vehicle=0, s_epoch=0;
	static bool s_updating=false;
	static float s_retry=0;
	static std::mt19937 s_rng{0x48504B31};
	struct View { Slot slots[Count]; float boost=0; };
	static View s_view;
	static SRWLOCK s_lock=SRWLOCK_INIT;
	static const char* const kNames[Count]={"REPAIR", "SPEED BOOST", "WIPEOUT", "CRYO", "PYRO"};

	static void Publish()
	{
		View view;
		for (unsigned i=0; i<Count; ++i) view.slots[i]=s_state.slots[i];
		view.boost=s_state.boost;
		AcquireSRWLockExclusive(&s_lock);
		s_view=view;
		ReleaseSRWLockExclusive(&s_lock);
	}

	void Reset()
	{
		++s_epoch;
		s_vehicle=0; s_state={}; s_retry=0;
		Publish();
	}
	void Begin(unsigned vehicle)
	{
		Reset();
		s_vehicle=vehicle; s_state=HordePickupPolicy::Begin();
		Publish();
	}
	bool BoostFor(unsigned vehicle) { return vehicle && vehicle==s_vehicle && s_state.boost>0; }
	void TuneBoost(unsigned vehicle, DrivingDynamics::Parameters& parameters, bool engaged)
	{
		if (!engaged || !BoostFor(vehicle)) return;
		constexpr float kTorque=3, kDrag=0.45f, kRevRange=1.35f;
		if (parameters.boostTorque<kTorque) parameters.boostTorque=kTorque;
		//the stock clutch clips boosted torque; the stock limiter caps speed even with less drag.
		float capacity=parameters.engineTorque*parameters.boostTorque*1.25f;
		if (parameters.clutchCapacity<capacity) parameters.clutchCapacity=capacity;
		parameters.engineMaxRPM*=kRevRange;
		parameters.shiftUpLightRPM*=kRevRange;
		parameters.shiftUpFullRPM*=kRevRange;
		parameters.aeroDrag*=kDrag;
	}

	static void Step(float dt)
	{
		if (!s_vehicle || GetPlayerVehicle()!=s_vehicle) return;
		TESForm* form=LookupForm(s_vehicle);
		TESObjectREFR* ref=form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (!ref || ref->IsDeleted()) return;
		Point car{ref->position.x,ref->position.y,ref->position.z+60};
		float heading=ref->rotation.z;
		unsigned epoch=s_epoch;
		unsigned collected=HordePickupPolicy::Step(s_state,dt,car);
		Publish();
		//consume before effects: repair and native actor damage can dispatch/reset the challenge.
		for (unsigned i=0; i<Count; ++i) if (collected & (1u<<i)) {
			if (i==Repair) {
				bool repaired=RepairVehicle(s_vehicle);
				if (epoch!=s_epoch) return;
				if (!repaired) { Log("horde pickup: repair refused"); continue; }
			}
			else if (i==Wipeout) Horde::Wipeout();
			else if (i==Cryo) Horde::Element(HordeElementPolicy::Cryo);
			else if (i==Pyro) Horde::Element(HordeElementPolicy::Pyro);
			if (epoch!=s_epoch) return;
			PlayOneShotVol("Data\\Sound\\fx\\ui\\hacking\\ui_hacking_passgood.wav",0.6f);
			if (epoch!=s_epoch) return;
			Log("horde pickup: collected %s at %.2f",kNames[i],s_state.clock);
			static const char* const messages[Count]={"Horde: buggy repaired.", "Horde: speed boost - 8 seconds!", "Horde: WIPEOUT!",
				"Horde: CRYO - nearby ghouls slowed for 8 seconds!", "Horde: PYRO - nearby ghouls ignited!"};
			CornerMessage(messages[i]);
			if (epoch!=s_epoch) return;
		}
		s_retry-=dt;
		if (s_retry>0) return;
		s_retry=0.5f;
		for (unsigned i=0; i<Count; ++i) {
			if (s_state.slots[i].live || s_state.clock<s_state.slots[i].ready) continue;
			std::uniform_real_distribution<float> angle(-0.75f,0.75f), distance(1400,2300);
			for (unsigned attempt=0; attempt<6; ++attempt) {
				float yaw=heading+angle(s_rng), range=distance(s_rng);
				NiVector3 at{car.x+std::sin(yaw)*range,car.y+std::cos(yaw)*range,car.z};
				if (!HordeBoundary::AllowsSpawn(at.x,at.y,true)) continue;
				if (!Traffic::GroundSnap(at,car.z) || std::fabs(at.z-car.z)>250) continue;
				at.z+=65;
				Point point{at.x,at.y,at.z};
				bool clear=true;
				for (const auto& slot:s_state.slots) if (slot.live && Distance2(slot.at,point)<450*450) clear=false;
				if (!clear) continue;
				Place(s_state,i,point);
				Log("horde pickup: spawned %s at %.0f/%.0f/%.0f",kNames[i],at.x,at.y,at.z);
				Publish();
				return;
			}
			//a refused location gets a retry; later kinds must not starve behind it.
			s_state.slots[i].ready=s_state.clock+2;
			return;
		}
	}

	void Update(float dt, bool playing)
	{
		if (s_updating || !playing || !std::isfinite(dt) || dt<=0) return;
		s_updating=true;
		Step(dt);
		s_updating=false;
	}

	void Draw(ImDrawList* draw, const ImVec2& display)
	{
		if (!draw || !std::isfinite(display.x) || !std::isfinite(display.y) || display.x<=0 || display.y<=0) return;
		View view;
		AcquireSRWLockShared(&s_lock);
		view=s_view;
		ReleaseSRWLockShared(&s_lock);
		MenuDraw::Canvas canvas;
		canvas.scale=display.y/960.0f;
		constexpr ImU32 colors[Count]={IM_COL32(95,255,125,255),IM_COL32(70,200,255,255),IM_COL32(255,170,45,255),
			IM_COL32(195,165,255,255),IM_COL32(255,80,65,255)};
		static const char* const textures[Count]={
			"interface\\drivables\\horde\\repair.dds",
			"interface\\drivables\\horde\\boost.dds",
			"interface\\drivables\\horde\\wipeout.dds",
			"interface\\drivables\\horde\\cryo.dds",
			"interface\\drivables\\horde\\pyro.dds"
		};
		for (unsigned i=0; i<Count; ++i) {
			if (!view.slots[i].live) continue;
			const Point& p=view.slots[i].at;
			NiVector3 at{p.x,p.y,p.z};
			float sx=0,sy=0;
			if (!ThermalView::WorldToScreen(at,&sx,&sy) || !std::isfinite(sx) || !std::isfinite(sy)
				|| sx<0.02f || sx>0.98f || sy<0.06f || sy>0.95f) continue;
			ImVec2 centre{sx*display.x,sy*display.y};
			GameTextures::Texture texture=GameTextures::Get(textures[i]);
			if (texture) {
				float half=32*canvas.scale, shadow=1.5f*canvas.scale;
				ImVec2 lo{centre.x-half,centre.y-half}, hi{centre.x+half,centre.y+half};
				draw->AddImage(texture.id,{lo.x-shadow,lo.y-shadow},{hi.x-shadow,hi.y-shadow},
					{0,0},{1,1},IM_COL32(0,0,0,200));
				draw->AddImage(texture.id,{lo.x+shadow,lo.y+shadow},{hi.x+shadow,hi.y+shadow},
					{0,0},{1,1},IM_COL32(0,0,0,230));
				draw->AddImage(texture.id,lo,hi,{0,0},{1,1},colors[i]);
			}
			NativeUI::Text(draw,canvas,GameFonts::kLarge,centre.x/canvas.scale,centre.y/canvas.scale+36,19,colors[i],kNames[i],NativeUI::Align::Centre);
		}
		if (view.boost>0) {
			char text[64]; sprintf_s(text,"SPEED BOOST  %.1fs",view.boost);
			NativeUI::Text(draw,canvas,GameFonts::kLarge,display.x/canvas.scale/2,132,22,colors[Boost],text,NativeUI::Align::Centre);
		}
	}
}
