#include "HorseCoatCache.h"
#include "HorseCoatBuild.h"
#include "Log.h"
#include <Windows.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>

namespace Drivables::HorseCoatCache {
	using namespace HorseCoatBuildPolicy;
	using HorseCoatBuild::Bytes;
	using Clock = std::chrono::steady_clock;

	enum Kind : uint32_t {
		kDiffuseKind,
		kNormalKind
	};

	constexpr uint32_t kReportBatch = 8;

	struct Job {
		uint32_t kind = kDiffuseKind;
		State state;
		Status status = Status::Pending;
		bool reported = false;
		double loadMs = 0, buildMs = 0;
		uint32_t encoded = 0, blocks = 0, lastError = 0;
		size_t bytes = 0;
		const char* error = nullptr;
		char file[MAX_PATH] = {}, detail[MAX_PATH] = {};
	};

	struct Shared {
		std::mutex lock;
		std::condition_variable wake;
		std::map<uint32_t, Job> jobs;
		std::deque<uint32_t> queue;
	};

	struct Store {
		Bytes coats[kCoats], fullWet, normals[kCoats];
		HorseCoatBuild::Field fields[kFields];
	};

	//never destroyed, the worker is still parked on it when the process exits
	static Shared& s_shared = *new Shared;
	static bool s_started = false;
	static char s_data[MAX_PATH];

	static uint32_t Key(uint32_t kind, const State& s)
	{
		return kind << 20 | s.coat << 12 | s.dirt << 9 | s.extent << 6 | s.intensity << 3 | s.sweat;
	}

	static void Describe(const Job& job, char* out, size_t size)
	{
		const State& s = job.state;
		if (job.kind == kDiffuseKind) snprintf(out, size, "diffuse %s d%u w%u i%u s%u", kCoatNames[s.coat % kCoats], s.dirt, s.extent, s.intensity, s.sweat);
		else if (NormalCoat(s.coat) == kBrown) snprintf(out, size, "normal w%u i%u s%u", s.extent, s.intensity, s.sweat);
		else snprintf(out, size, "normal %s w%u i%u s%u", kCoatNames[s.coat % kCoats], s.extent, s.intensity, s.sweat);
	}

	static void Absolute(const char* relative, char* out, size_t size)
	{
		snprintf(out, size, "%s%s", s_data, relative);
	}

	static uint32_t ExpectedBytes(uint32_t kind)
	{
		return FileBytes(kind == kDiffuseKind ? kDxt1BlockBytes : kDxt5BlockBytes);
	}

	static bool Exists(const Job& job)
	{
		char path[MAX_PATH];
		WIN32_FILE_ATTRIBUTE_DATA info;
		Absolute(job.file, path, sizeof(path));
		return GetFileAttributesExA(path, GetFileExInfoStandard, &info) && !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			&& !info.nFileSizeHigh && info.nFileSizeLow == ExpectedBytes(job.kind);
	}

	static bool ReadAll(const char* relative, Bytes& out)
	{
		char path[MAX_PATH];
		Absolute(relative, path, sizeof(path));
		HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE) return false;
		LARGE_INTEGER size;
		DWORD read = 0;
		bool ok = GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < (1 << 26);
		if (ok) {
			out.resize(static_cast<size_t>(size.QuadPart));
			ok = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) && read == out.size();
		}
		CloseHandle(file);
		if (!ok) out = {};
		return ok;
	}

	static bool Write(Job& job, const Bytes& data)
	{
		char directory[MAX_PATH], target[MAX_PATH], temp[MAX_PATH];
		Absolute(kCacheDir, directory, sizeof(directory));
		Absolute(job.file, target, sizeof(target));
		snprintf(temp, sizeof(temp), "%s.tmp", target);
		CreateDirectoryA(directory, nullptr);
		HANDLE file = CreateFileA(temp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE) {
			job.lastError = GetLastError();
			return false;
		}
		DWORD written = 0;
		bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
		ok = CloseHandle(file) && ok;
		//readers only ever see the final name, so a half-written file is never loaded
		if (ok) ok = MoveFileExA(temp, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
		if (!ok) {
			job.lastError = GetLastError();
			DeleteFileA(temp);
		}
		return ok;
	}

	static bool Need(Bytes& slot, const char* relative, Job& job)
	{
		if (!slot.empty() || ReadAll(relative, slot)) return true;
		job.error = "input unreadable";
		strcpy_s(job.detail, relative);
		return false;
	}

	static bool Load(Store& store, Job& job, HorseCoatBuild::Inputs& inputs)
	{
		const State& s = job.state;
		char path[MAX_PATH];
		bool diffuse = job.kind == kDiffuseKind;
		if (diffuse) {
			CoatFile(s.coat, path, sizeof(path));
			if (!Need(store.coats[s.coat], path, job)) return false;
			inputs.clean = &store.coats[s.coat];
			if (s.coat == kBrown && s.extent) {
				if (!Need(store.fullWet, kFullWetFile, job)) return false;
				inputs.fullWet = &store.fullWet;
			}
		} else {
			CoatNormalFile(s.coat, path, sizeof(path));
			if (!Need(store.normals[s.coat], path, job)) return false;
			inputs.normal = &store.normals[s.coat];
		}
		uint32_t used = diffuse ? HorseCoatBuild::DiffuseFields(s) : HorseCoatBuild::NormalFields(s);
		for (uint32_t i = 0; i < kFields; ++i) {
			if (!(used & 1u << i)) continue;
			if (store.fields[i].levels.empty()) {
				Bytes data;
				FieldFile(i, path, sizeof(path));
				if (!Need(data, path, job)) return false;
				if (!HorseCoatBuild::LoadField(data.data(), data.size(), store.fields[i])) {
					job.error = "field layout";
					strcpy_s(job.detail, path);
					return false;
				}
			}
			inputs.fields[i] = &store.fields[i];
		}
		return true;
	}

	static void Build(Store& store, Job& job)
	{
		auto begin = Clock::now();
		HorseCoatBuild::Inputs inputs;
		HorseCoatBuild::Result result;
		job.status = Status::Failed;
		if (!Load(store, job, inputs)) return;
		auto loaded = Clock::now();
		job.loadMs = std::chrono::duration<double, std::milli>(loaded - begin).count();
		bool built = job.kind == kDiffuseKind ? HorseCoatBuild::BuildDiffuse(inputs, job.state, result)
											  : HorseCoatBuild::BuildNormal(inputs, job.state, result);
		job.buildMs = std::chrono::duration<double, std::milli>(Clock::now() - loaded).count();
		if (!built) {
			job.error = result.error;
			return;
		}
		job.encoded = result.encoded;
		job.blocks = result.blocks;
		job.bytes = result.dds.size();
		if (!Write(job, result.dds)) {
			job.error = "cache write";
			return;
		}
		job.status = Status::Ready;
	}

	static DWORD WINAPI Worker(void*)
	{
		Store store;
		for (;;) {
			Job job;
			uint32_t key;
			{
				std::unique_lock lock(s_shared.lock);
				s_shared.wake.wait(lock, [] { return !s_shared.queue.empty(); });
				key = s_shared.queue.front();
				s_shared.queue.pop_front();
				job = s_shared.jobs[key];
			}
			Build(store, job);
			bool idle;
			{
				std::lock_guard lock(s_shared.lock);
				s_shared.jobs[key] = job;
				idle = s_shared.queue.empty();
			}
			//inputs and mip pyramids reach about 65 MB of a 32-bit address space
			if (idle) store = Store{};
		}
	}

	static void Report()
	{
		Job done[kReportBatch];
		uint32_t count = 0;
		{
			std::lock_guard lock(s_shared.lock);
			for (auto& entry : s_shared.jobs)
				if (entry.second.status != Status::Pending && !entry.second.reported && count < kReportBatch) {
					entry.second.reported = true;
					done[count++] = entry.second;
				}
		}
		for (uint32_t i = 0; i < count; ++i) {
			const Job& job = done[i];
			char name[64];
			Describe(job, name, sizeof(name));
			if (job.status == Status::Ready)
				Log("horse coat cache: built %s in %.0f ms (inputs %.0f ms), %u/%u blocks re-encoded, %u bytes, cache %s",
					name, job.buildMs, job.loadMs, job.encoded, job.blocks, static_cast<uint32_t>(job.bytes), job.file);
			else
				Log("horse coat cache: build failed %s: %s %s error=%u, cache %s",
					name, job.error ? job.error : "unknown", job.detail, job.lastError, job.file);
		}
	}

	static Status Request(uint32_t kind, const State& state, char* path, size_t size)
	{
		Report();
		Job job;
		job.kind = kind;
		job.state = state;
		if (kind == kDiffuseKind) DiffuseFile(state, job.file, sizeof(job.file));
		else NormalFile(state, job.file, sizeof(job.file));
		uint32_t key = Key(kind, state);
		{
			std::lock_guard lock(s_shared.lock);
			auto found = s_shared.jobs.find(key);
			if (found != s_shared.jobs.end()) {
				if (found->second.status == Status::Ready) strcpy_s(path, size, job.file);
				return found->second.status;
			}
		}
		char name[64];
		Describe(job, name, sizeof(name));
		bool cached = Exists(job);
		if (!cached && !s_started) {
			HANDLE thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
			if (thread) {
				SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
				CloseHandle(thread);
				s_started = true;
			} else {
				job.error = "worker thread";
				job.lastError = GetLastError();
			}
		}
		job.status = cached ? Status::Ready : s_started ? Status::Pending
														: Status::Failed;
		job.reported = cached;
		{
			std::lock_guard lock(s_shared.lock);
			s_shared.jobs.emplace(key, job);
			if (job.status == Status::Pending) s_shared.queue.push_back(key);
		}
		if (job.status == Status::Pending) s_shared.wake.notify_one();
		if (cached) {
			Log("horse coat cache: reused %s, cache %s", name, job.file);
			strcpy_s(path, size, job.file);
		} else if (job.status == Status::Pending) Log("horse coat cache: queued %s", name);
		return job.status;
	}

	void Configure()
	{
		if (!s_data[0]) {
			GetModuleFileNameA(nullptr, s_data, sizeof(s_data));
			if (char* slash = strrchr(s_data, '\\')) slash[1] = '\0';
			strcat_s(s_data, "Data\\");
		}
		Log("horse coat textures: built at runtime, recipe r%u, cache %s%s", kRecipeVersion, s_data, kCacheDir);
	}

	Status Diffuse(const State& state, char* path, size_t size) { return Request(kDiffuseKind, state, path, size); }

	Status Normal(const State& state, char* path, size_t size)
	{
		State shared = state;
		shared.coat = NormalCoat(state.coat);
		shared.dirt = 0;
		return Request(kNormalKind, shared, path, size);
	}
}
