#include <Windows.h>

#include "UserSettings.h"
#include "UserSettingsDocument.h"
#include "Log.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

namespace Drivables::UserSettings {
	using UserSettingsDocument::Document;

	namespace {
		struct Change {
			std::string section, key, value;
			bool erase;
		};

		constexpr const char* kHeader = ";written by New Vegas Drivables settings, safe to delete";
		constexpr Key kPotatoMode = {"Performance", "bPotatoMode", nullptr, "0"};
		std::atomic<bool> s_potatoMode{false};
		constexpr const char* kOwned[] = {kPotatoMode.section, "MountedTravellers", "Traffic", "Journeys", UserSettingsDocument::kMigrationSection};

		Document s_document;
		std::vector<Change> s_pending;
		bool s_loaded = false;

		Document Load(const char* path)
		{
			std::ifstream file(path);
			if (!file.is_open()) return Document();
			std::stringstream text;
			text << file.rdbuf();
			return Document::Parse(text.str());
		}

		bool Write(const char* path, Document document)
		{
			if (document.header.empty()) document.header.push_back(kHeader);
			return WriteText(path, document.Text());
		}

		bool Shipped(const Key& key, std::string& value)
		{
			char path[MAX_PATH], buffer[512];
			if (!key.shipped || !ConfigPath(key.shipped, path)) return false;
			GetPrivateProfileStringA(key.section, key.key, "\1", buffer, sizeof(buffer), path);
			if (buffer[0] == '\1') return false;
			value = buffer;
			return true;
		}

		void Migrate(const char* path)
		{
			UserSettingsDocument::Default keys[sizeof(kTrafficKeys) / sizeof(kTrafficKeys[0])];
			for (size_t i = 0; i < sizeof(kTrafficKeys) / sizeof(kTrafficKeys[0]); i++)
				keys[i] = {kTrafficKeys[i].section, kTrafficKeys[i].key, kTrafficKeys[i].fallback};
			auto shipped = [](const UserSettingsDocument::Default& entry, std::string& value) {
				for (const Key& key : kTrafficKeys)
					if (!strcmp(key.section, entry.section) && !strcmp(key.key, entry.key)) return Shipped(key, value);
				return false;
			};
			Document before = s_document;
			if (!UserSettingsDocument::MigrateOnce(s_document, kTrafficMigration, keys, sizeof(keys) / sizeof(keys[0]), shipped)) return;
			unsigned copied = 0;
			for (const Key& key : kTrafficKeys) copied += !before.Find(key.section, key.key) && s_document.Find(key.section, key.key);
			bool saved = Write(path, s_document);
			Log("user settings: %u traffic setting(s) moved out of %s, %s", copied, kTrafficFile, saved ? "saved" : "save failed");
			if (!saved) s_document = before;
		}

		void EnsureLoaded()
		{
			if (s_loaded) return;
			s_loaded = true;
			char path[MAX_PATH];
			if (!ConfigPath(kFileName, path)) {
				Log("user settings: cannot find the game folder");
				return;
			}
			s_document = Load(path);
			Migrate(path);
			const std::string* mode = s_document.Find(kPotatoMode.section, kPotatoMode.key);
			s_potatoMode.store(mode && *mode == "1", std::memory_order_relaxed);
		}

		void Mark(const char* section, const char* key, const char* value, bool erase)
		{
			EnsureLoaded();
			if (erase) s_document.Erase(section, key);
			else s_document.Set(section, key, value);
			s_pending.push_back({section, key, erase ? "" : value, erase});
		}
	}

	bool ConfigPath(const char* name, char* path, size_t size)
	{
		DWORD length = GetModuleFileNameA(nullptr, path, (DWORD)size);
		if (!length || length >= size) return false;
		char* slash = strrchr(path, '\\');
		if (!slash) return false;
		*slash = 0;
		return strcat_s(path, size, "\\Data\\config\\") == 0 && strcat_s(path, size, name) == 0;
	}

	void CarryOldNames()
	{
		static const char* const kKinds[] = {"settings", "user", "hints", "views", "workshop", "debug"};
		for (const char* kind : kKinds) {
			char was[64], now[64], from[MAX_PATH], to[MAX_PATH];
			sprintf_s(was, "DrivablesNVSE_%s.ini", kind);
			sprintf_s(now, "NewVegasDrivables_%s.ini", kind);
			if (!ConfigPath(was, from) || !ConfigPath(now, to)) continue;
			if (CopyFileA(from, to, TRUE)) Log("user settings: %s carried over to %s", was, now);
		}
	}

	std::string Read(const Key& key)
	{
		EnsureLoaded();
		if (const std::string* value = s_document.Find(key.section, key.key)) return *value;
		std::string value;
		return Shipped(key, value) ? UserSettingsDocument::Trim(value) : key.fallback;
	}

	int ReadInt(const Key& key)
	{
		std::string value = Read(key);
		char* end = nullptr;
		long number = strtol(value.c_str(), &end, 10);
		return end == value.c_str() ? atoi(key.fallback) : (int)number;
	}

	float ReadFloat(const Key& key)
	{
		std::string value = Read(key);
		char* end = nullptr;
		float number = strtof(value.c_str(), &end);
		while (end && (*end == ' ' || *end == '\t')) ++end;
		return end == value.c_str() || (end && *end) ? strtof(key.fallback, nullptr) : number;
	}

	void Set(const Key& key, const char* value)
	{
		std::string shipped;
		if (!Shipped(key, shipped)) shipped = key.fallback;
		bool inherited = UserSettingsDocument::SameValue(UserSettingsDocument::Trim(shipped), value);
		Mark(key.section, key.key, value, inherited);
	}

	void Put(const char* section, const char* key, const char* value) { Mark(section, key, value, false); }

	void Erase(const char* section, const char* key) { Mark(section, key, "", true); }

	bool Owned(const char* section)
	{
		for (const char* owned : kOwned)
			if (section && !_stricmp(section, owned)) return true;
		return false;
	}

	bool PotatoMode() { return s_potatoMode.load(std::memory_order_relaxed); }

	bool SetPotatoMode(bool enabled)
	{
		Set(kPotatoMode, enabled ? "1" : "0");
		s_potatoMode.store(enabled, std::memory_order_relaxed);
		bool saved = Flush();
		Log("potato mode: %s (%s)", enabled ? "on" : "off", saved ? "saved" : "session only");
		return saved;
	}

	bool Dirty() { return !s_pending.empty(); }

	bool Flush()
	{
		if (s_pending.empty()) return true;
		LogScope scope;
		char path[MAX_PATH];
		if (!ConfigPath(kFileName, path)) return false;
		//the pad page writes its own section in place, so the file on disk is the base, not the cache
		Document document = Load(path);
		for (const Change& change : s_pending)
			if (change.erase) document.Erase(change.section.c_str(), change.key.c_str());
			else document.Set(change.section.c_str(), change.key.c_str(), change.value);
		if (!Write(path, document)) return false;
		s_document = document;
		s_pending.clear();
		return true;
	}

	bool WriteText(const char* path, const std::string& text)
	{
		std::string temporary = std::string(path) + ".tmp";
		std::ofstream file(temporary, std::ios::trunc);
		if (!file.is_open()) {
			Log("user settings: cannot write %s", temporary.c_str());
			return false;
		}
		file << text;
		file.flush();
		bool wrote = file.good();
		file.close();
		if (wrote && MoveFileExA(temporary.c_str(), path, MOVEFILE_REPLACE_EXISTING)) return true;
		Log("user settings: cannot replace %s, error %u", path, wrote ? GetLastError() : 0u);
		DeleteFileA(temporary.c_str());
		return false;
	}
}
