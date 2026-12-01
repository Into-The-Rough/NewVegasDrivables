#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "StuntCourse.h"
#include "CourseMarker.h"
#include "Config.h"
#include "Racing.h"
#include "Records.h"
#include "Showtime.h"
#include "StuntXP.h"
#include "Log.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace Drivables
{
	extern Config s_cfgGlobal;
}

namespace Drivables::StuntCourse
{
	using namespace StuntGates;

	struct Loaded
	{
		Course course;
		UInt32 world = 0;
	};

	static std::vector<Loaded> s_courses;
	static bool s_loaded = false;
	static const Loaded* s_active = nullptr;
	static State s_state;
	static float s_clock = 0, s_speed = 0;
	static Vec s_lastPosition;
	static bool s_havePosition = false;
	//passes this ride, and the last pass of a piece for chaining the same piece
	static unsigned s_ridePasses = 0, s_chain = 0;
	static int s_chainPiece = -1;
	static float s_chainTime = 0;
	constexpr float kChainSeconds = 5;

	static void Load()
	{
		s_loaded = true;
		s_courses.clear();
		WIN32_FIND_DATAA found;
		HANDLE search = FindFirstFileA("Data\\config\\drivables\\stunts\\*.txt", &found);
		if (search == INVALID_HANDLE_VALUE) return;
		do {
			std::string path = std::string("Data\\config\\drivables\\stunts\\") + found.cFileName;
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
				Log("stunt course: %s rejected, %s", found.cFileName, error);
				continue;
			}
			entry.world = Racing::ResolveForm(entry.course.plugin, entry.course.world);
			if (!entry.world) {
				Log("stunt course: %s skipped, %s is not loaded", found.cFileName, entry.course.plugin);
				continue;
			}
			Log("stunt course: %s world %08X, %u pieces, %u gates", found.cFileName, entry.world,
				entry.course.pieceCount, entry.course.gateCount);
			s_courses.push_back(entry);
		} while (FindNextFileA(search, &found));
		FindClose(search);
	}

	void Reload()
	{
		CourseMarker::Hide();
		s_loaded = false;
		s_active = nullptr;
	}

	static void SpeedText(const Inputs& in, char* out, size_t size)
	{
		if (in.aircraft) snprintf(out, size, "at %.0f knots", s_speed * 1.94384f);
		else if (in.imperial) snprintf(out, size, "at %.0f mph", s_speed * 2.23694f);
		else snprintf(out, size, "at %.0f km/h", s_speed * 3.6f);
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

	static Records::JumpNews Counted()
	{
		return Records::Stunt(RecordsPolicy::Stat::SetPieces, (float)++s_ridePasses);
	}

	static void FormatTime(float seconds, char* out, size_t size)
	{
		int minutes = (int)(seconds / 60);
		snprintf(out, size, "%d:%04.1f", minutes, seconds - 60 * minutes);
	}

	//a single pass through a set piece, by how hard the piece is to thread
	static float PassXP(Kind kind)
	{
		switch (kind) {
		case Kind::KnifeEdge: case Kind::Through: return 20;
		case Kind::Ring: return 15;
		default: return 10;
		}
	}

	static void Present(const Inputs& in, const Result& r)
	{
		const Piece& piece = s_active->course.pieces[r.piece];
		StuntXP::Open();
		UInt32 pieceKey = StuntXPPolicy::Key(StuntXPPolicy::kPieceKey, StuntXPPolicy::NameHash(piece.name), (UInt32)piece.kind);
		if (r.event == Event::CourseFinish) StuntXP::Feat(pieceKey, piece.kind == Kind::Pylons ? StuntXPPolicy::kPylonLap : StuntXPPolicy::kHoopCourse);
		else if (r.event == Event::Pass) StuntXP::Feat(pieceKey, PassXP(piece.kind));
		bool pylons = piece.kind == Kind::Pylons;
		char time[16], line[64], detail[48], body[128];
		FormatTime(r.seconds, time, sizeof(time));
		switch (r.event) {
		case Event::CourseStart:
			snprintf(line, sizeof(line), pylons ? "Lap started" : "Hoop 1 of %u", r.total);
			Showtime::Banner(line, pylons ? "Round every pylon on the outside" : "", Showtime::Tone::Neutral, piece.name);
			break;
		case Event::CourseStep:
			snprintf(line, sizeof(line), pylons ? "Pylon %u of %u" : "Hoop %u of %u", r.step, r.total);
			Showtime::Banner(line, time, Showtime::Tone::Neutral, piece.name);
			break;
		case Event::CourseVoid:
			if (r.cutPylon) snprintf(detail, sizeof(detail), "Cut inside pylon %u", r.cutPylon);
			else snprintf(detail, sizeof(detail), "Took too long");
			Showtime::Banner(pylons ? "Lap void" : "Course abandoned", detail, Showtime::Tone::Bad, piece.name);
			break;
		case Event::CourseFinish: {
			Records::JumpNews news = Records::Stunt(pylons ? RecordsPolicy::Stat::PylonLap : RecordsPolicy::Stat::HoopCourse, r.seconds);
			Merge(news, Counted());
			snprintf(line, sizeof(line), pylons ? "Lap %s" : "%s", time);
			snprintf(body, sizeof(body), pylons ? "%u pylons" : "%u hoops", r.total);
			Card(piece.name, line, body, news);
			break;
		}
		case Event::Pass: {
			bool chained = s_chainPiece == (int)r.piece && s_clock - s_chainTime < kChainSeconds;
			s_chain = chained ? s_chain + 1 : 1;
			s_chainPiece = r.piece;
			s_chainTime = s_clock;
			if (s_chain > 1) snprintf(line, sizeof(line), "%s x%u", piece.name, s_chain);
			else snprintf(line, sizeof(line), "%s", piece.name);
			SpeedText(in, body, sizeof(body));
			Card("Stunt", line, body, Counted());
			break;
		}
		case Event::Trucks: {
			Records::JumpNews news = Records::Stunt(RecordsPolicy::Stat::TrucksCleared, (float)r.step);
			Merge(news, Counted());
			snprintf(line, sizeof(line), r.step == 1 ? "Cleared %u truck" : "Cleared %u trucks", r.step);
			Card(piece.name, line, "", news);
			break;
		}
		default: break;
		}
		Log("stunt course: %s %s step %u of %u time %.2f cut %u speed %.1f passes %u", piece.name,
			r.event == Event::CourseStart ? "start" : r.event == Event::CourseStep ? "step"
			: r.event == Event::CourseFinish ? "finish" : r.event == Event::CourseVoid ? "void"
			: r.event == Event::Trucks ? "trucks" : "pass", r.step, r.total, r.seconds, r.cutPylon, s_speed, s_ridePasses);
		StuntXP::Close();
	}

	static void Mark(const Inputs& in)
	{
		unsigned piece = 0, step = 0;
		Vec aim;
		if (!s_cfgGlobal.courseMarker || !NextAim(s_active->course, s_state, in.position, piece, step, aim)) {
			CourseMarker::Hide();
			return;
		}
		char label[32];
		float metres = Length(Sub(aim, in.position)) / 70.0f;
		snprintf(label, sizeof(label), "%s %u  %.0fm",
			s_active->course.pieces[piece].kind == Kind::Pylons ? "Pylon" : "Hoop", step, metres);
		CourseMarker::Show(NiVector3(aim.x, aim.y, aim.z), label);
	}

	static void Stand()
	{
		CourseMarker::Hide();
		s_active = nullptr;
		Reset(s_state);
		s_havePosition = false;
		s_speed = 0;
		s_ridePasses = s_chain = 0;
		s_chainPiece = -1;
	}

	void Update(const Inputs& in, float dt)
	{
		if (!in.riding || !in.world || !(dt > 0)) {
			if (!in.riding) Stand();
			return;
		}
		if (!s_loaded) Load();
		UInt32 world = in.world->refID;
		if (!s_active || s_active->world != world) {
			Stand();
			for (const Loaded& entry : s_courses) if (entry.world == world) s_active = &entry;
			if (!s_active) return;
		}
		s_clock += dt;
		if (s_havePosition) {
			Vec step = Sub(in.position, s_lastPosition);
			float speed = Length(step) / 70.0f / dt;
			if (std::isfinite(speed) && speed < 400) s_speed += (speed - s_speed) * (std::min)(1.0f, dt * 4);
		}
		s_lastPosition = in.position;
		s_havePosition = true;
		Frame frame;
		frame.position = in.position;
		frame.up = in.up;
		frame.aircraft = in.aircraft;
		frame.airborne = in.airborne;
		frame.time = s_clock;
		Result results[8];
		unsigned count = Advance(s_active->course, s_state, frame, results, 8);
		for (unsigned i = 0; i < count; i++) Present(in, results[i]);
		Mark(in);
	}
}
