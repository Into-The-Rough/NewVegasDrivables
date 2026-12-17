"""Exercise the production spawn against BSTempEffectParticle's model ownership contract."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/TempParticle.cpp").read_text()
production = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include "drivables/TempParticle.h"

struct NiNode {};
class NiAVObject {};
class TESObjectCELL {};
static NiNode root;
static NiAVObject node;
static bool attached = true, loaded = true, visible = true;
static int uses = 1, live;

struct ModelLoader {
	static ModelLoader* GetSingleton()
	{
		static ModelLoader loader;
		return &loader;
	}

	NiNode* LoadModel(const char* path, unsigned base, bool model, bool, bool skip)
	{
		assert(!strcmp(path, "dust.nif") && !base && model);
		if (!loaded) return nullptr;
		if (!skip) ++uses;
		return &root;
	}
};

template<class T>
T ThisCall(unsigned address, TESObjectCELL*, unsigned child)
{
	assert(address == 0x456FC0 && child == 4);
	return attached ? &root : nullptr;
}

template<class T>
T CdeclCall(unsigned address, TESObjectCELL*, float, const char* path,
	Drivables::TempParticle::Matrix, Drivables::TempParticle::Point, float, unsigned flags, NiAVObject*)
{
	assert(address == 0x689210 && flags == 3);
	static std::remove_pointer_t<T> effect;
	assert(ModelLoader::GetSingleton()->LoadModel(path, 0, true, false, true));
	++live;
	effect.node = visible ? &node : nullptr;
	return &effect;
}
'''
test = r'''
int main()
{
	TESObjectCELL cell;
	auto spawn = [&]() { return Drivables::TempParticle::Spawn(&cell, "dust.nif", {}, {}, 1, 1); };
	attached = false;
	assert(!spawn() && uses == 1 && live == 0);
	attached = true;
	for (int i = 0; i < 32; ++i) {
		visible = i % 3 != 0;
		assert(spawn() == visible);
		assert(uses == live + 1);
	}
	while (live) {
		--live;
		--uses;
	}
	assert(uses == 1);
	loaded = false;
	assert(!spawn() && uses == 1 && live == 0);
}
'''
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "particles"
    subprocess.run(["g++", "-std=c++17", "-I", str(root), "-x", "c++", "-", "-o", str(exe)],
                   input=fixture + production + test, text=True, check=True)
    subprocess.run([exe], cwd=folder, check=True)
print("PASS particle model references across overlapping effects, failed nodes and teardown")
