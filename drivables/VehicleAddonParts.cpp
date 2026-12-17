#include "dynamics/VehiclePresentation.h"
#include "VehicleAddonParts.h"
#include "VehicleAddonRegistry.h"
#include "VehicleProfiles.h"
#include "DoorCrash.h"
#include "Log.h"
#include "../dynamics/PlaneDamage.h"
#include <algorithm>
#include <memory>

namespace Drivables::VehicleAddonParts
{
	namespace
	{
		struct Entry
		{
			unsigned form = 0;
			BonnetProfiles::Profile bonnet{};
			BootProfiles::Profile boot{};
			BumperProfiles::Profile bumpers{};
			GeneratedDoorProfiles::Profile doors{};
			RearLightProfiles::Profile rearLights{};
			const VehicleFeatures::Door* door[2]{};
			const VehicleFeatures::RearLamp* lamp[2]{};
			VehicleGlass::ShapeContract glass[VehicleGlass::kPanelCapacity]{};
			unsigned glassCount = 0;
			bool meshPicking = false;
			SteeringWheelContract steeringWheel{};
			RoadInstrumentPolicy::Dial gauges[RoadInstrumentPolicy::kMaxDials]{};
			unsigned gaugeCount = 0;
		};

		struct Prop
		{
			unsigned form = 0;
			const char* marker = nullptr;
			bool container = false;
		};

		struct Catalog
		{
			VehicleFeatures::Definitions definitions;
			std::vector<Entry> entries;
			std::vector<std::pair<unsigned, unsigned>> aliases;
			std::vector<Prop> props;
			std::vector<unsigned> boots;
			std::vector<unsigned> bumpers, rearLights;
		};

		std::unique_ptr<const Catalog> s_catalog;
		unsigned s_generation = 0;

		const Entry* Find(unsigned form)
		{
			if (!s_catalog || !form) return nullptr;
			const auto& aliases = s_catalog->aliases;
			const auto alias = std::lower_bound(aliases.begin(), aliases.end(), form,
				[](const auto& entry, unsigned value) { return entry.first < value; });
			if (alias != aliases.end() && alias->first == form) form = alias->second;
			const auto& entries = s_catalog->entries;
			auto found = std::lower_bound(entries.begin(), entries.end(), form,
				[](const Entry& entry, unsigned value) { return entry.form < value; });
			return found != entries.end() && found->form == form ? &*found : nullptr;
		}

		template<class T> void Copy(const T& source, float* destination)
		{
			std::copy(source.begin(), source.end(), destination);
		}

		bool Bind(Catalog& catalog, Entry& entry, const char* parts)
		{
			auto prop = [&](const VehicleFeatures::Form& form, const std::string& marker, bool container = false) {
				catalog.props.push_back({ form.id, marker.c_str(), container });
			};
			for (const auto& part : catalog.definitions.bonnets) if (part.parts == parts) {
				if (entry.bonnet.propLow) return false;
				entry.bonnet = { entry.form, part.prop.id, part.node.c_str(), part.marker.c_str(),
					part.centerOffset.data(), part.contactMinimumX, part.liftScale, part.containerProp, part.latchGraceMs };
				prop(part.prop, part.marker, part.containerProp);
			}
			for (const auto& part : catalog.definitions.boots) if (part.parts == parts) {
				if (entry.boot.propLow) return false;
				entry.boot = { entry.form, part.prop.id, part.node.c_str(), part.marker.c_str(),
					part.centerOffset.data(), part.fullDamageHalfWidth, part.contactFront };
				prop(part.prop, part.marker);
			}
			for (const auto& part : catalog.definitions.bumpers) if (part.parts == parts) {
				if (part.slot >= 2 || entry.bumpers.parts[part.slot].propLow) return false;
				entry.bumpers.profileLow = entry.form;
				entry.bumpers.count = (std::max)(entry.bumpers.count, part.slot + 1);
				auto& target = entry.bumpers.parts[part.slot];
				target.propLow = part.prop.id; target.node = part.node.c_str(); target.marker = part.marker.c_str();
				Copy(part.pivot, target.pivot); Copy(part.centerOffset, target.offset);
				Copy(part.bounds.minimum, target.minimum); Copy(part.bounds.maximum, target.maximum);
				Copy(part.looseRotation, target.looseRotation);
				target.health = part.health; target.contactInset = part.contactInset;
				target.fixedTrim = part.fixedTrim; target.debrisScale = part.debrisScale;
				prop(part.prop, part.marker);
			}
			entry.doors.presentMask = 0;
			for (const auto& part : catalog.definitions.doors) if (part.parts == parts) {
				if (part.side >= 2 || entry.door[part.side]) return false;
				entry.doors.formLow = entry.form;
				entry.doors.presentMask |= 1u << part.side;
				entry.door[part.side] = &part;
				auto& target = entry.doors.side[part.side];
				Copy(part.bounds.minimum, target.minimum); Copy(part.bounds.maximum, target.maximum);
				Copy(part.centerOffset, target.centerOffset);
				prop(part.prop, part.marker);
			}
			for (const auto& part : catalog.definitions.rearLamps) if (part.parts == parts) {
				if (part.slot >= 2 || entry.lamp[part.slot]) return false;
				entry.rearLights.profileLow = entry.form;
				entry.rearLights.count = (std::max)(entry.rearLights.count, part.slot + 1);
				entry.rearLights.intactLayers |= part.intactLayers;
				entry.lamp[part.slot] = &part;
				Copy(part.bounds.minimum, entry.rearLights.parts[part.slot].minimum);
				Copy(part.bounds.maximum, entry.rearLights.parts[part.slot].maximum);
			}
			for (const auto& part : catalog.definitions.glass) if (part.parts == parts) {
				if (entry.glassCount == VehicleGlass::kPanelCapacity) return false;
				entry.glass[entry.glassCount++] = { part.shape.c_str(), part.group };
				entry.meshPicking |= part.meshPicking;
			}
			for (const auto& part : catalog.definitions.steeringWheels)
				if (part.parts == parts) {
					if (entry.steeringWheel.node) return false;
					entry.steeringWheel = {part.node.c_str(), part.lockDegrees};
				}
			for (const auto& part : catalog.definitions.gauges)
				if (part.parts == parts) {
					if (entry.gaugeCount == RoadInstrumentPolicy::kMaxDials) return false;
					auto& dial = entry.gauges[entry.gaugeCount++];
					dial.node = part.node.c_str();
					dial.reading = part.reading;
					dial.units = part.units;
					dial.maximum = part.maximum;
					dial.start = part.start;
					dial.sweep = part.sweep;
					dial.slide = part.slide;
				}
			for (unsigned i = 0; i < entry.bumpers.count; ++i) if (!entry.bumpers.parts[i].propLow) return false;
			for (unsigned i = 0; i < entry.rearLights.count; ++i) if (!entry.lamp[i]) return false;
			return true;
		}
	}

	bool Init()
	{
		if (s_catalog) return true;
		auto candidate = std::make_unique<Catalog>();
		candidate->definitions = VehicleAddons::Features();
		for (const auto& profile : VehicleProfiles::Entries()) {
			if (!profile.authored.qualifiedForms || !profile.authored.partsProfile[0]) continue;
			if (candidate->entries.size() >= VehiclePacks::kMaxVehicles) {
				Log("add-on parts: profile capacity exceeded"); return false;
			}
			Entry entry; entry.form = static_cast<unsigned>(profile.formID);
			if (!Bind(*candidate, entry, profile.authored.partsProfile)) {
				Log("add-on parts: invalid slots for %s", profile.section); return false;
			}
			if (entry.boot.propLow) candidate->boots.push_back(entry.form);
			if (entry.bumpers.count) candidate->bumpers.push_back(entry.form);
			if (entry.rearLights.count) candidate->rearLights.push_back(entry.form);
			for (unsigned i = 0; i < profile.authored.liveryCount && i < 4; ++i) {
				const unsigned form = static_cast<unsigned>(profile.authored.liveryLows[i]);
				candidate->aliases.emplace_back(form, entry.form);
				if (entry.boot.propLow) candidate->boots.push_back(form);
				if (entry.bumpers.count) candidate->bumpers.push_back(form);
				if (entry.rearLights.count) candidate->rearLights.push_back(form);
			}
			candidate->entries.push_back(entry);
		}
		std::sort(candidate->entries.begin(), candidate->entries.end(), [](const Entry& a, const Entry& b) { return a.form < b.form; });
		std::sort(candidate->aliases.begin(), candidate->aliases.end());
		std::sort(candidate->props.begin(), candidate->props.end(), [](const Prop& a, const Prop& b) { return a.form < b.form; });
		for (size_t i = 1; i < candidate->props.size(); ++i) {
			const auto& a = candidate->props[i - 1]; const auto& b = candidate->props[i];
			if (a.form == b.form && (a.container != b.container || std::strcmp(a.marker, b.marker))) {
				Log("add-on parts: prop %08X has incompatible marker or type", a.form); return false;
			}
		}
		for (const auto& profile : BootProfiles::kProfiles) {
			unsigned form = static_cast<unsigned>(SharedVehicleForm(profile.profileLow));
			if (form) candidate->boots.push_back(form);
		}
		for (const auto& profile : BumperProfiles::kProfiles) {
			unsigned form = static_cast<unsigned>(SharedVehicleForm(profile.profileLow));
			if (form) candidate->bumpers.push_back(form);
		}
		for (const auto& profile : RearLightProfiles::kProfiles) {
			unsigned form = static_cast<unsigned>(SharedVehicleForm(profile.profileLow));
			if (form) candidate->rearLights.push_back(form);
		}
		s_catalog = std::move(candidate);
		++s_generation;
		return true;
	}

	const BonnetProfiles::Profile* FindBonnetProfile(unsigned form)
	{
		if (const auto* entry = Find(form)) return entry->bonnet.propLow ? &entry->bonnet : nullptr;
		return BonnetProfiles::Find(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
	}
	const BootProfiles::Profile* FindBootProfile(unsigned form)
	{
		if (const auto* entry = Find(form)) return entry->boot.propLow ? &entry->boot : nullptr;
		return BootProfiles::Find(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
	}
	const BumperProfiles::Profile* FindBumperProfile(unsigned form)
	{
		if (const auto* entry = Find(form)) return entry->bumpers.count ? &entry->bumpers : nullptr;
		return BumperProfiles::Find(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
	}
	const GeneratedDoorProfiles::Profile* FindDoorProfile(unsigned form)
	{
		if (const auto* entry = Find(form)) return entry->doors.presentMask ? &entry->doors : nullptr;
		return GeneratedDoorProfiles::Find(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
	}
	const RearLightProfiles::Profile* FindRearLightProfile(unsigned form)
	{
		if (const auto* entry = Find(form)) return entry->rearLights.count ? &entry->rearLights : nullptr;
		return RearLightProfiles::Find(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
	}
	const BonnetProfiles::Profile* FindBonnetProp(unsigned form)
	{
		if (!form) return nullptr;
		if (s_catalog) for (const auto& entry : s_catalog->entries) if (entry.bonnet.propLow == form) return &entry.bonnet;
		return BonnetProfiles::FindProp(static_cast<unsigned>(BuiltinVehicleLow(form)));
	}
	const BootProfiles::Profile* FindBootProp(unsigned form)
	{
		if (!form) return nullptr;
		if (s_catalog) for (const auto& entry : s_catalog->entries) if (entry.boot.propLow == form) return &entry.boot;
		return BootProfiles::FindProp(static_cast<unsigned>(BuiltinVehicleLow(form)));
	}
	const BumperProfiles::Part* FindBumperProp(unsigned form)
	{
		if (!form) return nullptr;
		if (s_catalog) for (const auto& entry : s_catalog->entries)
			for (unsigned i = 0; i < entry.bumpers.count; ++i) if (entry.bumpers.parts[i].propLow == form) return &entry.bumpers.parts[i];
		return BumperProfiles::FindProp(static_cast<unsigned>(BuiltinVehicleLow(form)));
	}
	const char* PropMarker(unsigned form)
	{
		if (s_catalog) {
			auto found = std::lower_bound(s_catalog->props.begin(), s_catalog->props.end(), form,
				[](const Prop& prop, unsigned value) { return prop.form < value; });
			if (found != s_catalog->props.end() && found->form == form) return found->marker;
		}
		const unsigned builtin = static_cast<unsigned>(BuiltinVehicleLow(form));
		for (const auto& profile : GeneratedDoorProfiles::kProfiles)
			for (unsigned i = 0; i < 2; ++i)
				if (builtin && profile.rearProps[i] == builtin) return profile.rearMarkers[i];
		const char* door = DoorCrash::PropMarker(builtin);
		return door ? door : PlaneDamagePolicy::PropMarker(builtin);
	}
	const char* DoorNode(unsigned form, unsigned side)
	{
		if (side >= 4) return nullptr;
		if (side >= 2) {
			const auto* profile = GeneratedDoorProfiles::Find(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
			return profile && (profile->presentMask & (1u << side)) ? (side == 2 ? "DoorRL" : "DoorRR") : nullptr;
		}
		if (const auto* entry = Find(form)) return entry->door[side] ? entry->door[side]->node.c_str() : nullptr;
		return BuiltinVehicleLow(form) ? (side ? "DoorFR" : "DoorFL") : nullptr;
	}
	unsigned DoorProp(unsigned form, unsigned side)
	{
		if (side >= 2 && side < 4) {
			const auto* profile = GeneratedDoorProfiles::Find(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
			return profile && (profile->presentMask & (1u << side)) ? profile->rearProps[side - 2] : 0;
		}
		const auto* entry = side < 2 ? Find(form) : nullptr;
		return entry && entry->door[side] ? entry->door[side]->prop.id : 0;
	}
	const VehicleGlass::ShapeContract* GlassShapes(unsigned form, unsigned& count)
	{
		if (const auto* entry = Find(form)) { count = entry->glassCount; return entry->glass; }
		count = BuiltinVehicleLow(form) ? static_cast<unsigned>(VehicleGlass::kShapeCount) : 0;
		return count ? VehicleGlass::kShapes : nullptr;
	}
	bool GlassUsesMeshPicking(unsigned form)
	{
		if (const auto* entry = Find(form)) return entry->meshPicking;
		return VehicleGlass::UsesMeshPicking(static_cast<unsigned>(VehiclePresentation::BaseLow(BuiltinVehicleLow(form))));
	}
	unsigned char GlassBitForShape(unsigned form, const char* name)
	{
		if (!name) return 0;
		unsigned count = 0;
		const auto* shapes = GlassShapes(form, count);
		for (unsigned i = 0; i < count; ++i) if (!std::strcmp(shapes[i].name, name)) return shapes[i].bit;
		return 0;
	}
	const char* RearLampNode(unsigned form, unsigned side, unsigned layer, bool dead, bool intact)
	{
		if (side >= 2 || layer >= 2) return nullptr;
		if (const auto* entry = Find(form)) {
			const auto* part = entry->lamp[side];
			if (!part) return nullptr;
			const auto& name = intact ? part->intact[layer] : dead ? part->dead[layer] : part->glows[layer];
			return name.empty() ? nullptr : name.c_str();
		}
		if (!BuiltinVehicleLow(form)) return nullptr;
		static const char* glows[2][2] = { { "RearLampBrakeGlowL", "RearLampReverseGlowL" }, { "RearLampBrakeGlowR", "RearLampReverseGlowR" } };
		static const char* deadNodes[2][2] = { { "RearLampDead0Brake", "RearLampDead0Reverse" }, { "RearLampDead1Brake", "RearLampDead1Reverse" } };
		static const char* intactNodes[2][2] = { { "RearLampIntact0Lens", "RearLampIntact0Glow" }, { "RearLampIntact1Lens", "RearLampIntact1Glow" } };
		return intact ? intactNodes[side][layer] : dead ? deadNodes[side][layer] : glows[side][layer];
	}
	const char* RearLampParent(unsigned form, unsigned side, unsigned layer)
	{
		if (side >= 2 || layer >= 2) return nullptr;
		if (const auto* entry = Find(form)) {
			const auto* part = entry->lamp[side];
			return part ? part->parents[layer].c_str() : nullptr;
		}
		return BuiltinVehicleLow(form) ? (layer ? "ReverseLights" : "BrakeLights") : nullptr;
	}
	const unsigned* BootForms(unsigned& count)
	{
		count = s_catalog ? static_cast<unsigned>(s_catalog->boots.size()) : 0;
		return count ? s_catalog->boots.data() : nullptr;
	}
	const unsigned* BumperForms(unsigned& count)
	{
		count = s_catalog ? static_cast<unsigned>(s_catalog->bumpers.size()) : 0;
		return count ? s_catalog->bumpers.data() : nullptr;
	}
	const unsigned* RearLightForms(unsigned& count)
	{
		count = s_catalog ? static_cast<unsigned>(s_catalog->rearLights.size()) : 0;
		return count ? s_catalog->rearLights.data() : nullptr;
	}
	unsigned Generation() { return s_generation; }

	const SteeringWheelContract* SteeringWheel(unsigned form)
	{
		const auto* entry = Find(form);
		return entry && entry->steeringWheel.node ? &entry->steeringWheel : nullptr;
	}
	const RoadInstrumentPolicy::Dial* Gauges(unsigned form, unsigned& count)
	{
		const auto* entry = Find(form);
		count = entry ? entry->gaugeCount : 0;
		return count ? entry->gauges : nullptr;
	}
}
