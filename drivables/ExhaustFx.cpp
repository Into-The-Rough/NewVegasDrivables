#include "internal/prefix.h"
#include "drivables/ExhaustFx.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"

namespace Drivables::ExhaustFx
{
	static const char* kHeatNames[2] = {
		"##ExhaustHeat01", "##ExhaustHeat02"
	};

	static NiAVObject* Find(UInt8* root, const char* name)
	{
		if (!root) return nullptr;
		NiFixedString key = NiFixedString::Intern(name);
		//0xa5e560 searches the native subtree through slot 0x9c, thiscall key, ret 4
		return ((NiAVObject*)root)->GetObjectByName(&key);
	}

	static void Resolve(State& state, UInt8* root)
	{
		if (state.sceneRoot == root) return;
		state.sceneRoot = root;
		state.sooty = Find(root, "##ExhaustSoot01") != nullptr;
		for (int i = 0; i < 2; i++) {
			state.smoke[i] = nullptr;
			state.heat[i] = Find(root, kHeatNames[i]);
		}
		if (state.sooty)
			state.smoke[0] = Find(root, "EngineSmoke");
		else {
			static const char* anchors[2] = { "##Exhaust01", "##Exhaust02" };
			static const char* smokeNames[4] = {
				"TireSmokeFL", "TireSmokeFR", "TireSmokeRL", "TireSmokeRR"
			};
			for (int i = 0; i < 2; i++) {
				UInt8* anchor = (UInt8*)Find(root, anchors[i]);
				for (int w = 0; anchor && w < 4; w++) {
					state.smoke[i] = Find(anchor, smokeNames[w]);
					if (state.smoke[i]) break;
				}
			}
		}
		if (state.smoke[0] || state.smoke[1] || state.heat[0] || state.heat[1])
			Log("exhaust: %s emitters %d/%d heat %d/%d",
				state.sooty ? "soot" : "tyre",
				state.smoke[0] ? 1 : 0, state.smoke[1] ? 1 : 0,
				state.heat[0] ? 1 : 0, state.heat[1] ? 1 : 0);
	}

	static void Apply(NiAVObject* node, float target, float rate, float dt)
	{
		if (!node) return;
		float blend = rate * dt;
		if (blend > 1.0f) blend = 1.0f;
		float scale = node->m_transformLocal.scale;
		float next = scale + (target - scale) * blend;
		if (fabsf(next - scale) < 0.0001f) return;
		node->m_transformLocal.scale = next;
		UpdateSceneObject((UInt8*)node);
	}

	void ResetScene(State& state, UInt8* root)
	{
		state.sceneRoot = nullptr;
		Resolve(state, root);
		for (int i = 0; i < 2; i++) {
			if (state.smoke[i]) {
				state.smoke[i]->m_transformLocal.scale = 0;
				UpdateSceneObject((UInt8*)state.smoke[i]);
			}
			if (state.heat[i]) {
				state.heat[i]->m_transformLocal.scale = 0.001f;
				UpdateSceneObject((UInt8*)state.heat[i]);
			}
		}
	}

	void Update(State& state, TESObjectREFR* vehicle, ExhaustPresentation::Input input)
	{
		UInt8* root = GetVehicleNode(vehicle);
		if (!root) return;
		Resolve(state, root);
		if (!state.smoke[0] && !state.smoke[1] && !state.heat[0] && !state.heat[1]) return;
		input.sooty = state.sooty;
		ExhaustPresentation::Output output = ExhaustPresentation::Update(state.presentation, input);
		for (int i = 0; i < 2; i++) {
			Apply(state.smoke[i], output.smokeScale, 7.0f, input.dt);
			Apply(state.heat[i], output.heatScale, input.engineOn ? 3.0f : 1.5f, input.dt);
		}
	}
}
