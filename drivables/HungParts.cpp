#include "nvse/GameAPI.h"
#include "ScrapyardCrusher.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "HungParts.h"
#include "KitFits.h"
#include "SpikeRam.h"
#include "OneBody.h"
#include "RideApi.h"
#include "RideControls.h"
#include "VehicleCombat.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "GlassDamageRuntime.h"
#include "VehicleGlass.h"
#include "VehicleAddonParts.h"
#include "DrivingWeaponsAccess.h"
#include "FixedWingGunSight.h"
#include "../dynamics/TumbleCore.h"
#include "../dynamics/SkidMarks.h"
#include "CoreState.h"
#include "HavokBodyApi.h"
#include "audio/CueApi.h"
#include "audio/LoopApi.h"
#include "Log.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace Drivables {
	UInt32 SiblingFormID(TESObjectREFR* veh, UInt32 lowID);
	UInt8* HudRootTile();
	UInt8* HudTileChild(UInt8* tile, const char* name);
}

namespace Drivables::HungParts {
	constexpr unsigned kCars = 24;
	constexpr unsigned kParts = 16;
	//weapon parts a car can wear at once
	constexpr unsigned kWeapons = 6;
	constexpr unsigned kFollowers = 16;
	constexpr unsigned kRiders = 8;
	constexpr char kRiderPrefix[] = "KitOn_";
	constexpr unsigned kMuzzles = 4;
	constexpr unsigned kFilms = 8;
	constexpr unsigned kSwivels = 4;
	constexpr float kDegrees = 0.017453293f;
	constexpr float kPitchDown = -15.0f * kDegrees;
	constexpr float kPitchUp = 40.0f * kDegrees;
	constexpr float kTrainRate = 18.0f;
	constexpr float kReturnRate = 8.0f;
	constexpr float kNearAim = 200.0f;
	constexpr float kFarAim = 20000.0f;
	constexpr float kSightRange = 6000.0f;
	constexpr unsigned kChainLimit = 32;
	constexpr float kScanSeconds = 0.5f;
	using VehicleGlass::kFilmPrefix;
	constexpr char kBloodPrefix[] = "KitBlood";
	constexpr unsigned kBlood = 64;
	constexpr float kSwipeMinSpeed = 250.0f;
	constexpr unsigned kSpinners = 8;
	constexpr unsigned kCuts = 12;
	constexpr unsigned kPlateChars = 12;

	struct PlateStyle {
		const char* name;
		//half the room the line has on the plate, and the width of a gap between words
		float half;
		float space;
		//a hand-painted line wanders
		bool scrawl;
	};

	static const PlateStyle kPlateStyles[] = {
		{"nevada", 8.8f, 2.4f, false},
		{"ncr", 8.6f, 2.2f, false},
		{"legion", 8.4f, 2.2f, false},
		{"plank", 10.6f, 2.6f, true},
	};
	//a cutting point's ray starts this far behind the blade's leading edge and ends this far past it
	constexpr float kCutBack = 30.0f;
	constexpr float kCutAhead = 10.0f;
	constexpr float kSpinRate = 17.0f;
	constexpr char kTrophyPrefix[] = "KitTrophy";

	enum BankKind : UInt8 {
		kGuns,
		kFlame,
		kCannon,
		kBanks,
	};

	struct BankSpec {
		const char* name;
		const char* node;
		const char* weaponKey;
		const char* intervalKey;
		const char* weapon;
		const char* interval;
		const char* loop;
		const char* shot;
	};

	//the weapons are this mod's own records by low id
	static const BankSpec kBankSpecs[kBanks] = {
		{"gun", "KitMuzzle%u", "sGunWeapon", "fGunInterval", "B4A", "0.09", "Data\\Sound\\fx\\drivables\\vertibird\\gun_fire_lp.wav", nullptr},
		{"flame", "KitFlame%u", "sFlameWeapon", "fFlameInterval", "C74", "0.125", "Data\\Sound\\fx\\wpn\\flamer\\fire\\wpn_flamer_fire_3d_lpm.wav", nullptr},
		{"cannon", "KitCannon%u", "sCannonWeapon", "fCannonInterval", "C68", "1.6", nullptr, "Data\\Sound\\fx\\drivables\\pershing\\cannon\\"},
	};

	//one weapon part's nozzles
	struct Bank {
		NiAVObject* nozzles[kMuzzles] = {};
		unsigned count = 0;
		UInt8 kind = 0;
		UInt32 weapon = 0;
		//the boost control works it, the fire control every other bank
		bool onBoost = false;
		float interval = 0.1f;
		float timer = 0;
		unsigned next = 0;
		bool firing = false;
	};

	struct Spinner {
		NiAVObject* node = nullptr;
		UInt8 axis = 0;
	};

	struct Follower {
		NiAVObject* node = nullptr;
		UInt8 wheel = 0;
		UInt8 part = 0;
	};

	struct Rider {
		NiAVObject* node = nullptr;
		const char* on = nullptr;
		NiAVObject* target = nullptr;
	};

	struct Kit {
		UInt32 vehicle = 0, base = 0;
		NiAVObject* parts[kParts] = {};
		unsigned partCount = 0;
		Follower followers[kFollowers] = {};
		unsigned followerCount = 0;
		Rider riders[kRiders] = {};
		unsigned riderCount = 0;
		Bank banks[kWeapons];
		unsigned bankCount = 0;
		Spinner spinners[kSpinners] = {};
		unsigned spinnerCount = 0;
		NiAVObject* cuts[kCuts] = {};
		unsigned cutCount = 0;
		NiNode* plate = nullptr;
		UInt8 plateStyle = 0;
		char plateText[kPlateChars + 1] = "";
		NiAVObject* glyphs[kPlateChars] = {};
		unsigned glyphCount = 0;
		float spin = 0;
		NiAVObject* trophies[kTrophies] = {};
		unsigned trophyCount = 0;
		unsigned trophiesShown = 0;
		NiAVObject* films[kFilms] = {};
		unsigned filmCount = 0;
		NiAVObject* swivels[kSwivels] = {};
		unsigned swivelCount = 0;
		float yaw[kSwivels] = {};
		float pitch[kSwivels] = {};
		float cone = 50.0f * kDegrees;
		float last[3] = {};
		UInt8 ends[kParts] = {};
		UInt8 spikes = 0;
		UInt8 bloodied = 0;
		NiAVObject* blood[kBlood] = {};
		UInt8 bloodPart[kBlood] = {};
		unsigned bloodCount = 0;
		float sideReach = 50.0f;
	};

	struct Pose {
		float r[3][3];
		float t[3];
		float s;
	};

	struct Entry {
		char name[24];
		Fitting kind;
		SInt8 weapon;
		UInt8 ends;
		bool trophies;
		bool ready;
		//a weapon part the boost control works until the player moves it
		bool boost;
		//how far out a side part cuts, 0 for the kind's fSideReach
		float reach;
	};

	//everything made for one kind of car
	struct Catalogue {
		char section[96] = "";
		char folder[64] = "";
		Entry parts[kOptions] = {};
		unsigned count = 0;
		bool inspected = false;
		//parts that share a mount, a/b/c groups split by commas
		char shared[256] = "";
	};

	static Kit s_kits[kCars];
	static Kit s_preview;
	static UInt32 s_previewFor = 0;
	static char s_previewList[KitFits::kListChars] = "";
	static std::vector<Catalogue> s_catalogues;
	static UInt32 s_driver = 0;
	static char s_path[MAX_PATH];
	static float s_scan = 0;
	static SoundHandle s_loops[kWeapons];
	static UInt32 s_generation = 0, s_revision = 0;
	static unsigned s_nextFit = 0;
	static bool s_dispatching = false;
	static bool s_sight = false;
	static bool s_reload = false;

	static const char* Path()
	{
		if (s_path[0]) return s_path;
		GetModuleFileNameA(nullptr, s_path, sizeof(s_path));
		if (char* slash = strrchr(s_path, '\\')) *slash = '\0';
		strcat_s(s_path, sizeof(s_path), "\\Data\\config\\NewVegasDrivablesKits.ini");
		return s_path;
	}

	const char* ConfigPath() { return Path(); }

	static NiAVObject* Named(NiAVObject* root, const char* name)
	{
		return (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, name);
	}

	static void StopLoop(unsigned bank)
	{
		if (s_loops[bank].soundKey != 0xFFFFFFFF) StopLoopHandle(s_loops[bank]);
	}

	static void StopGun()
	{
		for (unsigned i = 0; i < kWeapons; ++i) StopLoop(i);
	}

	static void Detach(NiAVObject* model)
	{
		NiNode* parent = model ? model->m_parent : nullptr;
		if (!parent) return;
		parent->RemoveObject(model);
		UpdateSceneObject((UInt8*)parent);
	}

	static void Unletter(Kit& kit)
	{
		for (unsigned i = 0; i < kit.glyphCount; ++i) {
			Detach(kit.glyphs[i]);
			NiReleaseObject(kit.glyphs[i]);
		}
		kit.glyphCount = 0;
	}

	static void Release(Kit& kit)
	{
		if (kit.vehicle) ++s_generation;
		Unletter(kit);
		for (unsigned i = 0; i < kit.riderCount; ++i) NiReplaceObject(&kit.riders[i].target, nullptr);
		for (unsigned i = 0; i < kit.partCount; ++i) {
			Detach(kit.parts[i]);
			NiReleaseObject(kit.parts[i]);
		}
		kit = Kit();
	}

	static NiAVObject* Clone(const char* path)
	{
		ModelLoader* loader = ModelLoader::GetSingleton();
		NiAVObject* source = loader ? loader->LoadModel(path, 0, true, false, false) : nullptr;
		if (!source) return nullptr;
		NiAVObject* owned = nullptr;
		NiReplaceObject(&owned, source->Clone());
		ThisCall<void>(0x445300, loader, path, (UInt8)1, 1);
		return owned;
	}

	static const char* GlyphName(char c, char* letter)
	{
		static const struct {
			char c;
			const char* name;
		} kMarks[] = {{'-', "dash"}, {'!', "bang"}, {'?', "query"}, {'.', "dot"}, {'&', "amp"}, {'\'', "tick"}, {'#', "hash"}, {'/', "slash"}, {'+', "plus"}, {':', "colon"}, {'*', "star"}};
		if (isalnum((unsigned char)c)) {
			letter[0] = (char)tolower((unsigned char)c);
			letter[1] = '\0';
			return letter;
		}
		for (const auto& mark : kMarks)
			if (mark.c == c) return mark.name;
		return nullptr;
	}

	//a plate part carries a KitPlate_<style>0 node where its line goes, the registration is lettered there from one model a character and shrunk to the room the plate has
	static void Letter(Kit& kit, const char* text)
	{
		Unletter(kit);
		strncpy_s(kit.plateText, text, _TRUNCATE);
		if (!kit.plate) return;
		const PlateStyle& style = kPlateStyles[kit.plateStyle];
		NiAVObject* made[kPlateChars] = {};
		float advance[kPlateChars] = {}, total = 0;
		unsigned count = 0;
		for (const char* c = kit.plateText; *c && count < kPlateChars; ++c, ++count) {
			char letter[2], model[MAX_PATH];
			if (const char* name = GlyphName(*c, letter)) {
				sprintf_s(model, "drivables\\kits\\plates_%s\\%s.nif", style.name, name);
				made[count] = Clone(model);
			}
			//a glyph model's KitAdvance0 sits as far along x as the character takes of the line
			NiAVObject* room = made[count] ? Named(made[count], "KitAdvance0") : nullptr;
			advance[count] = room ? room->m_transformLocal.translate.x : style.space;
			total += advance[count];
		}
		float scale = total > style.half * 2.0f ? style.half * 2.0f / total : 1.0f, x = -total * scale * 0.5f;
		for (unsigned i = 0; i < count; ++i) {
			float middle = x + advance[i] * scale * 0.5f;
			x += advance[i] * scale;
			NiAVObject* glyph = made[i];
			if (!glyph) continue;
			float turn = style.scrawl ? ((int)((i * 37 + kit.vehicle * 11) % 9) - 4) * 0.014f : 0.0f;
			float rise = style.scrawl ? ((int)((i * 53 + kit.vehicle * 7) % 7) - 3) * 0.13f : 0.0f;
			NiTransform& local = glyph->m_transformLocal;
			for (unsigned r = 0; r < 3; ++r)
				for (unsigned c = 0; c < 3; ++c) local.rotate.cr[r][c] = r == c ? 1.0f : 0.0f;
			local.rotate.cr[0][0] = local.rotate.cr[1][1] = cosf(turn);
			local.rotate.cr[1][0] = sinf(turn);
			local.rotate.cr[0][1] = -local.rotate.cr[1][0];
			local.translate.x = middle;
			local.translate.y = rise;
			local.translate.z = 0;
			local.scale = scale;
			glyph->SetHidden(false);
			kit.plate->AddObject(glyph, true);
			kit.glyphs[kit.glyphCount++] = glyph;
		}
		UpdateSceneObject((UInt8*)kit.plate);
		Log("hung parts: %08X plate reads '%s' in %s, %u of %u characters modelled, line %.1f wide at scale %.2f", kit.vehicle, kit.plateText, style.name,
			kit.glyphCount, count, total * scale, scale);
	}

	//a car's own registration is kept with the save, its kind's is sPlate
	static void PlateText(TESObjectREFR* vehicle, char* text, UInt32 size)
	{
		text[0] = '\0';
		if (const char* own = KitFits::Plate(vehicle->refID)) {
			strncpy_s(text, size, own, _TRUNCATE);
			return;
		}
		const char* section = SectionForVehicle(vehicle);
		if (section && section[0]) GetPrivateProfileStringA(section, "sPlate", "", text, size, Path());
	}

	void Registration(UInt32 id, char* text, UInt32 size)
	{
		TESForm* form = LookupForm(id);
		if (form && form->GetIsReference()) PlateText(static_cast<TESObjectREFR*>(form), text, size);
		else text[0] = 0;
	}

	static Kit* Find(UInt32 vehicle)
	{
		for (Kit& kit : s_kits)
			if (kit.vehicle == vehicle) return &kit;
		return nullptr;
	}

	static void Bloods(Kit& kit, NiAVObject* object, unsigned depth)
	{
		const char* name = *object->m_blockName;
		if (name && !strncmp(name, kTrophyPrefix, sizeof(kTrophyPrefix) - 1)) {
			if (kit.trophyCount < kTrophies) {
				object->SetHidden(true);
				kit.trophies[kit.trophyCount++] = object;
			}
			return;
		}
		if (name && !strncmp(name, kBloodPrefix, sizeof(kBloodPrefix) - 1)) {
			if (kit.bloodCount < kBlood) {
				kit.blood[kit.bloodCount] = object;
				kit.bloodPart[kit.bloodCount++] = (UInt8)(kit.partCount - 1);
			}
			return;
		}
		NiNode* node = depth < 4 ? object->GetNiNode() : nullptr;
		for (unsigned i = 0; node && i < node->m_children.firstFreeEntry; ++i)
			if (NiAVObject* child = node->m_children.data[i]) Bloods(kit, child, depth + 1);
	}

	//a part's model carries its own contract: KitWheelXX nodes ride that wheel, KitSwivelN nodes turn to the crosshair, KitMuzzleN, KitFlameN and KitCannonN nodes fire along their own x, KitSpinXN/YN/ZN nodes turn about that axis, KitTrophyN nodes show after a kill, KitTint_<pane> shapes go when the pane does, KitGlass_<panel> shapes break and mend as that window, KitOn_<node> nodes ride the car's node of that name
	static void Adopt(Kit& kit, NiAVObject* part)
	{
		kit.parts[kit.partCount++] = part;
		for (UInt8 wheel = 0; wheel < 4 && kit.followerCount < kFollowers; ++wheel) {
			char name[24];
			sprintf_s(name, "Kit%s", kWheelNames6[wheel]);
			if (NiAVObject* node = Named(part, name)) kit.followers[kit.followerCount++] = {node, wheel, (UInt8)(kit.partCount - 1)};
		}
		for (unsigned i = 0; i < kSwivels && kit.swivelCount < kSwivels; ++i) {
			char name[24];
			sprintf_s(name, "KitSwivel%u", i);
			NiAVObject* node = Named(part, name);
			if (!node) break;
			kit.swivels[kit.swivelCount++] = node;
		}
		for (UInt8 kind = 0; kind < kBanks && kit.bankCount < kWeapons; ++kind) {
			Bank& bank = kit.banks[kit.bankCount];
			for (unsigned i = 0; i < kMuzzles; ++i) {
				char name[24];
				sprintf_s(name, kBankSpecs[kind].node, i);
				NiAVObject* node = Named(part, name);
				if (!node) break;
				bank.nozzles[bank.count++] = node;
			}
			if (!bank.count) continue;
			bank.kind = kind;
			++kit.bankCount;
		}
		for (UInt8 axis = 0; axis < 3; ++axis) {
			for (unsigned i = 0; kit.spinnerCount < kSpinners; ++i) {
				char name[24];
				sprintf_s(name, "KitSpin%c%u", 'X' + axis, i);
				NiAVObject* node = Named(part, name);
				if (!node) break;
				kit.spinners[kit.spinnerCount++] = {node, axis};
			}
		}
		for (unsigned i = 0; kit.cutCount < kCuts; ++i) {
			char name[24];
			sprintf_s(name, "KitCut%u", i);
			NiAVObject* node = Named(part, name);
			if (!node) break;
			kit.cuts[kit.cutCount++] = node;
		}
		for (UInt8 style = 0; style < _countof(kPlateStyles) && !kit.plate; ++style) {
			char name[32];
			sprintf_s(name, "KitPlate_%s0", kPlateStyles[style].name);
			NiAVObject* node = Named(part, name);
			if (!node || !node->GetNiNode()) continue;
			kit.plate = node->GetNiNode();
			kit.plateStyle = style;
		}
		NiNode* node = part->GetNiNode();
		for (unsigned i = 0; node && i < node->m_children.firstFreeEntry && kit.filmCount < kFilms; ++i) {
			NiAVObject* child = node->m_children.data[i];
			const char* name = child ? *child->m_blockName : nullptr;
			if (name && !strncmp(name, kFilmPrefix, sizeof(kFilmPrefix) - 1)) kit.films[kit.filmCount++] = child;
			if (!name || strncmp(name, kRiderPrefix, sizeof(kRiderPrefix) - 1)) continue;
			if (kit.riderCount < kRiders) kit.riders[kit.riderCount++] = {child, name + sizeof(kRiderPrefix) - 1};
			//a door pane's film swings with its door
			NiNode* rider = child->GetNiNode();
			for (unsigned j = 0; rider && j < rider->m_children.firstFreeEntry && kit.filmCount < kFilms; ++j) {
				NiAVObject* film = rider->m_children.data[j];
				const char* pane = film ? *film->m_blockName : nullptr;
				if (pane && !strncmp(pane, kFilmPrefix, sizeof(kFilmPrefix) - 1)) kit.films[kit.filmCount++] = film;
			}
		}
		Bloods(kit, part, 0);
	}

	static bool HoldsPane(NiAVObject* object)
	{
		const char* name = object ? *object->m_blockName : nullptr;
		if (!name) return false;
		if (!strncmp(name, VehicleGlass::kFittedPrefix, sizeof(VehicleGlass::kFittedPrefix) - 1)) return true;
		NiNode* node = strncmp(name, kRiderPrefix, sizeof(kRiderPrefix) - 1) ? nullptr : object->GetNiNode();
		for (unsigned i = 0; node && i < node->m_children.firstFreeEntry; ++i)
			if (HoldsPane(node->m_children.data[i])) return true;
		return false;
	}

	static bool Listed(const char* list, const char* name)
	{
		size_t length = strlen(name);
		for (const char* at = list; (at = strstr(at, name)) != nullptr; at += length) {
			char after = at[length];
			if ((at == list || at[-1] == ',' || at[-1] == ' ') && (!after || after == ',' || after == ' ')) return true;
		}
		return false;
	}

	static Catalogue* Known(const char* section)
	{
		for (Catalogue& catalogue : s_catalogues)
			if (!strcmp(catalogue.section, section)) return &catalogue;
		return nullptr;
	}

	//sParts lists every part made for the kind, each model says what it is
	static Catalogue* CatalogueFor(TESObjectREFR* vehicle)
	{
		const char* section = SectionForVehicle(vehicle);
		if (!section || !section[0]) return nullptr;
		if (Catalogue* known = Known(section)) return known;
		s_catalogues.emplace_back();
		Catalogue& made = s_catalogues.back();
		strncpy_s(made.section, section, _TRUNCATE);
		char list[512] = "", front[256] = "", rear[256] = "", side[256] = "", grind[256] = "";
		GetPrivateProfileStringA(section, "sKit", "", made.folder, sizeof(made.folder), Path());
		if (!made.folder[0]) return &made;
		GetPrivateProfileStringA(section, "sParts", "", list, sizeof(list), Path());
		GetPrivateProfileStringA(section, "sShared", "", made.shared, sizeof(made.shared), Path());
		GetPrivateProfileStringA(section, "sSpikesFront", "", front, sizeof(front), Path());
		GetPrivateProfileStringA(section, "sSpikesRear", "", rear, sizeof(rear), Path());
		GetPrivateProfileStringA(section, "sSpikesSide", "", side, sizeof(side), Path());
		GetPrivateProfileStringA(section, "sGrinder", "", grind, sizeof(grind), Path());
		char boosted[256] = "";
		GetPrivateProfileStringA(section, "sOnBoost", "", boosted, sizeof(boosted), Path());
		char* next = nullptr;
		for (char* name = strtok_s(list, ", ", &next); name && made.count < kOptions; name = strtok_s(nullptr, ", ", &next)) {
			if (*name == '@' || strlen(name) >= sizeof(made.parts[0].name)) continue;
			bool duplicate = false;
			for (unsigned i = 0; i < made.count; ++i) duplicate |= !strcmp(name, made.parts[i].name);
			if (duplicate) continue;
			Entry& entry = made.parts[made.count++];
			strncpy_s(entry.name, name, _TRUNCATE);
			entry.weapon = -1;
			entry.kind = Fitting::Body;
			entry.ends = (Listed(front, name) ? kFront : 0) | (Listed(rear, name) ? kRear : 0) | (Listed(side, name) ? kSide : 0)
				| (Listed(grind, name) ? kFront | kGrind : 0);
			entry.boost = Listed(boosted, name);
			char key[48], reach[32];
			sprintf_s(key, "fSideReach_%s", name);
			GetPrivateProfileStringA(section, key, "0", reach, sizeof(reach), Path());
			entry.reach = (float)atof(reach);
			if (!(entry.reach > 0 && entry.reach <= 200.0f)) entry.reach = 0;
		}
		return &made;
	}

	//only the garage needs to inspect unfitted models
	void PrepareOptions(UInt32 vehicle)
	{
		TESForm* form = vehicle ? LookupForm(vehicle) : nullptr;
		if (!form || !form->GetIsReference()) return;
		Catalogue* catalogue = CatalogueFor((TESObjectREFR*)form);
		if (!catalogue || catalogue->inspected) return;
		bool complete = true;
		for (unsigned i = 0; i < catalogue->count; ++i) {
			Entry& entry = catalogue->parts[i];
			char model[MAX_PATH], node[32];
			sprintf_s(model, "drivables\\kits\\%s\\%s.nif", catalogue->folder, entry.name);
			NiAVObject* part = Clone(model);
			if (!part) {
				complete = false;
				Log("hung parts: %s unavailable", model);
				continue;
			}
			entry.ready = true;
			entry.trophies = Named(part, "KitTrophy0") != nullptr;
			bool plate = false, wheels = false, glass = false, panes = false;
			for (const PlateStyle& style : kPlateStyles) {
				sprintf_s(node, "KitPlate_%s0", style.name);
				plate |= Named(part, node) != nullptr;
			}
			for (unsigned b = 0; b < kBanks && entry.weapon < 0; ++b) {
				sprintf_s(node, kBankSpecs[b].node, 0u);
				if (Named(part, node)) entry.weapon = (SInt8)b;
			}
			for (UInt8 wheel = 0; wheel < 4; ++wheel) {
				sprintf_s(node, "Kit%s", kWheelNames6[wheel]);
				wheels |= Named(part, node) != nullptr;
			}
			NiNode* root = part->GetNiNode();
			for (unsigned i = 0; root && i < root->m_children.firstFreeEntry; ++i) {
				NiAVObject* child = root->m_children.data[i];
				const char* shape = child ? *child->m_blockName : nullptr;
				glass |= shape && !strncmp(shape, kFilmPrefix, sizeof(kFilmPrefix) - 1);
				panes |= HoldsPane(child);
			}
			if (plate) entry.kind = Fitting::Plate;
			else if (entry.weapon >= 0) entry.kind = Fitting::Weapon;
			else if (wheels) entry.kind = Fitting::Wheels;
			else if (entry.ends) entry.kind = Fitting::Spikes;
			else entry.kind = panes ? Fitting::Windows : glass ? Fitting::Glass
															   : Fitting::Body;
			NiReleaseObject(part);
		}
		catalogue->inspected = complete;
	}

	static bool Boosted(const Entry& entry, UInt32 vehicle)
	{
		int chosen = KitFits::OnBoost(vehicle, entry.name);
		return chosen < 0 ? entry.boost : chosen > 0;
	}

	//a car wears nothing until the player fits it
	static const char* Worn(UInt32 vehicle)
	{
		const char* own = KitFits::Parts(vehicle);
		return own ? own : "";
	}

	static void RestoreWear(Kit& kit)
	{
		auto wear = KitFits::Condition(kit.vehicle, kit.base);
		while (kit.trophiesShown < kit.trophyCount && kit.trophiesShown < wear.trophies)
			kit.trophies[kit.trophiesShown++]->SetHidden(false);
		kit.bloodied = wear.blood & kit.spikes;
		for (unsigned i = 0; i < kit.bloodCount; ++i)
			if (kit.ends[kit.bloodPart[i]] & kit.bloodied) kit.blood[i]->SetHidden(false);
	}

	//clones the worn parts of the kind into an empty kit and reads what they carry, false for a car left bare
	static bool Build(Kit& kit, const Catalogue& catalogue, const char* worn, TESObjectREFR* vehicle)
	{
		float widest = 0;
		for (unsigned i = 0; i < catalogue.count && kit.partCount < kParts; ++i) {
			const Entry& entry = catalogue.parts[i];
			if (!Listed(worn, entry.name)) continue;
			char model[MAX_PATH];
			sprintf_s(model, "drivables\\kits\\%s\\%s.nif", catalogue.folder, entry.name);
			NiAVObject* part = Clone(model);
			if (!part) {
				Release(kit);
				return false;
			}
			part->SetHidden(false);
			unsigned banks = kit.bankCount;
			Adopt(kit, part);
			for (; banks < kit.bankCount; ++banks) kit.banks[banks].onBoost = Boosted(entry, vehicle->refID);
			kit.ends[kit.partCount - 1] = entry.ends;
			kit.spikes |= entry.ends;
			if ((entry.ends & kSide) && entry.reach > widest) widest = entry.reach;
		}
		if (!kit.partCount) return false;
		kit.vehicle = vehicle->refID;
		kit.base = vehicle->baseForm ? vehicle->baseForm->refID : 0;
		RestoreWear(kit);
		char registration[kPlateChars + 1];
		PlateText(vehicle, registration, sizeof(registration));
		Letter(kit, registration);
		const char* section = catalogue.section;
		char text[32];
		for (unsigned b = 0; b < kit.bankCount; ++b) {
			Bank& bank = kit.banks[b];
			const BankSpec& spec = kBankSpecs[bank.kind];
			GetPrivateProfileStringA(section, spec.weaponKey, spec.weapon, text, sizeof(text), Path());
			bank.weapon = strtoul(text, nullptr, 16);
			GetPrivateProfileStringA(section, spec.intervalKey, spec.interval, text, sizeof(text), Path());
			float interval = (float)atof(text);
			bank.interval = std::isfinite(interval) && interval > 0.02f ? interval : (float)atof(spec.interval);
			const NiMatrix33& points = bank.nozzles[0]->m_transformLocal.rotate;
			Log("hung parts: %08X %s bank, %u nozzles, weapon %06X, on %s, every %.3f s, the first points %.2f/%.2f/%.2f", kit.vehicle, spec.name, bank.count,
				bank.weapon, bank.onBoost ? "boost" : "fire", bank.interval, points.cr[0][0], points.cr[1][0], points.cr[2][0]);
		}
		GetPrivateProfileStringA(section, "fGunCone", "50", text, sizeof(text), Path());
		float cone = (float)atof(text);
		if (std::isfinite(cone) && cone >= 0 && cone <= 180.0f) kit.cone = cone * kDegrees;
		GetPrivateProfileStringA(section, "fSideReach", "50", text, sizeof(text), Path());
		float reach = (float)atof(text);
		if (std::isfinite(reach) && reach > 0 && reach <= 200.0f) kit.sideReach = reach;
		if (widest > 0) kit.sideReach = widest;
		Log("hung parts: %08X wears %u parts from %s, %u on wheels, %u spinning, %u trophy places, %u cutting points, %u tinted panes, spikes%s%s%s%s", kit.vehicle,
			kit.partCount, catalogue.folder, kit.followerCount, kit.spinnerCount, kit.trophyCount, kit.cutCount, kit.filmCount, kit.spikes & kFront ? " front" : "",
			kit.spikes & kRear ? " rear" : "", kit.spikes & kSide ? " side" : "", kit.spikes & kGrind ? " grinder" : "");
		return true;
	}

	static Kit* Fit(TESObjectREFR* vehicle, bool driven)
	{
		Kit* slot = Find(0);
		if (!slot && !driven) return nullptr;
		const char* worn = Worn(vehicle->refID);
		if (!worn[0]) return nullptr;
		const Catalogue* catalogue = CatalogueFor(vehicle);
		Kit pending;
		if (!catalogue || !Build(pending, *catalogue, worn, vehicle)) return nullptr;
		if (!slot) {
			slot = &s_kits[kCars - 1];
			Release(*slot);
		}
		*slot = pending;
		return slot;
	}

	static void Read(const NiTransform& from, Pose& to)
	{
		for (unsigned i = 0; i < 3; ++i)
			for (unsigned j = 0; j < 3; ++j) to.r[i][j] = from.rotate.cr[i][j];
		to.t[0] = from.translate.x;
		to.t[1] = from.translate.y;
		to.t[2] = from.translate.z;
		to.s = from.scale;
	}

	//the wheel's pose measured from the car's root, by walking its parents
	static bool PoseUnder(NiAVObject* node, NiNode* root, Pose& pose)
	{
		Read(node->m_transformLocal, pose);
		unsigned depth = 0;
		for (NiNode* parent = node->m_parent; parent != root; parent = parent->m_parent) {
			if (!parent || ++depth > kChainLimit) return false;
			Pose up, joined;
			Read(parent->m_transformLocal, up);
			for (unsigned i = 0; i < 3; ++i) {
				for (unsigned j = 0; j < 3; ++j)
					joined.r[i][j] = up.r[i][0] * pose.r[0][j] + up.r[i][1] * pose.r[1][j] + up.r[i][2] * pose.r[2][j];
				joined.t[i] = up.t[i] + up.s * (up.r[i][0] * pose.t[0] + up.r[i][1] * pose.t[1] + up.r[i][2] * pose.t[2]);
			}
			joined.s = up.s * pose.s;
			pose = joined;
		}
		return true;
	}

	static void Lay(NiAVObject* node, NiAVObject* onto, NiNode* body)
	{
		Pose pose;
		bool found = onto && PoseUnder(onto, body, pose);
		NiTransform& local = node->m_transformLocal;
		bool still = found && !(node->m_flags & 1) && local.scale == pose.s && local.translate.x == pose.t[0] && local.translate.y == pose.t[1] && local.translate.z == pose.t[2];
		for (unsigned r = 0; still && r < 3; ++r)
			for (unsigned c = 0; c < 3; ++c) still &= local.rotate.cr[r][c] == pose.r[r][c];
		if (still) return;
		node->SetHidden(!found);
		if (!found) return;
		for (unsigned r = 0; r < 3; ++r)
			for (unsigned c = 0; c < 3; ++c) local.rotate.cr[r][c] = pose.r[r][c];
		local.translate.x = pose.t[0];
		local.translate.y = pose.t[1];
		local.translate.z = pose.t[2];
		local.scale = pose.s;
		UpdateSceneObject((UInt8*)node);
	}

	static void Follow(Kit& kit, NiNode* body)
	{
		for (unsigned i = 0; i < kit.followerCount; ++i) {
			Follower& follower = kit.followers[i];
			NiAVObject* wheel = Named(body, kWheelNames6[follower.wheel]);
			Lay(follower.node, wheel && wheel->GetNiNode() ? wheel : nullptr, body);
		}
	}

	//a door opens and comes off with the car standing still
	static void Ride(Kit& kit, NiNode* body, bool refresh)
	{
		for (unsigned i = 0; i < kit.riderCount; ++i) {
			Rider& rider = kit.riders[i];
			if (refresh) NiReplaceObject(&rider.target, Named(body, rider.on));
			Lay(rider.node, rider.target, body);
		}
	}

	void RefreshFilms(TESObjectREFR* vehicle, UInt8 state)
	{
		if (ScrapyardCrusher::Pressing(vehicle)) state = 0xFF;
		Kit* kit = Find(vehicle->refID);
		if (!kit || !kit->filmCount || !vehicle->baseForm || kit->base != vehicle->baseForm->refID) return;
		UInt32 profile = state ? OneBody::ProfileFormForRef(vehicle) : 0;
		if (!profile) profile = kit->base;
		for (unsigned i = 0; i < kit->filmCount; ++i) {
			NiAVObject* film = kit->films[i];
			const char* name = film->GetName();
			if (!name || strncmp(name, kFilmPrefix, sizeof(kFilmPrefix) - 1)) continue;
			const char* pane = name + sizeof(kFilmPrefix) - 1;
			film->SetHidden(state && (state & VehicleAddonParts::GlassBitForShape(profile, pane)));
		}
	}

	//a car's 3d is rebuilt on a cell change, the clones outlive it and are hung again on the new body
	static void Dress(TESObjectREFR* vehicle, bool driven)
	{
		NiNode* body = (NiNode*)GetVehicleNode(vehicle);
		if (!body) return;
		Kit* kit = Find(vehicle->refID);
		if (!kit && !(kit = Fit(vehicle, driven))) return;
		unsigned hung = 0;
		for (unsigned i = 0; i < kit->partCount; ++i) {
			NiAVObject* part = kit->parts[i];
			if (part->m_parent == body) continue;
			Detach(part);
			body->AddObject(part, true);
			++hung;
		}
		if (!hung && kit->filmCount) RefreshFilms(vehicle, VehicleGlassState(vehicle->refID));
		Follow(*kit, body);
		Ride(*kit, body, true);
		if (!hung) return;
		//a pane hung fresh takes the car's broken glass
		ApplyGlassState(vehicle, VehicleGlassState(vehicle->refID));
		UpdateSceneObject((UInt8*)body);
		Log("hung parts: %u parts hung on %08X", hung, kit->vehicle);
	}

	UInt32 CatalogueRevision() { return s_revision; }

	void Reload()
	{
		s_reload = true;
		s_scan = 0;
	}

	static TESObjectREFR* LiveHull(UInt32 id)
	{
		if (!id || OneBody::Health(id) <= 0) return nullptr;
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = (TESObjectREFR*)form;
		if (ref->IsDeleted() || !ref->baseForm || !ref->GetRefNiNode() || !ref->parentCell
			|| !ref->parentCell->IsAttached() || ref->GetDisabled()) return nullptr;
		return ref;
	}

	static void Scan(UInt32 driven)
	{
		for (Kit& kit : s_kits) {
			if (!kit.vehicle) continue;
			TESObjectREFR* ref = LiveHull(kit.vehicle);
			if (!ref || ref->baseForm->refID != kit.base || !Worn(kit.vehicle)[0]) Release(kit);
		}
		bool built = false;
		if (TESObjectREFR* driver = LiveHull(driven)) {
			CatalogueFor(driver);
			bool fresh = !Find(driven);
			Dress(driver, true);
			built = fresh && Find(driven);
		}
		UInt32 ids[KitFits::kCars];
		unsigned count = KitFits::CopyFitted(ids, _countof(ids));
		unsigned start = s_nextFit;
		for (unsigned n = 0; n < count; ++n) {
			unsigned i = (start + n) % count;
			if (ids[i] == driven) continue;
			bool fresh = !Find(ids[i]);
			if (fresh && built) continue;
			if (TESObjectREFR* vehicle = LiveHull(ids[i])) {
				Dress(vehicle, false);
				if (fresh) {
					built = true;
					s_nextFit = i + 1;
				}
			}
		}
	}

	//the bank the ride's own fire control works, the first one fitted
	static int Primary(const Kit& kit)
	{
		for (unsigned b = 0; b < kit.bankCount; ++b)
			if (kit.banks[b].weapon && !kit.banks[b].onBoost) return (int)b;
		return -1;
	}

	bool Armed(UInt32 vehicle)
	{
		Kit* kit = vehicle ? Find(vehicle) : nullptr;
		return kit && Primary(*kit) >= 0;
	}

	static bool s_out = false;

	static void Stow()
	{
		if (!s_out) return;
		s_out = false;
		RideControls::SetRideWeaponsOut(false);
		Log("hung parts: car weapons off the pad triggers");
	}

	bool Toggle(UInt32 vehicle, bool pressed)
	{
		if (s_out) {
			//the pad's toggle button is the reload control while the gun-out layout is up
			if (!pressed && !RideControls::Pressed(RideControls::Action::Reload)) return false;
			Stow();
			return true;
		}
		if (!pressed || !RideControls::PadUsedLast() || !Armed(vehicle)) return pressed;
		s_out = true;
		RideControls::SetRideWeaponsOut(true);
		Log("hung parts: car weapons on the pad triggers, %08X", vehicle);
		return false;
	}

	bool FreeLook(UInt32 vehicle)
	{
		return vehicle && vehicle == GetPlayerVehicle() && Armed(vehicle)
			&& (RideControls::ControlKeyHeld(RideControls::kAimBlock) || RideControls::PadHeldAction(RideControls::Action::Aim));
	}

	unsigned Wears(UInt32 vehicle)
	{
		Kit* kit = vehicle ? Find(vehicle) : nullptr;
		if (!kit) return 0;
		unsigned wears = 0;
		for (unsigned b = 0; b < kit->bankCount; ++b) {
			const Bank& bank = kit->banks[b];
			if (!bank.weapon) continue;
			wears |= bank.onBoost ? kFiresOnBoost : bank.kind == kFlame ? kFiresFlames
				: bank.kind == kCannon                                  ? kFiresCannon
																		: kFiresGuns;
		}
		if (kit->spikes & (kFront | kRear | kGrind)) wears |= kGores;
		if (kit->spikes & kSide) wears |= kSlices;
		return wears;
	}

	bool Spiked(UInt32 vehicle, bool forward)
	{
		Kit* kit = vehicle ? Find(vehicle) : nullptr;
		return kit && (kit->spikes & (forward ? kFront : kRear));
	}

	bool Grinds(UInt32 vehicle, bool forward)
	{
		Kit* kit = vehicle ? Find(vehicle) : nullptr;
		return kit && forward && (kit->spikes & kGrind);
	}

	void Trophy(UInt32 vehicle)
	{
		Kit* kit = vehicle ? Find(vehicle) : nullptr;
		if (!kit || kit->trophiesShown >= kit->trophyCount) return;
		NiAVObject* trophy = kit->trophies[kit->trophiesShown++];
		KitFits::SetCondition(vehicle, {kit->base, kit->trophiesShown, kit->bloodied});
		trophy->SetHidden(false);
		UpdateSceneObject((UInt8*)trophy);
		Log("hung parts: %08X shows trophy %u of %u", vehicle, kit->trophiesShown, kit->trophyCount);
	}

	static void Spin(Kit& kit, float dt)
	{
		kit.spin = fmodf(kit.spin + kSpinRate * dt, 6.2831853f);
		float c = cosf(kit.spin), s = sinf(kit.spin);
		for (unsigned i = 0; i < kit.spinnerCount; ++i) {
			const Spinner& spinner = kit.spinners[i];
			NiMatrix33& turn = spinner.node->m_transformLocal.rotate;
			unsigned a = (spinner.axis + 1) % 3, b = (spinner.axis + 2) % 3;
			for (unsigned r = 0; r < 3; ++r)
				for (unsigned k = 0; k < 3; ++k) turn.cr[r][k] = r == k ? 1.0f : 0.0f;
			turn.cr[a][a] = c;
			turn.cr[a][b] = -s;
			turn.cr[b][a] = s;
			turn.cr[b][b] = c;
			UpdateSceneObject((UInt8*)spinner.node);
		}
	}

	void Bloody(UInt32 vehicle, UInt8 ends)
	{
		Kit* kit = vehicle ? Find(vehicle) : nullptr;
		if (!kit || !(ends & ~kit->bloodied)) return;
		kit->bloodied |= ends;
		KitFits::SetCondition(vehicle, {kit->base, kit->trophiesShown, kit->bloodied});
		unsigned shown = 0;
		for (unsigned i = 0; i < kit->bloodCount; ++i) {
			if (!(kit->ends[kit->bloodPart[i]] & ends)) continue;
			kit->blood[i]->SetHidden(false);
			++shown;
		}
		for (unsigned i = 0; i < kit->partCount; ++i)
			if (kit->ends[i] & ends) UpdateSceneObject((UInt8*)kit->parts[i]);
		Log("hung parts: %08X spikes bloodied on ends %u, %u shapes", vehicle, ends, shown);
	}

	static const Catalogue* CatalogueOf(UInt32 vehicle, TESObjectREFR** ref = nullptr)
	{
		TESForm* form = vehicle ? LookupForm(vehicle) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		if (ref) *ref = (TESObjectREFR*)form;
		const char* section = SectionForVehicle((TESObjectREFR*)form);
		const Catalogue* catalogue = section && section[0] ? Known(section) : nullptr;
		return catalogue && catalogue->count ? catalogue : nullptr;
	}

	unsigned Options(UInt32 vehicle, Option* options, unsigned room)
	{
		const Catalogue* catalogue = CatalogueOf(vehicle);
		if (!catalogue) return 0;
		const char* worn = Worn(vehicle);
		for (unsigned i = 0; i < catalogue->count && i < room; ++i) {
			const Entry& entry = catalogue->parts[i];
			Option& option = options[i];
			strncpy_s(option.name, entry.name, _TRUNCATE);
			option.kind = entry.kind;
			option.fitted = Listed(worn, entry.name);
			option.weapon = entry.weapon;
			option.onBoost = entry.weapon >= 0 && Boosted(entry, vehicle);
			option.defaultBoost = entry.boost;
			option.ends = entry.ends;
			option.trophies = entry.trophies;
		}
		return catalogue->count;
	}

	//the car's kit is taken down and fitted again from what it wears, its blood and trophies carried over
	void Refit(UInt32 vehicle)
	{
		TESObjectREFR* ref = nullptr;
		if (!CatalogueOf(vehicle, &ref)) return;
		if (Kit* kit = Find(vehicle)) Release(*kit);
		StopGun();
		Dress(ref, GetPlayerVehicle() == vehicle);
	}

	static bool Shares(const Catalogue& catalogue, const char* a, const char* b)
	{
		char groups[sizeof(catalogue.shared)], *next = nullptr;
		strcpy_s(groups, catalogue.shared);
		for (char* group = strtok_s(groups, ",", &next); group; group = strtok_s(nullptr, ",", &next)) {
			bool hasA = false, hasB = false;
			char* inner = nullptr;
			for (char* name = strtok_s(group, "/ ", &inner); name; name = strtok_s(nullptr, "/ ", &inner)) {
				hasA |= !strcmp(name, a);
				hasB |= !strcmp(name, b);
			}
			if (hasA && hasB) return true;
		}
		return false;
	}

	void Select(UInt32 vehicle, Option* options, unsigned count, const char* part, bool fitted)
	{
		const Catalogue* catalogue = CatalogueOf(vehicle);
		if (!catalogue) return;
		for (unsigned i = 0; i < count; ++i) {
			Option& option = options[i];
			if (!strcmp(option.name, part)) option.fitted = fitted;
			else if (option.fitted && fitted && Shares(*catalogue, part, option.name)) option.fitted = false;
		}
	}

	bool CanFit(UInt32 vehicle, const Option* options, unsigned count)
	{
		if (!count) return true;
		const Catalogue* catalogue = CatalogueOf(vehicle);
		if (!catalogue || catalogue->count != count) return false;
		unsigned fitted = 0;
		for (unsigned i = 0; i < count; ++i) {
			const Entry& entry = catalogue->parts[i];
			if (strcmp(options[i].name, entry.name)) return false;
			if (options[i].fitted && (!entry.ready || ++fitted > kParts)) return false;
		}
		return true;
	}

	void Preview(NiAVObject* model, UInt32 vehicle, const char* worn, const char* registration)
	{
		TESObjectREFR* ref = nullptr;
		NiNode* body = model ? model->GetNiNode() : nullptr;
		const Catalogue* catalogue = body ? CatalogueOf(vehicle, &ref) : nullptr;
		if (!catalogue) {
			if (s_previewFor) Release(s_preview);
			s_previewFor = 0;
			return;
		}
		if (s_previewFor != vehicle || strcmp(worn, s_previewList)) {
			Release(s_preview);
			s_previewFor = vehicle;
			strncpy_s(s_previewList, worn, _TRUNCATE);
			Build(s_preview, *catalogue, worn, ref);
		}
		if (s_preview.plate && strcmp(registration, s_preview.plateText)) Letter(s_preview, registration);
		unsigned hung = 0;
		for (unsigned i = 0; i < s_preview.partCount; ++i) {
			NiAVObject* part = s_preview.parts[i];
			if (part->m_parent == body) continue;
			Detach(part);
			body->AddObject(part, true);
			++hung;
		}
		Follow(s_preview, body);
		Ride(s_preview, body, true);
		if (hung) UpdateSceneObject((UInt8*)body);
	}

	static bool Current(const Kit& kit, TESObjectREFR* vehicle, NiNode* body, UInt32 generation)
	{
		return s_generation == generation && kit.vehicle && kit.vehicle == GetPlayerVehicle()
			&& LiveHull(kit.vehicle) == vehicle && vehicle->baseForm->refID == kit.base
			&& vehicle->GetRefNiNode() == body && kit.partCount && kit.parts[0]->m_parent == body;
	}

	static bool Swipes(Kit& kit, TESObjectREFR* vehicle, NiNode* body)
	{
		VehicleSessionState* session = SessionForVehicle(kit.vehicle);
		float speed = session ? fabsf(session->planarMotion.speed) : 0;
		if (!(speed >= kSwipeMinSpeed) || !std::isfinite(speed)) return true;
		UInt32 generation = s_generation;
		for (unsigned i = 0; i < kit.followerCount; ++i) {
			const Follower& follower = kit.followers[i];
			if (!(kit.ends[follower.part] & kSide) || (follower.node->m_flags & 1)) continue;
			float out = follower.node->m_transformLocal.translate.y >= 0 ? 1.0f : -1.0f;
			const NiMatrix33& facing = body->m_transformWorld.rotate;
			NiVector3 outward = {facing.cr[0][1] * out, facing.cr[1][1] * out, facing.cr[2][1] * out};
			if (SpikeRam::Swipe(vehicle, session->cfg, follower.node->m_transformWorld.translate, outward, kit.sideReach, speed)
				&& (!Current(kit, vehicle, body, generation) || SessionForVehicle(kit.vehicle) != session)) return false;
		}
		return true;
	}

	//a ray along the car's nose through every cutting point of a turning blade finds whoever its edge has reached
	static bool Cuts(Kit& kit, TESObjectREFR* vehicle, NiNode* body)
	{
		VehicleSessionState* session = SessionForVehicle(kit.vehicle);
		if (!session) return true;
		float speed = session->planarMotion.speed;
		if (!(speed >= SpikeRam::kMinSpeed) || !std::isfinite(speed)) return true;
		const NiMatrix33& facing = body->m_transformWorld.rotate;
		NiVector3 ahead = {facing.cr[0][0], facing.cr[1][0], facing.cr[2][0]};
		UInt32 generation = s_generation;
		for (unsigned i = 0; i < kit.cutCount; ++i) {
			const NiVector3& edge = kit.cuts[i]->m_transformWorld.translate;
			NiVector3 from = {edge.x - ahead.x * kCutBack, edge.y - ahead.y * kCutBack, edge.z - ahead.z * kCutBack};
			if (SpikeRam::Cut(vehicle, session->cfg, from, ahead, kCutBack + kCutAhead, speed)
				&& (!Current(kit, vehicle, body, generation) || SessionForVehicle(kit.vehicle) != session)) return false;
		}
		return true;
	}

	//the guns sit straight ahead, with aim held each swivel turns to the point under the screen centre inside its arc
	static void Train(Kit& kit, TESObjectREFR* vehicle, NiNode* body, float dt)
	{
		NiVector3 origin, ray;
		bool free = FreeLook(kit.vehicle) && CameraAimRay(origin, ray);
		NiVector3 distant = {}, target = {};
		if (free) {
			distant = {origin.x + ray.x * kFarAim, origin.y + ray.y * kFarAim, origin.z + ray.z * kFarAim};
			float reach = 1.0f;
			if (!ProbeRay(origin.x, origin.y, origin.z, distant.x, distant.y, distant.z, VehicleFilterInfo(vehicle, 37), &reach)
				|| !(reach > 0.0f && reach < 1.0f))
				reach = 1.0f;
			target = {origin.x + (distant.x - origin.x) * reach, origin.y + (distant.y - origin.y) * reach,
				origin.z + (distant.z - origin.z) * reach};
		}
		float blend = 1.0f - expf(-(free ? kTrainRate : kReturnRate) * dt);
		for (unsigned i = 0; i < kit.swivelCount; ++i) {
			NiAVObject* swivel = kit.swivels[i];
			float yaw = 0, pitch = 0;
			if (free) {
				const NiVector3& at = swivel->m_transformWorld.translate;
				NiVector3 delta = {target.x - at.x, target.y - at.y, target.z - at.z};
				//a point this close is the car itself or the ground under the gun
				if (delta.x * delta.x + delta.y * delta.y + delta.z * delta.z < kNearAim * kNearAim)
					delta = {distant.x - at.x, distant.y - at.y, distant.z - at.z};
				NiVector3 local = WorldDeltaToLocal(body, delta);
				float flat = sqrtf(local.x * local.x + local.y * local.y);
				if (std::isfinite(flat) && flat + fabsf(local.z) > 1.0f) {
					yaw = atan2f(local.y, local.x);
					pitch = atan2f(local.z, flat);
					yaw = yaw < -kit.cone ? -kit.cone : yaw > kit.cone ? kit.cone
																	   : yaw;
					pitch = pitch < kPitchDown ? kPitchDown : pitch > kPitchUp ? kPitchUp
																			   : pitch;
				}
			}
			kit.yaw[i] += (yaw - kit.yaw[i]) * blend;
			kit.pitch[i] += (pitch - kit.pitch[i]) * blend;
			float cy = cosf(kit.yaw[i]), sy = sinf(kit.yaw[i]), cp = cosf(kit.pitch[i]), sp = sinf(kit.pitch[i]);
			NiMatrix33& turn = swivel->m_transformLocal.rotate;
			turn.cr[0][0] = cy * cp;
			turn.cr[1][0] = sy * cp;
			turn.cr[2][0] = sp;
			turn.cr[0][1] = -sy;
			turn.cr[1][1] = cy;
			turn.cr[2][1] = 0;
			turn.cr[0][2] = -cy * sp;
			turn.cr[1][2] = -sy * sp;
			turn.cr[2][2] = cp;
			UpdateSceneObject((UInt8*)swivel);
		}
	}

	static void HideSight()
	{
		if (!s_sight) return;
		s_sight = false;
		FixedWingGunSight::Hide();
	}

	//the dot sits where the barrels' line first meets the world, or at the end of the sight range over open ground
	static void Sight(Kit& kit, const Bank& bank, TESObjectREFR* vehicle)
	{
		float from[3] = {};
		for (unsigned i = 0; i < bank.count; ++i) {
			const NiVector3& at = bank.nozzles[i]->m_transformWorld.translate;
			from[0] += at.x / (float)bank.count;
			from[1] += at.y / (float)bank.count;
			from[2] += at.z / (float)bank.count;
		}
		const NiMatrix33& facing = bank.nozzles[0]->m_transformWorld.rotate;
		float to[3] = {from[0] + facing.cr[0][0] * kSightRange, from[1] + facing.cr[1][0] * kSightRange,
			from[2] + facing.cr[2][0] * kSightRange};
		float reach = 1.0f;
		if (!ProbeRay(from[0], from[1], from[2], to[0], to[1], to[2], VehicleFilterInfo(vehicle, 37), &reach)
			|| !(reach > 0.0f && reach < 1.0f))
			reach = 1.0f;
		NiVector3 point = {from[0] + (to[0] - from[0]) * reach, from[1] + (to[1] - from[1]) * reach,
			from[2] + (to[2] - from[2]) * reach};
		FixedWingGunSight::Show(&point);
		if (!s_sight) Log("hung parts: sight %s for %08X", HudTileChild(HudRootTile(), "vehFixedWingGunSight") ? "shown" : "tile missing", kit.vehicle);
		s_sight = true;
	}

	//fires down each of a bank's nozzles in turn, false once the shot has reset this module
	static bool Fire(Kit& kit, unsigned index, TESObjectREFR* vehicle, float dt, bool held)
	{
		Bank& bank = kit.banks[index];
		const BankSpec& spec = kBankSpecs[bank.kind];
		bank.timer -= dt;
		if (held != bank.firing) Log("hung parts: %s trigger %s on %08X", spec.name, held ? "held" : "released", kit.vehicle);
		bank.firing = held;
		if (!held) {
			StopLoop(index);
			return true;
		}
		if (bank.timer > 0) return true;
		bank.timer = bank.interval;
		TESForm* weapon = LookupForm(SiblingFormID(vehicle, bank.weapon));
		if (!weapon || weapon->typeID != kFormType_TESObjectWEAP) {
			Log("hung parts: %s weapon %06X unavailable for %08X", spec.name, bank.weapon, kit.vehicle);
			bank.weapon = 0;
			StopLoop(index);
			return true;
		}
		const NiTransform& nozzle = bank.nozzles[bank.next++ % bank.count]->m_transformWorld;
		const NiVector3 at = nozzle.translate;
		const NiMatrix33& facing = nozzle.rotate;
		ShipWeapons::LaunchOptions options;
		options.overrideOrigin = true;
		options.origin = {at.x, at.y, at.z};
		float direction[3] = {facing.cr[0][0], facing.cr[1][0], facing.cr[2][0]};
		if (spec.loop) {
			if (s_loops[index].soundKey == 0xFFFFFFFF) StartLoopFile(&s_loops[index], spec.loop, 1.0f);
		} else if (spec.shot) PlayRandomFromFolder(spec.shot, 1.0f, &at);
		UInt32 generation = s_generation;
		NiNode* body = kit.parts[0]->m_parent;
		ShipWeapons::Shot shot = FireAimedVehicleWeapon(vehicle, weapon, direction, true, false, 0, options);
		if (!Current(kit, vehicle, body, generation)) return false;
		if (!shot.refID) {
			Log("hung parts: %s round from %08X did not launch", spec.name, vehicle->refID);
			StopLoop(index);
		}
		return true;
	}

	static void ResetVisuals()
	{
		++s_generation;
		Stow();
		StopGun();
		HideSight();
		SpikeRam::Reset();
		for (Kit& kit : s_kits) Release(kit);
		Release(s_preview);
		s_previewFor = 0;
		s_driver = 0;
		s_catalogues.clear();
		++s_revision;
		s_nextFit = 0;
	}

	void Update(float dt, bool gameplay)
	{
		if (s_dispatching) return;
		struct Dispatch {
			Dispatch() { s_dispatching = true; }
			~Dispatch() { s_dispatching = false; }
		} dispatch;
		if (!gameplay) {
			StopGun();
			return;
		}
		bool timed = std::isfinite(dt) && dt > 0;
		SpikeRam::Watch("the frame before the kits");
		if (timed) {
			UInt32 generation = s_generation;
			SpikeRam::Update(dt);
			if (generation != s_generation) return;
			s_scan -= dt;
		}
		UInt32 driven = GetPlayerVehicle();
		if (s_reload) {
			s_reload = false;
			ResetVisuals();
		}
		if (s_scan <= 0 || driven != s_driver) {
			s_driver = driven;
			s_scan = kScanSeconds;
			Scan(driven);
		}
		for (Kit& kit : s_kits) {
			NiNode* body = kit.partCount ? kit.parts[0]->m_parent : nullptr;
			if (!body || !(kit.followerCount || kit.riderCount || kit.spinnerCount)) continue;
			const NiVector3& at = body->m_transformWorld.translate;
			bool moved = at.x != kit.last[0] || at.y != kit.last[1] || at.z != kit.last[2];
			kit.last[0] = at.x;
			kit.last[1] = at.y;
			kit.last[2] = at.z;
			if (kit.riderCount) Ride(kit, body, false);
			if (!moved && kit.vehicle != driven) continue;
			if (kit.followerCount) Follow(kit, body);
			if (timed && kit.spinnerCount) Spin(kit, dt);
		}
		Kit* kit = driven ? Find(driven) : nullptr;
		if (!kit || Primary(*kit) < 0) Stow();
		NiNode* body = kit && kit->partCount ? kit->parts[0]->m_parent : nullptr;
		TESForm* form = kit ? LookupForm(driven) : nullptr;
		auto* vehicle = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (!timed || !body || !vehicle || vehicle->IsDeleted() || !vehicle->baseForm
			|| vehicle->baseForm->refID != kit->base || vehicle->GetRefNiNode() != body) {
			StopGun();
			HideSight();
			return;
		}
		if ((kit->spikes & kSide) && !Swipes(*kit, vehicle, body)) return;
		if (kit->cutCount && !Cuts(*kit, vehicle, body)) return;
		bool banked = false;
		for (unsigned b = 0; b < kit->bankCount; ++b) banked |= kit->banks[b].weapon != 0;
		if (!banked) {
			StopGun();
			HideSight();
			return;
		}
		Train(*kit, vehicle, body, dt);
		//a flame is laid by eye, the first other bank on the fire control gets the mark
		int marked = -1;
		for (unsigned b = 0; b < kit->bankCount && marked < 0; ++b) {
			const Bank& bank = kit->banks[b];
			if (bank.kind != kFlame && bank.weapon && !bank.onBoost) marked = (int)b;
		}
		if (marked < 0) HideSight();
		else Sight(*kit, kit->banks[marked], vehicle);
		//the fire control works its banks while no personal weapon is drawn
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		bool fire = RideControls::Held(RideControls::Action::Fire) && player && !DriveByArmed(player);
		bool boost = RideControls::Held(RideControls::Action::Boost);
		for (unsigned b = 0; b < kit->bankCount; ++b) {
			Bank& bank = kit->banks[b];
			if (!bank.weapon) continue;
			if (!Fire(*kit, b, vehicle, dt, bank.onBoost ? boost : fire)) return;
		}
		SpikeRam::Watch("the kit guns");
	}

	void Reset()
	{
		ResetVisuals();
		KitFits::Reset();
		s_reload = false;
		s_scan = 0;
	}
}
