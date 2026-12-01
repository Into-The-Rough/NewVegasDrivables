#include "VehiclePackLoader.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>

namespace Drivables::VehiclePacks
{
	namespace
	{
		namespace fs = std::filesystem;

		std::string Trim(const std::string& value)
		{
			const auto first = value.find_first_not_of(" \t\r\n");
			return first == std::string::npos ? std::string() : value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
		}

		std::string Lower(std::string value)
		{
			for (char& c : value) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
			return value;
		}

		bool ValidID(const std::string& value)
		{
			if (value.empty() || value.size() > kMaxIDBytes) return false;
			for (size_t i = 0; i < value.size(); ++i) {
				const char c = value[i];
				if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) continue;
				if (i && (c == '.' || c == '_' || c == '-')) continue;
				return false;
			}
			return true;
		}

		void Fingerprint(Result& result, const std::string& value)
		{
			result.fingerprint += std::to_string(value.size()) + ":" + value;
		}

		void Add(Result& result, const Field& field, const std::string& message)
		{
			result.diagnostics.push_back({ field.source, field.section, field.key, message, field.line });
			Fingerprint(result, field.source);
			Fingerprint(result, field.section);
			Fingerprint(result, field.key);
			Fingerprint(result, std::to_string(field.line));
			Fingerprint(result, message);
		}

		struct Section
		{
			Field location;
			std::vector<Field> fields;
		};

		bool Read(const fs::path& path, Result& result, size_t& packBytes, size_t& totalBytes, std::vector<Section>& sections)
		{
			const Field location{ path.generic_string(), {}, {}, {}, 0 };
			Fingerprint(result, location.source);
			std::error_code ec;
			const auto bytes = fs::file_size(path, ec);
			if (ec || !fs::is_regular_file(path, ec)) {
				Fingerprint(result, "unreadable");
				Add(result, location, "cannot read regular file");
				return false;
			}
			if (bytes > kMaxFileBytes || packBytes + bytes > kMaxPackBytes || totalBytes + bytes > kMaxTotalBytes) {
				Fingerprint(result, "oversize:" + std::to_string(bytes));
				Add(result, location, "file, pack or total source byte limit exceeded");
				return false;
			}
			std::ifstream stream(path, std::ios::binary);
			std::string content(static_cast<size_t>(bytes), '\0');
			if (!stream || (bytes && !stream.read(content.data(), static_cast<std::streamsize>(bytes))) || stream.peek() != EOF) {
				Fingerprint(result, "read failed");
				Add(result, location, "file could not be read completely");
				return false;
			}
			packBytes += content.size();
			totalBytes += content.size();
			Fingerprint(result, content);
			if (content.find('\0') != std::string::npos) {
				Add(result, location, "NUL byte in INI file");
				return false;
			}
			if (content.compare(0, 3, "\xEF\xBB\xBF") == 0) content.erase(0, 3);
			std::istringstream lines(content);
			std::set<std::string> sectionNames, keys;
			std::string line;
			unsigned lineNumber = 0;
			bool valid = true;
			while (std::getline(lines, line)) {
				++lineNumber;
				line = Trim(line);
				if (line.empty() || line.front() == ';' || line.front() == '#') continue;
				Field field{ location.source, sections.empty() ? "" : sections.back().location.section, {}, {}, lineNumber };
				if (line.front() == '[') {
					if (line.back() != ']' || line.size() < 3) {
						Add(result, field, "malformed section header"); valid = false; continue;
					}
					field.section = Trim(line.substr(1, line.size() - 2));
					if (field.section.empty() || !sectionNames.insert(Lower(field.section)).second) {
						Add(result, field, "empty or duplicate section"); valid = false;
					}
					sections.push_back({ field, {} });
					keys.clear();
					continue;
				}
				const auto equal = line.find('=');
				if (sections.empty() || equal == std::string::npos || Trim(line.substr(0, equal)).empty()) {
					Add(result, field, "expected a key=value inside a section"); valid = false; continue;
				}
				field.key = Trim(line.substr(0, equal));
				field.value = Trim(line.substr(equal + 1));
				if (!keys.insert(Lower(field.key)).second) {
					Add(result, field, "duplicate key"); valid = false;
				}
				sections.back().fields.push_back(std::move(field));
			}
			return valid;
		}

		const Field* Find(const std::vector<Field>& fields, const char* section, const char* key)
		{
			for (const auto& field : fields)
				if (Lower(field.section) == section && Lower(field.key) == key) return &field;
			return nullptr;
		}

		bool Split(const Field& field, std::vector<std::string>& values, Result& result)
		{
			if (field.value.empty()) return true;
			std::set<std::string> seen;
			size_t begin = 0;
			do {
				const auto comma = field.value.find(',', begin);
				const auto value = Trim(field.value.substr(begin, comma == std::string::npos ? comma : comma - begin));
				if (value.empty() || !seen.insert(Lower(value)).second) {
					Add(result, field, "empty or duplicate list entry"); return false;
				}
				values.push_back(value);
				if (comma == std::string::npos) break;
				begin = comma + 1;
			} while (begin <= field.value.size());
			return true;
		}

		bool RelativePath(const fs::path& folder, std::string name, fs::path& output)
		{
			std::replace(name.begin(), name.end(), '\\', '/');
			if (name.empty() || name.size() > 240 || name.front() == '/' || name.find(':') != std::string::npos) return false;
			const fs::path relative(name);
			for (const auto& part : relative) if (part == ".." || part == ".") return false;
			std::error_code ec;
			const auto base = fs::weakly_canonical(folder, ec);
			if (ec) return false;
			output = folder / relative;
			const auto resolved = fs::weakly_canonical(output, ec);
			if (ec) return false;
			auto b = base.begin(), r = resolved.begin();
			for (; b != base.end(); ++b, ++r) if (r == resolved.end() || *b != *r) return false;
			return r != resolved.end();
		}

		bool Manifest(Pack& pack, const std::vector<Section>& sections, Result& result)
		{
			bool valid = true;
			const std::set<std::string> packKeys{ "iformatversion", "sid", "sname", "srequiredplugins", "sdependencies", "sminimumversion" };
			const std::set<std::string> fileKeys{ "svehicles", "sanimations", "saudio", "sparts" };
			for (const auto& section : sections) {
				const auto name = Lower(section.location.section);
				if (name != "pack" && name != "files") {
					Add(result, section.location, "unknown manifest section"); valid = false;
				}
				for (const auto& field : section.fields) {
					pack.fields.push_back(field);
					if (!(name == "pack" ? packKeys : fileKeys).count(Lower(field.key))) {
						Add(result, field, "unknown manifest key"); valid = false;
					}
				}
			}
			const Field* version = Find(pack.fields, "pack", "iformatversion");
			if (!version || version->value != "1") {
				Add(result, version ? *version : Field{ pack.source, "Pack", "iFormatVersion", {}, 0 }, "supported iFormatVersion is 1"); valid = false;
			}
			const Field* id = Find(pack.fields, "pack", "sid");
			if (id) pack.id = id->value;
			if (!ValidID(pack.id) || pack.id == "drivables" || pack.id.compare(0, 7, "legacy.") == 0) {
				Add(result, id ? *id : Field{ pack.source, "Pack", "sID", {}, 0 }, "invalid or reserved pack ID; use lowercase ASCII, at most 95 bytes"); valid = false;
			}
			if (const auto* field = Find(pack.fields, "pack", "sname")) pack.name = field->value;
			if (const auto* field = Find(pack.fields, "pack", "sminimumversion")) pack.minimumVersion = field->value;
			if (const auto* field = Find(pack.fields, "pack", "srequiredplugins")) {
				if (!Split(*field, pack.requiredPlugins, result)) valid = false;
				for (const auto& plugin : pack.requiredPlugins) {
					const auto extension = Lower(fs::path(plugin).extension().string());
					if (plugin.size() > 255 || plugin.find_first_of("/\\:") != std::string::npos || (extension != ".esp" && extension != ".esm")) {
						Add(result, *field, "required plugin must be an ESP/ESM filename: " + plugin); valid = false;
					}
				}
			}
			if (const auto* field = Find(pack.fields, "pack", "sdependencies")) {
				if (!Split(*field, pack.dependencies, result)) valid = false;
				for (const auto& dependency : pack.dependencies) if (!ValidID(dependency)) {
					Add(result, *field, "invalid dependency ID: " + dependency); valid = false;
				}
			}
			return valid;
		}

		bool ReadPack(const fs::path& folder, Pack& pack, Result& result, size_t& totalBytes, size_t& totalVehicles)
		{
			pack.source = (folder / "pack.ini").generic_string();
			fs::path manifestPath;
			if (!RelativePath(folder, "pack.ini", manifestPath)) {
				Add(result, { pack.source, {}, {}, {}, 0 }, "manifest must stay inside pack folder");
				return false;
			}
			size_t packBytes = 0, fileCount = 1;
			std::vector<Section> sections;
			bool valid = Read(manifestPath, result, packBytes, totalBytes, sections);
			valid = Manifest(pack, sections, result) && valid;
			std::set<std::string> loaded{ "pack.ini" }, vehicleIDs, featureSections[3];
			const char* keys[] = { "svehicles", "sanimations", "saudio", "sparts" };
			for (unsigned kind = 0; kind < 4; ++kind) {
				const auto* field = Find(pack.fields, "files", keys[kind]);
				if (!field) continue;
				std::vector<std::string> files;
				if (!Split(*field, files, result)) valid = false;
				for (const auto& name : files) {
					if (++fileCount > kMaxFilesPerPack) {
						Add(result, *field, "pack file count exceeds 128"); return false;
					}
					fs::path path;
					if (!RelativePath(folder, name, path)) {
						Add(result, *field, "file must stay inside pack folder and use a relative path of at most 240 bytes: " + name); valid = false; continue;
					}
					if (!loaded.insert(Lower(path.lexically_relative(folder).generic_string())).second) {
						Add(result, *field, "file listed more than once: " + name); valid = false; continue;
					}
					sections.clear();
					if (!Read(path, result, packBytes, totalBytes, sections)) valid = false;
					for (const auto& section : sections) {
						if (kind) {
							if (!featureSections[kind - 1].insert(Lower(section.location.section)).second) {
								Add(result, section.location, "duplicate feature section across pack files"); valid = false;
							}
							auto& fields = kind == 1 ? pack.animations : kind == 2 ? pack.audio : pack.parts;
							fields.insert(fields.end(), section.fields.begin(), section.fields.end());
							continue;
						}
						const auto& name = section.location.section;
						const std::string local = name.compare(0, 8, "Vehicle ") == 0 ? name.substr(8) : "";
						const std::string id = pack.id + ":" + local;
						if (!ValidID(local) || id.size() > kMaxIDBytes) {
							Add(result, section.location, "expected [Vehicle local-id] with a qualified ID of at most 95 bytes"); valid = false; continue;
						}
						if (!vehicleIDs.insert(id).second) {
							Add(result, section.location, "duplicate vehicle ID: " + id); valid = false;
						}
						if (++totalVehicles > kMaxVehicles) {
							Add(result, section.location, "total vehicle count exceeds 4096"); valid = false; continue;
						}
						pack.vehicles.push_back({ id, section.location.source, section.fields });
					}
				}
			}
			return valid;
		}
	}

	Result Load(const std::string& addonsRoot)
	{
		Result result;
		const fs::path root(addonsRoot);
		std::error_code ec;
		if (!fs::exists(root, ec) && !ec) return result;
		std::vector<fs::path> folders;
		fs::directory_iterator it(root, ec), end;
		for (; !ec && it != end; it.increment(ec)) {
			const bool directory = it->is_directory(ec);
			if (ec) break;
			if (!directory) continue;
			if (fs::exists(it->path() / "pack.ini", ec)) folders.push_back(it->path());
			if (ec) break;
			if (folders.size() > kMaxPacks) {
				Add(result, { addonsRoot, {}, {}, {}, 0 }, "pack count exceeds 256"); return result;
			}
		}
		if (ec) {
			Add(result, { addonsRoot, {}, {}, {}, 0 }, "cannot enumerate add-on folders: " + ec.message());
			return result;
		}
		std::sort(folders.begin(), folders.end());
		std::vector<Pack> candidates;
		std::vector<bool> valid;
		size_t totalBytes = 0, totalVehicles = 0;
		std::map<std::string, std::vector<size_t>> owners;
		for (const auto& folder : folders) {
			Pack pack;
			valid.push_back(ReadPack(folder, pack, result, totalBytes, totalVehicles));
			if (!pack.id.empty()) owners[pack.id].push_back(candidates.size());
			candidates.push_back(std::move(pack));
		}
		for (const auto& pair : owners) if (pair.second.size() > 1) {
			std::string sources;
			for (const auto index : pair.second) sources += " " + candidates[index].source;
			for (const auto index : pair.second) {
				valid[index] = false;
				const auto* field = Find(candidates[index].fields, "pack", "sid");
				Add(result, field ? *field : Field{ candidates[index].source, "Pack", "sID", {}, 0 }, "duplicate pack ID " + pair.first + ":" + sources);
			}
		}
		std::vector<unsigned> states(candidates.size(), 0);
		std::function<bool(size_t)> resolve = [&](size_t index) {
			if (states[index] == 2) return bool(valid[index]);
			if (states[index] == 1) return false;
			states[index] = 1;
			for (const auto& dependency : candidates[index].dependencies) {
				const auto found = owners.find(dependency);
				if (found == owners.end() || found->second.size() != 1 || !resolve(found->second.front())) {
					valid[index] = false;
					const auto* field = Find(candidates[index].fields, "pack", "sdependencies");
					Add(result, field ? *field : Field{ candidates[index].source, "Pack", "sDependencies", {}, 0 }, "missing, rejected or cyclic dependency: " + dependency);
				}
			}
			states[index] = 2;
			return bool(valid[index]);
		};
		for (size_t i = 0; i < candidates.size(); ++i) resolve(i);
		for (size_t i = 0; i < candidates.size(); ++i) if (valid[i]) result.packs.push_back(std::move(candidates[i]));
		return result;
	}
}
