#pragma once

#include <cmath>
#include <cstdint>

//mojave thermal updraft field: named landmark columns over ridges, basins and helios one
//plus a dense deterministic desert grid and daytime ridge lift that peak in midday heat
namespace ThermalField {
	struct Landmark {
		float x, y;
		float radius; //game units
		float strength; //peak core updraft, m/s
		const char* label;
	};

	struct Sample {
		float liftMS = 0; //net vertical airmass speed, m/s (positive = updraft, negative = sink ring)
		float coreShare = 0; //0..1 strength inside active lift core
		float turbulence = 0; //0..1 gentle gust intensity near thermal edge
		float nearestDist = 1e9f; //game units to nearest thermal core
		float nearestDirX = 0, nearestDirY = 0; //unit vector toward nearest thermal core
		const char* nearestLabel = nullptr;
	};

	constexpr float kGridSpacing = 7500.0f; //~107 m between desert thermal cells so pilots can link columns
	constexpr float kFloorFadeStart = 35.0f;
	constexpr float kFloorFadeFull = 140.0f;
	constexpr float kCloudbaseStart = 18000.0f;
	constexpr float kCloudbaseCap = 25000.0f;

	inline const Landmark* Landmarks(unsigned& count)
	{
		static const Landmark kSites[] = {
			{-10500.0f, -14000.0f, 3400.0f, 5.4f, "BLACK MTN"},
			{-54000.0f, 36000.0f, 3200.0f, 5.0f, "RED ROCK"},
			{91000.0f, -17000.0f, 3200.0f, 5.2f, "HOOVER GORGE"},
			{40500.0f, -35500.0f, 3800.0f, 6.8f, "HELIOS ONE"},
			{-47500.0f, -49500.0f, 3200.0f, 4.6f, "GOODSPRINGS"},
			{-18500.0f, -24500.0f, 3000.0f, 4.8f, "QUARRY RIDGE"},
			{-66000.0f, 72000.0f, 3400.0f, 5.0f, "CHARLESTON"},
			{-74000.0f, -108000.0f, 3000.0f, 4.6f, "MOJAVE RIDGE"},
			{38000.0f, -68000.0f, 3000.0f, 4.6f, "NOVAC BASIN"},
			{43000.0f, -96000.0f, 3000.0f, 4.6f, "COTTONWOOD"},
		};
		count = (unsigned)(sizeof(kSites) / sizeof(kSites[0]));
		return kSites;
	}

	inline float Clamp(float x, float lo, float hi)
	{
		return x < lo ? lo : x > hi ? hi
									: x;
	}

	inline float SmoothStep(float lo, float hi, float x)
	{
		float t = Clamp((x - lo) / (hi - lo), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	inline uint32_t HashCell(int32_t cx, int32_t cy)
	{
		uint32_t h = (uint32_t)cx * 374761393u + (uint32_t)cy * 668265263u + 0x9E3779B9u;
		h = (h ^ (h >> 13)) * 1274126177u;
		return h ^ (h >> 16);
	}

	inline float HashFloat(uint32_t h)
	{
		return (float)(h & 0x00FFFFFFu) / 16777215.0f;
	}

	//desert convection peaks in midday sun (11:00-16:00) and keeps usable ridge lift overnight
	inline float SolarFactor(float gameHour)
	{
		if (!std::isfinite(gameHour)) return 0.90f;
		float h = std::fmod(gameHour, 24.0f);
		if (h < 0.0f) h += 24.0f;
		float day = std::cos((h - 13.5f) * (3.14159265f / 12.0f));
		float warm = Clamp((day + 0.35f) / 1.35f, 0.0f, 1.0f);
		return 0.50f + 0.50f * warm;
	}

	inline float HeightEnvelope(float gap)
	{
		if (!std::isfinite(gap) || gap <= 0.0f) return 0.0f;
		float low = SmoothStep(kFloorFadeStart, kFloorFadeFull, gap);
		float high = 1.0f - SmoothStep(kCloudbaseStart, kCloudbaseCap, gap);
		return low * high;
	}

	inline void EvaluateColumn(float px, float py, float cx, float cy, float radius, float strength,
		float pulse, const char* label, Sample& out)
	{
		float dx = cx - px, dy = cy - py;
		float dist = std::hypot(dx, dy);
		if (dist < out.nearestDist) {
			out.nearestDist = dist;
			if (dist > 1.0f) {
				out.nearestDirX = dx / dist;
				out.nearestDirY = dy / dist;
			} else {
				out.nearestDirX = out.nearestDirY = 0.0f;
			}
			out.nearestLabel = label;
		}
		float u = dist / (radius > 1.0f ? radius : 1.0f);
		if (u > 1.65f) return;
		float core = std::exp(-1.95f * u * u);
		//gentle cool sink ring outside the rising column
		float ring = u > 0.95f ? std::exp(-8.0f * (u - 1.28f) * (u - 1.28f)) * 0.12f : 0.0f;
		float net = strength * pulse * (core - ring);
		out.liftMS += net;
		if (core > out.coreShare) out.coreShare = core;
		float edge = std::exp(-6.0f * (u - 0.65f) * (u - 0.65f)) * Clamp(strength / 5.5f, 0.25f, 1.0f);
		if (edge > out.turbulence) out.turbulence = edge;
	}

	inline Sample Evaluate(float x, float y, float gap, float gameHour, float windX, float windY, float timeSec)
	{
		Sample out;
		if (!std::isfinite(x) || !std::isfinite(y)) return out;
		float env = HeightEnvelope(gap);
		float solar = SolarFactor(gameHour);
		float lean = (std::isfinite(gap) && gap > 0.0f ? gap : 0.0f) * 0.10f;
		float wx = std::isfinite(windX) ? windX * lean : 0.0f;
		float wy = std::isfinite(windY) ? windY * lean : 0.0f;
		float t = std::isfinite(timeSec) ? timeSec : 0.0f;

		unsigned count = 0;
		const Landmark* sites = Landmarks(count);
		for (unsigned i = 0; i < count; ++i) {
			float pulse = 0.88f + 0.12f * std::sin(t * 0.08f + (float)i * 1.7f);
			EvaluateColumn(x, y, sites[i].x + wx, sites[i].y + wy, sites[i].radius, sites[i].strength * solar,
				pulse, sites[i].label, out);
		}

		int32_t gx = (int32_t)std::floor(x / kGridSpacing);
		int32_t gy = (int32_t)std::floor(y / kGridSpacing);
		for (int32_t dy = -1; dy <= 1; ++dy) {
			for (int32_t dx = -1; dx <= 1; ++dx) {
				int32_t cx = gx + dx, cy = gy + dy;
				uint32_t h = HashCell(cx, cy);
				//85% of desert cells hold a warm thermal column so thermals are always huntable
				if ((h & 0xFFu) > 218u) continue;
				float jx = 0.15f + 0.70f * HashFloat(h);
				float jy = 0.15f + 0.70f * HashFloat(h * 1664525u + 1013904223u);
				float colX = ((float)cx + jx) * kGridSpacing + wx;
				float colY = ((float)cy + jy) * kGridSpacing + wy;
				float rad = 2250.0f + 950.0f * HashFloat(h ^ 0x5A5A5A5Au);
				float str = (3.1f + 2.0f * HashFloat(h ^ 0xA5A5A5A5u)) * solar;
				float phase = HashFloat(h ^ 0x3C3C3C3Cu) * 6.2831853f;
				float pulse = 0.86f + 0.14f * std::sin(t * 0.07f + phase);
				EvaluateColumn(x, y, colX, colY, rad, str, pulse, "THERMAL", out);
			}
		}

		out.liftMS *= env;
		out.coreShare = Clamp(out.coreShare * env, 0.0f, 1.0f);
		out.turbulence = Clamp(out.turbulence * env, 0.0f, 1.0f);
		out.liftMS = Clamp(out.liftMS, -2.0f, 9.0f);
		return out;
	}
}
