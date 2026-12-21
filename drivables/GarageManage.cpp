#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "GarageManage.h"
#include "GarageAccess.h"
#include "InventoryPayment.h"
#include "VehicleProfiles.h"
#include "GarageManagePolicy.h"
#include "VehicleGarage.h"
#include "Log.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::GarageManage {
	using namespace NativeUI;
	using GarageManagePolicy::Choice;

	constexpr UInt32 kCaps = 0xF;
	constexpr float kX = 300, kY = 230, kW = 1000, kH = 440;
	constexpr float kButtonW = 215, kButtonH = 58, kButtonGap = 18;

	static GarageManagePolicy::State s_state;
	static uint32_t s_refID = 0, s_bonus = 0;
	static uint32_t s_fee = 0, s_base = 0, s_balance = 0;
	static float s_feeScale = 1.0f;
	static bool s_freeDelivery = false;
	static char s_name[64] = {};
	static const char* s_sendRefusal = nullptr;
	static const char* s_scrapRefusal = nullptr;

	static bool AnyParked()
	{
		static VehicleGarage::Row rows[VehicleGarage::kCapacity];
		uint32_t count = VehicleGarage::GetOwnedRows(rows, VehicleGarage::kCapacity);
		for (uint32_t i = 0; i < count; ++i)
			if (rows[i].status == VehicleGarage::Status::World && !VehicleGarage::SendRefusal(rows[i].id)) return true;
		return false;
	}

	void Configure(float scale, bool free)
	{
		s_feeScale = scale >= 0.1f && scale <= 10.0f ? scale : 1.0f;
		s_freeDelivery = free;
	}

	static uint32_t ScaleFee(uint32_t fee)
	{
		return s_freeDelivery ? 0 : (uint32_t)std::lround(fee * s_feeScale);
	}

	static uint32_t DeliveryFee(uint32_t base)
	{
		auto* profile = ProfileForForm(base);
		float mass = profile ? profile->mass : 1500;
		uint32_t fee = mass <= 500 ? 250 : mass <= 2000 ? 500
														: 1000;
		return ScaleFee(fee);
	}

	bool OfferDelivery(uint32_t ref, uint32_t base, const char* name, uint32_t approvedFee)
	{
		uint32_t fee = DeliveryFee(base);
		int count = RefItemCount(PlayerCharacter::GetSingleton(), LookupForm(kCaps));
		s_balance = count > 0 ? (uint32_t)count : 0;
		if (approvedFee == fee && s_balance >= fee) return false;
		s_refID = ref;
		s_base = base;
		s_fee = fee;
		strncpy_s(s_name, name ? name : "", _TRUNCATE);
		s_state.Open(s_balance >= fee, false, false);
		s_state.focus = Choice::Cancel;
		return true;
	}

	uint32_t Deliver(uint32_t base, uint32_t ref, uint32_t fee, const char** failure)
	{
		if (!ref) return GarageAccess::Deliver(base, ref, failure);
		auto* form = LookupForm(ref);
		if (!form || !form->GetIsReference() || fee != DeliveryFee(base) || VehicleGarage::Parked(ref)) {
			*failure = "CHECK THE DELIVERY AGAIN";
			return 0;
		}
		VehicleReference car((TESObjectREFR*)form), player(PlayerCharacter::GetSingleton());
		auto* vehicle = car.Get();
		if (!vehicle || vehicle->baseForm->refID != base) {
			*failure = "VEHICLE UNAVAILABLE";
			return 0;
		}
		*failure = VehicleGarage::Refusal(ref);
		if (*failure) return 0;
		InventoryPayment caps{kCaps, (int)fee};
		bool paid = caps.Take(player);
		if (paid && player.Get() && car.Get() && !VehicleGarage::Parked(ref)
			&& GarageAccess::Deliver(base, ref, failure)) return ref;
		caps.Restore(player);
		if (!*failure) *failure = paid ? "DELIVERY CANCELLED" : "NEED MORE CAPS";
		return 0;
	}

	bool Open(uint32_t refID, const char* name)
	{
		s_fee = 0;
		if (!refID) return false;
		s_refID = refID;
		strncpy_s(s_name, name ? name : "", _TRUNCATE);
		s_sendRefusal = VehicleGarage::SendRefusal(refID);
		s_scrapRefusal = VehicleGarage::ScrapRefusal(refID);
		s_bonus = s_scrapRefusal ? 0 : VehicleGarage::ScrapBonus(refID);
		s_state.Open(!s_sendRefusal, !s_scrapRefusal, AnyParked());
		return true;
	}

	bool IsOpen() { return s_state.open; }

	void Close() { s_state = {}; }

	unsigned Focus() { return (unsigned)s_state.focus + (s_state.confirming ? (unsigned)Choice::Count : 0); }

	static void Status(Outcome& outcome, const char* text)
	{
		size_t i = 0;
		for (; text[i] && i + 1 < sizeof(outcome.status); ++i) outcome.status[i] = (char)toupper((unsigned char)text[i]);
		outcome.status[i] = 0;
		if (i && outcome.status[i - 1] == '.') outcome.status[i - 1] = 0;
	}

	static bool Resolve(Choice picked, Outcome& outcome)
	{
		Choice choice = s_state.Choose(picked);
		if (choice == Choice::Count || choice == Choice::Cancel) return false;
		if (s_fee) {
			outcome.delivery = s_refID;
			outcome.base = s_base;
			outcome.fee = s_fee;
			return true;
		}
		const char* failure = nullptr;
		char text[96] = "Nothing changed";
		if (choice == Choice::SendAll) {
			uint32_t sent = VehicleGarage::SendAllToGarage();
			if (sent) sprintf_s(text, "%u %s sent to the garage", sent, sent == 1 ? "ride" : "rides");
			else strcpy_s(text, "No parked rides could be sent");
			outcome.changed = sent != 0;
		} else if (choice == Choice::Send) {
			outcome.changed = VehicleGarage::SendToGarage(s_refID, failure);
			if (outcome.changed) sprintf_s(text, "%.60s sent to the garage", s_name);
		} else {
			uint32_t bonus = VehicleGarage::ScrapBonus(s_refID);
			if (bonus != s_bonus) failure = "Scrap value changed. Check the vehicle again.";
			else outcome.changed = VehicleGarage::Scrap(s_refID, failure, bonus != 0);
			if (outcome.changed && bonus) {
				sprintf_s(text, "%.48s scrapped for %u caps", s_name, bonus);
			} else if (outcome.changed) sprintf_s(text, "%.60s scrapped", s_name);
		}
		Status(outcome, failure ? failure : text);
		Log("garage manage: %08X choice %u %s", s_refID, (unsigned)choice, outcome.status);
		return true;
	}

	bool Input(int horizontal, bool accept, bool back, Outcome& outcome)
	{
		if (back) {
			s_state.Back();
			return false;
		}
		s_state.Move(horizontal);
		return accept && Resolve(s_state.focus, outcome);
	}

	static void DrawShortfall(ImDrawList* draw, const Canvas& canvas)
	{
		constexpr float centre = kX + kW * 0.5f, width = kW - 80;
		char line[128];
		TextFit(draw, canvas, GameFonts::kGlowFutura, centre, kY + 28, 52, width, Hud(1), "NOT ENOUGH CAPS", Align::Centre);
		TextFit(draw, canvas, GameFonts::kLarge, centre, kY + 98, 28, width, Hud(0.85f), s_name, Align::Centre);
		Rule(draw, canvas, kX + 40, kY + 150, width);
		sprintf_s(line, "Delivery costs %u caps. You have %u.", s_fee, s_balance);
		TextFit(draw, canvas, GameFonts::kLarge, centre, kY + 174, 29, width, Hud(0.95f), line, Align::Centre);
		uint32_t shortfall = s_fee - s_balance;
		sprintf_s(line, "YOU NEED %u MORE %s", shortfall, shortfall == 1 ? "CAP" : "CAPS");
		TextFit(draw, canvas, GameFonts::kGlowLarge, centre, kY + 222, 39, width, Hud(1), line, Align::Centre);
		if (Button(draw, canvas, centre - kButtonW * 0.5f, kY + kH - 130, kButtonW, kButtonH, "BACK", true, true))
			s_state.Back();
		TextFit(draw, canvas, GameFonts::kLarge, centre, kY + kH - 50, 18, width, Hud(0.65f),
			PadGlyphs() ? "Press A or B to go back." : "Click Back or press Enter or Esc.", Align::Centre);
	}

	bool Draw(ImDrawList* draw, const Canvas& canvas, const ImVec2& display, Outcome& outcome)
	{
		if (!s_state.open) return false;
		SetLive(true);
		Backdrop(draw, display, 0.6f);
		Panel(draw, canvas, kX, kY, kW, kH);
		if (s_fee && s_balance < s_fee) {
			DrawShortfall(draw, canvas);
			return false;
		}
		char title[96], body[512];
		if (s_fee) {
			sprintf_s(title, "DELIVER %.60s?", s_name);
			sprintf_s(body, "Delivery costs %u caps. Storage is free. You only pay if the vehicle arrives.", s_fee);
		} else if (s_state.confirming) {
			sprintf_s(title, "SCRAP %.60s?", s_name);
			strcpy_s(body, "Scrap permanently deletes the car and its boot contents, including bodies and captives. Quest and essential captives are freed where the car last stood.");
			if (s_bonus) sprintf_s(body + strlen(body), sizeof(body) - strlen(body), "\n\nFitted parts return %u caps.", s_bonus);
		} else {
			sprintf_s(title, "%.80s", s_name);
			char delivery[64];
			if (s_freeDelivery) strcpy_s(delivery, "Storage and delivery are free.");
			else sprintf_s(delivery, "Storage is free. Delivery costs %u to %u caps.", ScaleFee(250), ScaleFee(1000));
			sprintf_s(body, "%s The boot goes with the car. Quest and essential captives can escape.%s%s\n\n"
							"Scrap frees quest and essential captives and deletes everything else.%s%s\n\n"
							"Send all stores your parked rides. Rides in use stay where they are.",
				delivery, s_sendRefusal ? " " : "", s_sendRefusal ? s_sendRefusal : "", s_scrapRefusal ? " " : "", s_scrapRefusal ? s_scrapRefusal : "");
		}
		for (char* c = title; *c; ++c) *c = (char)toupper((unsigned char)*c);
		TextFit(draw, canvas, GameFonts::kGlowFutura, kX + 34, kY + 18, 44, kW - 68, Hud(1), title);
		TextWrapped(draw, canvas, GameFonts::kLarge, kX + 36, kY + 84, 22, 29, kW - 72, Hud(0.85f), body);
		const char* labels[(unsigned)Choice::Count] = {s_fee ? "PAY & DELIVER" : "SEND TO GARAGE", "SCRAP", "SEND ALL", "CANCEL"};
		Choice clicked = Choice::Count;
		float x = kX + 34;
		for (unsigned i = 0; i < (unsigned)Choice::Count; i++) {
			Choice choice = (Choice)i;
			if (!s_state.Shown(choice) || (s_fee && !s_state.Usable(choice))) continue;
			if (Button(draw, canvas, x, kY + kH - 130, kButtonW, kButtonH, labels[i], s_state.Usable(choice), s_state.focus == choice))
				clicked = choice;
			x += kButtonW + kButtonGap;
		}
		TextFit(draw, canvas, GameFonts::kLarge, kX + 34, kY + kH - 50, 18, kW - 68, Hud(0.5f),
			PadGlyphs() ? "Stick or D-pad to choose, A to confirm, B goes back." : "Mouse or arrows to choose, Enter to confirm, Esc goes back.");
		return clicked != Choice::Count && Resolve(clicked, outcome);
	}
}
