#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "drivables/BalloonField.h"
#include "drivables/Balloon.h"
#include "drivables/Racing.h"
#include "drivables/Records.h"
#include "drivables/SceneApi.h"
#include "drivables/Showtime.h"
#include "drivables/StuntXP.h"
#include "drivables/Log.h"
#include <cstdio>
#include <string>
#include <vector>

namespace Drivables::BalloonField {
	using namespace ::BalloonCourse;
	using RecordsPolicy::Stat;

	//the pieces stand while the player is this close to the cross or the key, and come down past the second range
	constexpr float kShowRange = 8000, kHideRange = 11000;
	//how near a stray has to stand to a place to be taken for one of ours from an earlier game
	constexpr float kPlaceMatch = 40;

	struct Loaded {
		Course course;
		UInt32 world = 0;
		UInt32 bases[kMaxPlaces] = {};
	};

	static std::vector<Loaded> s_courses;
	static bool s_loaded = false;
	static const Loaded* s_active = nullptr;
	static bool s_present = false;
	static UInt32 s_refs[kMaxPlaces] = {};
	static Run s_run;
	static float s_clock = 0;

	static UInt32 Base(const char* plugin, unsigned low)
	{
		UInt32 id = Racing::ResolveForm(plugin, low);
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->typeID == kFormType_TESObjectSTAT ? id : 0;
	}

	static void Load()
	{
		s_loaded = true;
		s_courses.clear();
		WIN32_FIND_DATAA found;
		HANDLE search = FindFirstFileA("Data\\config\\drivables\\balloon\\*.txt", &found);
		if (search == INVALID_HANDLE_VALUE) return;
		do {
			std::string path = std::string("Data\\config\\drivables\\balloon\\") + found.cFileName;
			FILE* file = nullptr;
			if (fopen_s(&file, path.c_str(), "rb") || !file) continue;
			std::string text;
			char chunk[4096];
			size_t read;
			while ((read = fread(chunk, 1, sizeof(chunk), file)) > 0) text.append(chunk, read);
			fclose(file);
			Loaded entry;
			char error[96] = {};
			if (!Parse(text.c_str(), entry.course, error, sizeof(error))) {
				Log("balloon field: %s rejected, %s", found.cFileName, error);
				continue;
			}
			entry.world = Racing::ResolveForm(entry.course.plugin, entry.course.world);
			if (!entry.world) {
				Log("balloon field: %s skipped, %s is not loaded", found.cFileName, entry.course.plugin);
				continue;
			}
			unsigned missing = 0;
			for (unsigned i = 0; i < entry.course.placeCount; i++) {
				entry.bases[i] = Base(entry.course.places[i].plugin, entry.course.places[i].base);
				missing += !entry.bases[i];
			}
			Log("balloon field: %s world %08X %s, %u places, %u without a static base", found.cFileName, entry.world,
				entry.course.name, entry.course.placeCount, missing);
			s_courses.push_back(entry);
		} while (FindNextFileA(search, &found));
		FindClose(search);
	}

	static TESObjectREFR* Owned(UInt32 id, UInt32 base)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->baseForm && ref->baseForm->refID == base && !ref->IsDeleted() ? ref : nullptr;
	}

	//copies of our places a save brought back, from an earlier game
	static void Sweep()
	{
		auto tes = TES::GetSingleton();
		if (!tes || tes->currentInterior || !tes->gridCellArray) return;
		auto grid = tes->gridCellArray;
		if (!grid->gridCells || !grid->gridSize || grid->gridSize > 15) return;
		const Course& course = s_active->course;
		UInt32 strays[32];
		unsigned count = 0;
		for (auto it = grid->Begin(); (bool)it; ++it) {
			TESObjectCELL* cell = *it;
			if (!cell || !cell->IsAttached()) continue;
			ThisCall<void>(0x541AC0, cell);
			for (auto refs = cell->objectList.Begin(); (bool)refs && count < 32; ++refs) {
				TESObjectREFR* ref = *refs;
				if (!ref || !ref->baseForm || (ref->refID >> 24) != 0xFF || ref->IsDeleted()) continue;
				for (unsigned i = 0; i < course.placeCount; i++) {
					const Vec& at = course.places[i].at;
					float dx = ref->position.x - at.x, dy = ref->position.y - at.y;
					if (ref->baseForm->refID == s_active->bases[i] && ref->refID != s_refs[i]
						&& dx * dx + dy * dy <= kPlaceMatch * kPlaceMatch) {
						strays[count++] = ref->refID;
						break;
					}
				}
			}
			ThisCall<void>(0x541AE0, cell);
		}
		for (unsigned i = 0; i < count; i++)
			if (TESForm* form = LookupForm(strays[i])) DeleteTemporaryReference((TESObjectREFR*)form);
		if (count) Log("balloon field: swept %u left from an earlier game", count);
	}

	static UInt32 Put(UInt32 baseID, const Place& place)
	{
		TESForm* base = baseID ? LookupForm(baseID) : nullptr;
		TESForm* world = LookupForm(s_active->world);
		DataHandler* data = DataHandler::GetSingleton();
		if (!data || !base || !world || world->typeID != kFormType_TESWorldSpace) return 0;
		NiVector3 pos{place.at.x, place.at.y, place.at.z}, rot{0, 0, place.rz};
		//the native primitive assigns the cell and the full transform before 3d loads
		auto ref = ThisCall<TESObjectREFR*>(0x4698A0, data, base, &pos, &rot, (TESObjectCELL*)nullptr, (TESWorldSpace*)world,
			(TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
		if (!ref || !ref->baseForm || ref->baseForm->refID != baseID || (ref->refID >> 24) != 0xFF) return 0;
		return ref->refID;
	}

	static void Show()
	{
		s_present = true;
		Sweep();
		unsigned placed = 0;
		for (unsigned i = 0; i < s_active->course.placeCount; i++) {
			if (!Owned(s_refs[i], s_active->bases[i])) s_refs[i] = Put(s_active->bases[i], s_active->course.places[i]);
			placed += s_refs[i] != 0;
		}
		Log("balloon field: %s placed %u of %u", s_active->course.name, placed, s_active->course.placeCount);
	}

	static void Hide()
	{
		unsigned removed = 0;
		for (unsigned i = 0; s_active && i < s_active->course.placeCount; i++) {
			if (TESObjectREFR* ref = Owned(s_refs[i], s_active->bases[i])) {
				DeleteTemporaryReference(ref);
				removed++;
			}
			s_refs[i] = 0;
		}
		if (s_present && s_active) Log("balloon field: %s taken down, %u removed", s_active->course.name, removed);
		s_present = false;
	}

	static void FormatTime(float seconds, char* out, size_t size)
	{
		int minutes = (int)(seconds / 60);
		snprintf(out, size, "%d:%04.1f", minutes, seconds - 60 * minutes);
	}

	static void Card(const char* eyebrow, const char* title, const char* body, const Records::JumpNews& news)
	{
		if (!news.count) {
			Showtime::ShowCard(eyebrow, title, body);
			Showtime::Play(Showtime::Cue::StuckIt);
			return;
		}
		char graded[128];
		snprintf(graded, sizeof(graded), "%s, %s", title, body);
		Showtime::ShowCard(news.labels[0], news.count > 1 ? "New records" : "New record", graded);
		Showtime::Play(Showtime::Cue::Record);
	}

	static const char* Reason(Why why)
	{
		switch (why) {
			case Why::Early: return "Landed before the key";
			case Why::Left: return "Off the balloon";
			case Why::Time: return "Out of time";
			default: return "";
		}
	}

	static void Present(const Course& course, const Result& r)
	{
		char time[16], title[64], body[96], sink[32];
		FormatTime(r.seconds, time, sizeof(time));
		switch (r.event) {
			case Event::Ready:
				Showtime::Banner("Lift off to start", "Take the prize off the key pole, then land on the cross", Showtime::Tone::Neutral, course.name);
				break;
			case Event::Start:
				Showtime::Banner("Clock running", "Fly to the key pole", Showtime::Tone::Neutral, course.name);
				break;
			case Event::Untimed:
				Showtime::Banner("Prize in reach", "Lift off from the cross to time the key grab", Showtime::Tone::Neutral, course.name);
				break;
			case Event::Grab: {
				StuntXP::Open();
				StuntXP::Feat(StuntXPPolicy::Key(StuntXPPolicy::kPieceKey, StuntXPPolicy::NameHash(course.name), 0x200), StuntXPPolicy::kKeyGrab);
				Records::JumpNews news = Records::Stunt(Stat::KeyGrab, r.seconds);
				StuntXP::Close();
				snprintf(title, sizeof(title), "Key in %s", time);
				Card(course.name, title, "Now land on the cross", news);
				break;
			}
			case Event::Land: {
				StuntXP::Open();
				Records::JumpNews news = Records::Stunt(Stat::FlyIn, r.distance);
				StuntXP::Close();
				RecordsPolicy::Format(Stat::SoftLanding, r.sink, Records::Imperial(), RideControls::Ride::Balloon, sink, sizeof(sink));
				snprintf(title, sizeof(title), "%.1f m from the cross", r.distance);
				snprintf(body, sizeof(body), "Key in %s, touched down at %s", time, sink);
				Card(course.name, title, body, news);
				break;
			}
			case Event::Void:
				Showtime::Banner("Run void", Reason(r.why), Showtime::Tone::Bad, course.name);
				break;
		}
		Log("balloon field: %s event %u why %u seconds %.2f distance %.2f sink %.2f", course.name, (unsigned)r.event, (unsigned)r.why,
			r.seconds, r.distance, r.sink);
	}

	void Reset()
	{
		for (UInt32& ref : s_refs) ref = 0;
		s_active = nullptr;
		s_present = false;
		s_run = Run();
	}

	void Update(const Inputs& in, float dt)
	{
		if (!(dt > 0)) return;
		if (!s_loaded) Load();
		UInt32 world = in.world ? in.world->refID : 0;
		if (!s_active || s_active->world != world) {
			Hide();
			Reset();
			for (const Loaded& entry : s_courses)
				if (entry.world == world) s_active = &entry;
			if (!s_active) return;
		}
		s_clock += dt;
		const Course& course = s_active->course;
		float reach = Flat(in.position, course.cross);
		float pole = Flat(in.position, course.key);
		if (pole < reach) reach = pole;
		bool running = s_run.phase == Phase::Flying || s_run.phase == Phase::Grabbed;
		if (!s_present) {
			if (reach > kShowRange) return;
			Show();
		} else if (reach > kHideRange && !running) {
			Hide();
			return;
		}
		Frame frame;
		frame.at = in.position;
		frame.time = s_clock;
		frame.balloon = in.balloon && Balloon::Basket(frame.grounded, frame.sink);
		Result results[4];
		unsigned count = Step(course, s_run, frame, results, 4);
		for (unsigned i = 0; i < count; i++) Present(course, results[i]);
	}
}
