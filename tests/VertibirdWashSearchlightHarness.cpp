#include <cassert>
#include <cmath>
#include <limits>
#include <cstdio>
#include "dynamics/RotorWashActors.h"
#include "dynamics/Searchlight.h"

int main()
{
 using namespace RotorWashActorsPolicy;
 Encounters encounters;
 encounters.Begin(.25f);
 assert(encounters.Ready(42));
 assert(encounters.Ready(42));
 assert(encounters.Enter(42));
 assert(!encounters.Enter(42));
 encounters.End(.25f);
 for (int i=0; i<8; ++i) { encounters.Begin(.25f); encounters.End(.25f); }
 encounters.Begin(.25f);
 assert(!encounters.Enter(42));
 encounters.End(.25f);
 for (int i=0; i<60; ++i) { encounters.Begin(.25f); encounters.End(.25f); }
 encounters.Begin(.25f);
 assert(encounters.Enter(42));
 for (unsigned i=1; i<kCapacity; ++i) assert(encounters.Enter(100+i));
 assert(!encounters.Enter(10000));
 encounters.End(.25f);
 assert(InWash(749,0,0,500,1));
 assert(!InWash(751,0,0,500,1));
 assert(InWash(162,367,0,500,1));
 assert(!InWash(0,0,0,500,std::numeric_limits<float>::quiet_NaN()));
 assert(!InWash(0,0,0,std::numeric_limits<float>::infinity(),1));
 assert(!SmallCreature(0,20,20));
 assert(!SmallCreature(20,20,std::numeric_limits<float>::quiet_NaN()));
 using namespace SearchlightPolicy;
 assert(Next(kOff)==kAim && Next(kAim)==kHold && Next(kHold)==kOff);
 assert(Distance(true,.125f)==1000);
 assert(Distance(false,.125f)==kRange);
 assert(Distance(true,std::numeric_limits<float>::quiet_NaN())==kRange);
 assert(Distance(true,-1)==kRange);
 assert(Distance(true,2)==kRange);
 assert(Radius(0)==120 && Radius(kRange)==720);
 puts("PASS wash cooldown, capacity, invalid geometry and searchlight mode/range limits");
}
