"""Exercise flight visuals across skeleton swaps, reentry, missing meshes and camera overrides."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/WingsuitRuntime.cpp").read_text()
flight = source[source.index("struct WingEffects {"):source.index("static void ClearBodyPivot")]
visibility = source[source.index("struct Visibility {"):source.index("static Visibility s_arms")]
fixture = r'''
#include <cassert>
#include "dynamics/WingsuitDynamics.h"
using namespace Drivables;
float s_flutterPhase;
unsigned searches;
struct NiFixedString {
	const char* name;
	static NiFixedString Intern(const char* name) {return {name};}
	operator bool() const {return name != nullptr;}
};
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct { bool active = true; float flightTime = 0; } s_state;
unsigned s_animEpoch, loaded, released, clones, stale;
bool s_splicing, missing;
float s_retryAt;
struct NiNode;
struct NiAVObject {
	static constexpr unsigned kNiFlag_Hidden = 1;
	NiNode* m_parent = nullptr;
	unsigned m_flags = 0, refs = 0;
	NiAVObject* GetObjectByName(NiFixedString*);
	struct Vec { float x,y,z; } position;
	Vec& LocalTranslate() { return position; }
	unsigned& LocalRotate() { return m_flags; }
	void SetHidden(bool h) { m_flags = (m_flags & ~1u) | h; }
} objects[8], *s_wings, ripples[4];
NiAVObject* NiAVObject::GetObjectByName(NiFixedString* key) {
	++searches;
	return &ripples[key->name[13] - '0'];
}
struct NiFloatInterpolator : NiAVObject {
	bool data = false;
	float value = 0;
} rates[2];
NiFloatInterpolator* VapourRate(NiAVObject*, const char* name) {
	++searches;
	return &rates[name[14] == 'L' ? 0 : 1];
}
template<class T> void NiReplaceObject(T** out, T* obj) {
	assert(!*out && obj);
	*out = obj;
	++obj->refs;
}
void NiReleaseObject(NiAVObject* obj) { assert(obj->refs > 0); --obj->refs; }
struct NiNode : NiAVObject {
	NiAVObject* child = nullptr;
	NiAVObject* Clone() { return &objects[clones++]; }
	void AddObject(NiAVObject* obj, bool) {
		assert(!obj->m_parent && !child);
		obj->m_parent = this;
		NiReplaceObject(&child, obj);
		if (stale == 2) ++s_animEpoch;
	}
	void RemoveObject(NiAVObject* obj) {
		assert(obj->m_parent == this && child == obj);
		obj->m_parent = nullptr;
		child = nullptr;
		NiReleaseObject(obj);
	}
} oldRig, newRig, model;
struct PlayerCharacter {
	NiNode* root = &oldRig;
	static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
NiNode* PlayerSceneRoot(PlayerCharacter* pc) { return pc->root; }
NiNode* WingSocket(NiNode* root) { return root; }
struct ModelLoader {
	static ModelLoader* GetSingleton() { static ModelLoader loader; return &loader; }
	NiNode* LoadModel(const char*, int, bool, bool, bool) {
		++loaded;
		if (stale == 1) ++s_animEpoch;
		return missing ? nullptr : &model;
	}
};
constexpr unsigned kAddr_MatrixFromEuler = 1;
constexpr const char* kWingsModelPath = "wings";
template<class T, class... Args> void ThisCall(unsigned address, Args...) {
	if (address == 0x445300) ++released;
	else assert(address == kAddr_MatrixFromEuler);
}
void Log(const char*, ...) {}
void UpdateSceneObject(UInt8*) {}
''' + flight + visibility + r'''
int main() {
	SpliceWings(&player);
	SpliceWings(&player);
	assert(loaded == 1 && released == 1 && clones == 1 && oldRig.child == &objects[0]);
	s_state.flightTime = 1;
	for (int frame = 0; frame < 120; ++frame) {
		UpdateFabric(s_wings, 0.016f, 0.8f, 0.5f);
		UpdateVapour(s_wings, 32);
	}
	assert(searches == 6 && ripples[0].position.y != 0 && rates[0].value > 0 && rates[1].value > 0);
	player.root = &newRig;
	SpliceWings(&player);
	assert(!oldRig.child && !objects[0].refs && newRig.child == &objects[1]);
	player.root = nullptr;
	UnspliceWings();
	UnspliceWings();
	assert(!newRig.child && !objects[1].refs && loaded == released);
	player.root = &oldRig;
	for (stale = 1; stale <= 2; ++stale) {
		SpliceWings(&player);
		assert(!s_wings && !oldRig.child && loaded == released);
	}
	stale = 0;
	missing = true;
	unsigned before = loaded;
	SpliceWings(&player);
	SpliceWings(&player);
	assert(loaded == before+1 && !s_wings);
	s_state.flightTime += 2;
	missing = false;
	SpliceWings(&player);
	assert(s_wings && !model.m_parent && loaded == released + 1);
	UnspliceWings();
	for (auto& o : objects) assert(!o.refs);
	for (auto& o : ripples) assert(!o.refs);
	for (auto& o : rates) assert(!o.refs);

	Visibility body;
	oldRig.m_flags = 2;
	newRig.m_flags = 3;
	body.Apply(&oldRig, false);
	body.Apply(&oldRig, false);
	assert(oldRig.refs == 1);
	body.Apply(&newRig, false);
	assert(oldRig.m_flags == 2 && !oldRig.refs && newRig.m_flags == 2);
	body.Restore(false);
	assert(newRig.m_flags == 3 && !newRig.refs);
	body.Apply(&oldRig, false);
	oldRig.SetHidden(true);
	body.Restore(false);
	assert(oldRig.m_flags == 3 && !oldRig.refs);
	body.Apply(&newRig, false);
	body.Restore(true);
	assert(newRig.m_flags == 2 && !newRig.refs);
}
'''
with tempfile.TemporaryDirectory() as directory:
    src = Path(directory) / 'lifetime.cpp'
    src.write_text(fixture)
    exe = src.with_suffix('')
    subprocess.run(['g++', '-std=c++17', '-O1', '-I', str(root), '-fsanitize=address,undefined',
                    '-no-pie', str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("PASS wingsuit cloned mesh lifetime, stale callbacks, retry, camera visibility")
