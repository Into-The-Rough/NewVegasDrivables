#include "drivables/HorseExitLeanTrace.h"

#if DRIVABLES_BUILD_MODE == 0
#include "nvse/GameObjects.h"
#include "drivables/Log.h"
#include "drivables/RideApi.h"
#include "drivables/RideControls.h"
#include "drivables/VehicleProfiles.h"
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <initializer_list>

namespace Drivables::HorseExitLeanTrace {
	namespace {
		constexpr unsigned kRows = 4096;
		constexpr unsigned kPostMs = 800;
		constexpr unsigned kTimeoutMs = 15000;
		constexpr float kMissing = std::numeric_limits<float>::quiet_NaN();

		enum Stage {
			Request,
			Playing,
			OnFoot
		};

		constexpr const char* kStage[] = {"request", "clip", "released"};

		struct Point {
			float x, y, z;
		};

		struct Frame {
			unsigned frame, elapsed, passes, attempt;
			int sinceRelease;
			Stage stage;
			const char* clip;
			bool boost, bindingDown, third, valid;
			float degrees;
			Point pelvis, chest, left, right;
		};

		struct Trace {
			unsigned horse, start, release, first, count, dropped, attempt;
			std::uint64_t generation;
			Stage stage;
			const char* clip;
			std::uint8_t boostKey, boostPad;
			bool boost;
		};

		struct Range {
			unsigned count = 0;
			float min = kMissing, max = kMissing;

			void Add(float v)
			{
				min = count ? std::fmin(min, v) : v;
				max = count ? std::fmax(max, v) : v;
				++count;
			}
		};

		Frame s_rows[kRows];
		Trace s_trace{};
		unsigned s_serial;

		void ReadPoint(NiNode* root, NiFixedString& name, Point& point)
		{
			auto* bone = root->GetObjectByName(&name);
			if (!bone) return;
			const auto& pos = bone->m_transformWorld.translate;
			point = {pos.x, pos.y, pos.z};
		}

		void Measure(NiNode* root, Frame& row)
		{
			static NiFixedString pelvis = NiFixedString::Intern("Bip01 Pelvis");
			static NiFixedString chest = NiFixedString::Intern("Bip01 Spine2");
			static NiFixedString left = NiFixedString::Intern("Bip01 L Thigh");
			static NiFixedString right = NiFixedString::Intern("Bip01 R Thigh");
			ReadPoint(root, pelvis, row.pelvis);
			ReadPoint(root, chest, row.chest);
			ReadPoint(root, left, row.left);
			ReadPoint(root, right, row.right);
			float dx = row.right.x - row.left.x;
			float dy = row.right.y - row.left.y;
			float width = std::hypot(dx, dy);
			if (!std::isfinite(width) || width < 1.f || !std::isfinite(row.left.z) || !std::isfinite(row.right.z)) return;
			//vertical crossed with anatomical right points toward the rider's toes
			float forward = (dx * (row.chest.y - row.pelvis.y) - dy * (row.chest.x - row.pelvis.x)) / width;
			float up = row.chest.z - row.pelvis.z;
			if (!std::isfinite(forward) || !std::isfinite(up) || std::hypot(forward, up) < 1.f) return;
			row.degrees = std::atan2(forward, up) * 57.2957795f;
			row.valid = true;
		}

		void WriteName(FILE* file, const char* name)
		{
			std::fputc('"', file);
			for (const char* c = name; c && *c; ++c) {
				if (*c == '"') std::fputc('"', file);
				std::fputc(*c == '\n' || *c == '\r' ? ' ' : *c, file);
			}
			std::fputc('"', file);
		}

		void Finish(const char* reason)
		{
			if (!s_trace.horse) return;
			auto trace = s_trace;
			s_trace.horse = 0;
			auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::system_clock::now().time_since_epoch())
							 .count();
			char path[128];
			std::snprintf(path, sizeof(path), "drivables_horse_exit_lean_%lld_%u.csv", static_cast<long long>(stamp), ++s_serial);
			auto* file = std::fopen(path, "w");
			if (!file) {
				Log("horse exit lean: cannot open %s (%s, %u rows)", path, reason, trace.count);
				return;
			}
			std::fprintf(file, "#horse_exit_lean,1\n#horse,%08X\n#end,%s\n#request_boost,%u\n#dropped,%u\n",
				trace.horse, reason, unsigned(trace.boost), trace.dropped);
			std::fputs("#forward_deg,atan2(chest-pelvis along rendered forward axis; vertical rise) in degrees; positive is forward\n"
					   "frame,elapsed_ms,since_release_ms,stage,clip,clip_attempt,boost_held,third_person,valid,forward_deg,"
					   "pelvis_x,pelvis_y,pelvis_z,chest_x,chest_y,chest_z,left_hip_x,left_hip_y,left_hip_z,right_hip_x,right_hip_y,right_hip_z,passes,horse_boost_down\n",
				file);
			Range range[3];
			for (unsigned i = 0; i < trace.count; ++i) {
				const auto& r = s_rows[(trace.first + i) % kRows];
				std::fprintf(file, "%u,%u,%d,%s,", r.frame, r.elapsed, r.sinceRelease, kStage[r.stage]);
				WriteName(file, r.clip);
				std::fprintf(file, ",%u,%u,%u,%u,%.4f", r.attempt, unsigned(r.boost), unsigned(r.third), unsigned(r.valid), r.degrees);
				for (const Point* p : {&r.pelvis, &r.chest, &r.left, &r.right})
					std::fprintf(file, ",%.4f,%.4f,%.4f", p->x, p->y, p->z);
				std::fprintf(file, ",%u,%u\n", r.passes, unsigned(r.bindingDown));
				if (r.valid) range[r.stage].Add(r.degrees);
			}
			bool saved = !std::ferror(file);
			if (std::fclose(file)) saved = false;
			std::error_code ec;
			auto absolute = std::filesystem::absolute(path, ec);
			Log("horse exit lean: %s %s (%s, %u rows, %u dropped) clip %u valid %.1f..%.1f deg, on foot %u valid %.1f..%.1f deg",
				saved ? "saved" : "write failed", ec ? path : absolute.string().c_str(), reason, trace.count, trace.dropped,
				range[Playing].count, range[Playing].min, range[Playing].max, range[OnFoot].count, range[OnFoot].min, range[OnFoot].max);
		}
	}

	void Begin(unsigned horseID, bool boostHeld)
	{
		Finish("superseded");
		if (!horseID) return;
		s_trace = {};
		s_trace.horse = horseID;
		s_trace.boost = boostHeld;
		s_trace.boostKey = RideControls::KeyFor(RideControls::Action::Boost);
		s_trace.boostPad = RideControls::PadCode(RideControls::Action::Boost);
		s_trace.start = GetTickCount();
		s_trace.generation = VehicleProfiles::LifetimeGeneration();
	}

	void Clip(const char* actualStaticClipName)
	{
		if (!s_trace.horse || s_trace.stage == OnFoot || !actualStaticClipName || !*actualStaticClipName) return;
		s_trace.stage = Playing;
		s_trace.clip = actualStaticClipName;
		++s_trace.attempt;
	}

	void Released(unsigned horseID)
	{
		if (!s_trace.horse || s_trace.horse != horseID || s_trace.stage == OnFoot) return;
		s_trace.stage = OnFoot;
		s_trace.release = GetTickCount();
	}

	void Sample(PlayerCharacter* player, unsigned frame)
	{
		if (!s_trace.horse) return;
		if (s_trace.generation != VehicleProfiles::LifetimeGeneration()) {
			Finish("world reset");
			return;
		}
		auto vehicle = GetPlayerVehicle();
		if (vehicle && (s_trace.stage == OnFoot || vehicle != s_trace.horse)) {
			Finish("remounted");
			return;
		}
		unsigned now = GetTickCount();
		unsigned elapsed = now - s_trace.start;
		if (s_trace.stage != OnFoot && elapsed >= kTimeoutMs) {
			Finish("timeout");
			return;
		}
		unsigned next = (s_trace.first + s_trace.count) % kRows;
		auto& previous = s_rows[(next + kRows - 1) % kRows];
		bool repeat = s_trace.count && previous.frame == frame;
		if (!repeat && s_trace.count && previous.sinceRelease >= int(kPostMs)) {
			Finish("complete");
			return;
		}
		Frame row{};
		row.frame = frame;
		row.elapsed = elapsed;
		row.passes = repeat ? previous.passes + 1 : 1;
		row.attempt = s_trace.attempt;
		row.sinceRelease = s_trace.stage == OnFoot ? int(now - s_trace.release) : -1;
		row.stage = s_trace.stage;
		row.clip = s_trace.clip;
		row.boost = RideControls::Held(RideControls::Action::Boost);
		row.bindingDown = (s_trace.boostKey && RideControls::KeyHeldRaw(s_trace.boostKey))
			|| RideControls::PadHeld(RideControls::Pad(), s_trace.boostPad);
		row.degrees = kMissing;
		row.chest = row.pelvis = row.left = row.right = {kMissing, kMissing, kMissing};
		row.third = player && player->IsThirdPerson();
		if (row.third) {
			if (auto* root = player->GetRefNiNode()) Measure(root, row);
		}
		if (repeat) {
			previous = row;
		} else {
			s_rows[next] = row;
			if (s_trace.count < kRows) ++s_trace.count;
			else {
				s_trace.first = (s_trace.first + 1) % kRows;
				++s_trace.dropped;
			}
		}
	}

	void Cancel()
	{
		Finish("cancelled");
	}
}
#endif
