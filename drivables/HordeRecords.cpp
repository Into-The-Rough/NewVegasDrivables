#include "HordeRecords.h"
#include "Log.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <limits>

namespace Drivables::HordeRecords
{
	static Board s_board;
	static bool s_loaded = false, s_writable = true;

	static bool Path(char* path)
	{
		DWORD length = GetModuleFileNameA(nullptr, path, MAX_PATH);
		if (!length || length >= MAX_PATH) return false;
		char* slash = strrchr(path, '\\');
		if (!slash) return false;
		*slash = 0;
		constexpr const char* suffix = "\\Data\\config\\DrivablesHorde.ini";
		return strlen(path) + strlen(suffix) + 5 < MAX_PATH && strcat_s(path, MAX_PATH, suffix) == 0;
	}

	static bool Valid(const Run& run)
	{
		return run.kills <= kMaxKills && run.milliseconds <= kDurationMs && run.wave >= 1 && run.wave <= 7
			&& ((run.result >= Result::Survived && run.result <= Result::Retired) || run.result == Result::Abandoned)
			&& (run.result != Result::Survived || run.milliseconds == kDurationMs);
	}

	static bool Better(const Run& a, const Run& b)
	{
		if (a.kills != b.kills) return a.kills > b.kills;
		if ((a.result == Result::Survived) != (b.result == Result::Survived)) return a.result == Result::Survived;
		return a.milliseconds > b.milliseconds;
	}

	static bool ReadRun(FILE* file, Run& run)
	{
		unsigned result = 0;
		if (fscanf_s(file, "%u %u %u %u", &run.kills, &run.milliseconds, &run.wave, &result) != 4) return false;
		run.result = static_cast<Result>(result);
		return Valid(run);
	}

	static bool Read(FILE* file, Board& board)
	{
		unsigned version = 0;
		unsigned long long total = 0;
		if (fscanf_s(file, "[Horde]\nVersion=%u\nRuns=%u\nWins=%u\nTotalKills=%llu\nBestTimeMs=%u\nTopCount=%u\nLast=",
			&version, &board.runs, &board.wins, &total, &board.bestTime, &board.count) != 6
			|| version != 1 || !board.runs || board.wins > board.runs || board.bestTime > kDurationMs
			|| !board.count || board.count > kTopCount || board.count > board.runs || !ReadRun(file, board.last)) return false;
		board.totalKills = total;
		for (unsigned i = 0; i < board.count; ++i) {
			unsigned index = kTopCount;
			if (fscanf_s(file, "\nRun%u=", &index) != 1 || index != i || !ReadRun(file, board.top[i])) return false;
			if (i && Better(board.top[i], board.top[i - 1])) return false;
			if (board.top[i].kills > board.totalKills || board.top[i].milliseconds > board.bestTime) return false;
		}
		return board.last.kills <= board.totalKills && board.last.milliseconds <= board.bestTime;
	}

	const Board& Current()
	{
		if (s_loaded) return s_board;
		s_loaded = true;
		char path[MAX_PATH] = {};
		FILE* file = nullptr;
		if (!Path(path)) s_writable = false;
		else if (fopen_s(&file, path, "r")) s_writable = errno == ENOENT;
		else {
			Board loaded;
			s_writable = Read(file, loaded);
			fclose(file);
			if (s_writable) s_board = loaded;
		}
		if (!s_writable) Log("horde records: could not read records; existing file will not be overwritten");
		return s_board;
	}

	static bool Save()
	{
		char path[MAX_PATH] = {}, temporary[MAX_PATH] = {};
		if (!s_writable || !Path(path) || strcpy_s(temporary, path) || strcat_s(temporary, ".tmp")) return false;
		FILE* file = nullptr;
		if (fopen_s(&file, temporary, "w")) return false;
		bool written = fprintf(file, "[Horde]\nVersion=1\nRuns=%u\nWins=%u\nTotalKills=%llu\nBestTimeMs=%u\nTopCount=%u\nLast=%u %u %u %u\n",
			s_board.runs, s_board.wins, (unsigned long long)s_board.totalKills, s_board.bestTime, s_board.count,
			s_board.last.kills, s_board.last.milliseconds, s_board.last.wave, (unsigned)s_board.last.result) >= 0;
		for (unsigned i = 0; i < s_board.count && written; ++i) {
			const Run& run = s_board.top[i];
			written = fprintf(file, "Run%u=%u %u %u %u\n", i, run.kills, run.milliseconds, run.wave, (unsigned)run.result) >= 0;
		}
		if (fclose(file)) written = false;
		if (written && MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
		DeleteFileA(temporary);
		return false;
	}

	bool Record(const Run& run)
	{
		if (!Valid(run)) return false;
		Current();
		if (s_board.runs != (std::numeric_limits<unsigned>::max)()) ++s_board.runs;
		if (run.result == Result::Survived && s_board.wins != (std::numeric_limits<unsigned>::max)()) ++s_board.wins;
		auto maxKills = (std::numeric_limits<std::uint64_t>::max)();
		s_board.totalKills = maxKills - s_board.totalKills < run.kills ? maxKills : s_board.totalKills + run.kills;
		if (run.milliseconds > s_board.bestTime) s_board.bestTime = run.milliseconds;
		s_board.last = run;
		unsigned at = 0;
		while (at < s_board.count && !Better(run, s_board.top[at])) ++at;
		if (at < kTopCount) {
			if (s_board.count < kTopCount) ++s_board.count;
			for (unsigned i = s_board.count - 1; i > at; --i) s_board.top[i] = s_board.top[i - 1];
			s_board.top[at] = run;
		}
		bool saved = Save();
		Log("horde records: result %u kills %u time %u wave %u runs %u wins %u saved %u",
			(unsigned)run.result, run.kills, run.milliseconds, run.wave, s_board.runs, s_board.wins, saved);
		return saved;
	}
}
