#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "JourneyPackages.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "Log.h"

namespace Drivables::JourneyPackages
{
	//addscriptpackage marks this through 0x674e00, independently of the form being created
	constexpr unsigned kScriptAssignedPackage = 0x4000;
	struct State
	{
		unsigned rider = 0, base = 0, world = 0, target = 0, radius = 0;
		Actor* identity = nullptr;
		PackageInfo lease = {};
		Kind kind = Kind::Hold;
		Pool pool = Pool::Journey;
		unsigned busyLogged = 0;
		bool run = false;
	};
	//one lease per journey rider in each pool
	constexpr unsigned kMaxLeases = 8, kPools = 3;
	static State s_states[kPools][kMaxLeases];
	static unsigned s_generation = 0, s_depth = 0;
	static State (&States(Pool pool)) [kMaxLeases] {
		return s_states[pool == Pool::Hold ? 1 : pool == Pool::Walk ? 2
																	: 0];
	}
	//a rider keeps its slot between leases so busy orders are logged once
	static State* Find(unsigned rider, Pool pool)
	{
		for (State& state : States(pool))
			if (state.rider == rider) return &state;
		return nullptr;
	}
	static State* Slot(unsigned rider, Pool pool)
	{
		State* state = Find(rider, pool);
		return state && state->lease.package ? state : nullptr;
	}
	static State* Claim(unsigned rider, Pool pool)
	{
		if (State* state = Find(rider, pool)) return state;
		for (State& state : States(pool))
			if (!state.rider) return &state;
		for (State& state : States(pool))
			if (!state.lease.package) return &state;
		return nullptr;
	}

	static Actor* Resolve(const State& state)
	{
		if (!state.rider || (state.pool != Pool::Hold && state.world != SpawnedActorWorld())) return nullptr;
		TESForm* form = LookupForm(state.rider);
		if (!form || form != state.identity || !form->IsActor()) return nullptr;
		Actor* actor = static_cast<Actor*>(form);
		return actor->baseForm && actor->baseForm->refID == state.base ? actor : nullptr;
	}
	static TESObjectREFR* Target(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = static_cast<TESObjectREFR*>(form);
		return ref->IsDeleted() || ref->GetDisabled() ? nullptr : ref;
	}
	static TESPackage* ScriptOrder(Actor* actor)
	{
		if (!actor || !actor->baseProcess) return nullptr;
		TESPackage* package = actor->baseProcess->GetStablePackage();
		if (package && (package->packageFlags & kScriptAssignedPackage)) return package;
		package = actor->baseProcess->GetInterruptPackage();
		return package && (package->packageFlags & kScriptAssignedPackage) ? package : nullptr;
	}
	static void Release(PackageInfo& lease)
	{
		//packageinfo::clear destroys its own sandbox data as well as releasing the package
		ThisCall(0x8C5EF0, &lease);
	}
	static void Detach(const State& state, TESPackage* package)
	{
		Actor* actor = Resolve(state);
		if (actor && actor->baseProcess && package
			&& actor->baseProcess->GetStablePackage() == package)
			actor->baseProcess->StopStablePackage();
	}
	static void EndSlot(State& slot)
	{
		State old = slot;
		slot = {};
		slot.rider = old.rider;
		slot.pool = old.pool;
		slot.busyLogged = old.busyLogged;
		++s_generation;
		Detach(old, old.lease.package);
		Release(old.lease);
	}
	//ending also invalidates an installation in flight, so each form moves the generation
	void End(unsigned rider, Pool pool)
	{
		if (State* slot = Find(rider, pool)) EndSlot(*slot);
		else ++s_generation;
	}
	void EndFor(unsigned target)
	{
		if (!target) return;
		for (auto& pool : s_states)
			for (State& state : pool)
				if (state.lease.package && state.target == target) EndSlot(state);
	}
	void End(Pool pool)
	{
		++s_generation;
		for (State& state : States(pool))
			if (state.lease.package) EndSlot(state);
	}
	void Reset(Pool pool)
	{
		//world teardown releases the plugin leases without touching an actor's old process
		for (State& state : States(pool)) {
			PackageInfo old = state.lease;
			state = {};
			Release(old);
		}
		++s_generation;
	}
	bool ScriptOrdered(unsigned rider)
	{
		TESForm* form = rider ? LookupForm(rider) : nullptr;
		Actor* actor = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		return actor && !actor->IsDeleted() && ScriptOrder(actor) != nullptr;
	}
	bool Owns(unsigned rider, Pool pool)
	{
		State* slot = Slot(rider, pool);
		if (!slot) return false;
		Actor* actor = Resolve(*slot);
		return actor && actor->baseProcess && !ScriptOrder(actor)
			&& actor->baseProcess->GetStablePackage() == slot->lease.package;
	}
	Result Set(unsigned rider, unsigned base, Kind kind, unsigned target, unsigned radius, Pool pool, bool run)
	{
		if (s_depth) return Result::Interrupted;
		struct Guard { Guard() { ++s_depth; } ~Guard() { --s_depth; } } guard;
		if (kind > Kind::Hold || !rider || !base || radius > 1000) return Result::Unavailable;
		TESForm* form = LookupForm(rider);
		Actor* actor = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		if (!actor || !actor->baseForm || actor->baseForm->refID != base
			|| actor->IsDeleted() || actor->GetDisabled() || actor->GetDead() || !actor->baseProcess)
			return Result::Unavailable;
		if (TESPackage* assigned = ScriptOrder(actor)) {
			Log("journey package: script order rider %08X package %08X type %u flags %08X",
				rider, assigned->refID, unsigned(assigned->type), assigned->packageFlags);
			return Result::Foreign;
		}
		if (kind != Kind::Hold && !Target(target)) return Result::Unavailable;
		State* slot = Claim(rider, pool);
		if (!slot) return Result::Unavailable;
		slot->rider = rider;
		slot->pool = pool;
		bool held = slot->lease.package != nullptr;
		if (held) {
			if (Owns(rider, pool)) {
				if (slot->kind == kind && slot->target == target && slot->radius == radius && slot->run == run)
					return Result::Installed;
			} else {
				//the engine replaced the lease with an order of its own, keep the stage and wait for it
				TESPackage* active = actor->baseProcess->GetStablePackage();
				unsigned id = active ? active->refID : 0;
				if (id != slot->busyLogged)
					Log("journey package: lease replaced rider %08X kind %u current %08X type %u flags %08X",
						rider, unsigned(slot->kind), id, active ? unsigned(active->type) : 255, active ? active->packageFlags : 0);
				EndSlot(*slot);
				slot->busyLogged = id;
				return Result::Busy;
			}
		}
		State wanted;
		wanted.rider = rider; wanted.base = base; wanted.identity = actor;
		wanted.world = SpawnedActorWorld();
		wanted.kind = kind;
		wanted.pool = pool;
		wanted.target = target; wanted.radius = radius;
		wanted.run = run;
		TESPackage* previous = held ? nullptr : actor->baseProcess->GetStablePackage();
		if (previous && previous->IsCreated()) {
			//spectating, chatter, warnings and blocked movement all arrive this way and end by themselves
			if (previous->refID != slot->busyLogged)
				Log("journey package: engine order %08X type %u flags %08X on rider %08X, waiting",
					previous->refID, unsigned(previous->type), previous->packageFlags, rider);
			slot->busyLogged = previous->refID;
			return Result::Busy;
		}
		unsigned generation = s_generation + 1;
		if (held) EndSlot(*slot); else ++s_generation;
		slot->busyLogged = 0;
		auto current = [&]() { return generation == s_generation && Resolve(wanted); };
		if (!current()) return Result::Interrupted;
		actor = Resolve(wanted);
		TESObjectREFR* destination = kind == Kind::Hold ? nullptr : Target(target);
		if (!actor || !actor->baseProcess || (kind != Kind::Hold && !destination)) return Result::Unavailable;
		if (ScriptOrder(actor)) return Result::Foreign;
		if (actor->baseProcess->GetStablePackage() != previous) return Result::Busy;
		//travel to an actor (the parked bicycle) completes at its bound and is dropped at once;
		//a follow stays on an actor target, as the native traveller follow proves
		bool follow = kind == Kind::Travel && destination && destination->IsActor();
		unsigned type = follow ? TESPackage::kPackageType_Follow : kind == Kind::Travel ? TESPackage::kPackageType_Travel
			: kind == Kind::Activity ? TESPackage::kPackageType_Sandbox : TESPackage::kPackageType_DoNothing;
		//0x670b90 is the cdecl native factory; it also creates travel/sandbox location data
		TESPackage* package = CdeclCall<TESPackage*>(0x670B90, type);
		if (!package) return Result::Unavailable;
		ThisCall(0x674D70, package, true);
		PackageInfo pin = {};
		//set acquires a reference and allocates separate sandbox state for this lease; ret 8
		ThisCall(0x8C6080, &pin, package, nullptr);
		if ((destination && !(follow ? package->target != nullptr : package->location != nullptr))
			|| (kind == Kind::Activity && !pin.actorPkgData)) {
			Release(pin);
			return Result::Unavailable;
		}
		ThisCall(0x826B90, package, true);
		if (run) package->packageFlags |= kPackageFlag_AlwaysRun;
		if (follow) {
			//native createfollownoescort (0x8f7070) uses these target setters
			ThisCall(0x6800B0, package->target, TESPackage::kTargetType_Refr);
			ThisCall(0x680110, package->target, destination);
			ThisCall(0x403550, package->target, radius);
		}
		else if (destination) {
			ThisCall(0x67F3C0, package->location, destination);
			ThisCall(0x67F1F0, package->location, radius);
		}
		//native donothing caller 0x8a8060 initializes the procedure array before installation
		ThisCall(0x6777B0, package, nullptr);
		*slot = wanted;
		actor->PutCreatedPackage(package, false, true);
		actor = current() ? Resolve(wanted) : nullptr;
		if (!actor || !actor->baseProcess || actor->baseProcess->GetStablePackage() != package || ScriptOrder(actor)
			|| (kind == Kind::Activity && !actor->baseProcess->currentPackage.actorPkgData)) {
			Log("journey package: installation deferred/replaced rider %08X kind %u actor %u process %u current %u generation %u",
				rider, unsigned(kind), unsigned(actor != nullptr), unsigned(actor && actor->baseProcess),
				unsigned(actor && actor->baseProcess && actor->baseProcess->GetStablePackage() == package), unsigned(generation == s_generation));
			Detach(wanted, package);
			Release(pin);
			if (generation != s_generation) return Result::Interrupted;
			*slot = {};
			slot->rider = rider;
			slot->pool = pool;
			return actor && ScriptOrder(actor) ? Result::Foreign : Result::Busy;
		}
		slot->lease = pin;
		pin = {};
		return Result::Installed;
	}
}
