#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

using UInt8 = std::uint8_t;
using UInt16 = std::uint16_t;
using UInt32 = std::uint32_t;
#define __cdecl
struct NiMatrix33 { float cr[3][3]; };

static std::map<std::string, const char*> s_strings;
static const char* InternStub(const char* text)
{
	auto found = s_strings.find(text);
	if (found != s_strings.end()) return found->second;
	char* copy = new char[strlen(text) + 1];
	strcpy(copy, text);
	return s_strings[text] = copy;
}
static const std::uintptr_t kAddr_InternString = (std::uintptr_t)&InternStub;

struct NiNode;
struct NiAVObject {
	virtual ~NiAVObject() {}
	virtual NiNode* GetNiNode() { return nullptr; }
	const char* m_name = nullptr;
	NiMatrix33 rotation = {1,0,0, 0,1,0, 0,0,1};
	unsigned updates = 0;
	NiMatrix33& LocalRotate() { return rotation; }
};
#include "drivables/BicycleHandGrip.h"
#include "drivables/SeatNodeEpoch.h"
UInt32 Drivables::SeatNodeEpoch::g_current = 1;
struct NiNode : NiAVObject {
	NiAVObject** kids = nullptr;
	UInt16 end = 0;
	unsigned walks = 0;
	NiNode* GetNiNode() override { ++walks; return this; }
};
static const std::size_t kKidsOffset = offsetof(NiNode, kids);
static const std::size_t kKidsEndOffset = offsetof(NiNode, end);
static_assert(offsetof(NiAVObject, m_name) == 0x8, "the walk reads the name at +0x8");
struct Actor {
	NiNode* root;
	NiNode* GetRefNiNode() { return root; }
};
namespace Drivables {
	static void UpdateSceneObject(UInt8* node) { ++reinterpret_cast<NiAVObject*>(node)->updates; }
	static void Log(const char*, ...) {}
#include "BicycleHandGripFunctions.inc"
}

//an actor root holding both hands, each hand holding its finger joints
struct Skeleton {
	NiNode root;
	NiNode hands[2];
	NiAVObject* handKids[2][BicycleHandPose::kHandBones] = {};
	NiAVObject* rootKids[2] = { &hands[0], &hands[1] };
	Skeleton()
	{
		hands[0].m_name = InternStub("Bip01 L Hand");
		hands[1].m_name = InternStub("Bip01 R Hand");
		root.kids = rootKids;
		root.end = 2;
		for (unsigned side = 0; side < 2; ++side) {
			hands[side].kids = handKids[side];
			hands[side].end = BicycleHandPose::kHandBones;
		}
	}
	void Place(unsigned bone, NiAVObject* object)
	{
		object->m_name = InternStub(BicycleHandPose::kBones[bone].name);
		handKids[bone / BicycleHandPose::kHandBones][bone % BicycleHandPose::kHandBones] = object;
	}
};

struct Fixture {
	Skeleton skeleton;
	NiNode& root = skeleton.root;
	Actor actor{&skeleton.root};
	NiAVObject digits[BicycleHandPose::kBoneCount];
	NiNode (&hands)[2] = skeleton.hands;
	Drivables::BicycleHandGrip grip;
	Fixture() { for (unsigned i=0; i<BicycleHandPose::kBoneCount; ++i) skeleton.Place(i, &digits[i]); }
	void Apply(bool left=true, bool right=true) {
		Drivables::ApplyBicycleHandGrip(grip, &actor, actor.root, left, right);
	}
	void Restore() { Drivables::RestoreBicycleHandGrip(grip, &actor); }
};

int main()
{
	const NiMatrix33 identity = {1,0,0, 0,1,0, 0,0,1};
	Fixture f;
	for (unsigned frame=0; frame<500; ++frame) f.Apply();
	assert(f.root.walks == 1);
	assert(f.grip.hands[0] == &f.hands[0] && f.grip.hands[1] == &f.hands[1]);
	assert(f.grip.written == (1u << BicycleHandPose::kBoneCount)-1);
	f.Restore();
	for (auto& bone : f.digits) assert(!memcmp(&bone.rotation, &identity, sizeof identity));
	assert(!f.grip.written);
	f.Apply();
	f.Apply(false, true);
	for (unsigned i=0; i<BicycleHandPose::kHandBones; ++i)
		assert(!memcmp(&f.digits[i].rotation, &identity, sizeof identity));
	f.Apply(true, false);
	for (unsigned i=BicycleHandPose::kHandBones; i<BicycleHandPose::kBoneCount; ++i)
		assert(!memcmp(&f.digits[i].rotation, &identity, sizeof identity));
	f.Apply(false, false);
	assert(!f.grip.written);
	//an animation or weapon writer that supersedes us owns the new value
	f.Apply();
	const NiMatrix33 other = {0,-1,0, 1,0,0, 0,0,1};
	f.digits[0].rotation = other;
	f.Restore();
	assert(!memcmp(&f.digits[0].rotation, &other, sizeof other));
	f.Apply();
	f.Restore();
	assert(!memcmp(&f.digits[0].rotation, &other, sizeof other));
	//a new engine callback re-finds the joints, a rebuild under the same root never touches the old ones
	f.Apply();
	f.digits[0].rotation = identity;
	NiAVObject* rebuilt[BicycleHandPose::kBoneCount];
	for (unsigned i=0; i<BicycleHandPose::kBoneCount; ++i) {
		rebuilt[i] = new NiAVObject;
		f.skeleton.Place(i, rebuilt[i]);
	}
	f.grip.bones[0] = reinterpret_cast<NiAVObject*>(1);
	Drivables::SeatNodeEpoch::Begin();
	unsigned walks = f.root.walks;
	f.Restore();
	assert(f.root.walks == walks + 1);
	assert(!f.grip.written);
	for (unsigned i=0; i<BicycleHandPose::kBoneCount; ++i) assert(f.grip.bones[i] == rebuilt[i]);
	f.Apply();
	assert(f.root.walks == walks + 1);
	assert(!memcmp(&rebuilt[0]->rotation, BicycleHandPose::kBones[0].rotation, sizeof(NiMatrix33)));
	f.Restore();
	for (unsigned i=0; i<BicycleHandPose::kBoneCount; ++i) {
		assert(!memcmp(&rebuilt[i]->rotation, &identity, sizeof identity));
		f.skeleton.Place(i, &f.digits[i]);
		delete rebuilt[i];
	}
	Drivables::SeatNodeEpoch::Begin();
	//old pointers must not be touched after the scene root has changed
	f.Apply();
	f.grip.bones[0] = reinterpret_cast<NiAVObject*>(1);
	f.grip.hands[0] = reinterpret_cast<NiAVObject*>(1);
	Skeleton next;
	f.actor.root = &next.root;
	f.Restore();
	assert(!f.grip.written);
	NiAVObject replacement;
	next.Place(0, &replacement);
	f.Apply();
	assert(f.grip.written == 1);
	f.Restore();
	assert(!memcmp(&replacement.rotation, &identity, sizeof identity));
	f.Apply();
	Drivables::RestoreBicycleHandGrip(f.grip, nullptr);
	assert(!f.grip.written);
	std::puts("passed: grip restore, repeated passes, independent hands, competing writers, same-address rebuild, root replacement and missing bones");
}
