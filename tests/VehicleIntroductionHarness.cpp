#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
using UInt32 = unsigned;

struct Point { float x = 0, y = 0, z = 0; };

struct TESForm {
	UInt32 refID = 0;
	bool reference = false;

	bool GetIsReference() { return reference; }
};

struct TESObjectCELL : TESForm {};

struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	TESObjectCELL* parentCell = nullptr;
	Point position;
	bool deleted = false, disabled = false, node = true;

	bool IsDeleted() { return deleted; }

	void* GetRefNiNode() { return node ? this : nullptr; }
};

struct PlayerCharacter : TESObjectREFR { static PlayerCharacter* GetSingleton(); } player;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }

#include "drivables/VehicleIntroduction.h"

namespace Drivables {
	struct Config {
		bool livingMount = false;
		unsigned identity = 0;
	} config, replacementConfig;

	std::map<UInt32, TESForm*> forms;
	UInt32 world = 1, lookups = 0, occupied = 0, loan = 0;
	bool riding = false, racing = false, playerDead = false;
	Config* currentConfig = &config;
	UInt32 inspectCalls = 0, boardCalls = 0, lastVehicle = 0, lastProfile = 0;
	std::function<void()> resumeCallback;

	UInt32 SpawnedActorWorld() { return world; }

	TESForm* LookupForm(UInt32 id)
	{
		++lookups;
		auto found = forms.find(id);
		return found == forms.end() ? nullptr : found->second;
	}

	bool VehicleBusy(UInt32 id) { return occupied == id; }

	namespace Racing {
		bool IsLoanVehicle(unsigned id) { return id == loan; }

		bool Active() { return racing; }
	}

	namespace VehicleInteractionAccess {
		bool PlayerRideBlocksPrompt() { return riding; }
	}

	namespace ConfigMenu {
		bool open = false;

		bool IsOpen() { return open; }
	}

	TESObjectREFR* ResolveVehicleServiceRef(UInt32 id, Config*& profile)
	{
		profile = nullptr;
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference() || playerDead) return nullptr;
		auto* ref = static_cast<TESObjectREFR*>(form);
		if (ref->disabled || ref->deleted || !ref->parentCell || occupied == id) return nullptr;
		profile = currentConfig;
		return profile ? ref : nullptr;
	}

	/*service_context*/
	bool OpenVehicleServiceOverview(TESObjectREFR* vehicle, const Config& profile)
	{
		++inspectCalls;
		lastVehicle = vehicle->refID;
		lastProfile = profile.identity;
		if (resumeCallback) resumeCallback();
		return true;
	}

	void ServiceBeginMount(TESObjectREFR* vehicle)
	{
		++boardCalls;
		lastVehicle = vehicle->refID;
		if (resumeCallback) resumeCallback();
	}

	namespace Hints {
		bool answered = false, requested = false, enabled = false;
		UInt32 requests = 0, cancellations = 0;
		std::function<void()> requestCallback;

		bool RequestVehicleChoice()
		{
			++requests;
			if (answered) return false;
			requested = true;
			if (requestCallback) requestCallback();
			return true;
		}

		bool VehicleChoiceWaiting() { return requested; }

		bool ChoiceAnswered() { return answered; }

		void CancelVehicleChoice()
		{
			requested = false;
			++cancellations;
		}

		void Choose(bool show)
		{
			enabled = show;
			answered = true;
			requested = false;
		}
	}
}

#define VEHICLE_INTRODUCTION_TEST
#include "drivables/VehicleIntroduction.cpp"
using namespace Drivables;
using VehicleIntroduction::Action;
TESForm base, otherBase;
TESObjectCELL firstCell, secondCell;
TESObjectREFR car, otherCar;

void Reset()
{
	Hints::requestCallback = resumeCallback = {};
	VehicleIntroduction::Cancel();
	Hints::answered = Hints::requested = Hints::enabled = false;
	Hints::requests = Hints::cancellations = 0;
	ConfigMenu::open = false;
	world = 1;
	lookups = occupied = loan = inspectCalls = boardCalls = lastVehicle = lastProfile = 0;
	riding = racing = playerDead = false;
	config = {};
	config.identity = 1;
	replacementConfig = {};
	replacementConfig.identity = 2;
	currentConfig = &config;
	firstCell.refID = 40;
	secondCell.refID = 41;
	base.refID = 20;
	otherBase.refID = 21;
	player = {};
	player.refID = 0x14;
	player.parentCell = &firstCell;
	car = {};
	car.refID = 30;
	car.reference = true;
	car.baseForm = &base;
	car.parentCell = &firstCell;
	otherCar = car;
	otherCar.refID = 31;
	forms.clear();
	forms[car.refID] = &car;
	forms[otherCar.refID] = &otherCar;
}

unsigned Actions() { return inspectCalls + boardCalls; }

int main()
{
	for (Action action : {Action::Inspect, Action::Board}) {
		for (bool show : {false, true}) {
			Reset();
			assert(VehicleIntroduction::Defer(&car, action));
			assert(Hints::requested && !Actions());
			VehicleIntroduction::Update();
			assert(!Actions());
			Hints::Choose(show);
			ConfigMenu::open = true;
			VehicleIntroduction::Update();
			assert(!Actions());
			ConfigMenu::open = false;
			currentConfig = &replacementConfig;
			VehicleIntroduction::Update();
			assert(Actions() == 1 && lastVehicle == car.refID && Hints::enabled == show);
			assert(action == Action::Inspect ? inspectCalls == 1 && lastProfile == 2 : boardCalls == 1);
			VehicleIntroduction::Update();
			assert(Actions() == 1);
			assert(!VehicleIntroduction::Defer(&car, action));
			VehicleIntroduction::Update();
			assert(Actions() == 1);
		}
		Reset();
		assert(VehicleIntroduction::Defer(&car, action));
		Hints::CancelVehicleChoice();
		VehicleIntroduction::Update();
		assert(!Actions() && !Hints::answered && !Hints::requested);
		Hints::Choose(true);
		VehicleIntroduction::Update();
		assert(!Actions());
	}
	for (unsigned cause = 0; cause < 18; ++cause) {
		Reset();
		assert(VehicleIntroduction::Defer(&car, Action::Board));
		switch (cause) {
			case 0: ++world; break;
			case 1: forms.erase(car.refID); break;
			case 2: car.reference = false; break;
			case 3: car.deleted = true; break;
			case 4: car.disabled = true; break;
			case 5: car.baseForm = &otherBase; break;
			case 6: car.parentCell = &secondCell; break;
			case 7: player.parentCell = &secondCell; break;
			case 8: player.position.x = 513; break;
			case 9: racing = true; break;
			case 10: occupied = car.refID; break;
			case 11: riding = true; break;
			case 12: currentConfig = nullptr; break;
			case 13: config.livingMount = true; break;
			case 14: car.node = false; break;
			case 15: playerDead = true; break;
			case 16: player.refID = 999; break;
			case 17: loan = car.refID; break;
		}
		VehicleIntroduction::Update();
		assert(!Actions() && !Hints::requested);
		Hints::Choose(true);
		VehicleIntroduction::Update();
		assert(!Actions());
	}
	Reset();
	assert(VehicleIntroduction::Defer(&car, Action::Board));
	player.position.x = std::numeric_limits<float>::quiet_NaN();
	VehicleIntroduction::Update();
	assert(!Hints::requested && !Actions());
	Reset();
	assert(VehicleIntroduction::Defer(&car, Action::Board));
	player.position.x = 512;
	Hints::Choose(false);
	VehicleIntroduction::Update();
	assert(boardCalls == 1);
	Reset();
	assert(VehicleIntroduction::Defer(&car, Action::Inspect));
	assert(VehicleIntroduction::Defer(&otherCar, Action::Board));
	assert(Hints::requests == 1);
	Hints::Choose(true);
	VehicleIntroduction::Update();
	assert(inspectCalls == 1 && !boardCalls && lastVehicle == car.refID);
	Reset();
	Hints::requestCallback = [] {
		assert(VehicleIntroduction::Defer(&otherCar, Action::Board));
		VehicleIntroduction::Update();
	};
	assert(VehicleIntroduction::Defer(&car, Action::Inspect));
	assert(Hints::requests == 1 && !Actions());
	Hints::Choose(false);
	resumeCallback = [] {
		VehicleIntroduction::Update();
		assert(!VehicleIntroduction::Defer(&car, Action::Inspect));
	};
	VehicleIntroduction::Update();
	assert(inspectCalls == 1);
	Reset();
	Hints::requestCallback = [] {
		VehicleIntroduction::Cancel();
		assert(VehicleIntroduction::Defer(&otherCar, Action::Board));
	};
	assert(VehicleIntroduction::Defer(&car, Action::Inspect));
	assert(!Hints::requested);
	Hints::Choose(true);
	VehicleIntroduction::Update();
	assert(!Actions());
	Reset();
	for (unsigned frame = 0; frame < 100; ++frame) VehicleIntroduction::Update();
	assert(!lookups && !Hints::requests && !Hints::answered);
	auto spawned = std::make_unique<TESObjectREFR>(car);
	spawned->refID = 88;
	forms[88] = spawned.get();
	VehicleIntroduction::Update();
	assert(!Hints::requests && !Hints::answered);
	assert(VehicleIntroduction::Defer(spawned.get(), Action::Inspect));
	forms.erase(88);
	spawned.reset();
	Hints::Choose(true);
	VehicleIntroduction::Update();
	assert(!Actions());
	Reset();
	assert(VehicleIntroduction::Defer(&car, Action::Inspect));
	VehicleIntroduction::Cancel();
	++world;
	Hints::Choose(false);
	VehicleIntroduction::Update();
	assert(!Actions());
	assert(!VehicleIntroduction::Defer(nullptr, Action::Inspect));
	assert(!VehicleIntroduction::Defer(&car, static_cast<Action>(255)));
	puts("PASS vehicle introduction yes/no resume, cancellation, stale contexts, shared service range, reentry and idle/spawn isolation");
}
