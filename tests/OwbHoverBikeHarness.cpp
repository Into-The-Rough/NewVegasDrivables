#include "world_distribution_stubs.h"
#include "../drivables/OwbHoverBike.cpp"
#include <cmath>
#include <cstring>

static TESQuest quest;
static TESObjectREFR anchor, bike, replacement, parent;
static TESWorldSpace wrongWorld;
static bool missingDlc, missingQuest, missingAnchor, missingBike, wrongDestination;
static bool resetInMove, resetInAngle, replaceInMove, deleteInMove;
static unsigned moves, angles, logs;
static bool busy, missingParent, wrongPosition;
static UInt32 dlcPrefix=0x03000000;
static TESObjectREFR* currentBike=&bike;
static TESWorldSpace* bikeWorld=&wrongWorld;

TESWorldSpace* WorldFor(void* ref) { return ref==&anchor ? &world : bikeWorld; }
void Log(const char*, ...) { ++logs; }
static TESForm* Find(UInt32 id)
{
    if (id==(dlcPrefix|0x2FCC)) return missingQuest ? nullptr : &quest;
    if (id==(dlcPrefix|0xBE20)) return missingAnchor ? nullptr : &anchor;
    if (id==0x2B000CB2) return missingParent ? nullptr : &parent;
    return missingBike ? nullptr : currentBike;
}
static UInt32 Angle(TESObjectREFR* ref, float x, float y, float z)
{
    assert(ref==currentBike && x==0 && y==0 && std::abs(z-1.570796327f)<.00001f);
    ++angles;
    if (resetInAngle) Drivables::OwbHoverBike::Reset();
    return 0;
}
namespace Drivables
{
    const LookupFormFn LookupForm=Find;
    bool VehicleBusy(UInt32) { return busy; }
    const SetAngleFn SetAngleZ=Angle;
    namespace Racing {
        unsigned ResolveForm(const char* mod, unsigned id) {
            assert(!strcmp(mod,"OldWorldBlues.esm"));
            return missingDlc ? 0 : dlcPrefix|id;
        }
    }
    void MoveToRef(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z) {
        assert(ref==currentBike && target==&anchor && parent.GetDisabled() && !busy);
        assert(std::abs(target->position.x+x-1998.58f)<.01f);
        assert(std::abs(target->position.y+y+19001.85f)<.01f);
        assert(std::abs(target->position.z+z+334.95f)<.01f);
        ++moves;
        bikeWorld=wrongDestination ? &wrongWorld : &world;
        if (replaceInMove) currentBike=&replacement;
        currentBike->position=wrongPosition ? NiVector3(0,0,-30000) : NiVector3(target->position.x+x,target->position.y+y,target->position.z+z);
        if (deleteInMove) missingBike=true;
        if (resetInMove) OwbHoverBike::Reset();
    }
}
int main()
{
    namespace H=Drivables::OwbHoverBike;
    world.refID=dlcPrefix|0xE81;
    anchor.position={1756.33837890625f,-17987.814453125f,-278.9253845214844f};
    H::Bind(); assert(H::Completed());
    for (UInt8 flags : {0, 1, 0x40, 0x42}) { quest.questFlags=flags; assert(!H::Completed() && !H::Place(0x2B000CB1,0x2B000CB2)); }
    quest.questFlags=2;
    missingDlc=true; H::Bind(); assert(!H::Completed() && !H::Place(0x2B000CB1,0x2B000CB2));
    missingDlc=false; missingQuest=true; H::Bind(); assert(!H::Completed());
    missingQuest=false; quest.typeID=0; H::Bind(); assert(!H::Completed());
    quest.typeID=kFormType_TESQuest; dlcPrefix=0x09000000; world.refID=dlcPrefix|0xE81; H::Bind();
    assert(H::Completed());
    missingAnchor=true; assert(!H::Place(0x2B000CB1,0x2B000CB2)); missingAnchor=false;
    missingBike=true; assert(!H::Place(0x2B000CB1,0x2B000CB2)); missingBike=false;
    missingParent=true; assert(!H::Place(0x2B000CB1,0x2B000CB2)); missingParent=false;
    parent.disabled=false; assert(!H::Place(0x2B000CB1,0x2B000CB2)); parent.disabled=true;
    busy=true; assert(!H::Place(0x2B000CB1,0x2B000CB2)); busy=false;
    world.refID=0; assert(!H::Place(0x2B000CB1,0x2B000CB2)); world.refID=dlcPrefix|0xE81;
    assert(moves==0 && angles==0);
    wrongDestination=true; assert(!H::Place(0x2B000CB1,0x2B000CB2) && angles==0);
    unsigned logCount=logs;
    for(unsigned i=0;i<1000;++i) assert(!H::Place(0x2B000CB1,0x2B000CB2));
    assert(logs==logCount); wrongDestination=false;
    wrongPosition=true; assert(!H::Place(0x2B000CB1,0x2B000CB2) && angles==0); wrongPosition=false;
    resetInMove=true; assert(!H::Place(0x2B000CB1,0x2B000CB2) && angles==0); resetInMove=false;
    deleteInMove=true; assert(!H::Place(0x2B000CB1,0x2B000CB2) && angles==0); deleteInMove=false; missingBike=false;
    replaceInMove=true; assert(H::Place(0x2B000CB1,0x2B000CB2) && angles==1); replaceInMove=false;
    resetInAngle=true; assert(!H::Place(0x2B000CB1,0x2B000CB2)); resetInAngle=false;
    assert(H::Place(0x2B000CB1,0x2B000CB2));
    //an unloaded persistent anchor and a child with only a disabled parent must still relocate
    anchor.parentCell=nullptr; currentBike->disabled=false; currentBike->loaded=false;
    bikeWorld=&wrongWorld; currentBike->position={0,0,-30000};
    assert(H::Place(0x2B000CB1,0x2B000CB2));
    assert(std::abs(currentBike->position.x-1998.58f)<.01f && std::abs(currentBike->position.y+19001.85f)<.01f && std::abs(currentBike->position.z+334.95f)<.01f);
    puts("OWB production binding/move checks passed");
}
