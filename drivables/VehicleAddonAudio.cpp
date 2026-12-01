#include "VehicleAddonAudio.h"
#include <map>
#include <sstream>

namespace Drivables::VehicleAddons
{
	bool ParseAudio(const VehiclePacks::Pack& pack, std::vector<VehicleAudio::Profile>& output,
		std::vector<VehiclePacks::Diagnostic>& errors)
	{
		std::ostringstream text;
		std::string current;
		std::map<std::string, const VehiclePacks::Field*> sources;
		const auto before = errors.size();
		for (const auto& field : pack.audio) {
			if (field.section.compare(0, 11, "ImpactBank ") == 0) continue;
			if (field.section.compare(0, 13, "AudioProfile ") || field.section.size() == 13) {
				errors.push_back({field.source, field.section, field.key, "expected [AudioProfile local-id]", field.line});
				continue;
			}
			const std::string local = field.section.substr(13);
			const std::string id = pack.id + ':' + local;
			if (local.empty() || !((local[0] >= 'a' && local[0] <= 'z') || (local[0] >= '0' && local[0] <= '9')) || id.size() > VehiclePacks::kMaxIDBytes || local.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos) {
				errors.push_back({field.source, field.section, field.key, "invalid audio profile id", field.line});
				continue;
			}
			if (current != id) { text << "\n[AudioProfile." << id << "]\n"; current = id; }
			text << field.key << '=' << field.value << '\n';
			sources[id + ':' + field.key] = &field;
			sources.emplace(id, &field);
		}
		VehicleAudio::ParseResult result;
		if (!text.str().empty() && !VehicleAudio::ParseProfileText(text.str().c_str(), result))
			errors.push_back({pack.source, "Files", "sAudio", "invalid audio profile file", 0});
		for (const auto& error : result.rejected) {
			auto found = sources.find(error.profile + ':' + error.field);
			if (found == sources.end()) found = sources.find(error.profile);
			const auto* field = found != sources.end() ? found->second : nullptr;
			errors.push_back({field ? field->source : pack.source, field ? field->section : error.profile,
				error.field, error.reason, field ? field->line : 0});
		}
		if (result.unknownKeys) errors.push_back({pack.source, "Files", "sAudio", "unknown audio fields", 0});
		if (errors.size() != before) return false;
		output = std::move(result.profiles);
		return true;
	}

	bool ParseImpactBanks(const VehiclePacks::Pack& pack, std::vector<ImpactBanks>& output,
		std::vector<VehiclePacks::Diagnostic>& errors)
	{
		const auto before = errors.size();
		std::map<std::string, std::map<int, std::vector<const VehiclePacks::Field*>>> banks;
		for (const auto& field : pack.audio) {
			if (field.section.compare(0, 11, "ImpactBank ")) continue;
			const auto dot = field.section.find_last_of('.');
			const auto local = dot == std::string::npos ? std::string() : field.section.substr(11, dot - 11);
			const auto cls = dot == std::string::npos ? VehicleImpact::kClass_None : VehicleImpact::FindClass(field.section.c_str() + dot + 1);
			const auto id = pack.id + ':' + local;
			if (local.empty() || !((local[0] >= 'a' && local[0] <= 'z') || (local[0] >= '0' && local[0] <= '9'))
				|| local.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos
				|| id.size() > VehiclePacks::kMaxIDBytes || cls >= VehicleImpact::kClass_BankCount) {
				errors.push_back({field.source, field.section, field.key, "expected [ImpactBank local-id.class-name]", field.line});
				continue;
			}
			if (field.key != "sTapFolder" && field.key != "sHitFolder" && field.key != "sBreakFolder" && field.key != "fGainDb") {
				errors.push_back({field.source, field.section, field.key, "unknown impact bank field", field.line});
				continue;
			}
			banks[id][cls].push_back(&field);
		}
		std::vector<ImpactBanks> parsed;
		for (const auto& profile : banks) {
			ImpactBanks candidate; candidate.id = profile.first;
			for (const auto& bank : profile.second) {
				std::ostringstream text;
				text << "[ImpactBank." << VehicleImpact::ClassName(bank.first) << "]\n";
				for (const auto* field : bank.second) text << field->key << '=' << field->value << '\n';
				VehicleImpact::ParseResult result;
				if (!VehicleImpact::ParseImpactText(text.str().c_str(), result) || result.unknownKeys) {
					for (const auto& error : result.rejected) {
						const auto key = error.detail.substr(0, error.detail.find('='));
						const VehiclePacks::Field* source = bank.second.front();
						for (const auto* field : bank.second) if (field->key == key) { source = field; break; }
						errors.push_back({source->source, source->section, source->key, error.reason + ": " + error.detail, source->line});
					}
					continue;
				}
				candidate.profile.banks[bank.first] = std::move(result.profile.banks[bank.first]);
				candidate.classMask |= 1u << bank.first;
			}
			parsed.push_back(std::move(candidate));
		}
		if (errors.size() != before) return false;
		output = std::move(parsed);
		return true;
	}
}
