#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameData.h"
#include "MaterialApi.h"
#include "Log.h"
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace Drivables {
	namespace RoadSurface {
		constexpr char kDefaultLandTextures[] =
			"landscape\\asphaltwasteland01.dds,landscape\\asphaltwasteland02.dds,landscape\\asphaltwasteland03.dds";
		constexpr char kDefaultMeshes[] =
			"landscape\\roads\\,landscape\\snow roads\\,architecture\\wasteland\\highway\\,"
			"scol\\scolroad,scol\\scolparkinglotchunk,scol\\scolparkinglotsquare";

		static std::vector<std::string> s_meshPrefixes;
		static std::vector<UInt32> s_landTextures;
		static std::unordered_map<UInt32, bool> s_meshRoad;
		static bool s_loaded = false;

		//lowercase, backslashes, no data or asset root, so ini and form paths compare
		static std::string Normalised(const char* text, const char* root)
		{
			std::string path;
			for (; text && *text; ++text) path += *text == '/' ? '\\' : (char)tolower((unsigned char)*text);
			size_t first = path.find_first_not_of(" \t"), last = path.find_last_not_of(" \t");
			path = first == std::string::npos ? std::string() : path.substr(first, last - first + 1);
			if (!path.compare(0, 5, "data\\")) path.erase(0, 5);
			size_t rootLength = strlen(root);
			if (!path.compare(0, rootLength, root)) path.erase(0, rootLength);
			return path;
		}

		static std::vector<std::string> Split(const char* list, const char* root)
		{
			std::vector<std::string> out;
			std::string item;
			for (const char* at = list;; ++at) {
				if (*at && *at != ',') {
					item += *at;
					continue;
				}
				std::string path = Normalised(item.c_str(), root);
				if (!path.empty()) out.push_back(path);
				item.clear();
				if (!*at) return out;
			}
		}

		static void Read(const char* key, const char* fallback, char* out, DWORD size)
		{
			char root[MAX_PATH] = {};
			DWORD length = GetModuleFileNameA(nullptr, root, sizeof(root));
			if (char* slash = length && length < sizeof(root) ? strrchr(root, '\\') : nullptr) *slash = 0;
			char path[MAX_PATH + 40], user[MAX_PATH + 40], shipped[2048];
			_snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables.ini", root);
			_snprintf_s(user, sizeof(user), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables_user.ini", root);
			GetPrivateProfileStringA("Advanced", key, fallback, shipped, sizeof(shipped), path);
			GetPrivateProfileStringA("Advanced", key, shipped, out, size, user);
		}

		static void Load()
		{
			auto* data = DataHandler::GetSingleton();
			if (!data) return;
			s_loaded = true;
			char list[2048];
			Read("sRoadMeshes", kDefaultMeshes, list, sizeof(list));
			s_meshPrefixes = Split(list, "meshes\\");
			Read("sRoadLandTextures", kDefaultLandTextures, list, sizeof(list));
			std::vector<std::string> specs = Split(list, "textures\\");
			std::vector<bool> matched(specs.size());
			for (auto it = data->landTextureList.Begin(); it; ++it) {
				TESLandTexture* texture = it.Get();
				if (!texture) continue;
				std::string diffuse = Normalised(texture->textureSet
						? texture->textureSet->textures[BGSTextureSet::kDiffuse].ddsPath.m_data
						: nullptr,
					"textures\\");
				std::string editorID = Normalised(texture->GetEditorID(), "");
				for (size_t i = 0; i < specs.size(); i++) {
					if (specs[i] != diffuse && specs[i] != editorID) continue;
					matched[i] = true;
					s_landTextures.push_back(texture->refID);
					Log("road surface: land texture %08X (%s) is road", texture->refID, diffuse.c_str());
					break;
				}
			}
			for (size_t i = 0; i < specs.size(); i++)
				if (!matched[i]) Log("road surface: no land texture matches '%s'", specs[i].c_str());
			Log("road surface: %u land textures, %u mesh prefixes",
				(unsigned)s_landTextures.size(), (unsigned)s_meshPrefixes.size());
		}

		static bool Mesh(TESForm* base)
		{
			std::string model = Normalised(base->GetModelPath(), "meshes\\");
			for (const std::string& prefix : s_meshPrefixes)
				if (!model.compare(0, prefix.size(), prefix)) return true;
			return false;
		}
	}

	bool RoadLikeHit(int material, unsigned landTextureID, TESForm* base)
	{
		using namespace RoadSurface;
		if (!s_loaded) Load();
		if (landTextureID) {
			for (UInt32 id : s_landTextures)
				if (id == landTextureID) return true;
			return false;
		}
		if (material != kHavokStone || !base) return false;
		auto found = s_meshRoad.find(base->refID);
		if (found != s_meshRoad.end()) return found->second;
		bool road = Mesh(base);
		//created forms recycle their ids, a cached answer could outlive the form
		if (base->refID >> 24 != 0xFF) s_meshRoad.emplace(base->refID, road);
		return road;
	}
}
