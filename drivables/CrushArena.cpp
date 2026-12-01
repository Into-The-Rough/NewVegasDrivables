#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "CrushArena.h"
#include "CarCrush.h"
#include "Racing.h"
#include "Records.h"
#include "SceneApi.h"
#include "Showtime.h"
#include "StuntXP.h"
#include "Log.h"

#include <cstdio>
#include <string>
#include <vector>

namespace Drivables::CrushArena
{
	using namespace ::CrushCourse;
	using RecordsPolicy::Stat;

	//a piece's cars stand while the player is this close to it, and are taken down past the second range
	constexpr float kShowRange = 8000, kHideRange = 11000;
	//strays a save brought back are looked for again this close, where the piece's cells are loaded
	constexpr float kSweepRange = 2800;
	//a piece that has been run gets fresh cars once the player is this far from all of it, or back at its start
	constexpr float kRefreshRange = 2800, kStageRange = 2100;
	//references placed per frame, and how near a stray has to stand to a slot to be taken for one of ours
	constexpr unsigned kPlacePerFrame = 4;
	constexpr float kSlotMatch = 40;

	struct Loaded
	{
		Course course;
		UInt32 world = 0;
		UInt32 carBases[kMaxCars] = {};
		UInt32 clearBases[kMaxClears] = {};
	};

	//a piece standing in the world: its cars by slot, how many are placed, and its run
	struct Standing
	{
		bool present = false, sweptNear = false;
		UInt32 cars[kMaxPieceCars] = {};
		unsigned carsPlaced = 0;
		Run run;
	};

	static std::vector<Loaded> s_courses;
	static bool s_loaded = false;
	static const Loaded* s_active = nullptr;
	static Standing s_pieces[kMaxPieces];
	static float s_clock = 0, s_speed = 0;
	static Vec s_lastPosition;
	static bool s_havePosition = false;

	static UInt32 Base(const char* plugin, unsigned low, bool car)
	{
		UInt32 id = Racing::ResolveForm(plugin, low);
		TESForm* form = id ? LookupForm(id) : nullptr;
		bool placeable = form && (form->typeID == kFormType_TESObjectSTAT || (car && form->typeID == kFormType_BGSMovableStatic));
		return placeable ? id : 0;
	}

	static void Load()
	{
		s_loaded = true;
		s_courses.clear();
		WIN32_FIND_DATAA found;
		HANDLE search = FindFirstFileA("Data\\config\\drivables\\crush\\*.txt", &found);
		if (search == INVALID_HANDLE_VALUE) return;
		do {
			std::string path = std::string("Data\\config\\drivables\\crush\\") + found.cFileName;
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
				Log("crush arena: %s rejected, %s", found.cFileName, error);
				continue;
			}
			entry.world = Racing::ResolveForm(entry.course.plugin, entry.course.world);
			if (!entry.world) {
				Log("crush arena: %s skipped, %s is not loaded", found.cFileName, entry.course.plugin);
				continue;
			}
			unsigned missing = 0;
			for (unsigned c = 0; c < entry.course.carCount; c++) {
				entry.carBases[c] = Base(entry.course.cars[c].plugin, entry.course.cars[c].base, true);
				missing += !entry.carBases[c];
			}
			for (unsigned k = 0; k < entry.course.clearCount; k++) {
				entry.clearBases[k] = Base(entry.course.clears[k].plugin, entry.course.clears[k].base, false);
				missing += !entry.clearBases[k];
			}
			Log("crush arena: %s world %08X, %u pieces, %u cars, %u clears, %u without a placeable base", found.cFileName,
				entry.world, entry.course.pieceCount, entry.course.carCount, entry.course.clearCount, missing);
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

	static unsigned RemoveCars(unsigned p)
	{
		const Piece& piece = s_active->course.pieces[p];
		Standing& standing = s_pieces[p];
		unsigned removed = 0;
		for (unsigned slot = 0; slot < piece.carCount; slot++) {
			if (TESObjectREFR* ref = Owned(standing.cars[slot], s_active->carBases[piece.firstCar + slot])) {
				DeleteTemporaryReference(ref);
				removed++;
			}
			standing.cars[slot] = 0;
		}
		standing.carsPlaced = 0;
		standing.run = Run();
		return removed;
	}

	static void Remove(unsigned p)
	{
		const Piece& piece = s_active->course.pieces[p];
		Standing& standing = s_pieces[p];
		unsigned removed = RemoveCars(p);
		standing = Standing();
		Log("crush arena: %s taken down, %u removed", piece.name, removed);
	}

	static void RemoveAll()
	{
		if (!s_active) return;
		for (unsigned p = 0; p < s_active->course.pieceCount; p++) if (s_pieces[p].present) Remove(p);
	}

	static bool Ours(const Standing& standing, UInt32 id)
	{
		for (UInt32 own : standing.cars) if (own == id) return true;
		return false;
	}

	//cars a save brought back stand on a piece's slots, and copies of its clears on theirs, ours from an earlier game
	static void Sweep(unsigned p)
	{
		const Piece& piece = s_active->course.pieces[p];
		const Standing& standing = s_pieces[p];
		auto tes = TES::GetSingleton();
		if (!tes || tes->currentInterior || !tes->gridCellArray) return;
		auto grid = tes->gridCellArray;
		if (!grid->gridCells || !grid->gridSize || grid->gridSize > 15) return;
		auto match = [](const TESObjectREFR* ref, UInt32 base, const Vec& at) {
			float dx = ref->position.x - at.x, dy = ref->position.y - at.y;
			return ref->baseForm->refID == base && dx * dx + dy * dy <= kSlotMatch * kSlotMatch;
		};
		UInt32 strays[96];
		unsigned count = 0;
		for (auto it = grid->Begin(); (bool)it; ++it) {
			TESObjectCELL* cell = *it;
			if (!cell || !cell->IsAttached()) continue;
			ThisCall<void>(0x541AC0, cell);
			for (auto ref_it = cell->objectList.Begin(); (bool)ref_it && count < 96; ++ref_it) {
				TESObjectREFR* ref = *ref_it;
				if (!ref || !ref->baseForm || (ref->refID >> 24) != 0xFF || ref->IsDeleted() || Ours(standing, ref->refID)) continue;
				bool stray = false;
				for (unsigned c = 0; c < piece.carCount && !stray; c++)
					stray = match(ref, s_active->carBases[piece.firstCar + c], s_active->course.cars[piece.firstCar + c].at);
				for (unsigned k = 0; k < piece.clearCount && !stray; k++)
					stray = match(ref, s_active->clearBases[piece.firstClear + k], s_active->course.clears[piece.firstClear + k].at);
				if (stray) strays[count++] = ref->refID;
			}
			ThisCall<void>(0x541AE0, cell);
		}
		for (unsigned i = 0; i < count; i++)
			if (TESForm* form = LookupForm(strays[i])) DeleteTemporaryReference((TESObjectREFR*)form);
		if (count) Log("crush arena: %s swept %u left from an earlier game", piece.name, count);
	}

	static UInt32 Place(UInt32 baseID, const Vec& at, float rz)
	{
		TESForm* base = baseID ? LookupForm(baseID) : nullptr;
		TESForm* world = LookupForm(s_active->world);
		DataHandler* data = DataHandler::GetSingleton();
		if (!data || !base || !world || world->typeID != kFormType_TESWorldSpace) return 0;
		NiVector3 pos{ at.x, at.y, at.z }, rot{ 0, 0, rz };
		//the native primitive assigns the cell and the full transform before 3d loads
		auto ref = ThisCall<TESObjectREFR*>(0x4698A0, data, base, &pos, &rot,
			(TESObjectCELL*)nullptr, (TESWorldSpace*)world, (TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
		if (!ref || !ref->baseForm || ref->baseForm->refID != baseID || (ref->refID >> 24) != 0xFF) return 0;
		return ref->refID;
	}

	//cars until the frame's budget is spent
	static void PlaceSome(unsigned p, unsigned& budget)
	{
		const Piece& piece = s_active->course.pieces[p];
		Standing& standing = s_pieces[p];
		while (budget && standing.carsPlaced < piece.carCount) {
			unsigned c = piece.firstCar + standing.carsPlaced;
			const Car& car = s_active->course.cars[c];
			UInt32 id = Place(s_active->carBases[c], car.at, car.rz);
			if (!id) Log("crush arena: %s car %u could not be placed", piece.name, standing.carsPlaced + 1);
			standing.cars[standing.carsPlaced++] = id;
			budget--;
			if (standing.carsPlaced == piece.carCount) Log("crush arena: %s cars placed", piece.name);
		}
	}

	//a run that ended, or a car pressed or gone, needs fresh cars before the next run
	static bool Spoilt(unsigned p)
	{
		const Piece& piece = s_active->course.pieces[p];
		const Standing& standing = s_pieces[p];
		if (standing.run.ended) return true;
		for (unsigned slot = 0; slot < standing.carsPlaced; slot++) {
			UInt32 id = standing.cars[slot];
			if (id && (!Owned(id, s_active->carBases[piece.firstCar + slot]) || CarCrush::IsCrushed(id))) return true;
		}
		return false;
	}

	static bool Staged(const Piece& piece, Vec at)
	{
		if (Flat(Sub(at, piece.start)) > kStageRange) return false;
		if (piece.kind == Kind::Pit) return Flat(Sub(at, piece.centre)) > piece.radius;
		return Along(piece, at, piece.start) < 0;
	}

	//the player's distance to the nearest part of a piece: its start or any of its cars
	static float Reach(const Piece& piece, Vec at)
	{
		float nearest = Flat(Sub(at, piece.start));
		for (unsigned c = 0; c < piece.carCount; c++) {
			float d = Flat(Sub(at, s_active->course.cars[piece.firstCar + c].at));
			if (d < nearest) nearest = d;
		}
		return nearest;
	}

	static void FormatTime(float seconds, char* out, size_t size)
	{
		int minutes = (int)(seconds / 60);
		snprintf(out, size, "%d:%04.1f", minutes, seconds - 60 * minutes);
	}

	static void Merge(Records::JumpNews& into, const Records::JumpNews& from)
	{
		for (unsigned i = 0; i < from.count && into.count < 4; i++) into.labels[into.count++] = from.labels[i];
	}

	static void Card(const char* eyebrow, const char* title, const char* body, const Records::JumpNews& news)
	{
		if (!news.count) {
			Showtime::ShowCard(eyebrow, title, body);
			Showtime::Play(Showtime::Cue::StuckIt);
			return;
		}
		char graded[128], heading[48];
		snprintf(graded, sizeof(graded), "%s%s%s", title, *body ? ", " : "", body);
		snprintf(heading, sizeof(heading), "%s", news.labels[0]);
		Showtime::ShowCard(heading, news.count > 1 ? "New records" : "New record", graded);
		Showtime::Play(Showtime::Cue::Record);
	}

	static const char* Reason(Why why)
	{
		switch (why) {
		case Why::Lane: return "Left the lane";
		case Why::Stall: return "Stalled";
		case Why::Time: return "Out of time";
		case Why::Left: return "Left the piece";
		case Why::Dismount: return "Off the ride";
		default: return "";
		}
	}

	static void Finish(const Piece& piece, const Result& r)
	{
		char time[16], title[64], body[96];
		FormatTime(r.seconds, time, sizeof(time));
		UInt32 key = StuntXPPolicy::Key(StuntXPPolicy::kPieceKey, StuntXPPolicy::NameHash(piece.name), 0x100 + (UInt32)piece.kind);
		Records::JumpNews news;
		switch (piece.kind) {
		case Kind::Line: {
			bool sweep = r.crushed == r.cars;
			if (sweep) {
				StuntXP::Feat(key, StuntXPPolicy::kCrushLine);
				news = Records::Stunt(Stat::CrushLine, r.seconds);
			}
			if (r.crushed) Merge(news, Records::Stunt(Stat::CarsCrushed, (float)r.crushed));
			if (sweep) {
				snprintf(title, sizeof(title), "%s", time);
				snprintf(body, sizeof(body), "All %u cars crushed", r.cars);
			}
			else {
				snprintf(title, sizeof(title), "%u of %u crushed", r.crushed, r.cars);
				snprintf(body, sizeof(body), "%s. No time unless you crush every car", time);
			}
			break;
		}
		case Kind::Pit: {
			unsigned score = r.crushed + r.bonus;
			if (score) news = Records::Stunt(Stat::CrushPit, (float)score);
			if (r.crushed) Merge(news, Records::Stunt(Stat::CarsCrushed, (float)r.crushed));
			snprintf(title, sizeof(title), "Score %u", score);
			snprintf(body, sizeof(body), r.why == Why::Left ? "%u crushed, %u landed on, left the pit" : "%u crushed, %u landed on",
				r.crushed, r.bonus);
			break;
		}
		case Kind::Tower:
			StuntXP::Feat(key, StuntXPPolicy::kCarTower);
			news = Records::Stunt(Stat::CarTower, r.seconds);
			snprintf(title, sizeof(title), "Top in %s", time);
			snprintf(body, sizeof(body), "%u cars high", (r.cars + 1) / 2);
			break;
		default: return;
		}
		Card(piece.name, title, body, news);
	}

	static void Present(const Piece& piece, const Result& r)
	{
		char line[64], detail[64], time[16];
		FormatTime(r.seconds, time, sizeof(time));
		switch (r.event) {
		case Event::Start:
			if (piece.kind == Kind::Line) {
				snprintf(line, sizeof(line), "%u cars", r.cars);
				Showtime::Banner(line, "Crush them all, keep to the lane", Showtime::Tone::Neutral, piece.name);
			}
			else if (piece.kind == Kind::Pit) {
				snprintf(line, sizeof(line), "%.0f seconds", piece.seconds);
				Showtime::Banner(line, "Crush what you can, land on what you can't", Showtime::Tone::Neutral, piece.name);
			}
			else Showtime::Banner("Climb to the top", "", Showtime::Tone::Neutral, piece.name);
			break;
		case Event::Refused:
			Showtime::Banner("Crushers only", "Bring a tank or a monster truck", Showtime::Tone::Bad, piece.name);
			break;
		case Event::Crushed:
			if (piece.kind == Kind::Tower) break;
			if (piece.kind == Kind::Pit) snprintf(line, sizeof(line), "Score %u", r.crushed + r.bonus);
			else snprintf(line, sizeof(line), "%u of %u crushed", r.crushed, r.cars);
			Showtime::Banner(line, time, Showtime::Tone::Good, piece.name);
			break;
		case Event::JumpOn:
			snprintf(line, sizeof(line), "Score %u", r.crushed + r.bonus);
			Showtime::Banner(line, "Landed on a car", Showtime::Tone::Good, piece.name);
			break;
		case Event::Finish:
			StuntXP::Open();
			Finish(piece, r);
			StuntXP::Close();
			break;
		case Event::Void:
			if (piece.kind == Kind::Line && r.crushed) {
				snprintf(detail, sizeof(detail), "%s, %u of %u crushed", Reason(r.why), r.crushed, r.cars);
				StuntXP::Open();
				Records::JumpNews news = Records::Stunt(Stat::CarsCrushed, (float)r.crushed);
				StuntXP::Close();
				if (news.count) Card(piece.name, "Run void", detail, news);
				else Showtime::Banner("Run void", detail, Showtime::Tone::Bad, piece.name);
			}
			else Showtime::Banner(piece.kind == Kind::Tower ? "Climb void" : "Run void", Reason(r.why), Showtime::Tone::Bad, piece.name);
			break;
		default: break;
		}
		Log("crush arena: %s %s %s crushed %u of %u bonus %u time %.2f speed %.1f", piece.name,
			r.event == Event::Start ? "start" : r.event == Event::Refused ? "refused" : r.event == Event::Crushed ? "crushed"
			: r.event == Event::JumpOn ? "jump on" : r.event == Event::Finish ? "finish" : "void",
			Reason(r.why), r.crushed, r.cars, r.bonus, r.seconds, s_speed);
	}

	void Reset()
	{
		for (Standing& standing : s_pieces) standing = Standing();
		s_active = nullptr;
		s_havePosition = false;
		s_speed = 0;
	}

	void Reload()
	{
		RemoveAll();
		Reset();
		s_loaded = false;
	}

	void Update(const Inputs& in, float dt)
	{
		if (!(dt > 0)) return;
		if (!s_loaded) Load();
		UInt32 world = in.world ? in.world->refID : 0;
		if (!s_active || s_active->world != world) {
			RemoveAll();
			Reset();
			for (const Loaded& entry : s_courses) if (entry.world == world) s_active = &entry;
			if (!s_active) return;
		}
		s_clock += dt;
		if (s_havePosition) {
			float speed = Flat(Sub(in.position, s_lastPosition)) / 70.0f / dt;
			if (std::isfinite(speed) && speed < 400) s_speed += (speed - s_speed) * (std::min)(1.0f, dt * 4);
		}
		s_lastPosition = in.position;
		s_havePosition = true;
		unsigned budget = kPlacePerFrame;
		for (unsigned p = 0; p < s_active->course.pieceCount; p++) {
			const Piece& piece = s_active->course.pieces[p];
			Standing& standing = s_pieces[p];
			float reach = Reach(piece, in.position);
			if (!standing.present) {
				if (reach > kShowRange) continue;
				standing.present = true;
				Sweep(p);
			}
			else if (reach > kHideRange && !standing.run.active) {
				Remove(p);
				continue;
			}
			if (!standing.sweptNear && reach <= kSweepRange) {
				standing.sweptNear = true;
				Sweep(p);
			}
			bool placed = standing.carsPlaced == piece.carCount;
			if (placed && !standing.run.active && (reach > kRefreshRange || Staged(piece, in.position)) && Spoilt(p)) {
				Log("crush arena: %s fresh cars, %u removed", piece.name, RemoveCars(p));
				placed = false;
			}
			if (!placed) {
				PlaceSome(p, budget);
				continue;
			}
			float flat[kMaxPieceCars] = {};
			for (unsigned slot = 0; slot < piece.carCount; slot++) flat[slot] = CarCrush::Flattened(standing.cars[slot]);
			Frame frame;
			frame.position = in.position;
			frame.riding = in.riding;
			frame.crusher = in.crusher;
			frame.airborne = in.airborne;
			frame.time = s_clock;
			frame.speed = s_speed;
			frame.flat = flat;
			Result results[kMaxPieceCars + 4];
			unsigned count = Step(s_active->course, p, standing.run, frame, results, kMaxPieceCars + 4);
			for (unsigned i = 0; i < count; i++) Present(piece, results[i]);
		}
	}
}
