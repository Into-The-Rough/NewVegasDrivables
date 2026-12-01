"""Build and run the production clipping code on standalone D3D9 devices, never FNV."""
from pathlib import Path
import subprocess
from xml.sax.saxutils import escape

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/foliage_clip_trial'
MSBUILD=Path('/mnt/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe')


def windows(path):
    path=str(path.resolve())
    return path[5].upper()+':'+path[6:].replace('/','\\')


def main():
    WORK.mkdir(parents=True,exist_ok=True)
    project=WORK/'FoliageClipDeviceHarness.vcxproj'
    root=escape(windows(ROOT))
    project.write_text(f'''<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
<ItemGroup Label="ProjectConfigurations"><ProjectConfiguration Include="Release|Win32"><Configuration>Release</Configuration><Platform>Win32</Platform></ProjectConfiguration></ItemGroup>
<PropertyGroup Label="Globals"><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.Default.props" />
<PropertyGroup Label="Configuration"><ConfigurationType>Application</ConfigurationType><PlatformToolset>v143</PlatformToolset></PropertyGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.props" />
<PropertyGroup><OutDir>$(ProjectDir)</OutDir><IntDir>$(ProjectDir)obj\\</IntDir><TargetName>foliage_clip_device</TargetName></PropertyGroup>
<ItemDefinitionGroup><ClCompile><AdditionalIncludeDirectories>{root};{root}\\lib\\d3dx9\\include</AdditionalIncludeDirectories><LanguageStandard>stdcpp17</LanguageStandard><RuntimeLibrary>MultiThreadedDLL</RuntimeLibrary><Optimization>MaxSpeed</Optimization><UndefinePreprocessorDefinitions>NDEBUG</UndefinePreprocessorDefinitions></ClCompile><Link><AdditionalLibraryDirectories>{root}\\lib\\d3dx9\\lib</AdditionalLibraryDirectories><AdditionalDependencies>d3dx9.lib;user32.lib;%(AdditionalDependencies)</AdditionalDependencies><SubSystem>Console</SubSystem></Link></ItemDefinitionGroup>
<ItemGroup><ClCompile Include="{root}\\tests\\FoliageClipDeviceHarness.cpp"/><ClCompile Include="{root}\\drivables\\FoliageClipDevice.cpp"/></ItemGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />
</Project>''')
    build=subprocess.run([str(MSBUILD),windows(project),'-p:Configuration=Release','-p:Platform=Win32','-verbosity:minimal'],capture_output=True,text=True)
    (WORK/'device_build.log').write_text(build.stdout+build.stderr)
    if build.returncode:
        raise RuntimeError(build.stdout+build.stderr)
    for label,dll in [('native',r'C:\Windows\SysWOW64\d3d9.dll'),('dxvk',r'D:\SteamLibrary\steamapps\common\Fallout New Vegas\d3d9.dll')]:
        for version in ('vs_1_1','vs_2_0','vs_3_0'):
            name=label+'_'+version
            run=subprocess.run([str(WORK/'foliage_clip_device.exe'),dll,version],cwd=WORK,capture_output=True,text=True)
            (WORK/(name+'.log')).write_text(run.stdout+run.stderr)
            if run.returncode:
                raise RuntimeError(name+': '+run.stdout+run.stderr)
            print(name+': '+run.stdout.strip())


if __name__=='__main__':
    main()
