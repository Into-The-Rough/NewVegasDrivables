#include "VehicleAddonRegistry.h"
#include "VehicleAddonDefaults.h"
#include "VehicleAddonAudio.h"
#include "Log.h"
#include "CarAnim.h"
#include "RoadInstrumentPolicy.h"
#include <cctype>
#include <algorithm>
#include <map>
#include <set>

namespace Drivables::VehicleAddons
{
	namespace
	{
		bool s_loaded = false;
		std::string s_fingerprint, s_reportedFingerprint;
		std::vector<Profile> s_profiles;
		VehicleFeatures::Definitions s_features;
		std::vector<VehicleAudio::Profile> s_audio;
		std::vector<ImpactBanks> s_impacts;

		std::vector<VehicleFeatures::Section> Sections(const VehiclePacks::Pack& pack)
		{
			std::vector<VehicleFeatures::Section> sections;
			for (const auto* fields : {&pack.animations, &pack.parts}) {
				for (const auto& field : *fields) {
					const auto space = field.section.find(' ');
					const std::string kind = field.section.substr(0, space);
					const std::string id = space == std::string::npos ? "" : field.section.substr(space + 1);
					if (sections.empty() || sections.back().file != field.source || sections.back().kind != kind || sections.back().id != id)
						sections.push_back({kind, id, field.source, field.line, {}});
					sections.back().fields.push_back({field.key, field.value, field.line});
				}
			}
			return sections;
		}

		template<class T> void Append(std::vector<T>& target, const std::vector<T>& source)
		{
			target.insert(target.end(), source.begin(), source.end());
		}

		void Append(VehicleFeatures::Definitions& target, const VehicleFeatures::Definitions& source)
		{
			Append(target.drivers, source.drivers); Append(target.transitions, source.transitions);
			Append(target.bonnets, source.bonnets); Append(target.boots, source.boots);
			Append(target.doors, source.doors); Append(target.bumpers, source.bumpers);
			Append(target.glass, source.glass); Append(target.rearLamps, source.rearLamps);
			Append(target.steeringWheels, source.steeringWheels);
			Append(target.gauges, source.gauges);
		}

		void Report(const VehiclePacks::Diagnostic& error)
		{
			Log("addon: %s:%u [%s] %s: %s", error.source.c_str(), error.line,
				error.section.c_str(), error.key.c_str(), error.message.c_str());
		}

		bool FeatureForm(const std::string& reference, VehicleFeatures::FormKind kind,
			std::uint32_t& id, std::string& reason, void* context)
		{
			id = static_cast<std::uint32_t>((*static_cast<const ResolveForm*>(context))(
				reference, kind == VehicleFeatures::FormKind::Container ? "CONT" : "MSTT"));
			if (!id) reason = "missing or wrong-type form";
			return id != 0;
		}
	}

	const VehicleFeatures::Definitions& Features() { return s_features; }
	const std::vector<VehicleAudio::Profile>& AudioProfiles() { return s_audio; }
	const std::vector<ImpactBanks>& ImpactProfiles() { return s_impacts; }

	const std::vector<Profile>& Load(const std::string& root, const Config& global,
		const ResolveForm& resolve, const std::function<bool(const std::string&)>& pluginLoaded,
		const std::vector<UInt32>& reservedForms, const std::vector<VehicleAudio::Profile>& sharedAudio)
	{
		auto parsed = VehiclePacks::Load(root);
		if (s_loaded) {
			if (parsed.fingerprint != s_fingerprint && parsed.fingerprint != s_reportedFingerprint) {
				Log("addon: definitions changed; restart the game to load asset or pack changes");
				s_reportedFingerprint = parsed.fingerprint;
			}
			return s_profiles;
		}
		s_fingerprint = parsed.fingerprint;
		s_loaded = true;
		for (const auto& error : parsed.diagnostics) Report(error);
		struct Candidate {
			const VehiclePacks::Pack* pack;
			std::vector<Profile> profiles;
			VehicleFeatures::Definitions features;
			std::vector<VehicleAudio::Profile> audio;
			std::vector<ImpactBanks> impacts;
			bool rejected = false;
		};
		std::vector<Candidate> candidates;
		for (const auto& pack : parsed.packs) {
			Candidate candidate{&pack, {}, {}, {}, {}, false};
			auto reject = [&](const char* detail) {
				Log("addon: pack %s rejected: %s", pack.id.c_str(), detail); candidate.rejected = true;
			};
			for (const auto& plugin : pack.requiredPlugins)
				if (!pluginLoaded(plugin)) { Log("addon: required plugin %s is not loaded", plugin.c_str()); reject("missing plugin"); }
			if (!pack.minimumVersion.empty() && pack.minimumVersion != "1") reject("unsupported minimum runtime version");
			ResolveForm declaredResolve = [&](const std::string& spec, const char* type) -> UInt32 {
				const auto plugin = spec.substr(0, spec.find('|'));
				auto lower = [](std::string value) {
					for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
					return value;
				};
				for (const auto& required : pack.requiredPlugins)
					if (lower(required) == lower(plugin)) return resolve(spec, type);
				Log("addon: %s uses undeclared plugin %s", pack.id.c_str(), plugin.c_str());
				return 0;
			};
			std::vector<VehicleFeatures::Error> featureErrors;
			if (!VehicleFeatures::Parse(pack.id, Sections(pack), FeatureForm,
				&declaredResolve, candidate.features, featureErrors)) {
				for (const auto& error : featureErrors)
					Log("addon: %s:%u [%s] %s: %s", error.source.file.c_str(), error.source.line,
						error.source.section.c_str(), error.source.key.c_str(), error.message.c_str());
				reject("invalid feature definitions");
			}
			std::vector<VehiclePacks::Diagnostic> audioErrors;
			if (!ParseAudio(pack, candidate.audio, audioErrors) || !ParseImpactBanks(pack, candidate.impacts, audioErrors)) {
				for (const auto& error : audioErrors) Report(error);
				reject("invalid audio definitions");
			}
			for (const auto& vehicle : pack.vehicles) {
				Profile profile; profile.id = vehicle.id;
				std::vector<VehiclePacks::Diagnostic> errors;
				if (!Build(vehicle, global, declaredResolve, profile.formID, profile.authored, errors)) {
					for (const auto& error : errors) Report(error);
					reject("invalid vehicle definition");
				} else {
					for (const auto& field : vehicle.fields)
						if (Defaults::IsKey(field.key)) profile.ownDefaults.push_back(field.key);
					candidate.profiles.push_back(std::move(profile));
				}
			}
			candidates.push_back(std::move(candidate));
		}
		struct PartGroup {
			unsigned bonnet = 0, boot = 0, doors = 0, bumpers = 0, glass = 0, lamps = 0, steeringWheels = 0, gauges = 0;
		};
		std::map<std::string, PartGroup> groups;
		struct PropOwner { size_t pack; std::string marker, kind; bool container; };
		std::map<unsigned, PropOwner> props;
		for (size_t i = 0; i < candidates.size(); ++i) {
			auto& candidate = candidates[i];
			auto fail = [&](const VehicleFeatures::Source& source, const char* key, const char* why) {
				Log("addon: %s:%u [%s] %s: %s", source.file.c_str(), source.line,
					source.section.c_str(), key, why); candidate.rejected = true;
			};
			auto owned = [&](const auto& part) {
				if (part.parts.substr(0, part.parts.find(':')) != candidate.pack->id)
					fail(part.source, "sParts", "parts definitions must belong to their own pack");
			};
			auto prop = [&](const auto& part, const char* kind, bool container) {
				const auto result = props.emplace(part.prop.id, PropOwner{i, part.marker, kind, container});
				if (!result.second && (result.first->second.marker != part.marker
					|| result.first->second.kind != kind || result.first->second.container != container)) {
					fail(part.source, "sProp", "prop has incompatible owners");
					candidates[result.first->second.pack].rejected = true;
				}
			};
			for (const auto& part : candidate.features.bonnets) { owned(part); ++groups[part.parts].bonnet; prop(part, "bonnet", part.containerProp); }
			for (const auto& part : candidate.features.boots) { owned(part); ++groups[part.parts].boot; prop(part, "boot", false); }
			for (const auto& part : candidate.features.doors) { owned(part); groups[part.parts].doors |= 1u << part.side; prop(part, "door", false); }
			for (const auto& part : candidate.features.bumpers) { owned(part); groups[part.parts].bumpers |= 1u << part.slot; prop(part, "bumper", false); }
			for (const auto& part : candidate.features.glass) { owned(part); ++groups[part.parts].glass; }
			for (const auto& part : candidate.features.rearLamps) { owned(part); groups[part.parts].lamps |= 1u << part.slot; }
			for (const auto& part : candidate.features.steeringWheels) {
				owned(part);
				++groups[part.parts].steeringWheels;
			}
			for (const auto& part : candidate.features.gauges) {
				owned(part);
				++groups[part.parts].gauges;
			}
			for (const auto& part : candidate.features.bumpers)
				if (groups[part.parts].bumpers == 2) fail(part.source, "iSlot", "bumper slots must start at zero");
			for (const auto& part : candidate.features.rearLamps)
				if (groups[part.parts].lamps == 2) fail(part.source, "iSlot", "lamp slots must start at zero");
		}
		for (auto& candidate : candidates) {
			auto accessible = [&](const std::string& id) {
				const auto owner = id.substr(0, id.find(':'));
				return owner == candidate.pack->id || owner == "drivables"
					|| std::find(candidate.pack->dependencies.begin(), candidate.pack->dependencies.end(), owner) != candidate.pack->dependencies.end();
			};
			auto find = [&](const std::string& id, auto member) {
				for (const auto& other : candidates)
					for (const auto& definition : other.features.*member)
						if (definition.id == id) return true;
				return false;
			};
			for (const auto& profile : candidate.profiles) {
				const auto& c = profile.authored;
				auto fail = [&](const char* key, const char* why) {
					const auto vehicle = std::find_if(candidate.pack->vehicles.begin(), candidate.pack->vehicles.end(),
						[&](const auto& v) { return v.id == profile.id; });
					const VehiclePacks::Field* field = nullptr;
					if (vehicle != candidate.pack->vehicles.end()) for (const auto& f : vehicle->fields) if (f.key == key) { field = &f; break; }
					Report({field ? field->source : candidate.pack->source, profile.id, key, why, field ? field->line : 0});
					candidate.rejected = true;
				};
				if (!c.driverIdleLow && !*c.driverPack) fail("sDriverPack", "driver idle or driver pack is required");
				if (c.driverIdleLow && *c.driverPack) fail("sDriverPack", "choose driver idle or driver pack");
				if (*c.driverPack && (!accessible(c.driverPack) || (!CarAnim::IsBuiltinDriverPack(c.driverPack)
					&& !find(c.driverPack, &VehicleFeatures::Definitions::drivers)))) fail("sDriverPack", "missing driver pack or undeclared dependency");
				if (*c.transitionPack && (!accessible(c.transitionPack) || (!CarAnim::IsBuiltinTransitionPack(c.transitionPack)
					&& !find(c.transitionPack, &VehicleFeatures::Definitions::transitions)))) fail("sTransitionPack", "missing transition pack or undeclared dependency");
				if (*c.transitionPack && !*c.driverPack) fail("sTransitionPack", "transitions require a driver pack");
				if (*c.audioProfile) {
					bool found = false;
					for (const auto& other : candidates) for (const auto& audio : other.audio) if (audio.id == c.audioProfile) found = true;
					if (std::string(c.audioProfile).compare(0, 10, "drivables:") == 0)
						for (const auto& audio : sharedAudio) if (audio.id == c.audioProfile + 10) found = true;
					if (!found || !accessible(c.audioProfile)) fail("sAudioProfile", "missing audio profile or undeclared dependency");
				}
				if (*c.impactProfile) {
					bool found = false;
					for (const auto& other : candidates) for (const auto& impact : other.impacts) if (impact.id == c.impactProfile) found = true;
					if (!found || !accessible(c.impactProfile)) fail("sImpactProfile", "missing impact profile or undeclared dependency");
				}
				auto parts = groups.find(c.partsProfile);
				if (*c.partsProfile && (parts == groups.end() || !accessible(c.partsProfile))) fail("sParts", "missing parts set or undeclared dependency");
				const PartGroup empty{};
				const auto& group = parts == groups.end() ? empty : parts->second;
				if (c.hoodDamage && !group.bonnet && !group.boot) fail("bHoodDamage", "bonnet or boot definition required");
				if ((c.doorDamage || c.animatedDoors) && !group.doors) fail("bDoorDamage", "door definition required");
				if (c.bumperDamage && !group.bumpers) fail("bBumperDamage", "bumper definition required");
				if (c.glassShatter && !group.glass && !group.lamps) fail("bGlassShatter", "glass or rear-lamp definition required");
				if (c.animatedDoors && !*c.transitionPack) fail("bAnimatedDoors", "transition pack required");
				if (group.bonnet > 1 || group.boot > 1 || group.glass > 16 || group.steeringWheels > 1
					|| group.gauges > RoadInstrumentPolicy::kMaxDials) fail("sParts", "parts capacity exceeded");
				//a transition's clip opens the driver's door, the ride's other doors are its own parts
				if (CarAnim::BuiltinTransitionClipDoor(c.transitionPack) & ~group.doors)
					fail("sTransitionPack", "transition requests a door absent from the parts set");
				for (const auto& other : candidates) for (const auto& transition : other.features.transitions)
						if (transition.id == c.transitionPack && transition.requiresDriverDoor && !(group.doors & 1))
							fail("sTransitionPack", "transition requests a door absent from the parts set");
			}
		}
		unsigned drivers = 0, transitions = 0;
		for (auto& candidate : candidates) if (!candidate.rejected) {
			if (drivers + candidate.features.drivers.size() > 1024 || transitions + candidate.features.transitions.size() > 1024) {
				candidate.rejected = true;
				Log("addon: %s exceeds animation registry capacity", candidate.pack->id.c_str());
			} else {
				drivers += static_cast<unsigned>(candidate.features.drivers.size());
				transitions += static_cast<unsigned>(candidate.features.transitions.size());
			}
		}
		std::map<UInt32, size_t> owners;
		for (UInt32 id : reservedForms) owners.emplace(id, candidates.size());
		for (size_t i = 0; i < candidates.size(); ++i) {
			for (const auto& profile : candidates[i].profiles) {
				std::vector<UInt32> forms{profile.formID};
				for (UInt32 j = 0; j < profile.authored.liveryCount; ++j) forms.push_back(profile.authored.liveryLows[j]);
				for (UInt32 id : forms) {
					auto result = owners.emplace(id, i);
					if (!result.second) {
						candidates[i].rejected = true;
						if (result.first->second < candidates.size()) candidates[result.first->second].rejected = true;
						Log("addon: %s conflicts with another owner of form %08X", profile.id.c_str(), id);
					}
				}
			}
		}
		bool changed;
		do {
			changed = false;
			for (auto& candidate : candidates) {
				if (candidate.rejected) continue;
				for (const auto& dependency : candidate.pack->dependencies) {
					const auto found = std::find_if(candidates.begin(), candidates.end(), [&](const Candidate& other) {
						return other.pack->id == dependency && !other.rejected;
					});
					if (found == candidates.end()) {
						candidate.rejected = changed = true;
						Log("addon: %s rejected because dependency %s is unavailable", candidate.pack->id.c_str(), dependency.c_str());
						break;
					}
				}
			}
		} while (changed);
		for (const auto& candidate : candidates) if (!candidate.rejected) {
			Append(s_profiles, candidate.profiles); Append(s_features, candidate.features); Append(s_audio, candidate.audio); Append(s_impacts, candidate.impacts);
		}
		for (auto& profile : s_profiles) {
			for (unsigned i = 0; i < s_impacts.size(); ++i)
				if (s_impacts[i].id == profile.authored.impactProfile) profile.authored.impactProfileIndex = i;
		}
		Log("addon: %u independent vehicles accepted", static_cast<unsigned>(s_profiles.size()));
		return s_profiles;
	}
}
