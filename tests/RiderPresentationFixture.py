"""Compile rider owners against the existing native-boundary stage fixture."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def adapt(fixture):
    fixture = fixture.replace('struct TESObjectREFR {',
        '#include "drivables/DrivingSeat.h"\n'
        '#include "drivables/CycleRiderPresentation.h"\n'
        '#include "camera/DeckCameraDiagnostics.h"\n'
        '#include "drivables/SceneQueries.h"\n'
        'namespace DrivingSeat=Drivables::DrivingSeat;\n'
        'namespace CycleRiderPresentation=Drivables::CycleRiderPresentation;\n'
        'namespace DeckCameraDiagnostics=Drivables::DeckCameraDiagnostics;\n'
        'namespace SteadyFrame {template<class... A> void Update(A&&...) {} inline float RiderLift() {return 0;}}\n'
        'float s_fvWX=0,s_fvWY=0;\n'
        'struct TESObjectREFR {', 1)
    fixture = fixture.replace('NiVector3 riderCameraOffset;', 'DrivingSeat::State riderSeat;')
    fixture = fixture.replace('float wheelieTime=0;', 'CycleRiderPresentation::State cyclePresentation;')
    fixture = fixture.replace('float s_hkSeatLift=0,s_heading=0', 'float s_heading=0')
    fixture = fixture.replace('Bank* s_cur=&bank;',
        'Bank* s_cur=&bank;\n#define s_hkSeatLift (s_cur->riderSeat.lift)')
    fixture = fixture.replace('struct Interface {UInt8 data[256]={};};Interface* ui=nullptr;', r'''
#pragma pack(push,1)
struct Menu {UInt8 prefix[0x20]={};UInt32 id=0;};
struct InterfaceManager {
 UInt8 prefix[0x0C]={};UInt32 currentMode=1;
 UInt8 gap[0xD0-0x0C-sizeof(UInt32)]={};Menu* activeMenu=nullptr;
 static InterfaceManager* GetSingleton();
};
#pragma pack(pop)
using Interface=InterfaceManager;Interface* ui=nullptr;
InterfaceManager* InterfaceManager::GetSingleton(){return ui;}
''')
    fixture += r'''
namespace Drivables::SceneQueries {
bool ProbeGroundSelected(const Context&,const GroundRequest& request,const GroundOutputs& output){
 return ProbeGround(request.position.x,request.position.y,request.position.z,request.filterInfo,
   output.height,nullptr,nullptr,request.ignoreA,nullptr);
}
}
Drivables::SceneQueries::Context CurrentSceneQueryContext(){return {};}
'''
    for path in ['drivables/DrivingSeat.cpp', 'drivables/CycleRiderPresentation.cpp',
                 'camera/DeckCameraDiagnostics.cpp']:
        fixture += '\n'.join(line for line in (ROOT / path).read_text().splitlines()
                             if not line.startswith('#include')) + '\n'
    return fixture


def migrate(code):
    return (code.replace('bank.wheelieTime', 'bank.cyclePresentation.wheelieTime')
            .replace('->wheelieTime', '->cyclePresentation.wheelieTime')
            .replace('->riderCameraOffset', '->riderSeat.cameraOffset'))
