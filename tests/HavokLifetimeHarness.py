"""Exercise the production resolver against replaced, unloaded and recycled references."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/HavokPhysics.cpp").read_text()


def function(name):
    start = source.rfind("\n", 0, source.index(name)) + 1
    brace = source.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


stub = r'''
#include <cassert>
#include <cstdint>
using UInt8=uint8_t;using UInt32=uint32_t;
struct hkpWorldObject { unsigned collisionType=1; };
struct bhkWorldObject { hkpWorldObject* refObject=nullptr; };
struct bhkNiCollisionObject { bhkWorldObject* worldObj=nullptr; };
struct NiAVObject { bhkNiCollisionObject* m_collisionObject=nullptr; };
struct TESForm { bool reference=true;bool GetIsReference(){return reference;} };
struct TESObjectREFR:TESForm { NiAVObject* root=nullptr;NiAVObject* GetRefNiNode(){return root;} };
TESForm* live=nullptr;
TESForm* LookupForm(UInt32 id){return id==1?live:nullptr;}
'''
tests = r'''
int main(){
    hkpWorldObject first,second;
    bhkWorldObject wrapper{&first};bhkNiCollisionObject collision{&wrapper};
    NiAVObject root{&collision};
    auto* ref=new TESObjectREFR;ref->root=&root;live=ref;
    UInt8* world=nullptr;NiAVObject* node=nullptr;TESObjectREFR* resolved=nullptr;
    assert(HkResolveBodyByID(1,&world,&node,&resolved)==(UInt8*)&first);
    assert(world==(UInt8*)&wrapper&&node==&root&&resolved==ref);
    delete ref;
    //the same id now names another reference; the old pointer must never be touched
    TESObjectREFR replacement;replacement.root=&root;live=&replacement;
    wrapper.refObject=&second;
    assert(HkResolveBodyByID(1,&world,&node,&resolved)==(UInt8*)&second);
    assert(resolved==&replacement);
    replacement.root=nullptr;
    assert(!HkResolveBodyByID(1,&world,&node,&resolved));
    assert(!world&&!node&&!resolved);
    replacement.root=&root;second.collisionType=2;
    assert(!HkResolveBodyByID(1,&world,&node,&resolved));
    assert(!world&&!node&&!resolved);
    second.collisionType=1;replacement.reference=false;
    assert(!HkResolveBodyByID(1,&world,&node,&resolved));
    live=nullptr;
    assert(!HkResolveBodyByID(1,&world,&node,&resolved));
    assert(!world&&!node&&!resolved);
}
'''
with tempfile.TemporaryDirectory(prefix="havok-lifetime-") as directory:
    cpp = Path(directory) / "test.cpp"
    cpp.write_text(stub + function("UInt8* HkResolveBody(") + "\n"
                   + function("UInt8* HkResolveBodyByID(") + tests)
    binary = Path(directory) / "test"
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        subprocess.run(["g++", "-std=c++17", "-no-pie", *flags, str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)

biped_stub = r'''
#include <cassert>
#include <cstdint>
using UInt8 = uint8_t;
using UInt32 = uint32_t;
using LONG = intptr_t;
LONG InterlockedExchange(volatile LONG* p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
LONG InterlockedIncrement(volatile LONG* p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
LONG InterlockedCompareExchange(volatile LONG* p, LONG v, LONG expected) {
    __atomic_compare_exchange_n(p, &expected, v, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
struct TESObjectREFR { UInt32 refID = 0; };
constexpr int kContactListenerSlotCount = 4;
constexpr UInt32 kBipedPartnerSlots = 8;
static volatile LONG s_hkSlotBipedPartners[kContactListenerSlotCount][kBipedPartnerSlots] = {};
static volatile LONG s_hkBipedWorldGen = 0;
static UInt32 s_hkBipedFrame[kBipedPartnerSlots] = {};
static UInt32 s_hkBipedFrameCount = 0;
static UInt8 s_hkContactSlot = 0xFF;
'''
biped_tests = r'''
int main() {
    //plain refIDs only: drain must never touch any body or ref pointer even if freed beforehand
    auto* freed = new TESObjectREFR{101};
    UInt32 freedID = freed->refID;
    InterlockedExchange(&s_hkSlotBipedPartners[0][0], (LONG)freedID);
    InterlockedExchange(&s_hkSlotBipedPartners[1][0], (LONG)202);
    InterlockedExchange(&s_hkSlotBipedPartners[1][1], (LONG)303);
    InterlockedExchange(&s_hkSlotBipedPartners[1][2], (LONG)202);
    delete freed;
    //detaching slot 0 preserves slot 1
    HkClearSlotBipedContacts(0);
    s_hkContactSlot = 0;
    HkDrainBipedContacts();
    assert(s_hkBipedFrameCount == 0);
    s_hkContactSlot = 1;
    HkDrainBipedContacts();
    assert(s_hkBipedFrameCount == 2 && s_hkBipedFrame[0] == 202 && s_hkBipedFrame[1] == 303);
    //draining after the contacted object was freed yields its refID with zero pointer deref
    InterlockedExchange(&s_hkSlotBipedPartners[0][0], (LONG)freedID);
    s_hkContactSlot = 0;
    HkDrainBipedContacts();
    assert(s_hkBipedFrameCount == 1 && s_hkBipedFrame[0] == 101);
    //world reset bumps generation and clears every slot plus frame results
    InterlockedExchange(&s_hkSlotBipedPartners[2][0], (LONG)freedID);
    LONG before = s_hkBipedWorldGen;
    HkResetBipedContacts();
    assert(s_hkBipedWorldGen == before + 1 && s_hkBipedFrameCount == 0);
    s_hkContactSlot = 2;
    HkDrainBipedContacts();
    assert(s_hkBipedFrameCount == 0);
}
'''
with tempfile.TemporaryDirectory(prefix="havok-biped-") as directory:
    cpp = Path(directory) / "biped.cpp"
    cpp.write_text(biped_stub
                   + function("static void HkClearSlotBipedContacts(") + "\n"
                   + function("void HkResetBipedContacts(") + "\n"
                   + function("static void HkDrainBipedContacts(") + "\n"
                   + biped_tests)
    binary = Path(directory) / "biped"
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        subprocess.run(["g++", "-std=c++17", "-no-pie", *flags, str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)

core = (ROOT / "Drivables.cpp").read_text()
reset_start = core.index("void OnWorldReset(bool loadingSave)")
reset_body = core[reset_start:core.index("\n\tvoid SerSave(", reset_start)]
for required in ("HkResetBipedContacts();", "s_pendingDetonateRefID = 0;",
                 "s_playerSession.hkLive = false;", "s_playerSession.hkFollowLive = false;",
                 "s_playerSession.hkBody = nullptr;", "s_playerSession.hkWorldObj = nullptr;",
                 "s_playerSession.hkRoot = nullptr;", "s_playerSession.hkRef = nullptr;"):
    assert required in reset_body, f"missing in OnWorldReset: {required}"
print("havok lifetime: replacement, unload, wrong collision type, recycled id, per-slot biped queue and world reset passed")
