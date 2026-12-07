from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/ConfigMenu.cpp').read_text()


def block(marker, declaration=False):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + (';' if declaration else '') + '\n'


code = r'''
#include "drivables/ConfigKeys.h"
#include "camera/RideViews.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
using namespace Drivables;
void Log(const char*, ...) {}
constexpr UInt32 kCategoryCount=7, kVehicleCategoryCount=8, kWeaponsCategory=7;
@ROWS@
constexpr UInt32 kGlobalCategoryCount=11, kGlobalMenuCategories=11;
constexpr UInt32 kGlobalSettingCounts[11]={5};
constexpr int MAX_PATH=512, MOVEFILE_REPLACE_EXISTING=1, MOVEFILE_WRITE_THROUGH=2;
unsigned GetLastError(){return 0;}
bool DeleteFileA(const char* p){return std::remove(p)==0;}
bool MoveFileExA(const char* from,const char* to,int){return std::rename(from,to)==0;}
namespace UserConfigFile {bool Replace(const char* from,const char* to){return MoveFileExA(from,to,0);}}
template<size_t N> void strcpy_s(char(&dst)[N],const char* src){assert(strlen(src)<N);strcpy(dst,src);}
template<size_t N> void strcat_s(char(&dst)[N],const char* src){assert(strlen(dst)+strlen(src)<N);strcat(dst,src);}
void WorkshopIniPath(char* out,size_t size){snprintf(out,size,"workshop.ini");}
std::vector<RawVehicleConfig> s_overrides;
struct VehicleRow {bool global=false; Config authored; Config shipped;};
std::vector<VehicleRow> s_vehicleRows;
UInt32 s_selectedVehicle=0,s_selectedCategory=7;
float s_preview[8][kSettingCount]={},s_authored[8][kSettingCount]={};
'''
rows = re.findall(r'constexpr UInt32 kSettingCounts?(?:\[kCategoryCount\])? = [^;]+;', source)
assert len(rows) == 2, rows
code = code.replace('@ROWS@', '\n'.join(rows))
code += source[source.index('struct SettingDef'):source.index('const SettingDef kSettings')]
code += source[source.index('const SettingDef kSettings'):source.index('const char* kGlobalCategories')]
code += block('const GlobalSettingDef kWeaponSettings[]', True)
code += 'constexpr UInt32 kWeaponSettingCount=2;\n'
code += block('const GlobalSettingDef kTankSettings[]', True)
code += block('const GlobalSettingDef kHoverSettings[]', True)
code += 'constexpr UInt32 kHoverSettingCount=sizeof(kHoverSettings)/sizeof(kHoverSettings[0]);\n'
for marker in ['const GlobalSettingDef* ProfileSettings(', 'float GlobalValue(', 'void SetGlobalValue(',
               'bool GlobalSelected()', 'UInt32 ActiveCategoryCount()', 'bool ProfileSettingsSelected()',
               'UInt32 SettingCountIn(', 'UInt32 ActiveSettingCount()', 'void ConfigToValues(', 'void ValuesToConfig(',
               'bool ValuesDiffer(', 'bool PreviewModified()', 'const GlobalSettingDef* FindWeaponSetting(',
               'bool ManagedKey(', 'RawVehicleConfig* FindOverride(std::vector<RawVehicleConfig>& overrides,',
               'void SetOverrideKey(', 'bool SaveProfileOverride(']:
    code += block(marker)
code += r'''
int main(){
 Config bike;bike.hoverBike=1;bike.motorcycle=1;
 UInt32 count=0;
 assert(ProfileSettings(bike,count)==kHoverSettings && count==4);
 s_vehicleRows.push_back({false,bike});
 assert(ActiveCategoryCount()==8 && ActiveSettingCount()==4);
 ConfigToValues(bike,s_preview);ConfigToValues(bike,s_authored);
 assert(!ValuesDiffer(s_preview,bike) && !PreviewModified());
 s_preview[7][0]=1.2f;s_preview[7][1]=.85f;
 s_preview[7][2]=3.25f;s_preview[7][3]=.75f;
 assert(ValuesDiffer(s_preview,bike) && PreviewModified());
 ValuesToConfig(s_preview,bike);
 assert(std::fabs(bike.hoverHopHangTime-1.2f)<.00001f && std::fabs(bike.hoverObstacleSpeed-.85f)<.00001f);
 assert(std::fabs(bike.hoverDodgeDistance-3.25f)<.00001f && std::fabs(bike.hoverDodgeCooldown-.75f)<.00001f);
 assert(SaveProfileOverride("Vehicle19",bike));
 Config car; assert(ProfileSettings(car,count)==nullptr && count==0);
 s_vehicleRows[0].authored=car; assert(ActiveCategoryCount()==7);
 assert(SaveProfileOverride("Vehicle0",car));
 Config bird;bird.hoverBike=1;bird.hoverRigidFlight=1;bird.rotorcraftPresentation=1;
 assert(ProfileSettings(bird,count)==kWeaponSettings && count==2);
 ConfigToValues(bird,s_preview);s_preview[7][0]=1;s_preview[7][1]=2;
 ValuesToConfig(s_preview,bird);
 assert(bird.vertibirdGun==1 && bird.vertibirdPayload==2);
 assert(SaveProfileOverride("Vehicle20",bird));
 Config tank;tank.turret=1;tank.weaponLow=1;
 assert(!tank.requireCompanionGunner);
 assert(ProfileSettings(tank,count)==kTankSettings&&count==1);
 s_vehicleRows[0].authored=tank;assert(ActiveCategoryCount()==8&&ActiveSettingCount()==1);
 ConfigToValues(tank,s_preview);assert(s_preview[7][0]==0);
 s_preview[7][0]=1;ValuesToConfig(s_preview,tank);assert(tank.requireCompanionGunner);
 assert(SaveProfileOverride("Vehicle41",tank));
 s_preview[7][0]=0;ValuesToConfig(s_preview,tank);assert(!tank.requireCompanionGunner);
 assert(SaveProfileOverride("Vehicle39",tank));
 Config loaded;std::ifstream file("workshop.ini");std::string line,section;int hoverKeys=0,weaponKeys=0,crewKeys=0;
 while(std::getline(file,line)){
  if(line.empty() || line[0]==';')continue;
  if(line[0]=='['){section=line.substr(1,line.size()-2);continue;}
  auto split=line.find('=');assert(split!=std::string::npos);
  auto key=line.substr(0,split),value=line.substr(split+1);
  if(key=="fHoverHopHangTime" || key=="fHoverObstacleSpeed" || key=="fHoverDodgeDistance" || key=="fHoverDodgeCooldown"){
   assert(section=="Vehicle19" && ManagedKey(key));++hoverKeys;
   UInt32 unknown=0,invalid=0;
   assert(ApplyLoadedKey(loaded,{section,key,value},true,unknown,invalid));
   assert(unknown==0 && invalid==0);
  }
  if(key=="bRequireCompanionGunner"){
   assert(ManagedKey(key));++crewKeys;Config crew;
   UInt32 unknown=0,invalid=0;assert(ApplyLoadedKey(crew,{section,key,value},true,unknown,invalid));
   assert(crew.requireCompanionGunner==(section=="Vehicle41")&&unknown==0&&invalid==0);
  }
  if(key=="iVertibirdGun" || key=="iVertibirdPayload"){
   assert(section=="Vehicle20" && value==(key=="iVertibirdGun"?"1":"2"));++weaponKeys;
  }
 }
 assert(hoverKeys==4 && weaponKeys==2 && crewKeys==2);
 assert(std::fabs(loaded.hoverHopHangTime-1.2f)<.00001f && std::fabs(loaded.hoverObstacleSpeed-.85f)<.00001f);
 assert(std::fabs(loaded.hoverDodgeDistance-3.25f)<.00001f && std::fabs(loaded.hoverDodgeCooldown-.75f)<.00001f);
 Config motorcycle;motorcycle.motorcycle=1;
 Config pedal;pedal.bicycle=1;
 Config horse;horse.livingMount=1;
 assert(!ProfileSettings(motorcycle,count) && !ProfileSettings(pedal,count) && !ProfileSettings(horse,count));
 puts("PASS workshop visibility, draft/apply, dirty state, file save/reload, profile isolation and aircraft weapon persistence");
}
'''
with tempfile.TemporaryDirectory(prefix='hover-workshop-') as temp:
    temp = Path(temp)
    (temp / 'test.cpp').write_text(code)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), '-include', str(root / 'tests/msvc_compat.h'),
                        str(temp / 'test.cpp'), str(root / 'drivables/ConfigKeys.cpp'), '-o', str(temp / name)], check=True)
        subprocess.run([str(temp / name)], cwd=temp, check=True)
