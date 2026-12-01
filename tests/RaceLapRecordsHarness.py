"""Lap records keyed by course stem and ride kind, saved per save with malformed records refused, and the lap banners they drive: final lap only in races of two laps or more, best lap of the race, record set and lap record."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
flat = lambda path: re.sub(r'\s+', '', (ROOT / path).read_text())

records = (ROOT / 'drivables/RaceLapRecords.cpp').read_text()
records = records[records.index('namespace Drivables::RaceLapRecords'):]
show = (ROOT / 'drivables/RacePresentation.cpp').read_text()
statics = re.search(r'\tstatic unsigned s_countShown.*?static char s_course\[128\] = \{\};\n', show, re.S).group()
laps = show[show.index('\tvoid Go(const char* course, unsigned ride)'):show.rindex('}')]

stubs = r'''
#include <cassert>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using UInt32 = unsigned;
using UInt8 = unsigned char;
constexpr int _TRUNCATE = -1;
template<size_t N> void strncpy_s(char (&d)[N], const char* s, int) { std::snprintf(d, N, "%s", s); }
template<size_t N> void strcpy_s(char (&d)[N], const char* s) { std::snprintf(d, N, "%s", s); }
void Log(const char*, ...) {}
struct NVSESerializationInterface {
	std::vector<unsigned char> data;
	size_t offset = 0;
	UInt32 type = 0, version = 0;
	bool opened = false;
	bool OpenRecord(UInt32 t, UInt32 v) { type = t; version = v; opened = true; return true; }
	void WriteRecord32(UInt32 n) { WriteRecordData(&n, 4); }
	void WriteRecordData(const void* p, UInt32 n) { auto b = (const unsigned char*)p; data.insert(data.end(), b, b + n); }
	UInt32 ReadRecordData(void* p, UInt32 n) { if (offset + n > data.size()) return 0; memcpy(p, &data[offset], n); offset += n; return n; }
	UInt32 ReadRecord32() { UInt32 n = 0; ReadRecordData(&n, 4); return n; }
};
#include "drivables/RaceLapRecords.h"
namespace Drivables::Showtime {
	enum class Cue : UInt8 { Record, Other };
	enum class Tone : UInt8 { Neutral, Good, Bad };
	struct Shown { std::string line, detail, note; Tone tone = Tone::Neutral; };
	std::vector<Shown> banners;
	unsigned records = 0;
	void Banner(const char* line, const char* detail, Tone tone, const char* note) { banners.push_back({line, detail, note, tone}); }
	void Play(Cue cue) { if (cue == Cue::Record) ++records; }
	void Countdown(unsigned, bool) {}
}
namespace Drivables::RaceAudio { unsigned finalLaps = 0; void FinalLap() { ++finalLaps; } }
namespace RaceAnnouncerCore { enum class Moment { Kick, Fence, Dynamite, Record }; }
namespace RaceAnnouncer { void Moment(RaceAnnouncerCore::Moment, unsigned) {} void Reset() {} void ReloadSettings(const char*) {} }
'''

tests = r'''
using namespace Drivables;
using Showtime::Tone;
constexpr unsigned Cars = 1, Bicycles = 2, Horses = 3;
const char* kOval = "Data\\config\\drivables\\races\\mojave_oval.txt";
static void fresh() { Showtime::banners.clear(); Showtime::records = 0; RaceAudio::finalLaps = 0; }
static const Showtime::Shown& last() { assert(!Showtime::banners.empty()); return Showtime::banners.back(); }
static std::string best() { char out[48]; RacePresentation::BestLap(out, sizeof out); return out; }
static std::string lap(float s) { char out[16]; RaceLapRecords::FormatLap(out, sizeof out, s); return out; }
static void reload(NVSESerializationInterface& ser, UInt32 version, UInt32 length) { ser.offset = 0; RaceLapRecords::Clear(); RaceLapRecords::Load(&ser, version, length); }

int main()
{
	assert(lap(83.44f) == "1:23.4" && lap(59.96f) == "1:00.0" && lap(5) == "0:05.0" && lap(600.04f) == "10:00.0");

	assert(RaceLapRecords::Submit(kOval, Cars, 80));
	assert(RaceLapRecords::Best("mojave_oval", Cars) == 80 && RaceLapRecords::Best("MOJAVE_OVAL.TXT", Cars) == 80);
	assert(RaceLapRecords::Best("races/mojave_oval.txt", Cars) == 80);
	assert(RaceLapRecords::Best(kOval, Horses) == 0 && RaceLapRecords::Best(kOval, Bicycles) == 0);
	assert(RaceLapRecords::Best("nuka_cola_speedway", Cars) == 0);
	assert(!RaceLapRecords::Submit(kOval, Cars, 81) && !RaceLapRecords::Submit(kOval, Cars, 80));
	assert(!RaceLapRecords::Submit(kOval, Cars, NAN) && !RaceLapRecords::Submit(kOval, Cars, 0) && !RaceLapRecords::Submit(kOval, Cars, -3));
	assert(!RaceLapRecords::Submit(kOval, 0, 50) && !RaceLapRecords::Submit("", Cars, 50) && !RaceLapRecords::Submit(nullptr, Cars, 50));
	assert(RaceLapRecords::Submit(kOval, Cars, 79.5f) && RaceLapRecords::Best(kOval, Cars) == 79.5f);
	assert(RaceLapRecords::Submit(kOval, Horses, 95) && RaceLapRecords::Best(kOval, Cars) == 79.5f);
	assert(std::string(RaceLapRecords::Label(kOval, Horses)) == "LAP RECORD 1:35.0" && !*RaceLapRecords::Label(kOval, Bicycles));
	puts("PASS lap records keyed by course stem without case and by ride kind, only faster valid laps stored");

	NVSESerializationInterface ser;
	RaceLapRecords::Save(&ser);
	assert(ser.opened && ser.type == RaceLapRecords::kRecordType && ser.version == 1);
	UInt32 length = (UInt32)ser.data.size();
	reload(ser, 1, length);
	assert(RaceLapRecords::Best(kOval, Cars) == 79.5f && RaceLapRecords::Best(kOval, Horses) == 95);
	reload(ser, 1, length - 1);
	assert(RaceLapRecords::Best(kOval, Cars) == 0);
	reload(ser, 1, length + 4);
	assert(RaceLapRecords::Best(kOval, Cars) == 0);
	reload(ser, 2, length);
	assert(RaceLapRecords::Best(kOval, Cars) == 0);
	reload(ser, 1, 3);
	assert(RaceLapRecords::Best(kOval, Cars) == 0);
	NVSESerializationInterface huge;
	huge.WriteRecord32(RaceLapRecords::kMaxRecords + 1);
	huge.data.resize(4 + (RaceLapRecords::kMaxRecords + 1) * (RaceLapRecords::kKeyLength + 8));
	reload(huge, 1, (UInt32)huge.data.size());
	assert(RaceLapRecords::Best(kOval, Cars) == 0);
	NVSESerializationInterface bad = ser;
	float nan = NAN;
	memcpy(&bad.data[4 + RaceLapRecords::kKeyLength + 4], &nan, 4);
	reload(bad, 1, length);
	assert(RaceLapRecords::Best(kOval, Cars) == 0 && RaceLapRecords::Best(kOval, Horses) == 95);
	NVSESerializationInterface empty;
	RaceLapRecords::Clear();
	RaceLapRecords::Save(&empty);
	assert(!empty.opened && empty.data.empty());
	puts("PASS lap records survive a save, malformed length, count, version and values are refused, nothing is written without records");

	RaceLapRecords::Clear();
	fresh();
	RacePresentation::Go(kOval, Cars);
	RacePresentation::Laps(1, 3, 80, false);
	assert(last().line == "LAP 1   1:20.0" && last().detail.empty() && last().note == "RECORD SET" && last().tone == Tone::Neutral);
	RacePresentation::Laps(2, 3, 158, false);
	assert(last().line == "FINAL LAP" && last().detail == "LAP 2   1:18.0   -2.0 s" && last().note == "BEST LAP" && last().tone == Tone::Good);
	assert(RaceAudio::finalLaps == 1 && !Showtime::records);
	size_t shown = Showtime::banners.size();
	RacePresentation::Laps(3, 3, 240, true);
	assert(Showtime::banners.size() == shown && RaceAudio::finalLaps == 1 && !Showtime::records);
	assert(best() == "BEST LAP 1:18.0 (LAP 2)  RECORD SET" && RaceLapRecords::Best(kOval, Cars) == 78);
	puts("PASS first race on a course: record set quietly, final lap headline with lap and gap, crowd lift once, best lap on the board");

	fresh();
	RacePresentation::Go(kOval, Cars);
	RacePresentation::Laps(1, 2, 77, false);
	assert(last().line == "FINAL LAP" && last().detail == "LAP 1   1:17.0" && last().note == "LAP RECORD, WAS 1:18.0" && last().tone == Tone::Good);
	assert(Showtime::records == 1 && RaceAudio::finalLaps == 1);
	RacePresentation::Laps(2, 2, 153.5f, true);
	assert(last().line == "LAP RECORD   1:16.5" && last().detail == "Old record 1:17.0" && last().note == "LAP 2" && last().tone == Tone::Good);
	assert(Showtime::records == 2 && best() == "BEST LAP 1:16.5 (LAP 2)  LAP RECORD");
	puts("PASS beating a stored record: record cue and old time, on the final lap note and on the finishing lap banner");

	fresh();
	RacePresentation::Go(kOval, Cars);
	RacePresentation::Laps(1, 5, 90, false);
	assert(last().line == "LAP 1   1:30.0" && last().note.empty() && last().tone == Tone::Neutral);
	RacePresentation::Laps(2, 5, 175, false);
	assert(last().line == "LAP 2   1:25.0" && last().detail == "-5.0 s" && last().note == "BEST LAP");
	RacePresentation::Laps(3, 5, 250, false);
	assert(last().line == "LAP RECORD   1:15.0" && last().detail == "Old record 1:16.5" && Showtime::records == 1);
	RacePresentation::Laps(4, 5, 340, false);
	assert(last().line == "FINAL LAP" && last().detail == "LAP 4   1:30.0   +15.0 s" && last().note.empty() && last().tone == Tone::Bad);
	assert(RaceAudio::finalLaps == 1 && best() == "BEST LAP 1:15.0 (LAP 3)  LAP RECORD");
	puts("PASS mid race lap record banner, best lap of the race only from lap 2, final lap at the last lap start");

	fresh();
	RacePresentation::Go(kOval, Cars);
	RacePresentation::Laps(1, 3, 100, false);
	assert(last().note.empty() && best() == "BEST LAP 1:40.0 (LAP 1)");
	fresh();
	RacePresentation::Go(kOval, Cars);
	RacePresentation::Laps(1, 1, 74, true);
	assert(RaceAudio::finalLaps == 0 && Showtime::records == 1 && last().line == "LAP RECORD   1:14.0");
	fresh();
	RacePresentation::Go(kOval, Cars);
	RacePresentation::Laps(1, 1, 90, true);
	assert(Showtime::banners.empty() && RaceAudio::finalLaps == 0);
	puts("PASS a one-lap race has no final lap banner or crowd lift, a slower race marks nothing");

	fresh();
	RacePresentation::Go(kOval, Horses);
	RacePresentation::Laps(1, 2, 120, false);
	assert(last().note == "RECORD SET" && !Showtime::records && RaceLapRecords::Best(kOval, Cars) == 74);
	fresh();
	RacePresentation::Go(kOval, 0);
	RacePresentation::Laps(1, 3, 10, false);
	assert(last().note.empty() && !Showtime::records && best() == "BEST LAP 0:10.0 (LAP 1)");
	puts("PASS a horse lap never competes with a car lap, a ride with no kind keeps no record");
}
'''

racing = flat('drivables/Racing.cpp')
assert 'RacePresentation::Go(s_courseIndex<kCourseCount?kCourses[s_courseIndex].route:"",VehicleForBase(s_racers[0].base));' in racing
assert 'RacePresentation::BestLap(board.bestLap,sizeofboard.bestLap);' in racing
assert 'if(!i)RacePresentation::Laps(r.progress.laps,s_laps,s_time,r.progress.finished);' in racing
menu = flat('drivables/ConfigMenu.cpp')
assert 'RaceLapRecords::Label(course.route,s_raceKind)' in menu
assert 'if(row.player)TextFit(draw,c,kLarge,560,y+30,15,300,Hud(0.5f),s_raceResults.bestLap);' in menu
main = flat('Drivables.cpp')
assert main.count('RaceLapRecords::Save(ser);') == 1 and main.count('RaceLapRecords::Clear();') == 2
assert 'elseif(type==RaceLapRecords::kRecordType)RaceLapRecords::Load(ser,version,length);' in main
assert 'charbestLap[48]={};' in flat('dynamics/RaceFinish.h')
assert '<ClCompileInclude="drivables\\RaceLapRecords.cpp"/>' in flat('DrivablesNVSE.vcxproj')

with TemporaryDirectory(prefix='race-lap-records-') as temp:
    cpp, exe = Path(temp) / 'harness.cpp', Path(temp) / 'harness'
    cpp.write_text(stubs + records + '\nnamespace Drivables::RacePresentation {\n' + statics + laps + '}\n' + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-Wno-multichar', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
