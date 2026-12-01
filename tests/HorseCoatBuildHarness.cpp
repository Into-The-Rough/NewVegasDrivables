#include "drivables/HorseCoatBuild.h"
#define STB_DXT_STATIC
#define STB_DXT_IMPLEMENTATION
#include "third_party/stb/stb_dxt.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

using namespace Drivables;
using namespace Drivables::HorseCoatBuildPolicy;
using HorseCoatBuild::Bytes;

static std::string s_mod;

static bool Read(const std::string& path, Bytes& out)
{
	std::ifstream file(path, std::ios::binary);
	if (!file) return false;
	out.assign(std::istreambuf_iterator<char>(file), {});
	return true;
}

static std::string Local(const char* runtime)
{
	std::string path = s_mod + "/" + runtime;
	for (char& c : path)
		if (c == '\\') c = '/';
	return path;
}

struct Score {
	double error = 0, floor = 0, bias = 0, worst = 0;
	uint64_t samples = 0;
	uint32_t changed = 0;

	void Add(const Score& other)
	{
		error += other.error;
		floor += other.floor;
		bias += other.bias;
		worst = std::max(worst, other.worst);
		samples += other.samples;
		changed += other.changed;
	}

	static double Db(double sum, uint64_t count) { return count ? (sum ? 10 * std::log10(255.0 * 255.0 * count / sum) : 99) : -1; }

	double Floor() const { return Db(floor, samples); }

	double Psnr() const { return Db(error, samples); }
};

static void Sample(Score& score, double built, double baked, double again)
{
	score.error += (built - baked) * (built - baked);
	score.floor += (again - baked) * (again - baked);
	score.bias += built - baked;
	score.worst = std::max(score.worst, std::fabs(built - baked));
	++score.samples;
}

//compares only blocks either file changed from the clean source, floor is the baked block re-encoded by this encoder
static void Compare(const Bytes& out, const Bytes& baked, const Bytes& clean, uint32_t blockBytes, uint32_t level, Score& score)
{
	uint32_t side = LevelSize(level), blocks = LevelBlocks(level), offset = LevelOffset(level, blockBytes);
	for (uint32_t b = 0; b < blocks * blocks; ++b) {
		uint32_t at = offset + b * blockBytes;
		if (!memcmp(&out[at], &clean[at], blockBytes) && !memcmp(&baked[at], &clean[at], blockBytes)) continue;
		++score.changed;
		uint8_t a[64], c[64], f[64], aa[16], ca[16], fa[16], again[8];
		if (blockBytes == kDxt1BlockBytes) {
			HorseCoatBuild::DecodeDxt1(&out[at], a);
			HorseCoatBuild::DecodeDxt1(&baked[at], c);
			stb_compress_dxt_block(again, c, 0, STB_DXT_HIGHQUAL);
			HorseCoatBuild::DecodeDxt1(again, f);
		} else {
			HorseCoatBuild::DecodeDxt5Alpha(&out[at], aa);
			HorseCoatBuild::DecodeDxt5Alpha(&baked[at], ca);
			stb_compress_bc4_block(again, ca);
			HorseCoatBuild::DecodeDxt5Alpha(again, fa);
		}
		for (uint32_t i = 0; i < 16; ++i) {
			if (i % 4 >= side || i / 4 >= side) continue;
			if (blockBytes == kDxt1BlockBytes)
				for (uint32_t k = 0; k < 3; ++k) Sample(score, a[i * 4 + k], c[i * 4 + k], f[i * 4 + k]);
			else Sample(score, aa[i], ca[i], fa[i]);
		}
	}
}

int main(int argc, char** argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: harness <mod dir> <out dir> < jobs\n");
		return 2;
	}
	s_mod = argv[1];
	std::string outDir = argv[2];
	auto started = std::chrono::steady_clock::now();
	HorseCoatBuild::Field fields[kFields];
	for (uint32_t i = 0; i < kFields; ++i) {
		char path[260];
		FieldFile(i, path, sizeof(path));
		Bytes data;
		if (!Read(Local(path), data) || !HorseCoatBuild::LoadField(data.data(), data.size(), fields[i])) {
			fprintf(stderr, "field %s unreadable\n", path);
			return 1;
		}
	}
	Bytes coats[kCoats], fullWet, normals[kCoats];
	for (uint32_t i = 0; i < kCoats; ++i) {
		char path[260];
		CoatFile(i, path, sizeof(path));
		if (!Read(Local(path), coats[i])) return fprintf(stderr, "coat %s unreadable\n", path), 1;
	}
	if (!Read(Local(kFullWetFile), fullWet)) return fprintf(stderr, "inputs unreadable\n"), 1;
	for (uint32_t i = 0; i < kCoats; ++i) {
		char path[260];
		CoatNormalFile(i, path, sizeof(path));
		if (NormalCoat(i) == i && !Read(Local(path), normals[i])) return fprintf(stderr, "normal %s unreadable\n", path), 1;
	}
	double loadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
	printf("{\"fields_ms\": %.1f}\n", loadMs);
	std::string line;
	while (std::getline(std::cin, line)) {
		std::istringstream words(line);
		std::string kind, baked;
		State s;
		if (!(words >> kind >> s.coat >> s.dirt >> s.extent >> s.intensity >> s.sweat >> baked)) continue;
		HorseCoatBuild::Inputs inputs;
		inputs.clean = &coats[s.coat % kCoats];
		inputs.fullWet = &fullWet;
		inputs.normal = &normals[NormalCoat(s.coat)];
		for (uint32_t i = 0; i < kFields; ++i) inputs.fields[i] = &fields[i];
		bool diffuse = kind == "diffuse";
		HorseCoatBuild::Result result;
		auto begin = std::chrono::steady_clock::now();
		bool built = diffuse ? HorseCoatBuild::BuildDiffuse(inputs, s, result) : HorseCoatBuild::BuildNormal(inputs, s, result);
		double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
		char name[260];
		if (diffuse) DiffuseFile(s, name, sizeof(name));
		else NormalFile(s, name, sizeof(name));
		const char* base = strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name;
		std::string target = outDir + "/" + base;
		if (built) std::ofstream(target, std::ios::binary).write(reinterpret_cast<const char*>(result.dds.data()), result.dds.size());
		printf("{\"kind\": \"%s\", \"state\": [%u, %u, %u, %u, %u], \"built\": %s, \"error\": \"%s\", \"ms\": %.2f, \"encoded\": %u, \"blocks\": %u, \"bytes\": %zu, \"file\": \"%s\"",
			kind.c_str(), s.coat, s.dirt, s.extent, s.intensity, s.sweat, built ? "true" : "false",
			result.error ? result.error : "", ms, result.encoded, result.blocks, result.dds.size(), target.c_str());
		Bytes reference;
		if (built && baked != "-" && Read(baked, reference) && reference.size() == result.dds.size()) {
			uint32_t blockBytes = diffuse ? kDxt1BlockBytes : kDxt5BlockBytes;
			const Bytes& clean = diffuse ? *inputs.clean : *inputs.normal;
			Score all, top;
			for (uint32_t level = 0; level < kLevels; ++level) Compare(result.dds, reference, clean, blockBytes, level, level ? all : top);
			Score total = all;
			total.Add(top);
			printf(", \"psnr_top\": %.2f, \"psnr_all\": %.2f, \"floor_all\": %.2f, \"bias\": %.3f, \"worst\": %.0f, \"changed_blocks\": %u",
				top.Psnr(), total.Psnr(), total.Floor(), total.samples ? total.bias / total.samples : 0, total.worst, total.changed);
		}
		printf("}\n");
		fflush(stdout);
	}
	return 0;
}
