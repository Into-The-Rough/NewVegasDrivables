#pragma once
#include <string>
#include <vector>

class TESForm;

//forms named in an ini: a full hex form id, Plugin.esm|local hex id, or an editor id the runtime keeps
namespace Drivables::FormSpec {
	//null when the plugin is not loaded or nothing answers to the spec
	TESForm* Resolve(const std::string& spec);
	//comma-separated specs, trimmed, empty entries dropped
	void Split(const char* list, std::vector<std::string>& out);
}
