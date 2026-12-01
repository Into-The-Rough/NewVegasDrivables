"""Exercise production traffic ownership release and the horse retention predicate over the
real horse ownership ledger: a ride is owned by its rider's base only while the rider lives,
the audit lifts it from dead, deleted and lost riders at once and from disabled ones after the
grace, a horse the player has is retained, and a horse stolen from a rider is refused to that rider."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
ownership = (root / 'drivables/TrafficOwnership.cpp').read_text()
access = (root / 'drivables/VehicleAccess.cpp').read_text()
horses = (root / 'drivables/HorseOwnership.cpp').read_text()
strip = lambda text: '\n'.join(line for line in text.splitlines() if not line.startswith('#include'))


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "drivables/HorseOwnershipPolicy.h"
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct TESForm { UInt32 refID = 0; bool reference = false, actor = false; bool GetIsReference() { return reference; } bool IsActor() { return actor; } };
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr; TESForm* owner = nullptr; bool deleted = false, disabled = false;
	bool IsDeleted() { return deleted; } bool GetDisabled() { return disabled; }
	TESForm* GetOwner() { return owner; }
	bool IsOwnedByActor(TESObjectREFR* who, bool) { return who && owner == who->baseForm; }
};
struct Actor : TESObjectREFR { bool dead = false; bool GetDead() { return dead; } };
namespace Drivables {
	namespace ArenaVehicleAccess { bool IsLoan(unsigned) { return false; } }
	std::map<UInt32, TESForm*> forms;
	std::vector<std::string> events;
	TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	template <class... A> void Log(const char*, A...) {}
	namespace NativeOwnership {
		void Set(TESObjectREFR* ref, TESForm* owner) { ref->owner = owner; events.push_back("set:" + std::to_string(ref->refID)); }
	}
	namespace HorseOwnership {
		HorseOwnershipPolicy::State s_state;
'''

middle = r'''
	}
	namespace RideClaims { std::map<unsigned long, bool> claimed; bool PlayerClaims(unsigned long id) { return claimed[id]; } }
	namespace VehicleAccess {
		struct Entry { UInt32 stolenOwner = 0; bool retained = false; };
		std::map<UInt32, Entry> s_entries;
		const char* Fault(UInt32) { return nullptr; }
'''

tests = r'''
	}
}
using namespace Drivables;
int main() {
	TESForm riderBase, otherBase, playerBase; riderBase.refID = 0x1532FD; otherBase.refID = 0x1536D3; playerBase.refID = 7;
	Actor rider, other; rider.refID = 0xFF000010; rider.actor = rider.reference = true; rider.baseForm = &riderBase;
	other.refID = 0xFF000011; other.actor = other.reference = true; other.baseForm = &otherBase;
	TESObjectREFR horse, bike; horse.refID = 0xFF000020; horse.reference = horse.actor = true;
	bike.refID = 0xFF000021; bike.reference = true;
	forms[horse.refID] = &horse; forms[bike.refID] = &bike; forms[rider.refID] = &rider; forms[other.refID] = &other;

	// the rider's base owns the ride, never over an existing owner
	TrafficOwnership::Assign(&horse, &rider);
	assert(horse.owner == &riderBase);
	bike.owner = &playerBase; TrafficOwnership::Assign(&bike, &rider);
	assert(bike.owner == &playerBase);
	bike.owner = nullptr; TrafficOwnership::Assign(&bike, &rider);
	assert(bike.owner == &riderBase);

	// a horse the player never had is not retained and its rider may ride it
	assert(!VehicleAccess::IsRetained(horse.refID) && VehicleAccess::NpcMayUse(&horse, &rider));
	assert(VehicleAccess::NpcMayUse(&horse, nullptr) && !VehicleAccess::NpcMayUse(&horse, &other));
	// a horse the player has claimed is nobody else's while the claim runs, its own rider included
	RideClaims::claimed[horse.refID] = true;
	assert(!VehicleAccess::NpcMayUse(&horse, &rider) && !VehicleAccess::NpcMayUse(&horse, nullptr));
	RideClaims::claimed[horse.refID] = false;
	assert(VehicleAccess::NpcMayUse(&horse, &rider));

	// stolen from its living rider: retained, refused to the rider and to ghost rides
	HorseOwnership::s_state.RecordMount(horse.refID, riderBase.refID, HorseOwnershipPolicy::kStolen);
	assert(HorseOwnership::IsKnown(horse.refID) && HorseOwnership::StolenFrom(horse.refID) == riderBase.refID);
	assert(VehicleAccess::IsRetained(horse.refID));
	assert(!VehicleAccess::NpcMayUse(&horse, &rider) && !VehicleAccess::NpcMayUse(&horse, nullptr));

	// an approved theft counts while it is pending: the rider dying before the mount keeps the owner
	// for the mount to record the theft, a lapsed claim lets the next audit lift it
	TESObjectREFR filly; filly.refID = 0xFF000023; filly.reference = filly.actor = true; forms[filly.refID] = &filly;
	TESForm fillyBase; fillyBase.refID = 0x1532FE;
	Actor fillyRider; fillyRider.refID = 0xFF000013; fillyRider.actor = fillyRider.reference = true; fillyRider.baseForm = &fillyBase;
	forms[fillyRider.refID] = &fillyRider;
	TrafficOwnership::Assign(&filly, &fillyRider);
	RideClaims::claimed[filly.refID] = true;
	fillyRider.dead = true; events.clear();
	TrafficOwnership::Audit(1.0f);
	assert(filly.owner == &fillyBase && events.empty());
	assert(!TrafficOwnership::Release(filly.refID, &fillyRider, true) && filly.owner == &fillyBase);
	RideClaims::claimed[filly.refID] = false;
	TrafficOwnership::Audit(1.0f);
	assert(!filly.owner && events.size() == 1);
	TrafficOwnership::Audit(1.0f); assert(events.size() == 1);

	// a theft stays a theft: the robbed rider's death and its delete keep the authored owner
	forms[rider.refID] = &rider;
	assert(horse.owner == &riderBase);
	rider.dead = true; events.clear(); bike.owner = nullptr;
	TrafficOwnership::Audit(1.0f);
	assert(horse.owner == &riderBase);
	assert(events.empty());
	assert(!TrafficOwnership::Release(horse.refID, &rider, true) && horse.owner == &riderBase);
	assert(!VehicleAccess::NpcMayUse(&horse, &rider) && !VehicleAccess::NpcMayUse(&horse, nullptr));
	rider.deleted = true; TrafficOwnership::Audit(1.0f);
	assert(horse.owner == &riderBase && events.empty());
	rider.deleted = false; rider.dead = false;

	// a created base dies with its rider, the delete lifts the owner so it never names freed memory
	TESForm createdBase; createdBase.refID = 0xFF000500;
	Actor spawned; spawned.refID = 0xFF000012; spawned.actor = spawned.reference = true; spawned.baseForm = &createdBase;
	TESObjectREFR mare; mare.refID = 0xFF000022; mare.reference = mare.actor = true; forms[mare.refID] = &mare;
	TrafficOwnership::Assign(&mare, &spawned);
	HorseOwnership::s_state.RecordMount(mare.refID, createdBase.refID, HorseOwnershipPolicy::kStolen);
	assert(!TrafficOwnership::Release(mare.refID, &spawned, false) && mare.owner == &createdBase);
	assert(TrafficOwnership::Release(mare.refID, &spawned, true) && !mare.owner);

	// a rider gone from the form table is gone for good: a stolen ride on its created base is lifted by
	// identity alone, after the base is freed and without reading it
	TESObjectREFR colt; colt.refID = 0xFF000024; colt.reference = colt.actor = true; forms[colt.refID] = &colt;
	Actor* doomed = new Actor; doomed->refID = 0xFF000014; doomed->actor = doomed->reference = true;
	TESForm* doomedBase = new TESForm; doomedBase->refID = 0xFF000501; doomed->baseForm = doomedBase;
	forms[doomed->refID] = doomed;
	TrafficOwnership::Assign(&colt, doomed);
	HorseOwnership::s_state.RecordMount(colt.refID, 0xFF000501, HorseOwnershipPolicy::kStolen);
	forms.erase(0xFF000014); delete doomed; delete doomedBase;
	events.clear(); TrafficOwnership::Audit(1.0f);
	assert(!colt.owner && events.size() == 1);

	// a theft from someone else does not stop this rider's release
	HorseOwnership::s_state.Forget(horse.refID);
	HorseOwnership::s_state.RecordMount(horse.refID, otherBase.refID, HorseOwnershipPolicy::kStolen);
	assert(HorseOwnership::StolenFrom(horse.refID) == otherBase.refID);

	// the rider dies: its base stops owning the ride, once
	rider.dead = true;
	events.clear(); TrafficOwnership::Audit(1.0f);
	assert(!horse.owner && events.size() == 1);
	TrafficOwnership::Audit(1.0f);
	assert(events.size() == 1);
	rider.dead = false;

	// the audit runs once a second whatever the frame rate, a bad step is ignored
	forms[other.refID] = &other;
	TESObjectREFR cart; cart.refID = 0xFF000025; cart.reference = true; forms[cart.refID] = &cart;
	TrafficOwnership::Assign(&cart, &other);
	other.dead = true; events.clear();
	TrafficOwnership::Audit(std::nanf("")); TrafficOwnership::Audit(-1.0f);
	for (int i = 0; i < 59; i++) TrafficOwnership::Audit(1.0f / 60.0f);
	assert(cart.owner == &otherBase);
	TrafficOwnership::Audit(1.0f / 30.0f);
	assert(!cart.owner && events.size() == 1);
	other.dead = false;

	// a disabled rider keeps its ride through the grace, enabling resets it, and then it lets go
	TrafficOwnership::Configure(10.0f);
	TrafficOwnership::Assign(&cart, &other);
	other.disabled = true;
	for (int i = 0; i < 9; i++) TrafficOwnership::Audit(1.0f);
	assert(cart.owner == &otherBase);
	other.disabled = false; TrafficOwnership::Audit(1.0f);
	other.disabled = true;
	for (int i = 0; i < 9; i++) TrafficOwnership::Audit(1.0f);
	assert(cart.owner == &otherBase);
	TrafficOwnership::Audit(1.0f);
	assert(!cart.owner);
	other.disabled = false;

	// a deleted rider lets go at once, a recycled refid is not the rider
	TrafficOwnership::Assign(&cart, &other);
	other.deleted = true; TrafficOwnership::Audit(1.0f); assert(!cart.owner);
	other.deleted = false;
	TrafficOwnership::Assign(&cart, &other);
	Actor impostor = other; forms[other.refID] = &impostor;
	TrafficOwnership::Audit(1.0f); assert(!cart.owner);
	forms[other.refID] = &other;

	// the player re-owning the ride before the rider goes keeps the player's claim and ends the rider's
	TrafficOwnership::Assign(&cart, &other);
	cart.owner = &playerBase; other.dead = true;
	TrafficOwnership::Audit(1.0f); assert(cart.owner == &playerBase);
	cart.owner = &otherBase; TrafficOwnership::Audit(1.0f); assert(cart.owner == &otherBase);
	other.dead = false; cart.owner = nullptr;

	// a deleted ride is left alone and forgotten
	TrafficOwnership::Assign(&cart, &other);
	cart.deleted = true; other.dead = true; TrafficOwnership::Audit(1.0f);
	assert(cart.owner == &otherBase);
	cart.deleted = false; TrafficOwnership::Audit(1.0f); assert(cart.owner == &otherBase);
	other.dead = false; cart.owner = nullptr;

	// a claim restored from a save adopts its rider once it resolves, and never someone else's ride
	TrafficOwnership::Clear();
	cart.owner = &otherBase;
	TrafficOwnership::Track(cart.refID, other.refID);
	TrafficOwnership::Track(cart.refID, rider.refID);
	other.dead = true; TrafficOwnership::Audit(1.0f); assert(!cart.owner);
	other.dead = false;
	cart.owner = &playerBase; TrafficOwnership::Track(cart.refID, other.refID);
	other.dead = true; TrafficOwnership::Audit(1.0f); assert(cart.owner == &playerBase);
	cart.owner = &otherBase; TrafficOwnership::Audit(1.0f); assert(cart.owner == &otherBase);
	other.dead = false; cart.owner = nullptr;

	// a world reset forgets every claim
	TrafficOwnership::Assign(&cart, &other);
	TrafficOwnership::Clear(); other.dead = true; TrafficOwnership::Audit(1.0f);
	assert(cart.owner == &otherBase);
	other.dead = false; cart.owner = nullptr;

	// non-actors and unknown riders do nothing
	TESObjectREFR crate; crate.refID = 0xFF000030; crate.reference = true;
	TrafficOwnership::Assign(&crate, nullptr); assert(!crate.owner);
	assert(!TrafficOwnership::Release(0, &rider, false) && !TrafficOwnership::Release(bike.refID, nullptr, true));

	// a claimed horse is retained without a theft record and ordinary owners still apply
	TESObjectREFR tame; tame.refID = 0xFF000040; tame.reference = tame.actor = true; tame.owner = &playerBase;
	HorseOwnership::s_state.RecordOwned(tame.refID);
	assert(VehicleAccess::IsRetained(tame.refID) && HorseOwnership::StolenFrom(tame.refID) == 0);
	assert(!VehicleAccess::NpcMayUse(&tame, &rider));
	HorseOwnership::s_state.Forget(horse.refID);
	assert(!VehicleAccess::IsRetained(horse.refID));

	// cars keep their own entries, a horse id never borrows one
	VehicleAccess::s_entries[bike.refID].retained = true;
	VehicleAccess::s_entries[bike.refID].stolenOwner = riderBase.refID;
	bike.owner = nullptr; TrafficOwnership::Assign(&bike, &rider);
	assert(VehicleAccess::IsRetained(bike.refID) && !VehicleAccess::NpcMayUse(&bike, &rider));
	assert(VehicleAccess::StolenFrom(bike.refID) == riderBase.refID);

	// a car stolen from its rider keeps the theft through the rider's death and delete
	rider.dead = true; TrafficOwnership::Audit(1.0f);
	assert(bike.owner == &riderBase && !TrafficOwnership::Release(bike.refID, &rider, true));
	VehicleAccess::s_entries[bike.refID].stolenOwner = 0;
	assert(TrafficOwnership::Release(bike.refID, &rider, true) && !bike.owner);
	TrafficOwnership::Audit(1.0f); assert(!bike.owner);
	puts("traffic ownership: assign, audit release on death, delete, loss and disabled grace, restored claims, foreign owners kept, thefts kept, created bases lifted, horse retention and stolen-from refusal passed");
}
'''

code = fixture + block(horses, 'bool IsKnown(UInt32 refID)') + '\n' + block(horses, 'UInt32 StolenFrom(UInt32 refID)')
code += middle + block(access, 'bool IsRetained(UInt32 refID)') + '\n' + block(access, 'UInt32 StolenFrom(UInt32 refID)')
code += '\n' + block(access, 'bool NpcMayUse(')
code += tests.replace('using namespace Drivables;', strip(ownership) + '\nusing namespace Drivables;', 1)

with TemporaryDirectory(prefix='traffic-ownership-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-function', '-I', str(root), *flags,
                        str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
