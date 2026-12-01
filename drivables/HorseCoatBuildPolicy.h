#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace Drivables::HorseCoatBuildPolicy {
	constexpr uint32_t kRecipeVersion = 1;
	constexpr uint32_t kSize = 2048;
	constexpr uint32_t kLevels = 12;
	constexpr uint32_t kHeaderBytes = 128;
	constexpr uint32_t kBlock = 4;
	constexpr uint32_t kDxt1BlockBytes = 8;
	constexpr uint32_t kDxt5BlockBytes = 16;
	constexpr uint32_t kCoats = 9;
	constexpr uint32_t kBrown = 0;

	constexpr float kDirtCover[] = {0, .34f, .72f};
	constexpr float kDustColour[] = {180, 153, 112};
	constexpr float kDustMottle = 35;
	constexpr float kWetSediment = .62f;
	constexpr float kWetIntensity[] = {0, .4f, 1};
	constexpr float kWetRatioMin = .36f, kWetRatioMax = 1.02f;
	constexpr float kSweatDarkening = .40f;
	constexpr float kWetGlossGain = .75f;
	constexpr float kSweatGlossGain = .80f;

	enum FieldId : uint32_t {
		kDust,
		kMottle,
		kWetE1,
		kWetE2,
		kWetRatio,
		kSweatS1,
		kSweatS2,
		kFields
	};

	constexpr const char* kFieldNames[kFields] = {"dust", "mottle", "wet_e1", "wet_e2", "wet_ratio", "sweat_s1", "sweat_s2"};
	constexpr const char* kCoatNames[kCoats] = {"brown", "black", "gray", "gray2", "palomino", "white", "ghoul", "ghoul2", "ghoul3"};
	//coats that ship their own body normal, the rest share one
	constexpr bool kCoatOwnNormal[kCoats] = {false, false, false, false, false, false, true, true, true};
	//coats that lather under effort
	constexpr bool kCoatSweats[kCoats] = {true, true, true, true, true, true, false, false, false};
	constexpr const char* kTextureDir = "textures\\drivables\\hap_horse\\";
	constexpr const char* kFieldDir = "textures\\drivables\\hap_horse\\build\\";
	constexpr const char* kCacheDir = "textures\\drivables\\hap_horse\\cache\\";
	constexpr const char* kNormalFile = "textures\\drivables\\hap_horse\\horse_body_n.dds";
	constexpr const char* kFullWetFile = "textures\\drivables\\hap_horse\\horse_body_damp_preview_d.dds";

	struct State {
		uint32_t coat = 0, dirt = 0, extent = 0, intensity = 0, sweat = 0;
	};

	inline bool Valid(const State& s)
	{
		return s.coat < kCoats && s.dirt < 3 && s.extent <= 3 && s.sweat <= 2
			&& (s.extent ? s.intensity >= 1 && s.intensity <= 2 : !s.intensity)
			&& !(s.extent == 3 && s.sweat) && !(s.sweat && !kCoatSweats[s.coat]);
	}

	//an unread coat sweats, the look is settled once the material names it
	inline bool Sweats(int coat) { return coat < 0 || coat >= static_cast<int>(kCoats) || kCoatSweats[coat]; }

	//the clean coat and the accepted brown full-wet texture ship as they are
	inline bool DiffuseBuilt(const State& s)
	{
		if (!Valid(s) || (!s.dirt && !s.extent && !s.sweat)) return false;
		return !(s.coat == kBrown && !s.dirt && s.extent == 3 && s.intensity == 2 && !s.sweat);
	}

	inline bool NormalBuilt(const State& s)
	{
		return Valid(s) && ((s.extent && s.extent < 3) || s.sweat);
	}

	inline void CoatFile(uint32_t coat, char* out, size_t size)
	{
		if (coat == kBrown) snprintf(out, size, "%shorse_body_d.dds", kTextureDir);
		else snprintf(out, size, "%shorse_body_%s_d.dds", kTextureDir, kCoatNames[coat % kCoats]);
	}

	inline uint32_t NormalCoat(uint32_t coat) { return kCoatOwnNormal[coat % kCoats] ? coat % kCoats : kBrown; }

	inline void CoatNormalFile(uint32_t coat, char* out, size_t size)
	{
		if (NormalCoat(coat) == kBrown) snprintf(out, size, "%s", kNormalFile);
		else snprintf(out, size, "%shorse_body_%s_n.dds", kTextureDir, kCoatNames[coat % kCoats]);
	}

	inline void FieldFile(uint32_t field, char* out, size_t size)
	{
		snprintf(out, size, "%s%s.dds", kFieldDir, kFieldNames[field % kFields]);
	}

	inline void DiffuseFile(const State& s, char* out, size_t size)
	{
		snprintf(out, size, "%sr%u_%s_d%u_w%u_i%u_s%u.dds", kCacheDir, kRecipeVersion,
			kCoatNames[s.coat % kCoats], s.dirt, s.extent, s.intensity, s.sweat);
	}

	inline void NormalFile(const State& s, char* out, size_t size)
	{
		if (NormalCoat(s.coat) == kBrown) snprintf(out, size, "%sr%u_n_w%u_i%u_s%u.dds", kCacheDir, kRecipeVersion, s.extent, s.intensity, s.sweat);
		else snprintf(out, size, "%sr%u_n_%s_w%u_i%u_s%u.dds", kCacheDir, kRecipeVersion, kCoatNames[s.coat % kCoats], s.extent, s.intensity, s.sweat);
	}

	inline uint32_t LevelSize(uint32_t level) { return (std::max)(1u, kSize >> level); }

	inline uint32_t LevelBlocks(uint32_t level) { return (LevelSize(level) + kBlock - 1) / kBlock; }

	inline uint32_t LevelOffset(uint32_t level, uint32_t blockBytes)
	{
		uint32_t offset = kHeaderBytes;
		for (uint32_t i = 0; i < level; ++i) offset += LevelBlocks(i) * LevelBlocks(i) * blockBytes;
		return offset;
	}

	inline uint32_t FileBytes(uint32_t blockBytes) { return LevelOffset(kLevels, blockBytes); }

	//texconv -dx9 layout of the baked states: caps, height, width, pixelformat, mipcount, linear size
	inline void WriteHeader(uint8_t* out, uint32_t blockBytes)
	{
		uint32_t words[kHeaderBytes / 4] = {};
		words[0] = 0x20534444;
		words[1] = 124;
		words[2] = 0xA1007;
		words[3] = words[4] = kSize;
		words[5] = LevelBlocks(0) * LevelBlocks(0) * blockBytes;
		words[6] = 1;
		words[7] = kLevels;
		words[19] = 32;
		words[20] = 0x4;
		words[21] = blockBytes == kDxt1BlockBytes ? 0x31545844 : 0x35545844;
		words[27] = 0x401008;
		memcpy(out, words, kHeaderBytes);
	}

	inline bool LayoutMatches(const uint8_t* data, size_t size, uint32_t blockBytes)
	{
		if (!data || size != FileBytes(blockBytes)) return false;
		uint32_t words[8], fourCC;
		memcpy(words, data, sizeof(words));
		memcpy(&fourCC, data + 84, 4);
		return words[0] == 0x20534444 && words[3] == kSize && words[4] == kSize && words[7] == kLevels
			&& fourCC == (blockBytes == kDxt1BlockBytes ? 0x31545844u : 0x35545844u);
	}

	struct Rgb {
		float r, g, b;
	};

	inline Rgb Mix(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

	inline Rgb Scale(Rgb a, float t) { return {a.r * t, a.g * t, a.b * t}; }

	//unit field values at one texel of one mip level
	struct Texel {
		float dust = 0, mottle = 0, wet = 0, ratio = 1, sweat = 0;
	};

	inline Rgb Diffuse(const State& s, Rgb clean, Rgb fullWet, const Texel& t)
	{
		float cover = t.dust * kDirtCover[s.dirt];
		float mottle = (t.mottle - .5f) * kDustMottle;
		Rgb dust = {kDustColour[0] + mottle, kDustColour[1] + mottle, kDustColour[2] + mottle};
		Rgb dry = Mix(clean, dust, cover);
		Rgb look = dry;
		if (s.extent) {
			float amount = kWetIntensity[s.intensity] * (s.extent == 3 ? 1 : t.wet);
			Rgb soaked = s.coat == kBrown ? fullWet : Scale(clean, t.ratio);
			look = Mix(dry, Mix(soaked, Scale(dust, kWetSediment), cover), amount);
		}
		if (s.sweat) {
			Rgb lather = Scale(dry, 1 - kSweatDarkening * t.sweat);
			look = {(std::min)(look.r, lather.r), (std::min)(look.g, lather.g), (std::min)(look.b, lather.b)};
		}
		return look;
	}

	inline float Gloss(const State& s, float clean, const Texel& t)
	{
		float gloss = clean;
		if (s.extent && s.extent < 3)
			gloss = std::nearbyint((std::min)(255.0f, clean * (1 + kWetGlossGain * kWetIntensity[s.intensity] * t.wet)));
		if (s.sweat) gloss = (std::max)(gloss, clean * (1 + kSweatGlossGain * t.sweat));
		return gloss;
	}

	inline uint8_t Byte(float value) { return static_cast<uint8_t>(std::nearbyint((std::max)(0.0f, (std::min)(255.0f, value)))); }

	inline float RatioFromByte(uint8_t value) { return kWetRatioMin + value / 255.0f * (kWetRatioMax - kWetRatioMin); }
}
