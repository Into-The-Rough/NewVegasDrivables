#include "HorseCoatBuild.h"
#define STB_DXT_STATIC
#define STB_DXT_IMPLEMENTATION
#include "../third_party/stb/stb_dxt.h"

namespace Drivables::HorseCoatBuild {
	using namespace HorseCoatBuildPolicy;

	constexpr uint32_t kTexels = kBlock * kBlock;
	constexpr uint32_t kLuminanceFlag = 0x20000;

	static uint32_t Bit(FieldId field) { return 1u << field; }

	static uint32_t WetField(const State& s) { return s.extent == 1 ? kWetE1 : kWetE2; }

	static uint32_t SweatField(const State& s) { return s.sweat == 1 ? kSweatS1 : kSweatS2; }

	bool LoadField(const uint8_t* dds, size_t size, Field& out)
	{
		uint32_t words[32];
		if (!dds || size != kHeaderBytes + kSize * kSize) return false;
		memcpy(words, dds, sizeof(words));
		if (words[0] != 0x20534444 || words[3] != kSize || words[4] != kSize
			|| !(words[20] & kLuminanceFlag) || words[22] != 8) return false;
		out.levels.assign(kLevels, {});
		out.levels[0].assign(dds + kHeaderBytes, dds + size);
		const uint8_t* full = out.levels[0].data();
		std::vector<uint8_t> rows;
		for (uint32_t level = 1; level < kLevels; ++level) {
			uint32_t side = LevelSize(level), factor = kSize / side;
			rows.assign(kSize * side, 0);
			for (uint32_t y = 0; y < kSize; ++y)
				for (uint32_t x = 0; x < side; ++x) {
					uint32_t sum = 0;
					for (uint32_t i = 0; i < factor; ++i) sum += full[y * kSize + x * factor + i];
					rows[y * side + x] = static_cast<uint8_t>((sum + factor / 2) / factor);
				}
			Bytes& pixels = out.levels[level];
			pixels.assign(side * side, 0);
			for (uint32_t y = 0; y < side; ++y)
				for (uint32_t x = 0; x < side; ++x) {
					uint32_t sum = 0;
					for (uint32_t i = 0; i < factor; ++i) sum += rows[(y * factor + i) * side + x];
					pixels[y * side + x] = static_cast<uint8_t>((sum + factor / 2) / factor);
				}
		}
		return true;
	}

	uint32_t DiffuseFields(const State& s)
	{
		uint32_t fields = 0;
		if (s.dirt) fields |= Bit(kDust) | Bit(kMottle);
		if (s.extent && s.extent < 3) fields |= 1u << WetField(s);
		if (s.extent && s.coat != kBrown) fields |= Bit(kWetRatio);
		if (s.sweat) fields |= 1u << SweatField(s);
		return fields;
	}

	uint32_t NormalFields(const State& s)
	{
		uint32_t fields = 0;
		if (s.extent && s.extent < 3) fields |= 1u << WetField(s);
		if (s.sweat) fields |= 1u << SweatField(s);
		return fields;
	}

	static uint32_t Expand(uint32_t value, uint32_t bits) { return (value << (8 - bits)) | (value >> (2 * bits - 8)); }

	void DecodeDxt1(const uint8_t* block, uint8_t (&rgba)[64])
	{
		uint32_t c[2] = {uint32_t(block[0] | block[1] << 8), uint32_t(block[2] | block[3] << 8)}, palette[4][3];
		for (uint32_t i = 0; i < 2; ++i) {
			palette[i][0] = Expand(c[i] >> 11, 5);
			palette[i][1] = Expand(c[i] >> 5 & 63, 6);
			palette[i][2] = Expand(c[i] & 31, 5);
		}
		for (uint32_t k = 0; k < 3; ++k)
			if (c[0] > c[1]) {
				palette[2][k] = (2 * palette[0][k] + palette[1][k] + 1) / 3;
				palette[3][k] = (palette[0][k] + 2 * palette[1][k] + 1) / 3;
			} else {
				palette[2][k] = (palette[0][k] + palette[1][k]) / 2;
				palette[3][k] = 0;
			}
		uint32_t indices = block[4] | block[5] << 8u | block[6] << 16u | static_cast<uint32_t>(block[7]) << 24u;
		for (uint32_t i = 0; i < kTexels; ++i) {
			uint32_t index = indices >> (2 * i) & 3;
			for (uint32_t k = 0; k < 3; ++k) rgba[i * 4 + k] = static_cast<uint8_t>(palette[index][k]);
			rgba[i * 4 + 3] = c[0] <= c[1] && index == 3 ? 0 : 255;
		}
	}

	void DecodeDxt5Alpha(const uint8_t* block, uint8_t (&alpha)[16])
	{
		uint32_t a0 = block[0], a1 = block[1], palette[8] = {a0, a1};
		for (uint32_t i = 1; i < 7; ++i)
			if (a0 > a1) palette[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
			else if (i < 5) palette[i + 1] = ((5 - i) * a0 + i * a1 + 2) / 5;
		if (a0 <= a1) {
			palette[6] = 0;
			palette[7] = 255;
		}
		uint64_t indices = 0;
		for (uint32_t i = 0; i < 6; ++i) indices |= static_cast<uint64_t>(block[2 + i]) << (8 * i);
		for (uint32_t i = 0; i < kTexels; ++i) alpha[i] = static_cast<uint8_t>(palette[indices >> (3 * i) & 7]);
	}

	struct Level {
		uint32_t side = 0, blocks = 0;
		const uint8_t* fields[kFields] = {};

		Level(const Inputs& inputs, uint32_t index, uint32_t used) : side(LevelSize(index)), blocks(LevelBlocks(index))
		{
			for (uint32_t i = 0; i < kFields; ++i)
				if (used & 1u << i) fields[i] = inputs.fields[i]->levels[index].data();
		}

		uint32_t Index(uint32_t bx, uint32_t by, uint32_t i) const
		{
			uint32_t x = (std::min)(bx * kBlock + i % kBlock, side - 1), y = (std::min)(by * kBlock + i / kBlock, side - 1);
			return y * side + x;
		}

		bool Touched(uint32_t bx, uint32_t by, uint32_t decision) const
		{
			for (uint32_t y = by * kBlock; y < (std::min)(side, by * kBlock + kBlock); ++y)
				for (uint32_t x = bx * kBlock; x < (std::min)(side, bx * kBlock + kBlock); ++x)
					for (uint32_t i = 0; i < kFields; ++i)
						if (decision & 1u << i && fields[i][y * side + x]) return true;
			return false;
		}

		float Unit(uint32_t field, uint32_t texel) const { return fields[field] ? fields[field][texel] / 255.0f : 0; }
	};

	static bool Ready(const Inputs& inputs, uint32_t used, Result& out)
	{
		for (uint32_t i = 0; i < kFields; ++i)
			if (used & 1u << i && (!inputs.fields[i] || inputs.fields[i]->levels.size() != kLevels)) {
				out.error = "missing field";
				return false;
			}
		return true;
	}

	bool BuildDiffuse(const Inputs& inputs, const State& s, Result& out)
	{
		out = {};
		bool soaked = s.extent && s.coat == kBrown;
		uint32_t used = DiffuseFields(s);
		if (!DiffuseBuilt(s)) out.error = "state ships unbuilt";
		else if (!inputs.clean || !LayoutMatches(inputs.clean->data(), inputs.clean->size(), kDxt1BlockBytes)) out.error = "clean coat layout";
		else if (soaked && (!inputs.fullWet || !LayoutMatches(inputs.fullWet->data(), inputs.fullWet->size(), kDxt1BlockBytes))) out.error = "full-wet layout";
		if (out.error || !Ready(inputs, used, out)) return false;
		uint32_t decision = used & ~(Bit(kMottle) | Bit(kWetRatio));
		out.dds = *inputs.clean;
		WriteHeader(out.dds.data(), kDxt1BlockBytes);
		for (uint32_t index = 0; index < kLevels; ++index) {
			Level level(inputs, index, used);
			uint32_t offset = LevelOffset(index, kDxt1BlockBytes);
			for (uint32_t by = 0; by < level.blocks; ++by)
				for (uint32_t bx = 0; bx < level.blocks; ++bx) {
					++out.blocks;
					if (s.extent != 3 && !level.Touched(bx, by, decision)) continue;
					uint32_t at = offset + (by * level.blocks + bx) * kDxt1BlockBytes;
					uint8_t clean[64], wet[64], pixels[64];
					DecodeDxt1(inputs.clean->data() + at, clean);
					if (soaked) DecodeDxt1(inputs.fullWet->data() + at, wet);
					for (uint32_t i = 0; i < kTexels; ++i) {
						//texels past a 2x2 or 1x1 level repeat the edge
						uint32_t texel = level.Index(bx, by, i);
						uint32_t source = (std::min)(i % kBlock, level.side - 1) + (std::min)(i / kBlock, level.side - 1) * kBlock;
						Texel t;
						t.dust = level.Unit(kDust, texel);
						t.mottle = level.Unit(kMottle, texel);
						t.wet = s.extent && s.extent < 3 ? level.Unit(WetField(s), texel) : 0;
						t.ratio = level.fields[kWetRatio] ? RatioFromByte(level.fields[kWetRatio][texel]) : 1;
						t.sweat = s.sweat ? level.Unit(SweatField(s), texel) : 0;
						const uint8_t* c = clean + source * 4;
						const uint8_t* w = wet + source * 4;
						Rgb look = Diffuse(s, {float(c[0]), float(c[1]), float(c[2])},
							soaked ? Rgb{float(w[0]), float(w[1]), float(w[2])} : Rgb{}, t);
						pixels[i * 4] = Byte(look.r);
						pixels[i * 4 + 1] = Byte(look.g);
						pixels[i * 4 + 2] = Byte(look.b);
						pixels[i * 4 + 3] = 255;
					}
					stb_compress_dxt_block(out.dds.data() + at, pixels, 0, STB_DXT_HIGHQUAL);
					++out.encoded;
				}
		}
		return true;
	}

	bool BuildNormal(const Inputs& inputs, const State& s, Result& out)
	{
		out = {};
		uint32_t used = NormalFields(s);
		if (!NormalBuilt(s)) out.error = "state ships unbuilt";
		else if (!inputs.normal || !LayoutMatches(inputs.normal->data(), inputs.normal->size(), kDxt5BlockBytes)) out.error = "normal layout";
		if (out.error || !Ready(inputs, used, out)) return false;
		out.dds = *inputs.normal;
		WriteHeader(out.dds.data(), kDxt5BlockBytes);
		for (uint32_t index = 0; index < kLevels; ++index) {
			Level level(inputs, index, used);
			uint32_t offset = LevelOffset(index, kDxt5BlockBytes);
			for (uint32_t by = 0; by < level.blocks; ++by)
				for (uint32_t bx = 0; bx < level.blocks; ++bx) {
					++out.blocks;
					if (!level.Touched(bx, by, used)) continue;
					uint8_t* block = out.dds.data() + offset + (by * level.blocks + bx) * kDxt5BlockBytes;
					uint8_t clean[16], gloss[16];
					DecodeDxt5Alpha(block, clean);
					for (uint32_t i = 0; i < kTexels; ++i) {
						uint32_t texel = level.Index(bx, by, i);
						uint32_t source = (std::min)(i % kBlock, level.side - 1) + (std::min)(i / kBlock, level.side - 1) * kBlock;
						Texel t;
						t.wet = s.extent && s.extent < 3 ? level.Unit(WetField(s), texel) : 0;
						t.sweat = s.sweat ? level.Unit(SweatField(s), texel) : 0;
						gloss[i] = Byte(Gloss(s, clean[source], t));
					}
					//the rgb half of the block stays the clean normal's bytes
					stb_compress_bc4_block(block, gloss);
					++out.encoded;
				}
		}
		return true;
	}
}
