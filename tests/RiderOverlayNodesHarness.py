"""Rider overlay node neutralization: NVCS 360 Movement / leaning / diagonal / headtracking
controller nodes below Bip01 NonAccum are held at identity while the player is posed on a ride,
preserving HHRoot translation (high heels), real bones, scales, and vanilla skeletons."""
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def function_body(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    for item in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]', source[opening:], re.S):
        if item.group() == "{":
            depth += 1
        elif item.group() == "}":
            depth -= 1
            if not depth:
                return source[opening:opening + item.end()]
    raise AssertionError(signature)


def check_wiring():
    rider = (ROOT / "drivables/RiderAnim.cpp").read_text()
    horse = (ROOT / "drivables/HorseMount.cpp").read_text()
    seated = (ROOT / "drivables/SeatedBody.cpp").read_text()
    assert re.search(
        r"if\s*\(\s*IsPlayerRider\(actor\)\s*\)\s*RiderOverlayNodes::Neutralize\(r\.visualPivot\);\s*UpdateSceneObject\(\(UInt8\*\)r\.visualPivot\);",
        rider,
    ), "ApplyBicycleRiderVisual must neutralize player overlay nodes before UpdateSceneObject"
    assert re.search(
        r"if\s*\(\s*IsPlayerRider\(pc\)\s*\)\s*RiderOverlayNodes::Neutralize\(s_seatedRiderVisualPivot\);\s*UpdateSceneObject\(\(UInt8\*\)s_seatedRiderVisualPivot\);",
        rider,
    ), "ApplySeatedRiderVisual must neutralize player overlay nodes before UpdateSceneObject"
    apply = function_body(horse, "static bool ApplyVisualRider(Rider& r, Actor* rider)")
    neutralize = [m.start() for m in re.finditer(
        r"if\s*\(\s*r\.player\s*\)\s*Drivables::RiderOverlayNodes::Neutralize\(r\.visualPivot\);", apply)]
    update = [m.start() for m in re.finditer(
        r"Drivables::UpdateSceneObject\(\s*\(UInt8\*\)\s*r\.visualPivot\s*\);", apply)]
    assert len(neutralize) == 1 and update and neutralize[0] < min(update), \
        "HorseMount::ApplyVisualRider must neutralize player overlay nodes before UpdateSceneObject"
    assert re.search(
        r"if\s*\(\s*pose\.player\s*\)\s*RiderOverlayNodes::Neutralize\(pose\.pivot\);\s*UpdateSceneObject\(\(UInt8\*\)pose\.pivot\);",
        seated,
    ), "SeatedBody::Present must neutralize player overlay nodes before UpdateSceneObject"
    camera = (ROOT / "drivables/DriveCamera.cpp").read_text()
    update_cam = function_body(camera, "PlayerCameraUpdateHook(PlayerCharacter* pc, void*,")
    neutralize_cam = update_cam.find("RiderOverlayNodes::NeutralizeCamera")
    update_dirty = update_cam.find("UpdateSceneObject((UInt8*)node)")
    original_cam = update_cam.find("original(pc, arg1, arg2)")
    assert 0 <= neutralize_cam < update_dirty < original_cam, \
        "PlayerCameraUpdateHook must neutralize and update third-person camera overlay nodes before original camera update"


def main():
    check_wiring()
    build = ROOT / "build/rider-overlay-nodes"
    build.mkdir(parents=True, exist_ok=True)
    harness = build / "RiderOverlayNodesHarness.cpp"
    harness.write_text(HARNESS)
    executable = build / "rider-overlay-nodes-harness"
    subprocess.run(
        [
            "g++",
            "-std=c++17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer",
            "-g",
            "-DRIDER_OVERLAY_NODES_TEST",
            "-I",
            str(ROOT),
            str(harness),
            "-o",
            str(executable),
        ],
        check=True,
    )
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
    subprocess.run([str(executable)], check=True, env=env)
    print("RiderOverlayNodesHarness passed")


HARNESS = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <vector>

using UInt8 = std::uint8_t;
using UInt16 = std::uint16_t;
using UInt32 = std::uint32_t;
#define __cdecl

static std::map<std::string, const char*> s_strings;
static const char* InternStub(const char* text)
{
	auto found = s_strings.find(text);
	if (found != s_strings.end()) return found->second;
	char* copy = new char[strlen(text) + 1];
	strcpy(copy, text);
	return s_strings[text] = copy;
}

namespace Drivables
{
	static const std::uintptr_t kAddr_InternString = (std::uintptr_t)&InternStub;
	static unsigned s_logs = 0;
	static void Log(const char*, ...) { ++s_logs; }
}

struct NiVector3
{
	float x = 0, y = 0, z = 0;
};

struct NiMatrix33
{
	float cr[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	NiMatrix33() = default;
	NiMatrix33(float m00, float m01, float m02, float m10, float m11, float m12, float m20, float m21, float m22)
	{
		cr[0][0] = m00; cr[0][1] = m01; cr[0][2] = m02;
		cr[1][0] = m10; cr[1][1] = m11; cr[1][2] = m12;
		cr[2][0] = m20; cr[2][1] = m21; cr[2][2] = m22;
	}
};

struct NiTransform
{
	NiMatrix33 rotate;
	NiVector3 translate;
	float scale = 1.0f;
};

template <typename T>
struct NiTArray
{
	T* data = nullptr;
	UInt16 capacity = 0;
	UInt16 firstFreeEntry = 0;
	UInt16 Size() const { return firstFreeEntry; }
};

class NiNode;
class NiAVObject
{
public:
	virtual ~NiAVObject() = default;
	virtual NiNode* GetNiNode() { return nullptr; }
	const char* m_name = nullptr;
	NiTransform m_transformLocal;
	const char* GetName() const { return m_name; }
};

class NiNode : public NiAVObject
{
public:
	NiNode* GetNiNode() override { return this; }
	NiTArray<NiAVObject*> m_children;
};

#include "drivables/RiderOverlayNodes.cpp"

static NiAVObject* Leaf(const char* name)
{
	auto* leaf = new NiAVObject;
	leaf->m_name = InternStub(name);
	return leaf;
}

static NiNode* Node(const char* name, std::vector<NiAVObject*> children, float scale = 1.0f)
{
	auto* node = new NiNode;
	node->m_name = name ? InternStub(name) : nullptr;
	node->m_transformLocal.scale = scale;
	node->m_children.capacity = node->m_children.firstFreeEntry = (UInt16)children.size();
	if (!children.empty()) {
		node->m_children.data = new NiAVObject*[children.size()]();
		for (std::size_t i = 0; i < children.size(); ++i) node->m_children.data[i] = children[i];
	}
	return node;
}

static void FreeTree(NiAVObject* obj)
{
	if (!obj) return;
	if (NiNode* node = obj->GetNiNode()) {
		for (UInt16 i = 0; i < node->m_children.Size(); ++i) FreeTree(node->m_children.data[i]);
		delete[] node->m_children.data;
	}
	delete obj;
}

static NiMatrix33 YawMatrix(float rad)
{
	float c = std::cos(rad), s = std::sin(rad);
	return NiMatrix33(c, -s, 0, s, c, 0, 0, 0, 1);
}

static bool IsId(const NiMatrix33& m)
{
	return m.cr[0][0] == 1 && m.cr[0][1] == 0 && m.cr[0][2] == 0
		&& m.cr[1][0] == 0 && m.cr[1][1] == 1 && m.cr[1][2] == 0
		&& m.cr[2][0] == 0 && m.cr[2][1] == 0 && m.cr[2][2] == 1;
}

int main()
{
	using namespace Drivables::RiderOverlayNodes;

	assert(Neutralize(nullptr) == 0);

	//1. vanilla skeleton (no nvcs nodes) is untouched
	{
		NiNode* head = Node("Bip01 Head", {});
		head->m_transformLocal.rotate = YawMatrix(0.4f);
		NiNode* pelvis = Node("Bip01 Pelvis", { head });
		pelvis->m_transformLocal.translate = { 1, 2, 3 };
		NiNode* nonAccum = Node("Bip01 NonAccum", { pelvis });
		nonAccum->m_transformLocal.rotate = YawMatrix(-1.5707963f);
		NiNode* pivot = Node("##DrvRiderBody", { nonAccum, Leaf("ArmorShape") });

		assert(Neutralize(pivot) == 0);
		assert(Drivables::s_logs == 0);
		assert(pelvis->m_transformLocal.translate.x == 1 && pelvis->m_transformLocal.translate.z == 3);
		assert(!IsId(nonAccum->m_transformLocal.rotate));
		assert(!IsId(head->m_transformLocal.rotate));
		FreeTree(pivot);
	}

	//2. full nvcs skeleton: all 13 overlay nodes neutralized, HHRoot translate, real bones and scales preserved
	{
		NiNode* head = Node("Bip01 Head", {}, 1.05f);
		head->m_transformLocal.rotate = YawMatrix(0.25f);
		NiNode* headTrack = Node("PlayerHeadTracking", { head }, 1.01f);
		NiNode* headCont = Node("HeadCont", { headTrack }, 1.02f);
		NiNode* neck1 = Node("Bip01 Neck1", { headCont });
		NiNode* neck1Cont = Node("Neck1Cont", { neck1 });
		NiNode* clavL = Node("Bip01 L Clavicle", {});
		clavL->m_transformLocal.rotate = YawMatrix(0.5f);
		NiNode* neck = Node("Bip01 Neck", { neck1Cont, clavL });
		NiNode* neck0Cont = Node("Neck0Cont", { neck });
		NiNode* spine2 = Node("Bip01 Spine2", { neck0Cont });
		NiNode* spineTrack = Node("PlayerSpineTracking", { spine2 });
		NiNode* spn2Cont = Node("Spn2Cont", { spineTrack });
		NiNode* spine1 = Node("Bip01 Spine1", { spn2Cont });
		NiNode* spn1Cont = Node("Spn1Cont", { spine1 });
		NiNode* spine = Node("Bip01 Spine", { spn1Cont });
		NiNode* spn0Cont = Node("Spn0Cont", { spine });
		NiNode* pelvis = Node("Bip01 Pelvis", {});
		pelvis->m_transformLocal.translate = { 0, 0, 5.0f };
		pelvis->m_transformLocal.rotate = YawMatrix(0.3f);
		NiNode* pelCont = Node("PelCont", { pelvis });
		NiNode* hhRoot = Node("HHRoot", { pelCont, spn0Cont }, 1.03f);
		NiNode* corr2 = Node("360Corr2", { hhRoot });
		NiNode* corr1 = Node("360Corr1", { corr2 });
		NiNode* corr0 = Node("360Corr0", { corr1 }, 1.04f);
		NiNode* nonAccum = Node("Bip01 NonAccum", { corr0 });
		nonAccum->m_transformLocal.translate = { 0, 0, 67.77f };
		nonAccum->m_transformLocal.rotate = YawMatrix(-1.5707963f);
		NiNode* pivot = Node("##DrvRiderBody", { nonAccum });

		//negative-zero identity rest pose (as authored in NVCS Skeleton.nif) must not count as dirty
		pelCont->m_transformLocal.rotate = NiMatrix33(1, -0.0f, 0, 0, 1, -0.0f, 0, 0, 1);
		assert(Neutralize(pivot) == 0);
		assert(Drivables::s_logs == 0);

		//simulate 360 movement (180 deg backwards + translation offset + leaning) + smooth headtracking + high heels
		corr0->m_transformLocal.translate = { 12.0f, -8.0f, 0.0f };
		corr0->m_transformLocal.rotate = YawMatrix(1.57f);
		corr1->m_transformLocal.rotate = YawMatrix(0.2f);
		corr2->m_transformLocal.rotate = YawMatrix(3.14159f);
		hhRoot->m_transformLocal.translate = { 0.0f, 0.0f, 8.5f };
		hhRoot->m_transformLocal.rotate = YawMatrix(-1.57f);
		pelCont->m_transformLocal.rotate = YawMatrix(0.15f);
		spn0Cont->m_transformLocal.rotate = YawMatrix(0.15f);
		spn1Cont->m_transformLocal.rotate = YawMatrix(0.15f);
		spn2Cont->m_transformLocal.rotate = YawMatrix(-0.35f);
		spineTrack->m_transformLocal.rotate = YawMatrix(0.6f);
		neck0Cont->m_transformLocal.rotate = YawMatrix(0.4f);
		neck1Cont->m_transformLocal.rotate = YawMatrix(0.3f);
		headCont->m_transformLocal.rotate = YawMatrix(0.2f);
		headTrack->m_transformLocal.rotate = YawMatrix(0.5f);

		UInt32 cleared = Neutralize(pivot);
		assert(cleared == 13);
		assert(Drivables::s_logs == 1);

		//360Corr0 translate & rotate cleared
		assert(corr0->m_transformLocal.translate.x == 0 && corr0->m_transformLocal.translate.y == 0 && corr0->m_transformLocal.translate.z == 0);
		assert(IsId(corr0->m_transformLocal.rotate));
		//all 12 other overlay rotations cleared
		for (NiNode* n : { corr1, corr2, hhRoot, pelCont, spn0Cont, spn1Cont, spn2Cont, spineTrack, neck0Cont, neck1Cont, headCont, headTrack })
			assert(IsId(n->m_transformLocal.rotate));
		//HHRoot translate (high heels) preserved
		assert(hhRoot->m_transformLocal.translate.z == 8.5f);
		//real bones untouched
		assert(nonAccum->m_transformLocal.translate.z == 67.77f && !IsId(nonAccum->m_transformLocal.rotate));
		assert(pelvis->m_transformLocal.translate.z == 5.0f && !IsId(pelvis->m_transformLocal.rotate));
		assert(!IsId(clavL->m_transformLocal.rotate));
		assert(!IsId(head->m_transformLocal.rotate));
		//scales untouched
		assert(corr0->m_transformLocal.scale == 1.04f);
		assert(hhRoot->m_transformLocal.scale == 1.03f);
		assert(headCont->m_transformLocal.scale == 1.02f);
		assert(headTrack->m_transformLocal.scale == 1.01f);
		assert(head->m_transformLocal.scale == 1.05f);

		//second pass is a clean no-op
		assert(Neutralize(pivot) == 0);
		assert(Drivables::s_logs == 1);

		//rebuilding the tree (free + fresh nodes) never touches stale pointers under ASan
		FreeTree(pivot);
		NiNode* freshCorr2 = Node("360Corr2", {});
		freshCorr2->m_transformLocal.rotate = YawMatrix(2.0f);
		NiNode* freshPivot = Node("##DrvRiderBody", { Node("Bip01 NonAccum", { freshCorr2 }) });
		assert(Neutralize(freshPivot) == 1);
		assert(IsId(freshCorr2->m_transformLocal.rotate));
		assert(Drivables::s_logs == 1);
		FreeTree(freshPivot);
	}

	//3. 3rd Person Procedural Movement (3PLean) body overlay nodes & NaN/Inf sanitization
	{
		float qnan = std::numeric_limits<float>::quiet_NaN();
		float pinf = std::numeric_limits<float>::infinity();
		NiNode* neck1 = Node("Bip01 Neck1", {});
		NiNode* neck1Cont = Node("Neck1Cont", { neck1 });
		NiNode* neck1Inrt = Node("Neck1ContInrt", { neck1Cont });
		NiNode* spn2Cont = Node("Spn2Cont", { neck1Inrt });
		NiNode* spn2Inrt = Node("Spn2ContInrt", { spn2Cont });
		NiNode* spn1Cont = Node("Spn1Cont", { spn2Inrt });
		NiNode* spn1Inrt = Node("Spn1ContInrt", { spn1Cont });
		NiNode* spn0Cont = Node("Spn0Cont", { spn1Inrt });
		NiNode* spn0Inrt = Node("Spn0ContInrt", { spn0Cont });
		NiNode* hhRoot = Node("HHRoot", { spn0Inrt }, 1.03f);
		NiNode* corr0 = Node("360Corr0", { hhRoot });
		NiNode* corr0Inrt = Node("360Corr0Inrt", { corr0 });
		NiNode* rootCtrl = Node("RootControl", { corr0Inrt });
		NiNode* nonAccum = Node("Bip01 NonAccum", { rootCtrl });
		NiNode* pivot = Node("##DrvRiderBody", { nonAccum });

		hhRoot->m_transformLocal.translate = { 0.0f, 0.0f, 7.5f };
		rootCtrl->m_transformLocal.rotate = NiMatrix33(qnan, 0, 0, 0, 1, 0, 0, 0, 1);
		corr0Inrt->m_transformLocal.translate = { pinf, qnan, 0.0f };
		corr0Inrt->m_transformLocal.rotate = YawMatrix(0.8f);
		spn0Inrt->m_transformLocal.rotate = YawMatrix(-0.4f);
		spn1Inrt->m_transformLocal.rotate = YawMatrix(0.2f);
		spn2Inrt->m_transformLocal.rotate = YawMatrix(0.3f);
		neck1Inrt->m_transformLocal.rotate = NiMatrix33(1, 0, 0, 0, qnan, 0, 0, 0, 1);
		neck1Inrt->m_transformLocal.translate = { 0.0f, qnan, 0.0f };
		neck1Inrt->m_transformLocal.scale = qnan;

		assert(Neutralize(pivot) == 6);
		assert(IsId(rootCtrl->m_transformLocal.rotate));
		assert(corr0Inrt->m_transformLocal.translate.x == 0 && corr0Inrt->m_transformLocal.translate.y == 0 && corr0Inrt->m_transformLocal.translate.z == 0);
		assert(IsId(corr0Inrt->m_transformLocal.rotate));
		for (NiNode* n : { spn0Inrt, spn1Inrt, spn2Inrt, neck1Inrt })
			assert(IsId(n->m_transformLocal.rotate));
		assert(neck1Inrt->m_transformLocal.translate.y == 0 && neck1Inrt->m_transformLocal.scale == 1.0f);
		assert(hhRoot->m_transformLocal.translate.z == 7.5f && hhRoot->m_transformLocal.scale == 1.03f);
		assert(Neutralize(pivot) == 0);
		FreeTree(pivot);
	}

	//4. 3PLean camera overlay chain above Camera3rd
	{
		assert(NeutralizeCamera(nullptr) == 0);
		float qnan = std::numeric_limits<float>::quiet_NaN();
		float ninf = -std::numeric_limits<float>::infinity();

		NiNode* cam3rd = Node("Camera3rd", {});
		cam3rd->m_transformLocal.translate = { 0, 0, 120.0f };
		NiNode* camZ = Node("CamContZ", { cam3rd });
		NiNode* camInt = Node("CamContInt", { camZ });
		NiNode* camBob = Node("CamContBob", { camInt });
		NiNode* root = Node("Scene Root", { Node("Bip01", { camBob }) });

		NiNode* dirty[kCameraNodeCount] = {};
		assert(NeutralizeCamera(root, dirty, kCameraNodeCount) == 0);
		assert(!dirty[0]);

		camBob->m_transformLocal.translate = { 0, 0, qnan };
		camInt->m_transformLocal.translate = { 0, 0, 8.0f };
		camZ->m_transformLocal.translate = { 0, 0, ninf };
		camZ->m_transformLocal.rotate = YawMatrix(0.5f);
		assert(NeutralizeCamera(root, dirty, kCameraNodeCount) == 3);
		assert(dirty[0] == camBob && !dirty[1] && !dirty[2]);
		for (NiNode* n : { camBob, camInt, camZ }) {
			assert(n->m_transformLocal.translate.x == 0 && n->m_transformLocal.translate.y == 0 && n->m_transformLocal.translate.z == 0);
			assert(IsId(n->m_transformLocal.rotate));
		}
		assert(cam3rd->m_transformLocal.translate.z == 120.0f);

		//only leaf CamContZ dirty -> reports CamContZ as sole dirty root
		dirty[0] = dirty[1] = dirty[2] = nullptr;
		camZ->m_transformLocal.translate = { 0, 0, -14.0f };
		assert(NeutralizeCamera(root, dirty, kCameraNodeCount) == 1);
		assert(dirty[0] == camZ && !dirty[1]);
		assert(camZ->m_transformLocal.translate.z == 0);
		assert(NeutralizeCamera(root, dirty, kCameraNodeCount) == 0);
		FreeTree(root);
	}

	puts("rider overlay nodes: nvcs + 3plean body/camera neutralized, NaN sanitized, high heels/real bones/scales/vanilla preserved");
	return 0;
}
'''

if __name__ == "__main__":
    main()
