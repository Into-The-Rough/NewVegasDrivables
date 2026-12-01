#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/TrafficOwnership.h"
#include "drivables/NativeOwnership.h"
#include "drivables/SceneApi.h"
#include "drivables/VehicleAccess.h"
#include "drivables/RideClaims.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdint>
#include <vector>

namespace Drivables::TrafficOwnership
{
	constexpr UInt32 kCreatedModIndex = 0xFF;
	constexpr float kAuditInterval = 1.0f;

	//base is compared by identity only, a generated base may be freed with its rider
	struct Claim {
		UInt32 ride = 0, rider = 0;
		uintptr_t identity = 0;
		TESForm* base = nullptr;
		UInt32 baseID = 0;
		float disabled = 0;
		bool keptLogged = false;
	};

	static std::vector<Claim> s_claims;
	static float s_grace = 10.0f;
	static float s_tick = 0;

	void Configure(float graceSeconds)
	{
		s_grace = std::isfinite(graceSeconds) && graceSeconds >= 0 ? graceSeconds : 10.0f;
	}

	static TESObjectREFR* ResolveRide(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		TESObjectREFR* ride = (TESObjectREFR*)form;
		return ride->IsDeleted() ? nullptr : ride;
	}

	static Claim* Find(UInt32 rideID)
	{
		for (Claim& c : s_claims)
			if (c.ride == rideID) return &c;
		return nullptr;
	}

	static void Forget(UInt32 rideID)
	{
		for (size_t i = 0; i < s_claims.size(); i++)
			if (s_claims[i].ride == rideID) {
				s_claims.erase(s_claims.begin() + i);
				return;
			}
	}

	static void Remember(TESObjectREFR* ride, Actor* rider)
	{
		Claim* c = Find(ride->refID);
		if (!c) {
			s_claims.push_back(Claim());
			c = &s_claims.back();
		}
		*c = Claim();
		c->ride = ride->refID;
		c->rider = rider->refID;
		c->identity = (uintptr_t)rider;
		c->base = rider->baseForm;
		c->baseID = rider->baseForm->refID;
	}

	void Assign(TESObjectREFR* ride, Actor* rider)
	{
		if (!ride || !rider || !rider->baseForm || ride->GetOwner()) return;
		UInt32 rideID = ride->refID, riderID = rider->refID;
		UInt32 owner = rider->baseForm->refID;
		NativeOwnership::Set(ride, rider->baseForm);
		Remember(ride, rider);
		Log("traffic owner: %08X owned by rider %08X base %08X (%s)", rideID, riderID,
			owner, owner >> 24 == kCreatedModIndex ? "created" : "authored");
	}

	void Track(UInt32 rideID, UInt32 riderID)
	{
		if (!rideID || !riderID || Find(rideID)) return;
		Claim c;
		c.ride = rideID;
		c.rider = riderID;
		s_claims.push_back(c);
	}

	//an approved theft counts before the mount records it, only a generated base gone for good lifts it
	static bool Lift(TESObjectREFR* ride, const Claim& c, bool forGood, const char* why, bool& keptLogged)
	{
		bool created = c.baseID >> 24 == kCreatedModIndex;
		bool theft = VehicleAccess::StolenFrom(c.ride) == c.baseID || RideClaims::PlayerClaims(c.ride);
		if (theft && !(forGood && created)) {
			if (!keptLogged) Log("traffic owner: %08X stolen from rider %08X, owner kept", c.ride, c.rider);
			keptLogged = true;
			return false;
		}
		NativeOwnership::Set(ride, nullptr);
		if (why) Log("traffic owner: %08X released, rider %08X %s", c.ride, c.rider, why);
		else Log("traffic owner: %08X released by rider %08X", c.ride, c.rider);
		return true;
	}

	bool Release(UInt32 rideID, TESObjectREFR* rider, bool riderDeleting)
	{
		TESObjectREFR* ride = ResolveRide(rideID);
		if (!ride || !rider || !rider->baseForm) return false;
		//pointer identity only, the ride may still name a freed generated base
		if (ride->GetOwner() != rider->baseForm) return false;
		Claim c;
		c.ride = rideID;
		c.rider = rider->refID;
		c.base = rider->baseForm;
		c.baseID = rider->baseForm->refID;
		bool logged = false;
		if (!Lift(ride, c, riderDeleting, nullptr, logged)) return false;
		Forget(rideID);
		return true;
	}

	//a claim restored from a save learns its rider's identity once the rider resolves
	static bool Adopt(Claim& c, TESObjectREFR* ride)
	{
		TESForm* form = LookupForm(c.rider);
		if (!form || !form->IsActor()) return false;
		Actor* rider = (Actor*)form;
		if (rider->IsDeleted() || !rider->baseForm || ride->GetOwner() != rider->baseForm) return false;
		c.identity = (uintptr_t)rider;
		c.base = rider->baseForm;
		c.baseID = rider->baseForm->refID;
		return true;
	}

	//dead, deleted or no longer resolving is gone at once, disabled only after the grace
	static const char* Gone(Claim& c, float step, bool& forGood)
	{
		forGood = false;
		TESForm* form = LookupForm(c.rider);
		if (!form || (uintptr_t)form != c.identity || !form->IsActor()) {
			forGood = true;
			return "lost";
		}
		Actor* rider = (Actor*)form;
		if (rider->IsDeleted()) {
			forGood = true;
			return "deleted";
		}
		if (rider->GetDead()) return "dead";
		if (!rider->GetDisabled()) {
			c.disabled = 0;
			return nullptr;
		}
		c.disabled += step;
		return c.disabled >= s_grace ? "disabled" : nullptr;
	}

	void Audit(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		s_tick += dt;
		if (s_tick < kAuditInterval) return;
		float step = s_tick;
		s_tick = 0;
		for (size_t i = 0; i < s_claims.size();) {
			Claim& c = s_claims[i];
			TESObjectREFR* ride = ResolveRide(c.ride);
			bool drop = !ride || (!c.base && !Adopt(c, ride)) || ride->GetOwner() != c.base;
			if (!drop) {
				bool forGood = false;
				const char* why = Gone(c, step, forGood);
				drop = why && Lift(ride, c, forGood, why, c.keptLogged);
			}
			if (drop) s_claims.erase(s_claims.begin() + i);
			else i++;
		}
	}

	void Clear()
	{
		s_claims.clear();
		s_tick = 0;
	}
}
