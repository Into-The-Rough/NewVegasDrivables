#pragma once

#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <vector>

namespace Drivables::UserSettingsDocument {
	struct Entry {
		std::string key, value;
	};

	struct Section {
		std::string name;
		std::vector<Entry> entries;
	};

	struct Default {
		const char* section;
		const char* key;
		const char* value;
	};

	constexpr const char* kMigrationSection = "Migration";

	inline bool Same(const std::string& a, const char* b)
	{
		size_t i = 0;
		for (; i < a.size() && b[i]; i++)
			if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
		return i == a.size() && !b[i];
	}

	inline std::string Trim(const std::string& text)
	{
		size_t first = text.find_first_not_of(" \t\r\n");
		if (first == std::string::npos) return "";
		size_t last = text.find_last_not_of(" \t\r\n");
		return text.substr(first, last - first + 1);
	}

	//numbers compare by value so 10 and 10.0 agree, anything else by text
	inline bool SameValue(const std::string& a, const std::string& b)
	{
		char *endA = nullptr, *endB = nullptr;
		double x = std::strtod(a.c_str(), &endA), y = std::strtod(b.c_str(), &endB);
		if (!a.empty() && !b.empty() && !*endA && !*endB) return x == y;
		return Same(a, b.c_str());
	}

	struct Document {
		std::vector<std::string> header;
		std::vector<Section> sections;

		static Document Parse(const std::string& text)
		{
			Document document;
			Section* active = nullptr;
			size_t at = 0;
			while (at <= text.size()) {
				size_t end = text.find('\n', at);
				if (end == std::string::npos) end = text.size();
				std::string line = Trim(text.substr(at, end - at));
				at = end + 1;
				if (line.empty()) continue;
				if (line[0] == '[') {
					size_t close = line.find(']');
					std::string name = Trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1));
					active = document.FindSection(name.c_str());
					if (!active) {
						document.sections.push_back({name, {}});
						active = &document.sections.back();
					}
					continue;
				}
				size_t equals = line.find('=');
				if (line[0] == ';' || line[0] == '#' || equals == std::string::npos) {
					if (active) active->entries.push_back({"", line});
					else document.header.push_back(line);
					continue;
				}
				if (!active) continue;
				std::string key = Trim(line.substr(0, equals)), value = Trim(line.substr(equals + 1));
				if (Entry* entry = Find(*active, key.c_str())) entry->value = value;
				else active->entries.push_back({key, value});
			}
			return document;
		}

		std::string Text() const
		{
			std::string text;
			for (const std::string& line : header) text += line + "\n";
			for (const Section& section : sections) {
				bool any = false;
				for (const Entry& entry : section.entries) any = any || !entry.key.empty();
				if (!any) continue;
				if (!text.empty()) text += "\n";
				text += "[" + section.name + "]\n";
				for (const Entry& entry : section.entries)
					text += entry.key.empty() ? entry.value + "\n" : entry.key + "=" + entry.value + "\n";
			}
			return text;
		}

		Section* FindSection(const char* name)
		{
			for (Section& section : sections)
				if (Same(section.name, name)) return &section;
			return nullptr;
		}

		static Entry* Find(Section& section, const char* key)
		{
			for (Entry& entry : section.entries)
				if (!entry.key.empty() && Same(entry.key, key)) return &entry;
			return nullptr;
		}

		const std::string* Find(const char* section, const char* key) const
		{
			Section* found = const_cast<Document*>(this)->FindSection(section);
			Entry* entry = found ? Find(*found, key) : nullptr;
			return entry ? &entry->value : nullptr;
		}

		void Set(const char* section, const char* key, const std::string& value)
		{
			Section* found = FindSection(section);
			if (!found) {
				sections.push_back({section, {}});
				found = &sections.back();
			}
			if (Entry* entry = Find(*found, key)) entry->value = value;
			else found->entries.push_back({key, value});
		}

		bool Erase(const char* section, const char* key)
		{
			Section* found = FindSection(section);
			if (!found) return false;
			for (size_t i = 0; i < found->entries.size(); i++)
				if (!found->entries[i].key.empty() && Same(found->entries[i].key, key)) {
					found->entries.erase(found->entries.begin() + (std::ptrdiff_t)i);
					return true;
				}
			return false;
		}
	};

	//copies a shipped value the player changed away from the compiled default, once, without overwriting the user file
	template<class Shipped>
	bool MigrateOnce(Document& user, const char* marker, const Default* keys, size_t count, Shipped shipped)
	{
		const std::string* done = user.Find(kMigrationSection, marker);
		if (done && *done == "1") return false;
		for (size_t i = 0; i < count; i++) {
			std::string value;
			if (user.Find(keys[i].section, keys[i].key) || !shipped(keys[i], value)) continue;
			if (!SameValue(Trim(value), keys[i].value)) user.Set(keys[i].section, keys[i].key, Trim(value));
		}
		user.Set(kMigrationSection, marker, "1");
		return true;
	}
}
