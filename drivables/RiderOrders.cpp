#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "RiderOrders.h"
#include "SceneApi.h"
#include "Log.h"
#include <cstdlib>
#include <string>

namespace Drivables::RiderOrders {
	static std::string s_spec;
	static UInt32 s_orders = 0;
	static bool s_resolved = false;

	static bool ActorBase(const TESForm* form)
	{
		return form && (form->typeID == kFormType_TESNPC || form->typeID == kFormType_TESCreature);
	}

	void ReadSettings(const char* path)
	{
		char buffer[128];
		GetPrivateProfileStringA("Census", "sOrders", "DrvTrafficWastelander", buffer, sizeof buffer, path);
		s_spec = buffer;
		s_orders = 0;
		s_resolved = false;
	}

	//editor ids resolve lazily, the runtime map is only complete once data has loaded
	TESForm* Orders()
	{
		if (!s_resolved) {
			s_resolved = true;
			TESForm* form = nullptr;
			if (!s_spec.empty()) {
				char* end = nullptr;
				UInt32 formID = strtoul(s_spec.c_str(), &end, 16);
				if (end && !*end && formID > 0xFF) form = LookupForm(formID);
				//0x483A00 = console editor-id lookup
				if (!form) form = ((TESForm * (__cdecl*)(const char*))0x483A00)(s_spec.c_str());
			}
			s_orders = ActorBase(form) ? form->refID : 0;
			Log("rider orders: census riders run %s%s", s_spec.empty() ? "their own packages" : s_spec.c_str(),
				!s_spec.empty() && !s_orders ? ", not found or not an npc base, their own packages stay" : "");
		}
		return s_orders ? LookupForm(s_orders) : nullptr;
	}

	bool Take(Actor* rider, TESForm* orders)
	{
		TESForm* base = rider ? rider->baseForm : nullptr;
		if (!ActorBase(base) || !ActorBase(orders) || base == orders) return false;
		//a placed base without a leveled template is the shared record, every placement of it would change
		if (!base->IsCreated()) {
			Log("rider orders: %08X rides the shared base %08X, its own packages stay", rider->refID, base->refID);
			return false;
		}
		//0x47F2D0 = TESAIForm package list copy, thiscall(dest, source), clears dest then appends each package
		ThisCall(0x47F2D0, &static_cast<TESActorBase*>(base)->ai, &static_cast<TESActorBase*>(orders)->ai);
		//0x8A6CE0 = Actor::EvaluatePackage, (0, 0) only flags a re-evaluation, as the console command does
		ThisCall(0x8A6CE0, rider, false, false);
		Log("rider orders: %08X base %08X runs the packages of %08X", rider->refID, base->refID, orders->refID);
		return true;
	}
}
