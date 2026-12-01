"""Exercise production exit identity capture through queue, drain and dispatch."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import re
import runpy
import subprocess

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--baseline')
args = parser.parse_args()
shared = runpy.run_path(str(root / 'tests/TeardownOwnershipHarness.py'),
                       init_globals={'baseline_revision': args.baseline})
read, block, core = (shared[key] for key in ['read', 'block', 'core'])
commands = read('commands/DrvCommands.cpp')
api = read('drivables/RideApi.h')
events = core if 'void QueueVehicleEvent(' in core else read('drivables/RideEvents.cpp')
if 'struct VehicleEvent' not in api:
    api += read('drivables/RideEvents.h')
assert 'void QueueVehicleEvent(' in events and 'UInt32 DrainVehicleEvents(' in events
code = shared['fixture'].split('int main(')[0]
code = code.replace('struct TESObjectREFR {UInt32 refID=100;};', '''
struct TESObjectREFR {UInt32 refID=100;bool reference=true;
 bool GetIsReference(){return reference;}};
using TESForm=TESObjectREFR;
''')
code = code.replace('void QueueVehicleEvent(UInt32,UInt32,UInt8){calls+=\'Q\';}',
                    'void QueueVehicleEvent(UInt32,UInt32,UInt8);')
code = code.replace('constexpr UInt8 kVev_Dismount=1;',
                    block(api, 'enum VehicleEventKind') + ';')
code = code.replace('void ResetRideFields(Session*){}', '''
void ResetRideFields(Session* bank){bank->aiNpc.refID=bank->chaseSpawnedDriverID=bank->rideDriverParamID=0;}
namespace HorseGateTransit {void Reset(const char*){}}
''')


def horse_exit(signature):
    body = block(core, signature)
    #run the identity capture and destructive tail; horse pose work is a stub.
    if 'StopAi' in signature:
        head = body[:body.index('\n\t\tTESObjectREFR* ref')]
        head += '\nActor* mount=nullptr; RideContinuation::Token continuation;'
    else:
        head = body[:body.index('\n\t\tMountInput::Reset();')]
        #older production captures identities farther into the player cleanup.
        if 'mountRefID' not in head:
            head += '\n' + re.search(r'UInt32 mountRefID = [^;]+;', body)[0]
            head += '\nPlayerCharacter* pc = PlayerCharacter::GetSingleton();'
    tail = body[body.index('\n\t\ts_driving = false;'):]
    tail = tail[:tail.index('\n\t\ts_vehRefID = 0;') + len('\n\t\ts_vehRefID = 0;')]
    event = body[body.rfind('\n', 0, body.index('QueueVehicleEvent(')) + 1:]
    event = event[:event.index(';') + 1]
    return head + tail + '\ns_cfg=s_cfgGlobal;\n' + event + '\n}\n'


code = code.replace('void StopAiLivingMount(){++aiHorse;AiSessionClosed();s_driving=s_driveActive=false;}',
                    horse_exit('static void StopAiLivingMount()'))
old_player = block(code, 'void StopLivingMount(bool,bool,')
code = code.replace(old_player, horse_exit('static void StopLivingMount(bool placeAtMount,'))
code += '\n' + block(api, 'struct VehicleEvent') + ';\n'
code += 'std::vector<VehicleEvent> s_vehicleEvents;\n'
code += 'namespace VehicleAccess {void Mounted(UInt32){}}\n'
code += 'namespace CapturedFuel {void PlayerMounts(UInt32){}}\n'
code += 'namespace WorldDistribution {void Claim(UInt32){}}\n'
for signature in ['void QueueVehicleEvent(', 'UInt32 DrainVehicleEvents(']:
    code += block(events, signature) + '\n'
code += r'''
#include <map>
#include <cstdarg>
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
struct Delivered {UInt32 vehicle,rider;};
std::vector<Delivered> delivered;
bool enqueueInCallback=false;
bool Dispatch(const char* name,TESObjectREFR* object,...){
 assert(!std::strcmp(name,"Drv:OnDismount"));
 va_list args;va_start(args,object);
 auto vehicle=va_arg(args,TESObjectREFR*);auto rider=va_arg(args,TESObjectREFR*);
 va_end(args);assert(object==vehicle);
 delivered.push_back({vehicle?vehicle->refID:0,rider?rider->refID:0});
 if(enqueueInCallback){
  enqueueInCallback=false;forms.erase(42);
  QueueVehicleEvent(200,41,kVev_Dismount);
 }
 return true;
}
auto s_dispatchRideEnd=&Dispatch;
'''
code += block(commands, 'static TESObjectREFR* AsRef(') + '\n'
code += block(commands, 'static TESObjectREFR* ResolveRef(') + '\n'
dispatch = block(commands, 'void DrvCommandsUpdate()')
dispatch = dispatch[dispatch.index('\tVehicleEvent vevents[8];'):dispatch.index('\tWaypointEvent wevents[8];')]
code += 'void DispatchVehicles(){\n' + dispatch + '}\n'
code += r'''
int main(int argc,char**argv){
 assert(argc==2);std::string group=argv[1];
 TESObjectREFR playerVehicle{100},aiVehicle{200},rider{41},secondRider{42};
 auto pc=PlayerCharacter::GetSingleton();pc->refID=20;
 for(bool player:{false,true})for(bool horse:{false,true})for(bool coast:{false,true})
 for(unsigned identity=0;identity<4;++identity)for(unsigned missing=0;missing<8;++missing){
  Seed(true);mutateFlag=false;s_vehicleEvents.clear();delivered.clear();
  forms={{20,pc},{100,&playerVehicle},{200,&aiVehicle},{41,&rider}};
  s_cur=player?&s_playerSession:&s_aiSessions[0];s_cfg.livingMount=horse;
  if(identity==0)s_cur->aiNpc.refID=41;
  if(identity==1)s_cur->chaseSpawnedDriverID=41;
  if(identity==2)s_cur->rideDriverParamID=41;
  const UInt32 expectedVehicle=player?100:200;
  UInt32 expectedRider=player?20:identity==3?0:41;
  if(group=="car" && horse)continue;
  if(group=="horse" && !horse)continue;
  if(missing&4)forms.erase(expectedRider);
  StopDriving(false,false,false,coast,nullptr);
  assert(delivered.empty());
  assert(s_vehicleEvents.size()==1);
  assert(s_vehicleEvents[0].vehRefID==expectedVehicle && s_vehicleEvents[0].actorRefID==expectedRider);
  //cleared/reused session state must not alter pending event identities.
  s_cur->aiNpc.refID=s_cur->chaseSpawnedDriverID=s_cur->rideDriverParamID=999;
  StopDriving(false,false,false,coast,nullptr);
  assert(s_vehicleEvents.size()==1);
  if(missing&1)forms.erase(expectedRider);
  if(missing&2)forms.erase(expectedVehicle);
  DispatchVehicles();assert(s_vehicleEvents.empty() && delivered.size()==1);
  assert(delivered[0].vehicle==((missing&2)?0:expectedVehicle));
  assert(delivered[0].rider==((missing&5)?0:expectedRider));
  DispatchVehicles();assert(delivered.size()==1);
 }
 delivered.clear();s_vehicleEvents.clear();forms={{200,&aiVehicle},{41,&rider},{42,&secondRider}};
 QueueVehicleEvent(200,41,kVev_Dismount);QueueVehicleEvent(200,42,kVev_Dismount);
 enqueueInCallback=true;DispatchVehicles();
 assert(delivered.size()==2 && delivered[0].rider==41 && delivered[1].rider==0);
 assert(s_vehicleEvents.size()==1);DispatchVehicles();assert(delivered.size()==3);
 //a resolved non-reference form is a null event argument, not an unsafe cast.
 rider.reference=false;QueueVehicleEvent(200,41,kVev_Dismount);DispatchVehicles();
 assert(delivered.back().rider==0);
 std::printf("dismount events: %s identity, repeats, unresolved refs and callback mutation passed\n",argv[1]);
}
'''
with TemporaryDirectory(prefix='dismount-events-') as directory:
    path = Path(directory)
    cpp = path / 'test.cpp'
    cpp.write_text(code)
    failures = []
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root / 'drivables'), str(cpp), '-o', str(exe)], check=True)
        for group in ['car', 'horse']:
            result = subprocess.run([str(exe), group])
            if result.returncode:
                failures.append(f'{mode}/{group}: {result.returncode}')
    if failures:
        raise SystemExit('dismount event failures: ' + ', '.join(failures))
