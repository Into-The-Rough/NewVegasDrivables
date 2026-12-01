#include "VehicleImpactProfile.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace VehicleImpact
{
	namespace
	{
		const char* kClassNames[kClass_BankCount] = {
			"vegetation", "thin_metal", "solid_metal", "hollow_metal", "wood",
			"hollow_wood", "stone", "glass", "organic", "generic_rigid"
		};

		void Trim(std::string& text)
		{
			size_t first = text.find_first_not_of(" \t\r\n");
			if (first == std::string::npos) {
				text.clear();
				return;
			}
			size_t last = text.find_last_not_of(" \t\r\n");
			text = text.substr(first, last - first + 1);
		}

		bool EqualNoCase(const char* a, const char* b)
		{
			for (; *a && *b; a++, b++) {
				char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
				char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
				if (ca != cb) return false;
			}
			return !*a && !*b;
		}

		bool PrefixNoCase(const char* text, const char* prefix, size_t length)
		{
			for (size_t i = 0; i < length; i++) {
				if (!text[i]) return false;
				char ca = text[i] >= 'A' && text[i] <= 'Z' ? (char)(text[i] + 32) : text[i];
				char cb = prefix[i] >= 'A' && prefix[i] <= 'Z' ? (char)(prefix[i] + 32) : prefix[i];
				if (ca != cb) return false;
			}
			return true;
		}

		void CopyID(char* target, size_t capacity, const char* source)
		{
			size_t i = 0;
			for (; source[i] && i + 1 < capacity; i++) target[i] = source[i];
			target[i] = 0;
		}

		int CompareNoCase(const char* a, const char* b)
		{
			for (;; a++, b++) {
				char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
				char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
				if (ca != cb) return ca < cb ? -1 : 1;
				if (!ca) return 0;
			}
		}

		bool ParseNumber(const std::string& text, float& out)
		{
			if (text.empty()) return false;
			char* end = nullptr;
			double value = strtod(text.c_str(), &end);
			if (!end || *end) return false;
			if (!std::isfinite(value)) return false;
			out = (float)value;
			return true;
		}

		bool ParseIndex(const std::string& text, int& out)
		{
			if (text.empty()) return false;
			char* end = nullptr;
			long value = strtol(text.c_str(), &end, 10);
			if (!end || *end || value < 0) return false;
			out = (int)value;
			return true;
		}

		void Reject(ParseResult& out, const char* where, const char* reason, const std::string& detail)
		{
			Rejection entry;
			entry.where = where;
			entry.reason = reason;
			entry.detail = detail;
			out.rejected.push_back(entry);
		}
	}

	const char* ClassName(int cls)
	{
		if (cls >= 0 && cls < kClass_BankCount) return kClassNames[cls];
		if (cls == kClass_EngineMaterial) return "engine_material";
		return "none";
	}

	int FindClass(const char* name)
	{
		if (!name) return kClass_None;
		for (int cls = 0; cls < kClass_BankCount; cls++)
			if (EqualNoCase(name, kClassNames[cls])) return cls;
		return kClass_None;
	}

	ImpactProfile::ImpactProfile()
	{
		for (int material = 0; material < kMaxRawMaterial; material++)
			materialClass[material] = kClass_None;
	}

	static const char* BankFolder(const ImpactBank& bank, ImpactKind kind)
	{
		const std::string* folder = nullptr;
		if (kind == kImpact_Tap) folder = &bank.tapFolder;
		else if (kind == kImpact_Hit || kind == kImpact_Actor) folder = &bank.hitFolder;
		else if (kind == kImpact_Break) folder = &bank.breakFolder;
		return folder && !folder->empty() ? folder->c_str() : nullptr;
	}

	const char* ImpactProfile::Folder(int cls, ImpactKind kind) const
	{
		if (cls < 0 || cls >= kClass_BankCount) return nullptr;
		return BankFolder(banks[cls], kind);
	}

	const char* ImpactProfile::MaterialFolder(int material, ImpactKind kind) const
	{
		if (material < 0 || material >= kMaxRawMaterial) return nullptr;
		return BankFolder(materialBanks[material], kind);
	}

	float ImpactProfile::MaterialGainDb(int material) const
	{
		if (material < 0 || material >= kMaxRawMaterial) return 0;
		return materialBanks[material].gainDb;
	}

	int ImpactProfile::OverrideClass(const char* editorID) const
	{
		if (!editorID || !*editorID) return kClass_None;
		int first = 0, last = overrideCount;
		while (first < last) {
			int middle = first + (last - first) / 2;
			int compare = CompareNoCase(editorID, overrides[middle].editorID);
			if (compare < 0) last = middle;
			else if (compare > 0) first = middle + 1;
			else return overrides[middle].cls;
		}
		return kClass_None;
	}

	bool CheckFolderPath(const std::string& path, std::string& reason)
	{
		if (path.empty()) { reason = "bad-path"; return false; }
		if (path.size() > kMaxFolderChars) { reason = "bad-path"; return false; }
		if (path.find('/') != std::string::npos) { reason = "bad-path"; return false; }
		if (path.find("..") != std::string::npos) { reason = "bad-path"; return false; }
		if (path.find(':') != std::string::npos) { reason = "bad-path"; return false; }
		//Data\ for loose folders, bare fx\ for BSA content (the SOUN FNAM style the resolver eats)
		bool loose = path.size() >= 6 && PrefixNoCase(path.c_str(), "Data\\", 5);
		bool archive = path.size() >= 4 && PrefixNoCase(path.c_str(), "fx\\", 3);
		if (!loose && !archive) { reason = "bad-path"; return false; }
		if (path[path.size() - 1] != '\\') { reason = "bad-path"; return false; }
		return true;
	}

	bool ParseDestructibleValue(const std::string& value, float& breakKJ, float& workKJ,
		int& cls, std::string& reason)
	{
		cls = kClass_None;
		size_t comma = value.find(',');
		if (comma == std::string::npos) { reason = "bad-number"; return false; }
		size_t second = value.find(',', comma + 1);
		std::string breakText = value.substr(0, comma);
		std::string workText = second == std::string::npos
			? value.substr(comma + 1) : value.substr(comma + 1, second - comma - 1);
		Trim(breakText);
		Trim(workText);
		if (!ParseNumber(breakText, breakKJ) || !ParseNumber(workText, workKJ)) {
			reason = "bad-number";
			return false;
		}
		if (breakKJ <= 0 || workKJ <= 0 || workKJ > breakKJ) { reason = "bad-number"; return false; }
		if (second != std::string::npos) {
			std::string clsText = value.substr(second + 1);
			Trim(clsText);
			if (clsText.find(',') != std::string::npos) { reason = "bad-number"; return false; }
			cls = FindClass(clsText.c_str());
			if (cls == kClass_None) { reason = "unknown-class"; return false; }
		}
		return true;
	}

	bool ParseImpactText(const char* text, ParseResult& out)
	{
		out.profile = ImpactProfile();
		out.rejected.clear();
		out.unknownKeys = 0;
		out.valid = false;
		if (!text) return false;

		std::string section;
		int bankClass = kClass_None;
		int bankMaterial = -1;
		const char* cursor = text;
		while (*cursor) {
			const char* lineEnd = cursor;
			while (*lineEnd && *lineEnd != '\n') lineEnd++;
			std::string line(cursor, lineEnd - cursor);
			cursor = *lineEnd ? lineEnd + 1 : lineEnd;
			Trim(line);
			if (line.empty() || line[0] == ';' || line[0] == '#') continue;

			if (line[0] == '[') {
				size_t close = line.find(']');
				if (close == std::string::npos) {
					Reject(out, "section", "bad-section", line);
					continue;
				}
				section = line.substr(1, close - 1);
				Trim(section);
				bankClass = kClass_None;
				bankMaterial = -1;
				if (section.size() > 11 && PrefixNoCase(section.c_str(), "ImpactBank.", 11)) {
					std::string suffix = section.substr(11);
					if (ParseIndex(suffix, bankMaterial)) {
						if (bankMaterial >= kMaxRawMaterial) {
							bankMaterial = -1;
							Reject(out, section.c_str(), "bad-material-index", suffix);
						}
					}
					else {
						bankClass = FindClass(suffix.c_str());
						if (bankClass == kClass_None)
							Reject(out, section.c_str(), "unknown-class", suffix);
					}
				}
				else if (!EqualNoCase(section.c_str(), "General")
					&& !EqualNoCase(section.c_str(), "MaterialMap")
					&& !EqualNoCase(section.c_str(), "ImpactOverrides")) {
					Reject(out, section.c_str(), "unknown-section", section);
				}
				continue;
			}

			size_t equals = line.find('=');
			if (equals == std::string::npos) {
				Reject(out, section.c_str(), "bad-line", line);
				continue;
			}
			std::string key = line.substr(0, equals);
			std::string value = line.substr(equals + 1);
			Trim(key);
			Trim(value);
			if (key.empty()) {
				Reject(out, section.c_str(), "bad-line", line);
				continue;
			}

			if (EqualNoCase(section.c_str(), "General")) {
				struct GeneralKey { const char* name; float* target; float minimum; float maximum; };
				float voices = (float)out.profile.maxVoices;
				const GeneralKey table[] = {
					{ "fSameTargetCooldownSeconds", &out.profile.sameTargetCooldown, 0, 10.0f },
					{ "fGlobalCooldownSeconds", &out.profile.globalCooldown, 0, 10.0f },
					{ "iMaximumImpactVoices", &voices, 1.0f, 4.0f },
					{ "fTapMinimumSpeed", &out.profile.tapMinimumSpeed, 0, 100000.0f },
					{ "fHitSpeed", &out.profile.hitSpeed, 1.0f, 100000.0f },
					{ "fChassisEnergyKJ", &out.profile.chassisEnergyKJ, 0.001f, 100000.0f },
					{ "fFullGainSpeed", &out.profile.fullGainSpeed, 1.0f, 100000.0f },
					{ "fOwnerlessGridUnits", &out.profile.ownerlessGridUnits, 1.0f, 100000.0f },
					{ "fEngineTierMass", &out.profile.engineTierMass, 0.001f, 100000.0f },
				};
				const GeneralKey* match = nullptr;
				for (const GeneralKey& entry : table)
					if (key == entry.name) { match = &entry; break; }
				if (!match) {
					out.unknownKeys++;
					continue;
				}
				float number = 0;
				if (!ParseNumber(value, number) || number < match->minimum || number > match->maximum) {
					Reject(out, "General", "bad-number", key + "=" + value);
					continue;
				}
				*match->target = number;
				out.profile.maxVoices = (int)voices;
			}
			else if (EqualNoCase(section.c_str(), "MaterialMap")) {
				int material = 0;
				if (!ParseIndex(key, material) || material >= kMaxRawMaterial) {
					Reject(out, "MaterialMap", "bad-material-index", key);
					continue;
				}
				int cls = FindClass(value.c_str());
				if (cls == kClass_None) {
					Reject(out, "MaterialMap", "unknown-class", value);
					continue;
				}
				out.profile.materialClass[material] = cls;
			}
			else if (bankClass != kClass_None || bankMaterial >= 0) {
				ImpactBank& bank = bankMaterial >= 0
					? out.profile.materialBanks[bankMaterial] : out.profile.banks[bankClass];
				if (key == "sTapFolder" || key == "sHitFolder" || key == "sBreakFolder") {
					std::string reason;
					if (!CheckFolderPath(value, reason)) {
						Reject(out, section.c_str(), reason.c_str(), key + "=" + value);
						continue;
					}
					if (key == "sTapFolder") bank.tapFolder = value;
					else if (key == "sHitFolder") bank.hitFolder = value;
					else bank.breakFolder = value;
				}
				else if (key == "fGainDb") {
					float number = 0;
					if (!ParseNumber(value, number) || number < -60.0f || number > 20.0f) {
						Reject(out, section.c_str(), "bad-number", key + "=" + value);
						continue;
					}
					bank.gainDb = number;
				}
				else
					out.unknownKeys++;
			}
			else if (EqualNoCase(section.c_str(), "ImpactOverrides")) {
				if (key.size() >= sizeof(out.profile.overrides[0].editorID)) {
					Reject(out, "ImpactOverrides", "editor-id-too-long", key);
					continue;
				}
				int cls = FindClass(value.c_str());
				if (cls == kClass_None) {
					Reject(out, "ImpactOverrides", "unknown-class", key + "=" + value);
					continue;
				}
				int slot = out.profile.overrideCount;
				for (int i = 0; i < out.profile.overrideCount; i++)
					if (!CompareNoCase(key.c_str(), out.profile.overrides[i].editorID)) {
						slot = i;
						Reject(out, "ImpactOverrides", "duplicate-key", key);
						break;
					}
				if (slot == out.profile.overrideCount) {
					if (out.profile.overrideCount >= kMaxOverrides) {
						Reject(out, "ImpactOverrides", "table-full", key);
						continue;
					}
					out.profile.overrideCount++;
				}
				CopyID(out.profile.overrides[slot].editorID,
					sizeof(out.profile.overrides[slot].editorID), key.c_str());
				out.profile.overrides[slot].cls = cls;
			}
		}

		for (int i = 1; i < out.profile.overrideCount; i++) {
			OverrideSpec entry = out.profile.overrides[i];
			int j = i;
			while (j > 0 && CompareNoCase(out.profile.overrides[j - 1].editorID, entry.editorID) > 0) {
				out.profile.overrides[j] = out.profile.overrides[j - 1];
				j--;
			}
			out.profile.overrides[j] = entry;
		}

		out.valid = out.rejected.empty();
		return out.valid;
	}

	bool ParseImpactFile(const char* path, ParseResult& out)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file.is_open()) {
			out.valid = false;
			Rejection entry;
			entry.where = "file";
			entry.reason = "missing-file";
			entry.detail = path ? path : "";
			out.rejected.push_back(entry);
			return false;
		}
		std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		return ParseImpactText(text.c_str(), out);
	}
}
