"""Exercise admitted frustration attempts, stale results and bounded retries."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
code = r'''
#include "src/TrafficFrustration.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
using namespace Drivables::TrafficFrustration;

Input Front() {
 Input in;
 in.requester={10,3,5};in.blocker={20,3,7};
 in.queueFront=in.blocked=in.eligible=true;
 return in;
}

void Fail(State& s, Input& in,float dt) {
 while(!Update(s,in,dt).requestYield) {}
 auto ticket=BeginAttempt(s,Attempt::MoveAside);
 assert(ticket.serial);
 assert(FinishAttempt(s,ticket,Result::Failed));
 unsigned before=s.failures;
 unsigned frames=0;
 while(s.active.serial && frames++<1000) Update(s,in,dt);
 assert(s.failures==before+1);
 assert(!FinishAttempt(s,ticket,Result::Failed));
}

int main() {
 for(float dt : {1.f/30,1.f/75,1.f/144}) {
  State s;auto in=Front();
  for(unsigned frame=0;frame<1000;frame++) {
   auto d=Update(s,in,dt);
   assert(d.requestYield&&!d.frustrated&&s.failures==0);
  }
  auto first=BeginAttempt(s,Attempt::MoveAside);
  assert(first.serial&&!BeginAttempt(s,Attempt::MoveAside).serial);
  assert(FinishAttempt(s,first,Result::Deferred));
  assert(s.failures==0);
  for(unsigned frame=0;frame<100;frame++) {
   in.eligible=false;assert(!Update(s,in,dt).requestYield);
  }
  in.eligible=true;Fail(s,in,dt);assert(s.failures==1);
  while(!Update(s,in,dt).requestYield) {}
  auto second=BeginAttempt(s,Attempt::MoveAside);
  in.progress=true;
  for(unsigned frame=0;frame<1000;frame++) {
   auto d=Update(s,in,dt);assert(d.active.serial==second.serial&&!d.frustrated);
  }
  in.progress=false;
  unsigned alerts=0;
  for(unsigned frame=0;frame<1000;frame++) alerts+=Update(s,in,dt).alert;
  assert(s.failures==2&&alerts==1);
  assert(!BeginAttempt(s,Attempt::MoveAside).serial);
  for(unsigned frame=0;frame<1000;frame++) {
   auto d=Update(s,in,dt);assert(!d.requestYield&&d.frustrated);
  }
 }
 State s;auto in=Front();Update(s,in,.1f);
 auto self=in;self.blocker.reference=self.requester.reference;
 assert(!Update(s,self,.1f).requestYield&&!BeginAttempt(s,Attempt::MoveAside).serial);
 Update(s,in,.1f);
 auto stale=BeginAttempt(s,Attempt::MoveAside);
 in.blocker.serial++;
 auto d=Update(s,in,.1f);assert(d.cancel.serial==stale.serial&&s.failures==0);
 assert(!FinishAttempt(s,stale,Result::Failed));
 Update(s,in,.1f);auto next=BeginAttempt(s,Attempt::MoveAside);assert(next.serial!=stale.serial);
 in.queueFront=false;d=Update(s,in,1);assert(d.cancel.serial==next.serial&&!d.requestYield);
 for(unsigned follower=0;follower<4;follower++) {
  State q;auto queued=Front();queued.requester.reference+=follower+1;queued.queueFront=false;
  for(unsigned tick=0;tick<100;tick++) assert(!Update(q,queued,.1f).requestYield);
  assert(!BeginAttempt(q,Attempt::MoveAside).serial&&!q.failures);
 }
 in=Front();Update(s,in,.1f);next=BeginAttempt(s,Attempt::MoveAside);
 in.paused=true;for(unsigned tick=0;tick<100;tick++) Update(s,in,10);
 assert(s.quiet==0&&s.failures==0);
 in.paused=false;in.eligible=false;d=Update(s,in,.1f);
 assert(d.cancel.serial==next.serial&&s.failures==0);
 Reset(s);in=Front();Update(s,in,.1f);next=BeginAttempt(s,Attempt::MoveAside);
 assert(FinishAttempt(s,next,Result::Cleared));assert(!s.requester.reference&&!s.active.serial);
 Update(s,in,.1f);next=BeginAttempt(s,Attempt::MoveAside);Reset(s);
 Update(s,in,.1f);auto replacement=BeginAttempt(s,Attempt::MoveAside);
 assert(replacement.serial!=next.serial&&!FinishAttempt(s,next,Result::Cleared));
 in.blocked=false;d=Update(s,in,.1f);assert(d.cancel.serial==replacement.serial);
 Reset(s);in=Front();
 assert(!Update(s,in,std::numeric_limits<float>::quiet_NaN()).requestYield&&!BeginAttempt(s,Attempt::MoveAside).serial);
 std::puts("traffic frustration: real attempts, progress, queue ownership, stale tickets and bounded retries passed");
}
'''

with TemporaryDirectory() as tmp:
    cpp, binary = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(code)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags,
                        "-I", str(root), str(cpp), str(root / "src/TrafficFrustration.cpp"),
                        "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True, timeout=30)
