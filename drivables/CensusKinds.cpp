#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "CensusKinds.h"
#include "FormSpec.h"
#include "RideShares.h"
#include "SceneApi.h"
#include "Log.h"
#include <string>
#include <vector>

namespace Drivables::CensusKinds {
	constexpr UInt32 kInFaction = 0x8B8E90;
	constexpr int kMaxKinds = 32;

	struct Kind {
		std::string name;
		std::vector<std::string> factionSpecs;
		std::vector<std::string> worldSpecs;
		std::vector<UInt32> factions;
		std::vector<UInt32> worlds;
		bool civilian = false;
	};

	static std::vector<Kind> s_kinds;
	static bool s_resolved = false;

	//key=value lines, separated by newlines or by the nul a profile section read leaves between them
	static void Rows(const char* text, size_t length, std::vector<std::pair<std::string, std::string>>& out)
	{
		out.clear();
		std::string line;
		for (size_t i = 0; i <= length; i++) {
			char c = i < length ? text[i] : '\0';
			if (c != '\0' && c != '\n' && c != '\r') {
				line += c;
				continue;
			}
			std::string trimmed = RideShares::Trim(line);
			line.clear();
			size_t equals = trimmed.find('=');
			if (trimmed.empty() || trimmed[0] == ';' || equals == std::string::npos) continue;
			out.emplace_back(RideShares::Trim(trimmed.substr(0, equals)), trimmed.substr(equals + 1));
		}
	}

	static Kind* Find(const std::string& name)
	{
		for (Kind& kind : s_kinds)
			if (RideShares::SameName(kind.name, name)) return &kind;
		return nullptr;
	}

	void ReadSettings(const char* path)
	{
		s_kinds.clear();
		s_resolved = false;
		static char section[16384];
		DWORD length = GetPrivateProfileSectionA("CensusKinds", section, sizeof section, path);
		std::vector<std::pair<std::string, std::string>> rows;
		if (length) Rows(section, length, rows);
		else {
			std::string text = kDefaultRows;
			Rows(text.c_str(), text.size(), rows);
		}
		for (const auto& [name, factions] : rows) {
			if (name.empty() || Find(name) || (int)s_kinds.size() >= kMaxKinds) {
				Log("census kinds: row '%s' skipped (empty, repeated or past %d kinds)", name.c_str(), kMaxKinds);
				continue;
			}
			Kind kind;
			kind.name = name;
			FormSpec::Split(factions.c_str(), kind.factionSpecs);
			s_kinds.push_back(kind);
		}
		length = GetPrivateProfileSectionA("CensusKindWorlds", section, sizeof section, path);
		Rows(section, length, rows);
		for (const auto& [name, worlds] : rows) {
			Kind* kind = Find(name);
			if (kind) FormSpec::Split(worlds.c_str(), kind->worldSpecs);
			else Log("census kinds: worldspaces for unknown kind '%s' skipped", name.c_str());
		}
		char civilian[512];
		GetPrivateProfileStringA("Census", "sCivilianKinds", kDefaultCivilianKinds, civilian, sizeof civilian, path);
		std::vector<std::string> names;
		FormSpec::Split(civilian, names);
		for (const std::string& name : names) {
			Kind* kind = Find(name);
			if (kind) kind->civilian = true;
			else Log("census kinds: civilian kind '%s' is not a kind", name.c_str());
		}
		for (const Kind& kind : s_kinds)
			Log("census kinds: %s, %u factions%s%s", kind.name.c_str(), (UInt32)kind.factionSpecs.size(),
				kind.civilian ? ", civilian" : "", kind.worldSpecs.empty() ? "" : ", limited to listed worldspaces");
	}

	//factions and worldspaces resolve lazily, the runtime map is only complete once data has loaded
	static void Resolve()
	{
		if (s_resolved) return;
		s_resolved = true;
		for (Kind& kind : s_kinds) {
			kind.factions.clear();
			kind.worlds.clear();
			for (const std::string& spec : kind.factionSpecs) {
				TESForm* form = FormSpec::Resolve(spec);
				if (form && form->typeID == kFormType_TESFaction) kind.factions.push_back(form->refID);
				else Log("census kinds: %s faction '%s' not loaded", kind.name.c_str(), spec.c_str());
			}
			for (const std::string& spec : kind.worldSpecs) {
				TESForm* form = FormSpec::Resolve(spec);
				if (form && form->typeID == kFormType_TESWorldSpace) kind.worlds.push_back(form->refID);
				else Log("census kinds: %s worldspace '%s' not loaded", kind.name.c_str(), spec.c_str());
			}
		}
	}

	int Count()
	{
		return (int)s_kinds.size();
	}

	const char* Name(int kind)
	{
		return kind >= 0 && kind < Count() ? s_kinds[kind].name.c_str() : "unrecognised";
	}

	bool Civilian(int kind)
	{
		return kind >= 0 && kind < Count() && s_kinds[kind].civilian;
	}

	static bool InWorld(const Kind& kind, unsigned worldID)
	{
		if (kind.worldSpecs.empty()) return true;
		for (UInt32 id : kind.worlds)
			if (id == worldID) return true;
		return false;
	}

	int Of(Actor* actor, unsigned worldID)
	{
		if (!actor) return kUnrecognised;
		Resolve();
		for (int i = 0; i < Count(); i++) {
			const Kind& kind = s_kinds[i];
			if (!InWorld(kind, worldID)) continue;
			for (UInt32 id : kind.factions) {
				TESForm* form = LookupForm(id);
				if (form && form->typeID == kFormType_TESFaction && ThisCall<bool>(kInFaction, actor, form)) return i;
			}
		}
		return kUnrecognised;
	}
}
