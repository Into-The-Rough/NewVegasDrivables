#include "VehicleAudioProfile.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace VehicleAudio
{
	namespace
	{
		const char* kBankNames[kBank_Count] = {
			"engine.off", "engine.on", "exhaust.off", "exhaust.on", "transmission", "chain"
		};

		const char* kShotNames[kShot_Count] = {
			"limiter", "upshift", "downshift", "reversal", "turboRelease", "backfire"
		};

		struct KeyValue
		{
			std::string key;
			std::string value;
		};

		struct Section
		{
			std::string id;
			std::vector<KeyValue> keys;
			bool duplicateKey = false;
			std::string duplicateName;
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

		bool StartsWithNoCase(const std::string& text, const char* prefix)
		{
			size_t length = strlen(prefix);
			if (text.size() < length) return false;
			for (size_t i = 0; i < length; i++) {
				char ca = text[i] >= 'A' && text[i] <= 'Z' ? (char)(text[i] + 32) : text[i];
				char cb = prefix[i] >= 'A' && prefix[i] <= 'Z' ? (char)(prefix[i] + 32) : prefix[i];
				if (ca != cb) return false;
			}
			return true;
		}

		bool EndsWithNoCase(const std::string& text, const char* suffix)
		{
			size_t length = strlen(suffix);
			if (text.size() < length) return false;
			return StartsWithNoCase(text.substr(text.size() - length), suffix);
		}

		bool AllDigits(const std::string& text)
		{
			if (text.empty()) return false;
			for (char ch : text)
				if (ch < '0' || ch > '9') return false;
			return true;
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

		bool ParseCount(const std::string& text, int& out)
		{
			if (text.empty()) return false;
			char* end = nullptr;
			long value = strtol(text.c_str(), &end, 10);
			if (!end || *end || value < 0) return false;
			out = (int)value;
			return true;
		}

		const std::string* Find(const Section& section, const std::string& key)
		{
			for (const KeyValue& entry : section.keys)
				if (entry.key == key) return &entry.value;
			return nullptr;
		}

		void Split(const std::string& value, std::vector<std::string>& parts)
		{
			parts.clear();
			size_t start = 0;
			while (true) {
				size_t bar = value.find('|', start);
				std::string piece = bar == std::string::npos
					? value.substr(start) : value.substr(start, bar - start);
				Trim(piece);
				parts.push_back(piece);
				if (bar == std::string::npos) break;
				start = bar + 1;
			}
		}

		bool ReadSections(const char* text, std::vector<Section>& sections)
		{
			const char* cursor = text;
			Section* active = nullptr;
			bool sawAny = false;
			while (*cursor) {
				const char* end = strchr(cursor, '\n');
				std::string line = end ? std::string(cursor, end - cursor) : std::string(cursor);
				cursor = end ? end + 1 : cursor + strlen(cursor);
				Trim(line);
				if (line.empty() || line[0] == ';' || line[0] == '#') continue;
				if (line[0] == '[') {
					size_t close = line.find(']');
					std::string name = close == std::string::npos ? "" : line.substr(1, close - 1);
					Trim(name);
					active = nullptr;
					if (!StartsWithNoCase(name, "AudioProfile.")) continue;
					sawAny = true;
					sections.push_back(Section());
					sections.back().id = name.substr(strlen("AudioProfile."));
					Trim(sections.back().id);
					active = &sections.back();
					continue;
				}
				if (!active) continue;
				size_t equals = line.find('=');
				if (equals == std::string::npos) continue;
				std::string key = line.substr(0, equals);
				std::string value = line.substr(equals + 1);
				Trim(key);
				Trim(value);
				if (key.empty()) continue;
				if (Find(*active, key)) {
					active->duplicateKey = true;
					if (active->duplicateName.empty()) active->duplicateName = key;
					continue;
				}
				KeyValue entry;
				entry.key = key;
				entry.value = value;
				active->keys.push_back(entry);
			}
			return sawAny;
		}

		struct Failure
		{
			std::string reason;
			std::string field;
		};

		bool ParsePath(const std::string& raw, std::string& out, Failure& failure, const char* field)
		{
			if (!CheckRuntimePath(raw, failure.reason)) {
				failure.field = field;
				out.clear();
				return false;
			}
			out = raw;
			return true;
		}

		bool ParseNode(const std::string& value, RpmNode& node, Failure& failure, const char* field)
		{
			std::vector<std::string> parts;
			Split(value, parts);
			if (parts.size() < 2 || parts.size() > 3) {
				failure.reason = "bad-node-format";
				failure.field = field;
				return false;
			}
			if (!ParseNumber(parts[0], node.rpm) || node.rpm <= 0) {
				failure.reason = "rpm-invalid";
				failure.field = field;
				return false;
			}
			if (!ParsePath(parts[1], node.path, failure, field)) return false;
			node.gain = 1.0f;
			if (parts.size() == 3 && (!ParseNumber(parts[2], node.gain) || node.gain < 0)) {
				failure.reason = "gain-invalid";
				failure.field = field;
				return false;
			}
			return true;
		}

		bool ParseShot(const std::string& value, OneShot& shot, Failure& failure, const char* field)
		{
			std::vector<std::string> parts;
			Split(value, parts);
			if (parts.empty() || parts.size() > 3) {
				failure.reason = "bad-oneshot-format";
				failure.field = field;
				return false;
			}
			if (!ParsePath(parts[0], shot.path, failure, field)) return false;
			shot.gain = 1.0f;
			shot.weight = 1.0f;
			if (parts.size() >= 2 && (!ParseNumber(parts[1], shot.gain) || shot.gain < 0)) {
				failure.reason = "gain-invalid";
				failure.field = field;
				return false;
			}
			if (parts.size() == 3 && (!ParseNumber(parts[2], shot.weight) || shot.weight <= 0)) {
				failure.reason = "weight-invalid";
				failure.field = field;
				return false;
			}
			return true;
		}

		bool ParseGroup(const Section& section, const char* prefix, int limit,
			std::vector<std::string>& values, Failure& failure)
		{
			values.clear();
			std::string countKey = std::string(prefix) + ".count";
			const std::string* rawCount = Find(section, countKey);
			int count = 0;
			if (rawCount && !ParseCount(*rawCount, count)) {
				failure.reason = "bad-count";
				failure.field = countKey;
				return false;
			}
			if (count > limit) {
				failure.reason = "too-many-nodes";
				failure.field = countKey;
				return false;
			}
			for (int index = 0; index < count; index++) {
				char key[64];
				snprintf(key, sizeof(key), "%s.%d", prefix, index);
				const std::string* value = Find(section, key);
				if (!value) {
					failure.reason = "missing-node";
					failure.field = key;
					return false;
				}
				values.push_back(*value);
			}
			std::string dotted = std::string(prefix) + ".";
			for (const KeyValue& entry : section.keys) {
				if (entry.key.compare(0, dotted.size(), dotted) != 0) continue;
				std::string suffix = entry.key.substr(dotted.size());
				if (!AllDigits(suffix)) continue;
				if (atoi(suffix.c_str()) >= count) {
					failure.reason = "extra-node";
					failure.field = entry.key;
					return false;
				}
			}
			return true;
		}

		CurveID ParseCurve(const std::string& value, CurveID fallback)
		{
			if (EqualNoCase(value.c_str(), "linear")) return kCurve_Linear;
			if (EqualNoCase(value.c_str(), "equal-power")) return kCurve_EqualPower;
			return fallback;
		}

		bool ApplySettings(const Section& section, Profile& profile, Failure& failure, int& unknown)
		{
			for (const KeyValue& entry : section.keys) {
				const std::string& key = entry.key;
				if (key[0] == 'f') {
					float value = 0;
					if (!ParseNumber(entry.value, value)) {
						failure.reason = "setting-not-finite";
						failure.field = key;
						return false;
					}
					if (key == "fPitchMinimum") profile.pitchMin = value;
					else if (key == "fPitchMaximum") profile.pitchMax = value;
					else if (key == "fRpmSmoothingSeconds") profile.rpmSmoothing = value;
					else if (key == "fLoadSmoothingSeconds") profile.loadSmoothing = value;
					else if (key == "fShiftMinimumGain") profile.shiftMinGain = value;
					else if (key == "fShiftAttackFraction") profile.shiftAttack = value;
					else if (key == "fShiftReleaseFraction") profile.shiftRelease = value;
					else if (key == "fShiftRpmGlideStartFraction") profile.shiftGlideStart = value;
					else if (key == "fShiftRpmGlideEndFraction") profile.shiftGlideEnd = value;
					else if (key == "fShiftNodeFadeScale") profile.shiftNodeFadeScale = value;
					else if (key == "fEngineMainGainDb") profile.engineGainDb = value;
					else if (key == "fExhaustMainGainDb") profile.exhaustGainDb = value;
					else if (key == "fEngineOffLoadGain") profile.engineOffGain = value;
					else if (key == "fEngineOnLoadGain") profile.engineOnGain = value;
					else if (key == "fExhaustOffLoadGain") profile.exhaustOffGain = value;
					else if (key == "fExhaustOnLoadGain") profile.exhaustOnGain = value;
					else if (key == "fProfileBusTrimDb") profile.busTrimDb = value;
					else if (key == "fIdleBoostDb") profile.idleBoostDb = value;
					else if (key == "fIdleBoostStartRPM") profile.idleBoostStartRPM = value;
					else if (key == "fIdleBoostEndRPM") profile.idleBoostEndRPM = value;
					else if (key == "fNodeSwitchFraction") profile.nodeSwitchFraction = value;
					else if (key == "fCrossfadeWidth") profile.crossfadeWidth = value;
					else if (key == "fLoadCrossfadeWidth") profile.loadCrossfadeWidth = value;
					else if (key == "fStartSeconds") profile.startSeconds = value;
					else if (key == "fShutdownSeconds") profile.shutdownSeconds = value;
					else if (key == "fSourceIdleRPM") profile.sourceIdleRPM = value;
					else if (key == "fSourceRedlineRPM") profile.sourceRedlineRPM = value;
					else if (key == "fMidrangeLift") profile.midrangeLift = value;
					else if (key == "fPitchRise") profile.pitchRise = value;
					else if (key == "fPitchRiseStartRPM") profile.pitchRiseStartRPM = value;
					else if (key == "fPitchRiseEndRPM") profile.pitchRiseEndRPM = value;
					else if (key == "fPhysicalIdleRPM") profile.physicalIdleRPM = value;
					else if (key == "fPhysicalRedlineRPM") profile.physicalRedlineRPM = value;
					else unknown++;
					continue;
				}
				if (key.compare(0, 8, "sSample.") == 0) {
					std::string name = key.substr(8);
					if (entry.value.empty()) continue;
					std::string* target = nullptr;
					if (name == "idle") target = &profile.idleSample;
					else if (name == "start") target = &profile.startSample;
					else if (name == "shutdown") target = &profile.shutdownSample;
					if (!target) {
						unknown++;
						continue;
					}
					if (!ParsePath(entry.value, *target, failure, key.c_str())) return false;
					continue;
				}
				if (key == "sNodeBlend") {
					if (EqualNoCase(entry.value.c_str(), "switch")) profile.switchNodes = true;
					else if (EqualNoCase(entry.value.c_str(), "crossfade")) profile.switchNodes = false;
					else {
						failure.reason = "node-blend-invalid";
						failure.field = key;
						return false;
					}
				}
				else if (key == "sCrossfadeCurve") profile.nodeCurve = ParseCurve(entry.value, kCurve_Linear);
				else if (key == "sLoadCrossfadeCurve") profile.loadCurve = ParseCurve(entry.value, kCurve_Linear);
				else if (key == "sMissingOffLoadFallback")
					profile.useOnLoadForMissingOff = EqualNoCase(entry.value.c_str(), "use-on-load");
				else if (key == "sVehicleProfile") profile.vehicleProfile = entry.value;
			}
			if (profile.pitchMin <= 0 || profile.pitchMax < profile.pitchMin) {
				failure.reason = "pitch-bounds-invalid";
				failure.field = "fPitchMinimum";
				return false;
			}
			bool anyMapKey = profile.sourceIdleRPM > 0 || profile.sourceRedlineRPM > 0
				|| profile.physicalIdleRPM > 0 || profile.physicalRedlineRPM > 0;
			if (anyMapKey && !profile.MapsRPM()) {
				failure.reason = "rpm-map-incomplete";
				failure.field = "fSourceRedlineRPM";
				return false;
			}
			//the hump's steepest fall is 3.85 times its height, keep pitch rising
			if (profile.midrangeLift < 0 || profile.midrangeLift > 0.2f
				|| (profile.midrangeLift > 0 && !profile.MapsRPM())) {
				failure.reason = "midrange-lift-invalid";
				failure.field = "fMidrangeLift";
				return false;
			}
			if (profile.pitchRise < 0 || profile.pitchRise > 0.5f || profile.pitchRiseStartRPM < 0
				|| !std::isfinite(profile.pitchRiseStartRPM) || !std::isfinite(profile.pitchRiseEndRPM) || profile.pitchRiseEndRPM < 0
				|| (profile.pitchRise > 0 && !(profile.pitchRiseEndRPM > profile.pitchRiseStartRPM))) {
				failure.reason = "pitch-rise-invalid";
				failure.field = "fPitchRise";
				return false;
			}
			if (profile.nodeSwitchFraction != 0 && (!profile.switchNodes || profile.nodeSwitchFraction <= 0.5f || profile.nodeSwitchFraction >= 1.0f)) {
				failure.reason = "node-switch-fraction-invalid";
				failure.field = "fNodeSwitchFraction";
				return false;
			}
			if (profile.crossfadeWidth <= 0 || profile.crossfadeWidth > 1.0f) {
				failure.reason = "crossfade-width-invalid";
				failure.field = "fCrossfadeWidth";
				return false;
			}
			if (profile.loadCrossfadeWidth <= 0 || profile.loadCrossfadeWidth > 1.0f) {
				failure.reason = "crossfade-width-invalid";
				failure.field = "fLoadCrossfadeWidth";
				return false;
			}
			if (profile.idleBoostDb < 0 || profile.idleBoostDb > 30.0f
				|| (profile.idleBoostDb > 0 && (!(profile.idleBoostStartRPM > 0)
					|| !(profile.idleBoostEndRPM > profile.idleBoostStartRPM)))) {
				failure.reason = "idle-boost-invalid";
				failure.field = "fIdleBoostDb";
				return false;
			}
			if (profile.shiftMinGain < 0 || profile.shiftMinGain > 1.0f) {
				failure.reason = "shift-gain-invalid";
				failure.field = "fShiftMinimumGain";
				return false;
			}
			if (profile.shiftAttack <= 0 || profile.shiftAttack > 1.0f
				|| profile.shiftRelease <= 0 || profile.shiftRelease > 1.0f
				|| profile.shiftAttack + profile.shiftRelease > 1.0f) {
				failure.reason = "shift-envelope-invalid";
				failure.field = "fShiftAttackFraction";
				return false;
			}
			if (profile.shiftGlideStart < 0 || profile.shiftGlideStart > 0.5f
				|| profile.shiftGlideEnd < 0.2f || profile.shiftGlideEnd > 0.85f
				|| profile.shiftGlideEnd - profile.shiftGlideStart < 0.2f) {
				failure.reason = "shift-glide-invalid";
				failure.field = "fShiftRpmGlideStartFraction";
				return false;
			}
			if (profile.shiftNodeFadeScale < 0.2f || profile.shiftNodeFadeScale > 0.8f) {
				failure.reason = "shift-fade-scale-invalid";
				failure.field = "fShiftNodeFadeScale";
				return false;
			}
			return true;
		}

		bool BuildProfile(const Section& section, Profile& profile, Failure& failure, int& unknown)
		{
			profile.id = section.id;
			if (profile.id.empty()) {
				failure.reason = "bad-section";
				return false;
			}
			if (section.duplicateKey) {
				failure.reason = "duplicate-key";
				failure.field = section.duplicateName;
				return false;
			}
			std::vector<std::string> values;
			for (int bank = 0; bank < kBank_Count; bank++) {
				if (!ParseGroup(section, kBankNames[bank], kMaxNodes, values, failure)) return false;
				for (size_t index = 0; index < values.size(); index++) {
					char field[64];
					snprintf(field, sizeof(field), "%s.%u", kBankNames[bank], (unsigned)index);
					RpmNode node;
					if (!ParseNode(values[index], node, failure, field)) return false;
					if (index > 0) {
						float previous = profile.banks[bank].back().rpm;
						if (node.rpm == previous) {
							failure.reason = "rpm-duplicate";
							failure.field = field;
							return false;
						}
						if (node.rpm < previous) {
							failure.reason = "rpm-unsorted";
							failure.field = field;
							return false;
						}
					}
					profile.banks[bank].push_back(node);
				}
			}
			for (int shot = 0; shot < kShot_Count; shot++) {
				if (!ParseGroup(section, kShotNames[shot], kMaxNodes, values, failure)) return false;
				for (size_t index = 0; index < values.size(); index++) {
					char field[64];
					snprintf(field, sizeof(field), "%s.%u", kShotNames[shot], (unsigned)index);
					OneShot entry;
					if (!ParseShot(values[index], entry, failure, field)) return false;
					profile.shots[shot].push_back(entry);
				}
			}
			if (!ApplySettings(section, profile, failure, unknown)) return false;
			if (!profile.HasBank(kBank_EngineOff) && !profile.HasBank(kBank_EngineOn)) {
				failure.reason = "no-engine-bank";
				return false;
			}
			return true;
		}
	}

	bool CheckRuntimePath(const std::string& path, std::string& reason)
	{
		if (path.empty()) {
			reason = "path-empty";
			return false;
		}
		if (path.find('/') != std::string::npos) {
			reason = "path-forward-slash";
			return false;
		}
		if (path[0] == '\\' || (path.size() > 1 && path[1] == ':')) {
			reason = "path-absolute";
			return false;
		}
		size_t start = 0;
		while (start < path.size()) {
			size_t slash = path.find('\\', start);
			std::string part = slash == std::string::npos
				? path.substr(start) : path.substr(start, slash - start);
			if (part == "..") {
				reason = "path-escape";
				return false;
			}
			if (slash == std::string::npos) break;
			start = slash + 1;
		}
		if (!StartsWithNoCase(path, "Data\\Sound\\")) {
			reason = "path-not-data-sound";
			return false;
		}
		if (!EndsWithNoCase(path, ".wav")) {
			reason = "path-not-wav";
			return false;
		}
		if (path.size() >= kMaxPathChars) {
			reason = "path-too-long";
			return false;
		}
		reason.clear();
		return true;
	}

	bool ParseProfileText(const char* text, ParseResult& out)
	{
		out.profiles.clear();
		out.rejected.clear();
		out.unknownKeys = 0;
		if (!text) return false;
		std::vector<Section> sections;
		if (!ReadSections(text, sections)) return false;
		out.profiles.reserve(sections.size());
		for (const Section& section : sections) {
			bool duplicate = false;
			for (const Profile& existing : out.profiles)
				if (EqualNoCase(existing.id.c_str(), section.id.c_str())) duplicate = true;
			Rejection rejection;
			rejection.profile = section.id;
			if (duplicate) {
				rejection.reason = "duplicate-id";
				out.rejected.push_back(rejection);
				continue;
			}
			Profile profile;
			Failure failure;
			if (!BuildProfile(section, profile, failure, out.unknownKeys)) {
				rejection.reason = failure.reason.empty() ? "invalid" : failure.reason;
				rejection.field = failure.field;
				out.rejected.push_back(rejection);
				continue;
			}
			out.profiles.push_back(profile);
		}
		return true;
	}

	bool ParseProfileFile(const char* path, ParseResult& out)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file.is_open()) return false;
		std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		return ParseProfileText(text.c_str(), out);
	}

	const Profile* FindProfile(const std::vector<Profile>& profiles, const char* id)
	{
		if (!id || !*id) return nullptr;
		for (const Profile& profile : profiles)
			if (EqualNoCase(profile.id.c_str(), id)) return &profile;
		return nullptr;
	}
}
