"""Run the production bone ledger and limb aim on an arm the clip stops keying, two passes a frame."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
rider = (ROOT/'drivables/RiderAnim.cpp').read_text()
header = (ROOT/'drivables/RiderAnim.h').read_text()
ledger = (ROOT/'drivables/RiderBoneLedger.cpp').read_text()

def section(text, start, end):
    pos = text.index(start)
    return text[pos:text.index(end, pos)]

types = section(header, '\tstruct BicycleRiderNodes', '\tstruct DriverTraceNode')
code = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "dynamics/RiderIK.h"
#define __thiscall
using UInt8 = unsigned char;
using UInt32 = std::uint32_t;
struct NiVector3 {float x, y, z; NiVector3(float a = 0, float b = 0, float c = 0) : x(a), y(b), z(c) {}};
struct NiMatrix33 {float cr[3][3]; operator const float*() const {return &cr[0][0];}};
struct Transform {NiMatrix33 rotate = {1, 0, 0, 0, 1, 0, 0, 0, 1}; NiVector3 translate;};
struct NiAVObject {
 NiAVObject* m_parent = nullptr; std::vector<NiAVObject*> children;
 Transform m_transformLocal, m_transformWorld;
};
using NiNode = NiAVObject;
struct Actor;
#include "drivables/SeatNodeEpoch.h"
UInt32 Drivables::SeatNodeEpoch::g_current = 1;
static void Multiply(NiMatrix33* a, NiMatrix33* out, NiMatrix33* b)
{
 NiMatrix33 r = {}; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) r.cr[i][j] += a->cr[i][k] * b->cr[k][j]; *out = r;
}
static NiVector3 Rotate(const NiMatrix33& m, NiVector3 v)
{
 return {m.cr[0][0]*v.x + m.cr[0][1]*v.y + m.cr[0][2]*v.z, m.cr[1][0]*v.x + m.cr[1][1]*v.y + m.cr[1][2]*v.z,
  m.cr[2][0]*v.x + m.cr[2][1]*v.y + m.cr[2][2]*v.z};
}
namespace Drivables {
const uintptr_t kAddr_MatrixMultiply = reinterpret_cast<uintptr_t>(&Multiply);
void UpdateSceneObject(UInt8* object)
{
 auto n = reinterpret_cast<NiAVObject*>(object); if (!n) return;
 if (auto p = n->m_parent) {
  Multiply(&p->m_transformWorld.rotate, &n->m_transformWorld.rotate, &n->m_transformLocal.rotate);
  NiVector3 v = Rotate(p->m_transformWorld.rotate, n->m_transformLocal.translate);
  n->m_transformWorld.translate = {p->m_transformWorld.translate.x + v.x, p->m_transformWorld.translate.y + v.y,
   p->m_transformWorld.translate.z + v.z};
 } else n->m_transformWorld = n->m_transformLocal;
 for (auto c : n->children) UpdateSceneObject(reinterpret_cast<UInt8*>(c));
}
''' + types + r'''
struct BicycleRider {
 BicycleRiderNodes nodes = {}; BicycleLegNodes legNodes = {};
 bool nodesResolved = false, legNodesResolved = false;
 UInt32 nodesEpoch = 0, legEpoch = 0;
 RiderBoneLedger ledger;
};
UInt32 s_frame = 0;
UInt32 RiderPoseFrame() {return s_frame;}
}
#include "drivables/RiderVisualDiag.h"
namespace RiderVisualDiag {
 unsigned outcomes[kBoneOutcomes];
 void Bone(Drivables::BicycleRider&, NiAVObject*, BoneOutcome outcome, float, UInt32) {outcomes[outcome]++;}
 float AngleDegrees(const NiMatrix33& a, const NiMatrix33& b)
 {
  float t = 0; for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) t += a.cr[k][i] * b.cr[k][i];
  float c = (t - 1) * 0.5f; c = c > 1 ? 1 : c < -1 ? -1 : c; return std::acos(c) * 57.29578f;
 }
}
''' + ledger[ledger.index('namespace Drivables {'):] + '''
namespace Drivables {
void Log(const char*, ...) {}
''' + section(rider, '\tstatic NiVector3 VectorSub(', '\tstatic bool BicycleRiderNodesReady(') + \
    section(rider, '\tstatic RiderIK::Vec3 ToIK(', '\t//elbows on upright bars') + r'''
}
using namespace Drivables;
static float Ortho(const NiMatrix33& m)
{
 float e = 0;
 for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
  float d = 0; for (int k = 0; k < 3; k++) d += m.cr[k][i] * m.cr[k][j];
  e = std::fmax(e, std::fabs(d - (i == j ? 1.0f : 0.0f)));
 }
 return e;
}
static float Gap(const NiMatrix33& a, const NiMatrix33& b)
{
 float e = 0; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) e = std::fmax(e, std::fabs(a.cr[i][j] - b.cr[i][j])); return e;
}
static NiMatrix33 Turn(float x, float y, float z)
{
 NiMatrix33 a = {1, 0, 0, 0, std::cos(x), -std::sin(x), 0, std::sin(x), std::cos(x)};
 NiMatrix33 b = {std::cos(y), 0, std::sin(y), 0, 1, 0, -std::sin(y), 0, std::cos(y)};
 NiMatrix33 c = {std::cos(z), -std::sin(z), 0, std::sin(z), std::cos(z), 0, 0, 0, 1};
 NiMatrix33 ab, abc; Multiply(&a, &ab, &b); Multiply(&ab, &abc, &c); return abc;
}
struct Arm {
 NiAVObject root, shoulder, upper, fore, hand;
 NiMatrix33 clip[3];
 BicycleRider r;
 Arm()
 {
  NiAVObject* chain[] = {&root, &shoulder, &upper, &fore, &hand};
  for (int i = 1; i < 5; i++) {chain[i]->m_parent = chain[i - 1]; chain[i - 1]->children.push_back(chain[i]);}
  root.m_transformLocal.translate = {100, -200, 30};
  shoulder.m_transformLocal.translate = {0, 0, 120};
  shoulder.m_transformLocal.rotate = Turn(.2f, -.1f, 1.1f);
  fore.m_transformLocal.translate = {17.36f, 0, 0};
  hand.m_transformLocal.translate = {18.13f, 0, 0};
  //a slightly skewed key, the drift seed the log showed at 0.0004
  clip[0] = Turn(.3f, .9f, -.4f); clip[0].cr[0][1] += 3e-4f;
  clip[1] = Turn(.1f, .2f, .95f); clip[1].cr[1][2] += 3e-4f;
  clip[2] = Turn(-.2f, .1f, .3f);
  Key();
  r.nodes.upperArmL = &upper; r.nodes.forearmL = &fore; r.nodes.handL = &hand;
  r.nodesResolved = true;
 }
 void Key()
 {
  upper.m_transformLocal.rotate = clip[0]; fore.m_transformLocal.rotate = clip[1]; hand.m_transformLocal.rotate = clip[2];
  UpdateSceneObject((UInt8*)&root);
 }
 NiVector3 Target(int frame) const
 {
  NiVector3 s = upper.m_transformWorld.translate;
  float a = frame * 0.05f;
  return {s.x + 20 + 4 * std::cos(a), s.y + 14 + 3 * std::sin(a), s.z - 12 + 2 * std::sin(a * .7f)};
 }
 void Pass(int frame, bool ledger)
 {
  ++s_frame; r.nodesEpoch = SeatNodeEpoch::g_current;
  if (ledger) BeginRiderBonePass(r);
  NiVector3 pole = {upper.m_transformWorld.translate.x, upper.m_transformWorld.translate.y - 30, upper.m_transformWorld.translate.z - 24};
  float miss = 0;
  bool solved = SolveRiderArm(&upper, &fore, &hand, Target(frame), pole, NiVector3(0, -1, 0), nullptr, miss, ledger ? &r : nullptr);
  assert(solved && miss < 0.05f);
 }
};
int main()
{
 //the clip keys the arm, then stops, two of our passes land in every frame
 Arm keyed, unkeyed, legacy;
 float worst = 0, worstLegacy = 0, worstRepeat = 0, worstAgree = 0;
 for (int frame = 0; frame < 4000; frame++) {
  SeatNodeEpoch::Begin();
  keyed.Key();
  if (frame < 50) {unkeyed.Key(); legacy.Key();}
  keyed.Pass(frame, true);
  unkeyed.Pass(frame, true);
  NiMatrix33 first = unkeyed.fore.m_transformLocal.rotate;
  unkeyed.Pass(frame, true);
  legacy.Pass(frame, false); legacy.Pass(frame, false);
  worstRepeat = std::fmax(worstRepeat, Gap(first, unkeyed.fore.m_transformLocal.rotate));
  worstAgree = std::fmax(worstAgree, Gap(keyed.fore.m_transformLocal.rotate, unkeyed.fore.m_transformLocal.rotate));
  for (NiAVObject* n : {&unkeyed.upper, &unkeyed.fore, &unkeyed.hand}) worst = std::fmax(worst, Ortho(n->m_transformLocal.rotate));
  for (NiAVObject* n : {&legacy.upper, &legacy.fore}) worstLegacy = std::fmax(worstLegacy, Ortho(n->m_transformLocal.rotate));
 }
 std::printf("unkeyed ortho %.6f repeat %.6f agree %.6f, legacy ortho %.6f\n", worst, worstRepeat, worstAgree, worstLegacy);
 //the clip's own skew is the floor, aims never add to it
 assert(worst < 1e-3f);
 //the second pass of a frame publishes what the first did
 assert(worstRepeat < 1e-4f);
 //an arm the clip stopped keying is posed from the last keyed pose, the same as a keyed one
 assert(worstAgree < 2e-3f);
 assert(worstLegacy < 1e-3f);

 //a fresh key is the new base, our last write is never put back over it
 Arm a;
 SeatNodeEpoch::Begin(); a.Pass(0, true);
 NiMatrix33 fresh = Turn(.5f, .4f, .3f);
 a.fore.m_transformLocal.rotate = fresh; UpdateSceneObject((UInt8*)&a.root);
 SeatNodeEpoch::Begin(); ++s_frame; a.r.nodesEpoch = SeatNodeEpoch::g_current; BeginRiderBonePass(a.r);
 assert(!Gap(a.fore.m_transformLocal.rotate, fresh));
 assert(a.r.ledger.restored & (1u << 5));
 assert(!(a.r.ledger.restored & (1u << 7)));

 //release puts the clip pose back on bones still holding our write
 Arm b;
 SeatNodeEpoch::Begin(); b.Pass(0, true);
 assert(Gap(b.fore.m_transformLocal.rotate, b.clip[1]) > 1e-3f);
 ReleaseRiderBones(b.r);
 assert(!Gap(b.fore.m_transformLocal.rotate, b.clip[1]) && !Gap(b.upper.m_transformLocal.rotate, b.clip[0]));
 assert(!b.r.ledger.committed && !b.r.ledger.previous);

 //a table not refreshed in this callback is never dereferenced
 Arm c;
 SeatNodeEpoch::Begin(); c.Pass(0, true);
 NiAVObject* gone = new NiAVObject; c.r.nodes.forearmL = gone; delete gone;
 SeatNodeEpoch::Begin(); ++s_frame; BeginRiderBonePass(c.r);
 assert(!c.r.ledger.restored);
 ReleaseRiderBones(c.r);
 std::puts("bone ledger ok");
}
'''
with tempfile.TemporaryDirectory() as work:
    source = Path(work)/'ledger.cpp'
    source.write_text(code)
    binary = Path(work)/'ledger'
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
