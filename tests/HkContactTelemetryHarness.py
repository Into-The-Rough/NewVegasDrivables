"""Exercise production capture ownership across player, AI and coast updates."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HavokPhysics.cpp').read_text()


def section(start, end):
    at = source.index(start)
    return source[at:source.index(end, at)]


capture = section('\tstruct HkContactCapture', '\n\tstatic volatile LONG s_hkContactCaptureState')
clear = section('\tstatic void HkClearContactTelemetry(', '\n\tstatic UInt8* HkCurrentProxyBody(')
sync = section('\tstatic void HkSyncContactListener(', '\n\tstatic void HkDrainContactCounters(')
drain = section('\tstatic void HkDrainContactCounters(', '\n\tstatic void HkLogWheelProbes(')
owner = section('\t\t//the single capture mailbox', '\n\t\tbool poseSeeded = false;')
read = section('\t\tHkContactCapture contact =', '\n\t\tHavokBody::GroundKickInput kickInput;')
code = r'''
#include "dynamics/HavokBody.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cmath>
using UInt8=std::uint8_t;using UInt32=std::uintptr_t;using SInt32=int;using LONG=std::intptr_t;
LONG InterlockedExchange(volatile LONG* p,LONG v){return __atomic_exchange_n(p,v,__ATOMIC_SEQ_CST);}
LONG InterlockedCompareExchange(volatile LONG* p,LONG v,LONG expected){__atomic_compare_exchange_n(p,&expected,v,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);return expected;}
void MemoryBarrier(){__atomic_thread_fence(__ATOMIC_SEQ_CST);}
constexpr int kContactListenerSlotCount=4,kNoContactSlot=255,kFunc_AddContactListener=1;
struct Bank { UInt8 slot=kNoContactSlot;UInt32 proxy=0;bool passiveMotion=false,flightAuthority=false;float hkLastContactAge=1000,hkLastTouchAge=1000;UInt8* hkBody=nullptr;bool driveActive=true;UInt32 vehRefID=0;struct {float fvWX=0,fvWY=0;} planarMotion; };
static Bank s_playerSession,coast,s_aiSessions[7];static Bank& ai=s_aiSessions[0];static Bank* s_cur=&s_playerSession;
#define s_hkContactSlot (s_cur->slot)
#define s_hkProxyID (s_cur->proxy)
#define s_hkLastContactAge (s_cur->hkLastContactAge)
#define s_hkLastTouchAge (s_cur->hkLastTouchAge)
#define s_vehRefID (s_cur->vehRefID)
struct HkContactListenerSlot {UInt32* vtbl=nullptr;UInt8* body=nullptr;UInt32 mode=0;volatile LONG support=0,tyres=0;UInt32 proxyRefID=0,bumpedHull=0;volatile LONG bumpCandidate=0;};
static HkContactListenerSlot s_hkListenerSlots[kContactListenerSlotCount];
static volatile LONG s_hkTouchBody=0,s_hkTelemetrySlot=-1,s_hkContactSeen=0,s_hkContactBiped=0,s_hkContactRagdoll=0,s_hkContactRejected=0,s_hkContactCaptureState=0;
static UInt32 s_hkListenerVtbl[8];static bool s_hkListenerSlotsFullLogged=false;
static float s_hkContactReportTime=0;static unsigned installs=0;
CAPTURE
static HkContactCapture s_hkContactCapture,s_hkLastContact;
struct {unsigned hkBipedContacts=1;bool supportRide=false,monsterTruck=false;} s_cfg;
template<class C> static bool UsesTyreContact(const C&){return true;}
template<class C> static bool UsesSuspensionContactAuthority(const C&){return false;}
namespace SupportContactDiagnostics {void Reset(){}}
namespace SupportHullFriction {void Bind(std::uintptr_t){}}
namespace SupportMeshWelding {void Reset(){}}
namespace SupportEnergyDiagnostics {void Reset(){}}
namespace Racing {bool PassesActors(UInt32){return false;}}
namespace RaceActorCollision {void Bind(UInt32,UInt32){assert(false);}void Forget(UInt32){}}
namespace TyreContactPartners {template<class C> void Publish(void*,const C&){}}
namespace LooseBodies {void Update(void*,UInt8*,float,float){}}
static void HkDrainBipedContacts(){}
constexpr float kHavokPerGameVel=.0699219f;static float s_hkImpScale=1;
static void Log(const char*,...){}
static bool HkListenerPresent(UInt8* body,HkContactListenerSlot* slot){return slot->body==body;}
template<class R> void ThisCall(UInt32 address,UInt8*,HkContactListenerSlot*){assert(address==kFunc_AddContactListener);++installs;}
CLEAR
static void HkDropContactListener(){auto slot=s_hkContactSlot;if(slot<kContactListenerSlotCount){HkClearContactTelemetry(slot);s_hkListenerSlots[slot]={};}s_hkContactSlot=kNoContactSlot;}
SYNC
DRAIN
namespace BumperContacts {void Bind(void*){}}
static void Frame(Bank& bank,UInt8* body,float dt=.01f){s_cur=&bank;void* veh=nullptr;OWNER}
static void Publish(UInt8* body,UInt8* other,float normal){
 assert(InterlockedCompareExchange(&s_hkContactCaptureState,-1,0)==0);
 s_hkContactCapture={};s_hkContactCapture.oursBody=(UInt32)body;s_hkContactCapture.otherBody=(UInt32)other;
 s_hkContactCapture.normalZ=normal;InterlockedExchange(&s_hkContactCaptureState,1);
}
static HavokBody::GroundKickResult Kick(UInt8* body){
 float roadRiseSpeed=0;
 READ
 HavokBody::GroundKickInput input;input.roadRiseSpeed=roadRiseSpeed;input.previousVz=0;input.currentVz=81.1f;input.previousValid=true;
 input.maximumDelta=1.75f;input.maximumUpSpeed=2.25f;input.upDot=1;input.minimumSupport=1;
 input.contactAge=contactAge;input.contactNormalZ=contact.normalZ;
 return HavokBody::LimitGroundKick(input);
}
int main(){
 alignas(16) static UInt8 playerBody[0x200],aiBody[0x200],coastBody[0x200],ground[0x200];
 s_playerSession.hkBody=playerBody;ai.hkBody=aiBody;ai.vehRefID=301;
 s_playerSession.proxy=10;ai.proxy=20;coast.proxy=30;coast.passiveMotion=true;
 Frame(s_playerSession,playerBody);auto playerSlot=s_hkContactSlot;
 Frame(ai,aiBody);Frame(coast,coastBody);
 assert(installs==3 && s_hkTelemetrySlot==playerSlot);
 assert(s_hkListenerSlots[ai.slot].mode==1 && s_hkListenerSlots[coast.slot].mode==1);
 Publish(playerBody,ground,1);
 Frame(ai,aiBody);Frame(coast,coastBody);
 assert(s_hkContactCaptureState==1 && s_hkTelemetrySlot==playerSlot && s_hkLastContact.oursBody==0);
 Frame(s_playerSession,playerBody);
 assert(s_hkContactCaptureState==0 && s_hkLastContact.oursBody==(UInt32)playerBody && s_playerSession.hkLastContactAge==0);
 assert(Kick(playerBody).clamped);
 Frame(ai,aiBody);ai.hkLastContactAge=0;assert(!Kick(aiBody).clamped);
 assert(s_hkLastContact.oursBody==(UInt32)playerBody);
 HkClearContactTelemetry(ai.slot);assert(s_hkTelemetrySlot==playerSlot && s_hkLastContact.oursBody==(UInt32)playerBody);
 Frame(s_playerSession,playerBody,.4f);assert(!Kick(playerBody).clamped);
 Publish(playerBody,ground,0);Frame(s_playerSession,playerBody);assert(!Kick(playerBody).clamped);
 Publish(playerBody,ground,1);Frame(s_playerSession,playerBody);assert(Kick(playerBody).clamped);
 HkClearContactTelemetry(playerSlot);assert(s_hkTelemetrySlot==-1 && s_hkLastContact.oursBody==0 && s_playerSession.hkLastContactAge==1000);
 Publish(aiBody,ground,1);Frame(s_playerSession,playerBody);assert(s_hkContactCaptureState==0 && !Kick(playerBody).clamped);
 for(unsigned i=0;i<1000;++i){Frame(ai,aiBody);Frame(coast,coastBody);Frame(s_playerSession,playerBody);}
 assert(installs==3 && s_hkTelemetrySlot==playerSlot);
 Publish(playerBody,aiBody,0);Frame(s_playerSession,playerBody);
 assert(HkRecentPlayerContact()==301);
 s_cur=&coast;coast.hkLastContactAge=1000;assert(HkRecentPlayerContact()==301);
 s_playerSession.hkLastContactAge=.4f;assert(!HkRecentPlayerContact());
 s_playerSession.hkLastContactAge=0;ai.driveActive=false;assert(!HkRecentPlayerContact());
 ai.driveActive=true;ai.hkBody=ground;assert(!HkRecentPlayerContact());
 ai.hkBody=aiBody;s_playerSession.hkBody=ground;assert(!HkRecentPlayerContact());
 puts("contact telemetry PASS: player capture survives AI/coast updates, other cars retain listeners, native-body identity and contact age gate ground protection, owner cleanup and stale capture rejection");
}
'''
for key, value in [('CAPTURE', capture), ('CLEAR', clear), ('SYNC', sync), ('DRAIN', drain), ('OWNER', owner), ('READ', read)]:
    code = code.replace(key, value)
with tempfile.TemporaryDirectory(prefix='hk-contact-telemetry-') as temp:
    cpp = Path(temp) / 'test.cpp'
    exe = Path(temp) / 'test'
    cpp.write_text(code)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
