"""Run the production contact callback in a standalone Win32 process, without FNV."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/HavokPhysics.cpp').read_text()
work = root/'build/oval_launch_20260910/contact_callback'
work.mkdir(parents=True, exist_ok=True)


def section(start, end):
    at = source.index(start)
    return source[at:source.index(end, at)]


code = r'''
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "dynamics/ContactFilter.h"
using UInt8=std::uint8_t;using SInt8=std::int8_t;using UInt16=std::uint16_t;using UInt32=std::uint32_t;
static_assert(sizeof(void*)==4);
struct hkVector4 {float x,y,z,w;};
struct hkpMotion {
    enum {kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5};
    UInt8 prefix[0x10];
    struct {
        UInt8 transform[0x40];
        struct {hkVector4 centerOfMass0,centerOfMass1;UInt8 tail[0x30];} sweptTransform;
        UInt8 tail[0x20];
    } motionState;
    float inertia[3],bodyMassInv;
    hkVector4 linVelocity,angVelocity;
    UInt8 tail[0x50];
};
struct hkpRigidBody {UInt8 prefix[0xE0];hkpMotion motion;UInt8 tail[0x20];};
struct hkCdBody;
namespace RaceActorCollision {
 bool active=false;
 bool IgnorePair(const hkCdBody*,const hkCdBody*) {return active;}
}
namespace SeatedCorpse {
 bool active=false;
 bool IgnorePair(const hkCdBody*,const hkCdBody*) {return active;}
}
#include "internal/HavokContactEvent.h"
static_assert(sizeof(hkpRigidBody)==0x240);
static_assert(offsetof(hkpRigidBody,motion)==0xE0);
static_assert(offsetof(hkpMotion,motionState)==0x10);
static_assert(offsetof(hkpMotion,linVelocity)==0xD0);
static_assert(offsetof(hkpMotion,angVelocity)==0xE0);
namespace TyreContactPartners {
    bool Accepts(const void*) {return true;}
    bool TyreKey(const void*) {return false;}
    bool Meets(const void*,const void*,const void*,bool,const void*) {return true;}
}
namespace StuntRims {
    bool Ghost(const void*) {return false;}
}
namespace SupportContactDiagnostics {
    static unsigned calls=0;
    static bool sideA=false,rejected=false,prior=false,toi=false;
    static const HavokContact::Point* point=nullptr;
    void Capture(const hkpRigidBody*,const hkpRigidBody*,const HavokContact::Point* p,
        bool a,bool reject,bool previous,bool isToi) {
        ++calls;point=p;sideA=a;rejected=reject;prior=previous;toi=isToi;
    }
}
namespace TrackedRollTrace {
    void CaptureContact(const hkpRigidBody*,const hkpRigidBody*,const hkCdBody*,const hkCdBody*,
        const HavokContact::Point*,bool,bool,bool) {}
}
namespace PedestrianImpact {
    static unsigned calls = 0;
    static void* hull = nullptr;
    static void* body = nullptr;
    static const float* point = nullptr;
    void Capture(hkpRigidBody* h, hkpRigidBody* b, const float* p) { ++calls; hull=h; body=b; point=p; }
}
namespace LooseBodies {
    static unsigned calls=0;
    static const UInt8* other=nullptr;
    static unsigned layer=0;
    static const float* point=nullptr;
    void NoteContact(const UInt8*,const UInt8* o,unsigned l,const float* p) {++calls;other=o;layer=l;point=p;}
}
constexpr unsigned kContactListenerSlotCount=9,kFunc_CdBodyRoot=0x624020;
SLOT
static HkContactListenerSlot s_hkListenerSlots[kContactListenerSlotCount];
static volatile LONG s_hkTelemetrySlot=-1,s_hkContactSeen=0,s_hkContactBiped=0,
    s_hkContactRagdoll=0,s_hkContactRejected=0,s_hkContactCaptureState=0,s_hkTouchBody=0;
constexpr float kTouchStep=1.0f/60.0f;
constexpr UInt32 kBipedPartnerSlots=8;
static volatile LONG s_hkSlotBipedPartners[kContactListenerSlotCount][kBipedPartnerSlots]={};
static volatile LONG s_hkBipedWorldGen=0;
static UInt32 s_hkBipedFrame[kBipedPartnerSlots]={},s_hkBipedFrameCount=0;
static UInt8 s_hkContactSlot=0xFF;
struct TESObjectREFR {UInt32 refID=0;};
constexpr UInt32 kStubBipedRefID=0x00123456;
static TESObjectREFR s_stubBipedRef{kStubBipedRefID};
static TESObjectREFR* HkWorldObjGetParentRef(UInt8* body){return body?&s_stubBipedRef:nullptr;}
CAPTURE
static HkContactCapture s_hkContactCapture;
template<class T> T ThisCall(UInt32 address,UInt8* body){
    assert(address==0x624020);
    //the native primitive walks child cd bodies to their root through +0x0c
    while(auto parent=*(UInt8**)(body+0x0C))body=parent;
    return (T)body;
}
CALLBACK
static unsigned cases=0;
static void Run(unsigned slotIndex,unsigned layer,unsigned motion,unsigned mode,bool reverse,bool expected,
    float gap=-6.01f,float height=-37.63f,unsigned addType=1,bool priorReject=false){
    alignas(16) UInt8 hull[0x240]={},other[0x240]={},ev[0x40]={},child[0x20]={};
    hull[0x20]=other[0x20]=(UInt8)-16;
    hull[0x28]=other[0x28]=1;
    hull[0x2C]=35;other[0x2C]=(UInt8)layer;
    hull[0xE8]=2;other[0xE8]=(UInt8)motion;
    *(UInt16*)(hull+0xAA)=*(UInt16*)(other+0xAA)=65535;
    *(unsigned short*)(other+0x2E)=0x02E9;
    *(UInt8**)(child+0x0C)=other+0x10;
    HavokContact::Point point={{4364.78f,6156.28f,height,0},{-.709f,.360f,.607f,gap}};
    auto originalPoint=point;
    UInt8 originalHull[sizeof(hull)],originalOther[sizeof(other)];
    std::memcpy(originalHull,hull,sizeof(hull));std::memcpy(originalOther,other,sizeof(other));
    *(UInt8**)(ev+0)=reverse?child:hull+0x10;
    *(UInt8**)(ev+4)=reverse?hull+0x10:child;
    *(UInt32*)(ev+8)=addType;
    *(UInt8**)(ev+0x0C)=hull;
    *(HavokContact::Point**)(ev+0x10)=&point;
    *(UInt32*)(ev+0x20)=priorReject?1u:0u;
    auto& slot=s_hkListenerSlots[slotIndex];slot={};slot.body=hull;slot.mode=mode;
    //odd slots are driven bodies, even ones bumped parked hulls, only driven hulls report partners
    slot.proxyRefID=slotIndex&1?0xFF000801u:0;LooseBodies::calls=0;
    s_hkTelemetrySlot=0;s_hkContactCaptureState=0;s_hkContactCapture={};
    s_hkContactSeen=s_hkContactBiped=s_hkContactRagdoll=s_hkContactRejected=0;
    s_hkTouchBody=0;PedestrianImpact::calls=0;SupportContactDiagnostics::calls=0;
    std::memset((void*)s_hkSlotBipedPartners,0,sizeof(s_hkSlotBipedPartners));
    HkContactAdded(&slot,nullptr,ev);
    assert(s_hkSlotBipedPartners[slotIndex][0]==(slot.proxyRefID&&expected&&layer==8?(LONG)kStubBipedRefID:0));
    assert(PedestrianImpact::calls==(layer==29&&!expected?1u:0u));
    assert(LooseBodies::calls==(slot.proxyRefID&&!expected?1u:0u));
    if(LooseBodies::calls) {
        assert(LooseBodies::other==other && LooseBodies::layer==layer);
        assert(LooseBodies::point==point.position);
    }
    if(PedestrianImpact::calls) {
        assert(PedestrianImpact::hull==hull && PedestrianImpact::body==other);
        assert(PedestrianImpact::point==point.position);
    }
    assert(*(UInt32*)(ev+0x20)==(expected||priorReject?1u:0u));
    assert(!std::memcmp(&point,&originalPoint,sizeof(point)));
    assert(!std::memcmp(hull,originalHull,sizeof(hull)));
    assert(!std::memcmp(other,originalOther,sizeof(other)));
    assert(SupportContactDiagnostics::calls==(slotIndex==0&&motion==5?1u:0u));
    if(SupportContactDiagnostics::calls) {
        assert(SupportContactDiagnostics::point==&point);
        assert(SupportContactDiagnostics::sideA==!reverse);
        assert(SupportContactDiagnostics::rejected==expected);
        assert(SupportContactDiagnostics::prior==priorReject);
        assert(SupportContactDiagnostics::toi==(addType==0));
    }
    assert(s_hkTouchBody==(slotIndex==0&&layer!=8&&!expected&&gap<=0?(LONG)hull:0));
    assert(s_hkContactRejected==(slotIndex==0&&expected?1:0));
    assert(s_hkContactRagdoll==(slotIndex==0&&layer==29?1:0));
    assert(slot.body==hull && hull[0x2C]==35 && other[0x2C]==layer);
    assert(slot.bumpCandidate==(!expected && motion==4 ? (LONG)other : 0));
    auto& neighbour=s_hkListenerSlots[(slotIndex+1)%kContactListenerSlotCount];
    LONG pending=neighbour.bumpCandidate;
    HkContactAdded(&slot,nullptr,ev);
    assert(neighbour.bumpCandidate==pending);
    if(slotIndex==0&&layer!=8&&!expected){
        assert(s_hkContactCaptureState==1);
        assert(s_hkContactCapture.otherBody==(UInt32)other);
        assert(s_hkContactCapture.layer==layer&&s_hkContactCapture.group==0x02E9);
        assert(s_hkContactCapture.oursSide==(reverse?1u:0u));
    }
    else assert(s_hkContactCaptureState==0);
    *(UInt32*)(ev+0x20)=0;*(UInt8**)(ev+0x0C)=other;
    unsigned captures=PedestrianImpact::calls;
    HkContactAdded(&slot,nullptr,ev);
    assert(PedestrianImpact::calls==captures);
    assert(*(UInt32*)(ev+0x20)==0);
    ++cases;
}
int main(){
    for(unsigned slot=0;slot<kContactListenerSlotCount;++slot)
    for(unsigned mode=0;mode<=2;++mode)
    for(unsigned layer=1;layer<44;++layer)
    for(unsigned motion=0;motion<=9;++motion)
    for(unsigned reverse=0;reverse<2;++reverse){
        //layer and motion numbers are the pc engine contract, not a copy of Reject
        bool reject=mode!=0 && layer==8 && (mode==2 || motion==4 || motion==5);
        Run(slot,layer,motion,mode,reverse!=0,reject);
    }
    for(unsigned slot=0;slot<kContactListenerSlotCount;++slot)
    for(unsigned mode=0;mode<=2;++mode)
    for(unsigned layer : {1u,13u,17u})
    for(unsigned reverse=0;reverse<2;++reverse)
    for(unsigned type : {0u,1u})
    for(bool prior : {false,true})
    for(float gap : {-0.2f,0.0f,0.9f,10.0f})
    for(float height : {-8.0f,0.0f,20.0f})
        Run(slot,layer,5,mode,reverse!=0,false,gap,height,type,prior);
    RaceActorCollision::active=true;
    for(unsigned slot=0;slot<kContactListenerSlotCount;++slot)
    for(unsigned layer : {8u,29u,30u})
    for(bool reverse : {false,true}) Run(slot,layer,1,0,reverse,true);
    RaceActorCollision::active=false;
    //a body held dead in its seat is refused by its own hull on every layer pairing the caller hands over
    SeatedCorpse::active=true;
    for(unsigned slot=0;slot<kContactListenerSlotCount;++slot)
    for(unsigned layer : {8u,29u,30u})
    for(bool reverse : {false,true}) Run(slot,layer,1,0,reverse,true);
    SeatedCorpse::active=false;
    HkContactAdded(nullptr,nullptr,nullptr);
    puts("PASS Win32 production callback: fixed hull contacts retained across gaps/heights/body sides/add types, prior rejection preserved, contact/body data unchanged, diagnostics and biped filtering intact");
    printf("%u contact cases across player, seven opponents and coast\n",cases);
}
'''
code = code.replace('SLOT', section('\tstruct HkContactListenerSlot', '\n\tstatic HkContactListenerSlot s_hkListenerSlots'))
code = code.replace('CAPTURE', section('\tstruct HkContactCapture', '\n\tstatic volatile LONG s_hkContactCaptureState'))
code = code.replace('CALLBACK', section('\tstatic ContactFilter::Side HkSideFromCdBody', '\n\tstatic UInt32 s_hkListenerVtbl'))
(work/'test.cpp').write_text(code)
windows_root = subprocess.check_output(['wslpath', '-w', str(root)], text=True).strip()
project = f'''<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations"><ProjectConfiguration Include="Release|Win32"><Configuration>Release</Configuration><Platform>Win32</Platform></ProjectConfiguration></ItemGroup>
  <PropertyGroup Label="Globals"><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration"><ConfigurationType>Application</ConfigurationType><PlatformToolset>v143</PlatformToolset></PropertyGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.props" />
  <PropertyGroup><OutDir>$(ProjectDir)bin\\</OutDir><IntDir>$(ProjectDir)obj\\</IntDir></PropertyGroup>
  <ItemDefinitionGroup><ClCompile><LanguageStandard>stdcpp17</LanguageStandard><Optimization>MaxSpeed</Optimization><RuntimeLibrary>MultiThreadedDLL</RuntimeLibrary><AdditionalIncludeDirectories>{windows_root}</AdditionalIncludeDirectories><PreprocessorDefinitions>WIN32;_CONSOLE</PreprocessorDefinitions></ClCompile></ItemDefinitionGroup>
  <ItemGroup><ClCompile Include="test.cpp" /></ItemGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />
</Project>'''
(work/'test.vcxproj').write_text(project)
windows_project = subprocess.check_output(['wslpath', '-w', str(work/'test.vcxproj')], text=True).strip()
subprocess.run(['/mnt/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe',
                windows_project, '-p:Configuration=Release', '-p:Platform=Win32', '-verbosity:minimal'], check=True)
subprocess.run([str(work/'bin/test.exe')], check=True)
