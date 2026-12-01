#define main ExistingFlightPlannerMain
#include "FlightPlannerHarness.cpp"
#undef main
#include <cassert>
#include <initializer_list>

static void ConsumeRange(Rig& rig, unsigned first, bool rejectRoute = false)
{
 for (unsigned i = first; i < rig.st.requestCount; ++i) {
  auto result = Execute(rig.w, rig.st.requests[i]);
  if (rejectRoute && rig.st.pending[i].routeWork) result.valid = false;
  ConsumeResult(rig.st, rig.p, i, result);
 }
}

static Command FlowStep(Rig& rig, float dt, bool rejectRoute = false)
{
 BeginFrame(rig.st, rig.p, rig.snap, 16);
 ConsumeRange(rig, 0, rejectRoute);
 while (true) {
  unsigned first = rig.st.requestCount;
  unsigned added = ContinueCandidates(rig.st, rig.p, 16 - first);
  if (!added) break;
  assert(rig.st.requestCount == first + added);
  ConsumeRange(rig, first, rejectRoute);
 }
 assert(rig.st.requestCount <= 16 && rig.st.candidatesThisFrame <= 3);
 return FinishFrame(rig.st, rig.p, dt);
}

static void RouteLatency()
{
 for (float hz : {30.f, 60.f, 75.f, 144.f}) {
  Rig rig; InitRig(rig); rig.p.hoverbikeFlow = true;
  AddBox(rig.w, 600, -2000, 0, 700, 2000, 60, kStatic, 1);
  unsigned frames = 0;
  do { FlowStep(rig, 1 / hz); assert(++frames < 34); } while (!rig.st.plan.valid);
  assert(frames / hz <= .10001f && rig.st.plan.rise >= 32);
  std::printf("PASS low rubble route %.0f Hz %.4f seconds %u frames\n", hz, frames / hz, frames);
 }
 Rig blocked; InitRig(blocked); blocked.p.hoverbikeFlow = true;
 AddBox(blocked.w, 600, -2000, 0, 700, 2000, 1000, kStatic, 1);
 for (unsigned frame = 0; frame < 11; ++frame) FlowStep(blocked, 1.f / 30);
 assert(blocked.st.ladderExhausted && !blocked.st.plan.valid && blocked.st.candidatesThisFrame == 3);
 assert(blocked.st.mode == kCruise);
 puts("PASS exhausted distant ladder permits only a proposed local move, without a fabricated route");
}

static void LocalMovement()
{
 for (float hz : {30.f,60.f,75.f,144.f}) {
  Rig rig; InitRig(rig); rig.p.hoverbikeFlow = true;
  rig.snap.velocity = {}; rig.snap.requestedVelocity = {.18f,0,0};
  rig.st.ladderExhausted = true; rig.st.speedCap = 0;
  for (int frame=0;frame<int(hz)*2;++frame) {
   Command cmd=FlowStep(rig,1/hz,true);
   assert(!rig.st.plan.valid && cmd.mode==kCruise && cmd.linearVelocity.x>0);
   assert(cmd.speedCap==rig.p.maxPlanarSpeed);
  }
 }
 for (int gate=0;gate<5;++gate) {
  Rig rig;InitRig(rig);rig.p.hoverbikeFlow=true;
  rig.snap.velocity={};rig.snap.requestedVelocity={1,0,0};
  if(gate==3)rig.snap.powered=false;
  if(gate==4)rig.snap.parking=true;
  BeginFrame(rig.st,rig.p,rig.snap,2);ConsumeRange(rig,0);
  rig.st.plan.valid=false;rig.st.ladderExhausted=true;rig.st.speedCap=0;
  if(gate==0)rig.st.safetyUnproven=true;
  if(gate==1)rig.st.snap.pitch=rig.p.maxPitch+.1f;
  if(gate==2){rig.st.trafficThisFrame=true;rig.st.trafficDirValid=true;rig.st.trafficDir={1,0,0};}
  Command cmd=FinishFrame(rig.st,rig.p,.016f);
  assert(cmd.mode!=kCruise&&cmd.linearVelocity.x==0);
 }
 puts("PASS repeated route rejection cannot latch zero speed; safety, attitude, traffic, power and parking gates remain");
}

static void Refresh()
{
 Rig rig; InitRig(rig); rig.p.hoverbikeFlow = true;
 FlowStep(rig, 1.f / 60);
 assert(rig.st.plan.valid);
 for (int i = 0; i < 80; ++i) {
  FlowStep(rig, 1.f / 60);
  assert(rig.st.plan.valid && rig.st.speedCap == rig.p.maxPlanarSpeed);
 }
 rig.st.plan.expiry = .1f;
 FlowStep(rig, .01f, true);
 assert(rig.st.plan.valid && std::fabs(rig.st.plan.expiry - .09f) < .0001f);
 for (int i = 0; i < 11; ++i) FlowStep(rig, .01f, true);
 assert(!rig.st.plan.valid);
 puts("PASS refresh starts before expiry; failed replacement retains but never extends prior proof");
 Rig changed; InitRig(changed); changed.p.hoverbikeFlow = true;
 FlowStep(changed, .01f);
 auto accepted = changed.st.plan;
 auto snapshot = changed.snap;
 changed.snap.requestedVelocity = RotateZ(snapshot.requestedVelocity, .01f);
 assert(PlanMatches(accepted, changed.p, changed.snap));
 changed.snap.requestedVelocity = RotateZ(snapshot.requestedVelocity, .08f);
 assert(!PlanMatches(accepted, changed.p, changed.snap));
 assert(QueryNeeds(changed.st, changed.p, changed.snap).candidateReserve == 4);
 BeginFrame(changed.st, changed.p, changed.snap, 1);
 assert(!changed.st.plan.valid);
 changed.snap = snapshot; changed.snap.yaw = .1f;
 assert(!PlanMatches(accepted, changed.p, changed.snap));
 changed.snap = snapshot; changed.snap.requestedYawRate = .5f;
 assert(!PlanMatches(accepted, changed.p, changed.snap));
 changed.snap = snapshot; changed.p.boostRatio = 1.2f;
 assert(!PlanMatches(accepted, changed.p, changed.snap));
 changed.p.boostRatio = 1; changed.snap.occupantCount = 1;
 assert(!PlanMatches(accepted, changed.p, changed.snap));
 puts("PASS captured route heading, yaw demand, boost and occupancy invalidate materially changed proof");
}

static void Fleet()
{
 for (unsigned count : {1u, 2u, 9u}) {
  Rig rigs[kMaxSessions]; FlightScheduler scheduler;
  unsigned serviced[kMaxSessions] = {};
  for (unsigned i = 0; i < count; ++i) {
   InitRig(rigs[i]); rigs[i].p.hoverbikeFlow = true; rigs[i].snap.proxyRefID = i + 1;
   AddBox(rigs[i].w, 600, -2000, 0, 700, 2000, 1000, kStatic, 1);
  }
  for (unsigned frame = 0; frame < 60; ++frame) {
   SessionNeed needs[kMaxSessions]; SessionGrant grants[kMaxSessions];
   for (unsigned i = 0; i < count; ++i) {
    auto n = QueryNeeds(rigs[i].st, rigs[i].p, rigs[i].snap);
    needs[i] = {i + 1, n.overlapVerify, n.supportDue, n.candidateReserve};
   }
   SchedulerBeginFrame(scheduler); SchedulerPlan(scheduler, needs, count, grants);
   unsigned issued = 0;
   for (unsigned i = 0; i < count; ++i) {
    issued += BeginFrame(rigs[i].st, rigs[i].p, rigs[i].snap, grants[i].tokens);
    ConsumeRange(rigs[i], 0);
    assert(rigs[i].st.safetyResolved);
   }
   unsigned spare = 16 - issued;
   for (unsigned offset = 0; offset < count; ++offset) {
    unsigned i = (frame + offset) % count;
    while (true) {
     unsigned first = rigs[i].st.requestCount;
     unsigned added = ContinueCandidates(rigs[i].st, rigs[i].p, spare);
     if (!added) break;
     spare -= added; issued += added; ConsumeRange(rigs[i], first);
    }
    if (rigs[i].st.candidatesThisFrame) ++serviced[i];
    FinishFrame(rigs[i].st, rigs[i].p, 1.f / 60);
   }
   assert(issued <= 16);
  }
  for (unsigned i = 0; i < count; ++i) assert(serviced[i] > 0);
  std::printf("PASS %u-session search preserves every safety cast, bounded route service and global 16-cast ceiling\n", count);
 }
}

static void AccelerationAgreement()
{
 for (float hz : {30.f,60.f,75.f,144.f}) {
  State state; Params p; p.hoverbikeFlow = true; p.clearanceGated = false;
  p.planarAccel = 7.5f;
  state.admitted = true; state.snap.hasBody = state.snap.powered = true;
  state.snap.requestedVelocity = {24,0,0};
  for (int i = 0; i < int(hz); ++i)
   state.snap.velocity.x = FinishFrame(state, p, 1 / hz).linearVelocity.x;
  assert(std::fabs(state.snap.velocity.x - 12.86803f) < .0001f);
 }
 Params p; p.hoverbikeFlow = true; p.brakeAccel = 15;
 assert(PlanarStep(p, {10,0,0}, {0,0,0}, 15, .1f) == 1.5f);
 assert(PlanarStep(p, {10,0,0}, {-24,0,0}, 15, .1f) == 1.5f);
 Rig legacy; InitRig(legacy); FlowStep(legacy, .01f, true);
 assert(legacy.st.candidatesThisFrame == 1 && legacy.st.nextCandidate == 1);
 puts("PASS publication shares exact low-speed law, braking/reversal retain their rate, aircraft keep one candidate per frame");
}

static void ContinuationGuards()
{
 Rig rig; InitRig(rig); rig.p.hoverbikeFlow = true;
 BeginFrame(rig.st, rig.p, rig.snap, 6);
 assert(ContinueCandidates(rig.st, rig.p, 10) == 0);
 ConsumeRange(rig, 0, true);
 unsigned before = rig.st.requestCount;
 assert(ContinueCandidates(rig.st, rig.p, 3) == 0 && rig.st.requestCount == before);
 rig.st.trafficThisFrame = true;
 assert(ContinueCandidates(rig.st, rig.p, 10) == 0);
 rig.st.trafficThisFrame = false; rig.st.safetyUnproven = true;
 assert(ContinueCandidates(rig.st, rig.p, 10) == 0);
 rig.st.safetyUnproven = false; rig.st.safetyOverlap = true;
 assert(ContinueCandidates(rig.st, rig.p, 10) == 0);
 rig.st.safetyOverlap = false;
 FinishFrame(rig.st, rig.p, .01f);
 assert(ContinueCandidates(rig.st, rig.p, 10) == 0);
 Rig occupants; InitRig(occupants); occupants.p.hoverbikeFlow = true;
 occupants.snap.occupantCount = 2;
 BeginFrame(occupants.st, occupants.p, occupants.snap, 16);
 ConsumeRange(occupants, 0, true);
 assert(occupants.st.requestCount == 14 && ContinueCandidates(occupants.st, occupants.p, 16) == 0);
 puts("PASS outstanding results, closed frames, traffic, failed safety, overlap and incomplete reservations cannot start continuation work");
}

static void ClimbRefresh()
{
 Rig rig; InitRig(rig); rig.p.hoverbikeFlow = true;
 AddBox(rig.w, 600, -2000, 0, 700, 2000, 60, kStatic, 1);
 FlowStep(rig, 1.f / 60);
 assert(rig.st.plan.valid && rig.st.plan.rise > 0);
 float target = rig.st.plan.anchorZ + rig.st.plan.rise;
 float gap = rig.st.plan.gapBase;
 float age = rig.st.plan.elapsed;
 for (unsigned i = 0; i < 4; ++i) {
  rig.snap.position.z += 3;
  rig.st.plan.expiry = .08f;
  FlowStep(rig, .02f);
  assert(rig.st.plan.valid && rig.st.plan.candidate == 0);
  assert(rig.st.plan.anchorZ + rig.st.plan.rise == target && rig.st.plan.gapBase == gap);
  assert(std::fabs(rig.st.plan.elapsed - age - .02f) < .0001f);
  age = rig.st.plan.elapsed;
 }
 rig.st.plan.expiry = .08f;
 FlowStep(rig, .02f, true);
 assert(rig.st.plan.valid && rig.st.plan.anchorZ + rig.st.plan.rise == target);
 assert(std::fabs(rig.st.plan.expiry - .06f) < .0001f);
 assert(std::fabs(rig.st.plan.elapsed - age - .02f) < .0001f);
 puts("PASS successful and failed continuation refresh retain climb target, support anchor and advancing phase");
}

int main()
{
 RouteLatency(); LocalMovement(); Refresh(); Fleet(); AccelerationAgreement(); ContinuationGuards(); ClimbRefresh();
 return 0;
}
