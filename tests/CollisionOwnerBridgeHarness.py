"""Exercise the production collision-owner hook's x86 ABI without running FNV."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/BumperContacts.cpp').read_text()
work = root / 'build/collision_owner_bridge'
work.mkdir(parents=True, exist_ok=True)
prototype = next(line.strip() for line in source.splitlines() if line.strip().startswith('using OwnerDispatch ='))
start = source.index('\tstatic void __fastcall OwnersHook(')
hook = source[start:source.index('\n\ttemplate<unsigned Site>', start)]
code = r'''
#include <cassert>
#include <cstdio>
struct hkpRigidBody {};
struct TESObjectREFR {};
static_assert(sizeof(void*) == 4);
PROTOTYPE
static OwnerDispatch s_ownerOriginal = nullptr;
static unsigned captures=0, originals=0;
static void* expectedListener;
static hkpRigidBody bodies[2];
static TESObjectREFR refs[2];
static bool originalRan=false, reenter=false;
static void CaptureOwners(float speed,hkpRigidBody* a,hkpRigidBody* b,TESObjectREFR* x,TESObjectREFR* y) {
 assert(!originalRan&&speed==-280.25f&&a==&bodies[0]&&b==&bodies[1]&&x==&refs[0]&&y==&refs[1]);
 ++captures;
}
HOOK
static void __fastcall Original(void* listener,void*,float speed,hkpRigidBody* a,hkpRigidBody* b,TESObjectREFR* x,TESObjectREFR* y) {
 assert(listener==expectedListener&&captures==originals+1);
 assert(speed==-280.25f&&a==&bodies[0]&&b==&bodies[1]&&x==&refs[0]&&y==&refs[1]);
 ++originals;
 if(reenter){reenter=false;reinterpret_cast<OwnerDispatch>(OwnersHook)(listener,speed,a,b,x,y);}
 originalRan=true;
}
int main() {
 int listener=42;expectedListener=&listener;
 s_ownerOriginal=reinterpret_cast<OwnerDispatch>(Original);
 volatile OwnerDispatch call=reinterpret_cast<OwnerDispatch>(OwnersHook);
 for(unsigned i=0;i<10000;++i){
  unsigned before,after;
  originalRan=false;reenter=(i==0);
  __asm mov before,esp
  call(&listener,-280.25f,&bodies[0],&bodies[1],&refs[0],&refs[1]);
  __asm mov after,esp
  assert(before==after&&originalRan&&captures==originals);
 }
 assert(originals==10001);
 puts("PASS Win32 production owner hook: ECX, all five arguments, stack balance, capture-before-original and reentry");
}
'''.replace('PROTOTYPE', prototype).replace('HOOK', hook)
(work / 'test.cpp').write_text(code)
project = '''<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations"><ProjectConfiguration Include="Release|Win32"><Configuration>Release</Configuration><Platform>Win32</Platform></ProjectConfiguration></ItemGroup>
  <PropertyGroup Label="Globals"><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration"><ConfigurationType>Application</ConfigurationType><PlatformToolset>v143</PlatformToolset></PropertyGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.props" />
  <PropertyGroup><OutDir>$(ProjectDir)bin\\</OutDir><IntDir>$(ProjectDir)obj\\</IntDir></PropertyGroup>
  <ItemDefinitionGroup><ClCompile><LanguageStandard>stdcpp17</LanguageStandard><Optimization>MaxSpeed</Optimization><RuntimeLibrary>MultiThreadedDLL</RuntimeLibrary><PreprocessorDefinitions>WIN32;_CONSOLE</PreprocessorDefinitions></ClCompile></ItemDefinitionGroup>
  <ItemGroup><ClCompile Include="test.cpp" /></ItemGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />
</Project>'''
(work / 'test.vcxproj').write_text(project)
windows_project = subprocess.check_output(['wslpath', '-w', str(work / 'test.vcxproj')], text=True).strip()
subprocess.run(['/mnt/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe',
                windows_project, '-p:Configuration=Release', '-p:Platform=Win32', '-verbosity:minimal'], check=True)
subprocess.run([str(work / 'bin/test.exe')], check=True)
