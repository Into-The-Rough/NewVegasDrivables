"""Seat node lookups: the batched walk matches the engine's first-match search, and a
rebuild that reuses the root address re-resolves instead of touching freed children."""
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def extract(source, start, end):
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


def main():
    source = (ROOT / "drivables/RiderAnim.cpp").read_text()
    walk = extract(source, "\t//pre-order with the first match per name",
                   "\tstatic void RefreshBicycleRiderNodes(BicycleRider& r, NiNode* root);")
    walk = walk.replace("(UInt8*)node + 0xA0", "(UInt8*)node + kKidsOffset")
    walk = walk.replace("(UInt8*)node + 0xA6", "(UInt8*)node + kKidsEndOffset")
    hopper = extract(source, "\tstatic const char* const s_hopperSeatBoneNames[]",
                     "\tstatic bool HopperSeatTransformFinite(")
    build = ROOT / "build/seat-node-epoch"
    build.mkdir(parents=True, exist_ok=True)
    (build / "SeatNodeFunctions.inc").write_text(walk + hopper)
    harness = build / "SeatNodeEpochHarness.cpp"
    harness.write_text(HARNESS)
    executable = build / "seat-node-epoch-harness"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-Wno-unused-variable", "-Wno-invalid-offsetof",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
                    "-I", str(ROOT), "-I", str(build), str(harness), "-o", str(executable)], check=True)
    #the interned string table lives for the process, as the engine's does
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
    subprocess.run([str(executable)], check=True, env=env)
    print("SeatNodeEpochHarness passed")


HARNESS = r'''
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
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
static const std::uintptr_t kAddr_InternString = (std::uintptr_t)&InternStub;

static unsigned s_logs = 0;
static void Log(const char*, ...) { ++s_logs; }

struct NiNode;
struct NiAVObject
{
	virtual ~NiAVObject() {}
	virtual NiNode* GetNiNode() { return nullptr; }
	const char* m_name = nullptr;
	NiAVObject* m_parent = nullptr;
};
struct NiNode : NiAVObject
{
	NiNode* GetNiNode() override { return this; }
	NiAVObject** kids = nullptr;
	UInt16 capacity = 0;
	UInt16 end = 0;
};
static const std::size_t kKidsOffset = offsetof(NiNode, kids);
static const std::size_t kKidsEndOffset = offsetof(NiNode, end);
static_assert(offsetof(NiAVObject, m_name) == 0x8, "the walk reads the name at +0x8");

struct NiMatrix33 { float m[9]; };
struct NiVector3 { float x, y, z; };
#include "drivables/SeatNodeEpoch.h"
UInt32 Drivables::SeatNodeEpoch::g_current = 1;
namespace Drivables
{
#include "SeatNodeFunctions.inc"
}
using namespace Drivables;

static NiAVObject* Leaf(const char* name)
{
	NiAVObject* leaf = new NiAVObject;
	leaf->m_name = InternStub(name);
	return leaf;
}
static NiNode* Node(const char* name, std::vector<NiAVObject*> children)
{
	NiNode* node = new NiNode;
	node->m_name = name ? InternStub(name) : nullptr;
	node->capacity = node->end = (UInt16)(children.size() + 1);
	node->kids = new NiAVObject*[node->end]();
	for (std::size_t i = 0; i < children.size(); ++i) {
		node->kids[i] = children[i];
		children[i]->m_parent = node;
	}
	return node;
}
static void FreeChildren(NiNode* node)
{
	for (UInt16 i = 0; i < node->end; ++i) {
		NiAVObject* kid = node->kids[i];
		if (!kid) continue;
		if (NiNode* inner = kid->GetNiNode()) {
			FreeChildren(inner);
			delete[] inner->kids;
		}
		delete kid;
	}
	delete[] node->kids;
	node->kids = nullptr;
	node->end = node->capacity = 0;
}
static NiAVObject* EngineLookup(NiAVObject* object, const char* key)
{
	if (object->m_name == key) return object;
	NiNode* node = object->GetNiNode();
	if (!node) return nullptr;
	for (UInt16 i = 0; i < node->end; ++i)
		if (node->kids[i])
			if (NiAVObject* found = EngineLookup(node->kids[i], key)) return found;
	return nullptr;
}
static NiNode* HopperSkeleton(bool withToe)
{
	std::vector<NiAVObject*> bones;
	for (UInt32 i = 2; i < kHopperSeatBoneCount; ++i)
		if (withToe || strcmp(s_hopperSeatBoneNames[i], "Bip01 R Toe0"))
			bones.push_back(Leaf(s_hopperSeatBoneNames[i]));
	NiNode* pelvis = Node("Bip01 Pelvis", bones);
	return Node("Bip01 NonAccum", { pelvis });
}
static void Rebuild(NiNode* root, bool withToe)
{
	FreeChildren(root);
	NiNode* fresh = Node(nullptr, { HopperSkeleton(withToe), Leaf("Armour Shape") });
	root->kids = fresh->kids;
	root->end = fresh->end;
	root->capacity = fresh->capacity;
	for (UInt16 i = 0; i < root->end; ++i)
		if (root->kids[i]) root->kids[i]->m_parent = root;
	fresh->kids = nullptr;
	delete fresh;
}

int main()
{
	{
		NiNode* tree = Node("Root", {
			Node("A", { Leaf("Dup"), Node("B", { Leaf("Deep") }) }),
			Leaf("Dup"),
			Node(nullptr, { Leaf("Deep"), Leaf("Last") }) });
		static const char* const names[] = { "Dup", "Deep", "Last", "Root", "Missing", "Dup" };
		static const char* keys[6] = {};
		NiAVObject* out[6];
		FindNodes(tree, names, keys, 6, out);
		for (UInt32 i = 0; i < 6; ++i)
			assert(out[i] == EngineLookup(tree, InternStub(names[i])));
		assert(out[4] == nullptr && out[0] == out[5] && out[3] == tree);
		FreeChildren(tree);
		delete tree;
	}
	{
		NiNode* root = Node("Scene Root", {});
		Rebuild(root, true);
		assert(ResolveHopperSeatNodes(root));
		NiAVObject* before[kHopperSeatBoneCount];
		memcpy(before, s_hopperSeatNodes, sizeof before);
		unsigned readyLogs = s_logs;

		assert(ResolveHopperSeatNodes(root));
		assert(!memcmp(before, s_hopperSeatNodes, sizeof before));

		Rebuild(root, true);
		SeatNodeEpoch::Begin();
		assert(ResolveHopperSeatNodes(root));
		for (UInt32 i = 0; i < kHopperSeatBoneCount; ++i) {
			assert(s_hopperSeatNodes[i]);
			assert(s_hopperSeatNodes[i]->m_name == InternStub(s_hopperSeatBoneNames[i]));
			assert(s_hopperSeatNodes[i] == EngineLookup(root, InternStub(s_hopperSeatBoneNames[i])));
		}
		assert(s_logs == readyLogs);

		Rebuild(root, false);
		SeatNodeEpoch::Begin();
		assert(!ResolveHopperSeatNodes(root));
		assert(!ResolveHopperSeatNodes(root));

		FreeChildren(root);
		delete root;
	}
	puts("seat node epoch: walk matches the engine search, same-address rebuild re-resolved");
	return 0;
}
'''

if __name__ == "__main__":
    main()
