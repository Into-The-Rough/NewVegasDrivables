"""Run the outgoing rider rotations and the production quaternion blend against a replaceable scene tree."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
camera = (root / 'drivables/DriveCamera.cpp').read_text()


def function(name):
    match = re.search(r'^.*?\b' + name + r'\([^;{]*\)\s*\{', camera, re.M)
    start = match.start()
    end = match.end()
    depth = 1
    while depth:
        depth += (camera[end] == '{') - (camera[end] == '}')
        end += 1
    return camera[start:end]


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

using UInt8 = unsigned char;
struct TESObjectCELL {};
struct NiVector3 {float x{}, y{}, z{};};
struct NiMatrix33 {
    float cr[3][3] = {{1,0,0},{0,1,0},{0,0,1}};
    operator float*() {return &cr[0][0];}
    operator const float*() const {return &cr[0][0];}
};
struct NiFixedString {
    const char* name{};
    explicit operator bool() const {return name;}
    static NiFixedString Intern(const char* name) {return {name};}
};
struct NiAVObject {
    NiAVObject(const char* n, NiAVObject* parent=nullptr): name(n) {
        if (parent) parent->children.push_back(this);
    }
    const char* name;
    NiVector3 translation{4,7,11};
    NiMatrix33 rotation{};
    std::vector<NiAVObject*> children;
    NiMatrix33& LocalRotate() {return rotation;}
    NiAVObject* GetObjectByName(NiFixedString* key) {
        if (!std::strcmp(name,key->name)) return this;
        for (auto* child : children) if (auto* found=child->GetObjectByName(key)) return found;
        return nullptr;
    }
};
struct NiNode : NiAVObject {using NiAVObject::NiAVObject;};
struct Actor {
    TESObjectCELL* parentCell;
    NiNode* root;
    NiVector3 position{};
    NiNode* GetRefNiNode() const {return root;}
};
namespace Drivables {
constexpr auto kRiderPivotName = "##DrvRiderBody";
namespace VehicleProfiles {
    std::uint64_t generation = 5;
    auto LifetimeGeneration() {return generation;}
}
NiAVObject* expected;
unsigned updates;
void UpdateSceneObject(UInt8* object) {
    assert(reinterpret_cast<NiAVObject*>(object)==expected);
    ++updates;
}
struct CameraQuaternion {float w=1, x=0, y=0, z=0;};
'''
fixture += '\n'.join(function(name) for name in
                     ('CameraQuaternionFromMatrix', 'CameraQuaternionSlerp', 'CameraMatrixFromQuaternion', 'BlendCameraRotation'))
fixture += r'''
}
#define HORSE_EXIT_POSE_TEST
#include "drivables/HorseExitPose.cpp"

using namespace Drivables;
namespace Pose = HorseExitPose;
struct Skeleton {
    NiNode root{"Scene"};
    NiAVObject pivot{kRiderPivotName,&root}, wrapper{"Bip01 NonAccum",&pivot};
    NiAVObject pelvis{"Bip01 Pelvis",&wrapper}, spine{"Bip01 Spine",&wrapper};
    NiAVObject thigh{"Bip01 L Thigh",&pelvis}, calf{"Bip01 L Calf",&thigh}, foot{"Bip01 L Foot",&calf}, toe{"Bip01 L Toe0",&foot};
    NiAVObject spine1{"Bip01 Spine1",&spine}, spine2{"Bip01 Spine2",&spine1}, neck{"Bip01 Neck",&spine2};
    NiAVObject clav{"Bip01 R Clavicle",&neck}, arm{"Bip01 R UpperArm",&clav};
};
NiMatrix33 Turn(float angle, unsigned axis) {
    NiMatrix33 result;
    unsigned i = (axis+1)%3, j = (axis+2)%3;
    result.cr[i][i]=result.cr[j][j]=std::cos(angle);
    result.cr[j][i]=std::sin(angle);
    result.cr[i][j]=-result.cr[j][i];
    return result;
}
bool Same(const NiMatrix33& a, const NiMatrix33& b) {return !std::memcmp(&a,&b,sizeof(a));}
bool Near(float a, float b) {return std::fabs(a-b)<.00002f;}
void Expect(const NiAVObject& node, float angle, unsigned axis) {
    auto expected=Turn(angle,axis);
    for (int i=0;i<3;++i) for (int j=0;j<3;++j) assert(Near(node.rotation.cr[i][j], expected.cr[i][j]));
}
int main() {
    Skeleton s,other;
    TESObjectCELL cell;
    Actor player{&cell,&s.root};
    auto capture=[&](){return Pose::Capture(&player,&s.root,&s.pivot);};
    auto apply=[&](float elapsed){return Pose::Apply(&player,&s.root,&s.pivot,elapsed);};
    auto clear=[&](){Pose::Clear(&player,&s.root,&s.pivot);};
    expected=&s.wrapper;
    assert(apply(0)==-1);
    s.pelvis.rotation=Turn(.95f,2); s.spine.rotation=Turn(.8f,1);
    s.arm.rotation=Turn(-1.f,0); s.foot.rotation=Turn(.75f,0);
    assert(capture());
    assert(apply(0)==1 && updates==0);
    s.pelvis.rotation=Turn(.25f,2); s.spine.rotation=Turn(.1f,1);
    s.arm.rotation=Turn(-.25f,0); s.foot.rotation=Turn(.25f,0);
    float weight=apply(.09f);
    assert(Near(weight,.784f) && updates==1);
    Expect(s.pelvis,.25f+.70f*weight,2);
    Expect(s.spine,.1f+.7f*weight,1);
    Expect(s.arm,-.25f-.75f*weight,0);
    Expect(s.foot,.25f+.50f*weight,0);
    auto last=s.foot.rotation;
    player.position.x=3.f;
    for (int i=0;i<8;++i) assert(apply(.09f)==weight && Same(s.foot.rotation,last));
    assert(updates==1);
    s.arm.rotation=Turn(.5f,0);
    assert(apply(.09f)==weight && updates==2);
    Expect(s.arm,.5f-1.5f*weight,0);
    player.position.x=0.f;
    weight=apply(.18f); assert(Near(weight,.104f));
    Expect(s.foot,.25f+.5f*weight,0);
    assert(s.foot.translation.z==11 && s.wrapper.translation.z==11 && s.pivot.translation.z==11);
    s.pelvis.rotation=Turn(-1.3f,2);
    assert(apply(.4f)==0);
    Expect(s.arm,.5f,0); Expect(s.foot,.25f,0); Expect(s.pelvis,-1.3f,2);
    auto finishedUpdates=updates;
    assert(apply(.45f)==0 && updates==finishedUpdates);
    clear(); assert(apply(.46f)==-1 && updates==finishedUpdates);

    assert(capture());
    s.pelvis.rotation=Turn(.4f,2); s.spine.rotation=Turn(-.6f,1);
    assert(apply(.15f)==.5f);
    auto foreign=Turn(-.25f,2);
    s.pelvis.rotation=foreign;
    auto beforeClear=updates; clear();
    assert(updates==beforeClear && Same(s.pelvis.rotation,foreign));
    Expect(s.spine,-.6f,1);

    assert(capture()); s.pelvis.rotation=Turn(.4f,2); s.foot.rotation=Turn(.9f,0);
    assert(apply(.15f)==.5f);
    auto written=s.pelvis.rotation; player.root=&other.root;
    assert(Pose::Apply(&player,&other.root,&other.pivot,.2f)==-1);
    assert(Same(s.pelvis.rotation,written)); Expect(other.pelvis,0,2); player.root=&s.root;

    assert(capture()); s.spine.rotation=Turn(.2f,1); assert(apply(.06f)>0);
    NiAVObject replacement{"Bip01 Pelvis"};
    s.wrapper.children[0]=&replacement;
    assert(apply(.09f)==-1); Expect(replacement,0,2); Expect(s.spine,.2f,1);
    s.wrapper.children[0]=&s.pelvis;
    assert(capture()); ++VehicleProfiles::generation; assert(apply(0)==-1);
    assert(capture()); player.parentCell=nullptr; assert(apply(0)==-1); player.parentCell=&cell;
    assert(capture());
    NiAVObject alternate{"Bip01 L Foot"};
    s.calf.children[0]=&alternate; alternate.rotation=Turn(.71f,1);
    assert(apply(.1f)>0); Expect(alternate,.71f,1); clear(); s.calf.children[0]=&s.foot;

    float nan=std::numeric_limits<float>::quiet_NaN();
    s.spine.rotation.cr[0][0]=nan; assert(!capture());
    s.spine.rotation=Turn(.4f,1); s.spine.rotation.cr[2][0]=s.spine.rotation.cr[2][1]=s.spine.rotation.cr[2][2]=0.f;
    assert(!capture()); s.spine.rotation=Turn(.4f,1);
    s.arm.rotation.cr[0][0]=nan; assert(capture());
    s.arm.rotation=Turn(.65f,0); s.foot.rotation.cr[1][1]=nan;
    assert(apply(.1f)>0); Expect(s.arm,.65f,0); assert(std::isnan(s.foot.rotation.cr[1][1]));
    auto broken=s.foot.rotation; clear(); assert(Same(s.foot.rotation,broken));
}
'''
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp, 'pose.cpp')
    exe = Path(tmp, 'pose')
    source.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', '-I', str(root), str(source), '-o', str(exe)], check=True)
    subprocess.run([exe], check=True)
print('HorseExitPoseHarness passed')
