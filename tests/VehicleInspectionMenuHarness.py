"""Run production inspection lesson branches and verify native wheel XML wiring."""
from pathlib import Path
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
runtime = (ROOT / 'drivables/VehicleServiceRuntime.cpp').read_text()
menu = (ROOT / 'drivables/HorseCommandMenu.cpp').read_text()
horse = (ROOT / 'drivables/HorseCommandRuntime.cpp').read_text()

def function(source, name):
    match = re.search(r'^\s*(?:static )?void ' + name + r'\([^;]*?\n\s*\{', source, re.M)
    assert match, name
    end = source.index('{', match.start()) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[match.start():end]

clear = function(runtime, 'ClearVehicleServiceSession')
handle = function(runtime, 'HandleVehicleCommandAction')
update = function(runtime, 'UpdateVehicleServiceMenu')
update = update[:update.index('\n\t\tMessageMenu* menu')] + '\n}\n'
process = function(horse, 'ProcessHorseCommandAction')
process = process[:process.index('\n\t\tHorseOwnership::StableHorseInfo')] + '\n}\n'
assert 'InspectionGuideShown' not in clear
assert 'view.inspection = VehicleInspectionSummary::Build(' in runtime
assert 'view.inspectionGuide = Hints::InspectionGuidePending()' in runtime
header = (ROOT / 'drivables/HorseCommandMenu.h').read_text()
actions = re.search(r'enum Action\s*:\s*UInt8\s*\{.*?\};', header, re.S).group()
a = menu.index('\t\tTileFloat(tiles[26], kTileValue_user0')
b = menu.index('\n\t\tif (view.vehicle)', a)
visibility = menu[a:b]
prefix = r'''
#include "drivables/VehicleInspectionSummary.h"
#include "audio/ContextActionAudio.h"
namespace ContextActionAudio=Drivables::ContextActionAudio;
namespace Drivables::ContextActionAudio {void Play(std::uint32_t,Cue){}}
#include <cassert>
#include <cstdint>
#include <cstring>
using UInt32=uint32_t; using UInt8=uint8_t;
struct Config{}; struct TESObjectREFR{}; struct InterfaceManager { int currentMode=1; };
namespace HorseCommandMenu {
ACTIONS
bool open=false,pending=false; Action queued=kActionNone; UInt32 target=10;
bool IsOpen(){return open;} bool PendingActionFor(UInt32){return pending;}
bool TakeAction(Action& a,UInt32& id){if(queued==kActionNone)return false;a=queued;queued=kActionNone;id=target;pending=false;return true;}
}
namespace Hints { int shown=0; void InspectionGuideShown(){++shown;} }
namespace VehicleDirt { bool Wash(UInt32){return true;} }
namespace Trailer { bool succeeds=true; int calls=0; bool Unhitch(UInt32){++calls;return succeeds;} }
namespace ConfigMenu { void RequestOpen(){} }
namespace VehicleServicePolicy=Drivables::VehicleServicePolicy;
enum {kVehicleServiceClosed,kVehicleServiceWheel};
struct VehicleServiceSession { int phase=kVehicleServiceClosed; UInt32 refID=0,requestedGeneration=0; bool inspectionGuide=false; };
VehicleServiceSession s_vehicleService; unsigned s_serviceLifetimeGeneration=0;
bool validRef=true,validConfig=true,validContext=true;
void HideVehicleServiceCard(){} template<class... T> void Log(T...){} void CornerMessage(const char*){}
void HandleVehicleServiceAction(VehicleServicePolicy::ServiceMenuAction){}
TESObjectREFR* ResolveVehicleServiceRef(UInt32,Config*& config){static Config c;static TESObjectREFR r;config=validConfig?&c:nullptr;return validRef?&r:nullptr;}
bool VehicleServiceContextMatches(TESObjectREFR*){return validContext;}
'''.replace('ACTIONS', actions)
dimensions = '\n'.join(re.findall(r'constexpr float kInspection\w+ = [^;]+;', menu))
visibility_stubs = dimensions + r'''
constexpr int kTileValue_visible=1,kTileValue_string=2,kTileValue_user0=3;
int tiles[29]; float visible[29],shift[29]; const char* strings[29];
void TileFloat(int tile,int trait,float value){if(trait==kTileValue_user0)shift[tile]=value;else visible[tile]=value;}
void TileString(int tile,int,const char* value){strings[tile]=value;}
struct View {bool vehicle=false,inspectionGuide=false;Drivables::VehicleInspectionSummary::View inspection{};};
void Paint(const View& view){bool secondBar=true;
'''+visibility+'\n}\n'
main = r'''
void Fresh(){s_vehicleService={kVehicleServiceWheel,10,0,true};Hints::shown=0;validRef=validConfig=validContext=true;HorseCommandMenu::open=HorseCommandMenu::pending=false;}
int main(){
 using namespace HorseCommandMenu;
 Fresh();HandleVehicleCommandAction(kActionDrive,99);assert(Hints::shown==0&&s_vehicleService.inspectionGuide);
 HandleVehicleCommandAction(kActionDrive,10);assert(Hints::shown==1&&!s_vehicleService.inspectionGuide);
 HandleVehicleCommandAction(kActionRepair,10);assert(Hints::shown==1);
 Fresh();ClearVehicleServiceSession("world-reset");assert(Hints::shown==0);UpdateVehicleServiceMenu();assert(Hints::shown==0);
 Fresh();validRef=false;UpdateVehicleServiceMenu();assert(Hints::shown==0&&s_vehicleService.phase==kVehicleServiceClosed);
 Fresh();validConfig=false;UpdateVehicleServiceMenu();assert(Hints::shown==0);
 Fresh();validContext=false;UpdateVehicleServiceMenu();assert(Hints::shown==0);
 Fresh();open=true;UpdateVehicleServiceMenu();assert(Hints::shown==0);open=false;pending=true;UpdateVehicleServiceMenu();assert(Hints::shown==0);
 pending=false;UpdateVehicleServiceMenu();assert(Hints::shown==1&&s_vehicleService.phase==kVehicleServiceClosed);UpdateVehicleServiceMenu();assert(Hints::shown==1);
 Fresh();InterfaceManager ui;queued=kActionUnhitch;pending=true;Trailer::succeeds=true;ProcessHorseCommandAction(&ui);
 assert(Hints::shown==0&&s_vehicleService.inspectionGuide&&!pending);UpdateVehicleServiceMenu();assert(Hints::shown==1);
 Fresh();queued=kActionUnhitch;pending=true;Trailer::succeeds=false;ProcessHorseCommandAction(&ui);assert(Hints::shown==1&&s_vehicleService.phase==kVehicleServiceClosed);
 for(int i=0;i<29;++i)tiles[i]=i;
 View view;view.vehicle=true;std::strcpy(view.inspection.rows[0],"Ready to drive.");Paint(view);
 for(int i=19;i<22;++i)assert(visible[i]==0);for(int i=22;i<25;++i)assert(visible[i]==1);assert(visible[25]==0&&std::strcmp(strings[22],"Ready to drive.")==0);
 assert(visible[27]==1&&shift[26]==205);for(int i=13;i<=18;++i)assert(visible[i]==0);
 view.inspectionGuide=true;Paint(view);assert(visible[25]==1);
 view.vehicle=false;Paint(view);for(int i=19;i<22;++i)assert(visible[i]==1);for(int i=22;i<26;++i)assert(visible[i]==0);assert(visible[27]==0&&shift[26]==0);for(int i=13;i<=18;++i)assert(visible[i]==1);
}
'''
with tempfile.TemporaryDirectory(prefix='inspection-menu-') as temporary:
    source = Path(temporary) / 'menu.cpp'
    source.write_text(prefix + clear + handle + update + process + visibility_stubs + main)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        exe = Path(temporary) / 'menu'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(source), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

xml_text = (ROOT / 'mod/menus/Drivables/HorseCommandWheel.xml').read_text()
for literal in re.findall(r'<string>(.*?)</string>', xml_text, re.S):
    assert not re.search(r'&(?:amp|lt|gt|quot|apos);',literal), 'native menu strings do not decode HTML entities'
xml = ET.fromstring(re.sub(r'&[-A-Za-z_][-A-Za-z_0-9]*;', '0', xml_text))
texts = {element.attrib['name']: element for element in xml.iter('text')}
ids = [int(element.text.strip()) for element in xml.iter('id') if element.text and element.text.strip().isdigit()]
capacity = int(re.search(r'kAttachedTileCapacity\s*=\s*(\d+)', menu).group(1))
assert max(ids) < capacity
inspection = [texts['CWM_Inspection'+str(i)] for i in range(4)]
assert [int(row.findtext('id')) for row in inspection] == list(range(22,26))
assert all(ids.count(i)==1 for i in range(22,29))
panel = next(e for e in xml.iter('rect') if e.attrib.get('name')=='CWM_InspectionPanel')
wheel = next(e for e in xml.iter('hotrect') if e.attrib.get('name')=='CWM_MainRect')
assert all(row in list(panel) for row in inspection)
assert not any(e.attrib.get('name','').startswith('CWM_Inspection') for e in wheel.iter())
assert float(panel.findtext('width'))==380
assert int(panel.findtext('id'))==27 and int(wheel.findtext('id'))==26
assert wheel.find('x/add').attrib=={'src':'me()','trait':'user0'}
assert panel.find('x/copy').attrib=={'src':'sibling(CWM_MainRect)','trait':'x'}
assert texts['CWM_HintTitle'].findtext('font').strip()=='8'
assert all(row.findtext('font').strip()=='2' for row in inspection)
assert not any('ReportSection' in e.attrib.get('name','') or 'Meter' in e.attrib.get('name','') for e in panel.iter())
native = (ROOT/'drivables/NativeUI.cpp').read_text()
assets = re.findall(r'constexpr char k(?:Panel|LineH|LineV|CornerUL|CornerUR|CornerDL|CornerDR)\[\] = "([^"]+)";',native)
normalize=lambda x:x.strip().lower().replace(chr(92)*2,chr(92))
used={normalize(e.text) for e in panel.iter('filename')}
assert all(normalize(a) in used for a in assets), 'reuse the hint/F10 panel art'
for width in (1200,1440,1600,2100):
    wheel_left=(width-float(wheel.findtext('width')))/2+205
    panel_left=wheel_left-float(panel.findtext('x/sub'))
    assert panel_left>=13 and panel_left+380<=wheel_left-15
    assert wheel_left+760+15<=width

# replay the authored equations with native text-height changes, including hidden tips
nodes={e.attrib['name']:e for e in panel if 'name' in e.attrib}
nodes['panel']=panel
for tall in (False,True):
 for guide in (0,1):
    heights={'CWM_HintTitle':34,'CWM_HintStatus':24,'CWM_Inspection0':90 if tall else 18,
             'CWM_Inspection1':110 if tall else 36,'CWM_Inspection2':110 if tall else 36,'CWM_Inspection3':65}
    cache={};active=set()
    def value(name,trait):
        key=(name,trait)
        if key in cache:return cache[key]
        assert key not in active, ('cyclic layout',key)
        if trait=='height' and name in heights:return heights[name]
        if name=='CWM_Inspection3' and trait=='visible':return guide
        active.add(key)
        node=nodes[name].find(trait)
        assert node is not None,(name,trait)
        if not len(node):result=float(node.text.strip())
        else:
            result=0
            for op in node:
                source=op.attrib.get('src','')
                if source:
                    if source=='me()':other=name
                    elif source=='parent()':other='panel'
                    else:
                        match=re.fullmatch(r'(?:child|sibling)\(([^)]+)\)',source)
                        assert match,source
                        other=match.group(1)
                    operand=value(other,op.attrib['trait'])
                else:operand=float(op.text)
                if op.tag=='copy':result=operand
                elif op.tag=='add':result+=operand
                elif op.tag=='sub':result-=operand
                elif op.tag=='mul':result*=operand
                else:raise AssertionError(op.tag)
        active.remove(key);cache[key]=result;return result
    names=['CWM_HintTitle','CWM_HintStatus']+['CWM_Inspection'+str(i)for i in range(4)]
    for previous,current in zip(names,names[1:]):
        assert value(current,'y')>=value(previous,'y')+heights[previous]
    panel_height=value('panel','height')
    assert panel_height<800
    assert panel_height==value('CWM_Inspection3','y')+guide*heights['CWM_Inspection3']+24
    if not tall:assert panel_height<400, 'short hint must not leave a tall empty panel'
print('Inspection: production lifecycle/Unhitch and horse isolation pass O2 + ASan/UBSan; F10 art/fonts, native strings and content-sized layout pass')
