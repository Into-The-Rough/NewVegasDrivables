#include "nvse/GameForms.h"
#include "CarAnimAddonAssets.h"
#include "CarAnim.h"
#include "Config.h"
#include "VehicleAddonRegistry.h"
#include "Log.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>

namespace CarAnimAssets
{
	static Store<Drivables::VehicleFeatures::DriverPack, Driver> s_drivers;
	static Store<Drivables::VehicleFeatures::Transition, Transition> s_transitions;
	static bool s_initialized = false, s_failed = false;
	constexpr unsigned kFormCapacity = kCapacity * (CarAnimPolicy::kGroupCount + 2);
	static TESIdleForm* s_owned[kFormCapacity]{};
	static unsigned s_ownedCount = 0;
	static NiFixedString s_transitionNames[kCapacity][3];

	bool Initialize()
	{
		if (s_initialized || s_failed) return s_initialized;
		const auto& definitions = Drivables::VehicleAddons::Features();
		if (definitions.drivers.size() > kCapacity || definitions.transitions.size() > kCapacity) {
			Log("caranim: add-on animation capacity exceeded (%u drivers, %u transitions, limit %u each)",
				static_cast<unsigned>(definitions.drivers.size()), static_cast<unsigned>(definitions.transitions.size()), kCapacity);
			s_failed = true;
			return false;
		}
		s_initialized = s_drivers.Bind(definitions.drivers) && s_transitions.Bind(definitions.transitions);
		s_failed = !s_initialized;
		return s_initialized;
	}

	Handle FindDriver(const char* id) { return Initialize() ? s_drivers.Find(id) : kInvalid; }
	Handle FindTransition(const char* id) { return Initialize() ? s_transitions.Find(id) : kInvalid; }
	const Driver* GetDriver(Handle handle) { return s_drivers.Get(handle); }
	const Transition* GetTransition(Handle handle) { return s_transitions.Get(handle); }
	const Drivables::VehicleFeatures::DriverPack* DriverDefinition(Handle handle) { return s_drivers.DefinitionAt(handle); }
	const Drivables::VehicleFeatures::Transition* TransitionDefinition(Handle handle) { return s_transitions.DefinitionAt(handle); }
	const NiFixedString* TransitionKey(Handle handle, unsigned transition)
	{
		return handle < kCapacity && transition > 0 && transition < 3
			&& s_transitions.Get(handle) ? &s_transitionNames[handle][transition] : nullptr;
	}
	bool Owns(TESIdleForm* form)
	{
		return form && std::binary_search(s_owned, s_owned + s_ownedCount, form, std::less<TESIdleForm*>{});
	}

	bool ResourceExists(const char* resource)
	{
		char path[256];
		if (!resource || !*resource || strlen(resource) > 240) return false;
		snprintf(path, sizeof(path), "meshes\\%s", resource);
		constexpr unsigned kArchiveMeshes = 1;
		//0x456a20: cdecl filefinder locate(path, output, skip flags, archive mask)
		return CdeclCall<unsigned>(0x456A20, path, static_cast<char*>(nullptr), 0, kArchiveMeshes) != 0;
	}

	bool ValidateProfileResources(const Drivables::Config& config, char* missingPath, unsigned capacity)
	{
		if (!missingPath || !capacity) return false;
		missingPath[0] = 0;
		if (config.driverPack[0]) {
			if (CarAnim::BuiltinDriverIdlePath(config.driverPack, missingPath, capacity)) {
				if (!ResourceExists(missingPath)) return false;
			}
			else {
				auto definition = DriverDefinition(FindDriver(config.driverPack));
				if (!definition) { snprintf(missingPath, capacity, "%s (unknown driver pack)", config.driverPack); return false; }
				for (const auto& clip : definition->clips) if (!clip.path.empty()) {
					snprintf(missingPath, capacity, "%s%s", definition->folder.c_str(), clip.path.c_str());
					if (!ResourceExists(missingPath)) return false;
				}
			}
		}
		if (config.transitionPack[0]) {
			if (CarAnim::IsBuiltinTransitionPack(config.transitionPack)) {
				for (bool mount : {true, false}) {
					CarAnim::BuiltinTransitionPath(config.transitionPack, mount, missingPath, capacity);
					if (!ResourceExists(missingPath)) return false;
				}
			}
			else {
				auto definition = TransitionDefinition(FindTransition(config.transitionPack));
				if (!definition) { snprintf(missingPath, capacity, "%s (unknown transition pack)", config.transitionPack); return false; }
				for (const auto* clip : {&definition->mount, &definition->dismount}) {
					snprintf(missingPath, capacity, "%s", clip->path.c_str());
					if (!ResourceExists(missingPath)) return false;
				}
			}
		}
		missingPath[0] = 0;
		return true;
	}

	static TESIdleForm* BuildIdle(TESIdleForm* source, const char* resource, bool loop)
	{
		if (!ResourceExists(resource)) {
			Log("caranim: add-on clip missing %s", resource);
			return nullptr;
		}
		//0x465110 creates idles; 0x5fe470 copies data at +38, model setter copies its path
		auto form = static_cast<TESIdleForm*>(TESForm::CreateFormByType(kFormType_TESIdleForm));
		if (!form) return nullptr;
		form->CopyFrom(source);
		form->anim.SetModelPath(resource);
		form->data.groupFlags = TESIdleForm::eIFgf_groupIdle;
		form->data.loopMin = loop ? 255 : 1;
		form->data.loopMax = loop ? 255 : 1;
		form->data.flags = 0;
		form->parent = nullptr;
		form->previous = nullptr;
		form->children = nullptr;
		auto position = std::lower_bound(s_owned, s_owned + s_ownedCount, form, std::less<TESIdleForm*>{});
		std::move_backward(position, s_owned + s_ownedCount, s_owned + s_ownedCount + 1);
		*position = form;
		++s_ownedCount;
		return form;
	}

	bool PrepareDriver(Handle handle, TESIdleForm* source)
	{
		if (!source || source->typeID != kFormType_TESIdleForm || !Initialize()) return false;
		return s_drivers.Prepare(handle, [source](const auto& definition, Driver& runtime) {
			bool complete = true;
			for (unsigned group = 0; group < CarAnimPolicy::kGroupCount; ++group) {
				const auto& clip = definition.clips[group];
				if (clip.path.empty()) continue;
				char path[256];
				snprintf(path, sizeof(path), "%s%s", definition.folder.c_str(), clip.path.c_str());
				runtime.forms[group] = BuildIdle(source, path, clip.loop);
				runtime.have.group[group] = runtime.forms[group] != nullptr;
				complete = complete && runtime.have.group[group];
			}
			complete = complete && runtime.have.group[CarAnimPolicy::kGIdle];
			Log("caranim: add-on driver pack %s %s", definition.id.c_str(), complete ? "ready" : "unavailable");
			return complete;
		});
	}

	bool PrepareTransition(Handle handle, TESIdleForm* source)
	{
		if (!source || source->typeID != kFormType_TESIdleForm || !Initialize()) return false;
		return s_transitions.Prepare(handle, [source, handle](const auto& definition, Transition& runtime) {
			//0xa5b690 interns once; retain the handles for allocation-free sequence lookup
			s_transitionNames[handle][1] = NiFixedString::Intern(definition.mountSequence.c_str());
			s_transitionNames[handle][2] = NiFixedString::Intern(definition.dismountSequence.c_str());
			runtime.forms[1] = BuildIdle(source, definition.mount.path.c_str(), false);
			runtime.forms[2] = BuildIdle(source, definition.dismount.path.c_str(), false);
			bool complete = runtime.forms[1] && runtime.forms[2];
			Log("caranim: add-on transition %s %s", definition.id.c_str(), complete ? "ready" : "unavailable");
			return complete;
		});
	}
}
