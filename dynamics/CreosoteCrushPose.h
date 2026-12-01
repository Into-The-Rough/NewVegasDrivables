#pragma once

#include <cstdint>

namespace CreosoteCrushPose
{
	constexpr unsigned kVertices=896, kIndices=1678, kDirections=8, kSteps=3;
	constexpr unsigned kSourceBytes=kVertices*14*sizeof(float)+kIndices*sizeof(std::uint16_t);
	struct Vertex { float position[3], normal[3], tangent[3]; };
	struct Header {
		char magic[4];
		std::uint32_t version, vertices, indices, sourceBytes, poses;
		float radius;
	};
	struct Asset {
		Header header;
		unsigned char source[kSourceBytes];
		Vertex frames[1+kDirections*kSteps][kVertices];
	};
	static_assert(sizeof(Header)==28);
	static_assert(sizeof(Vertex)==36);
	static_assert(sizeof(Asset)==sizeof(Header)+kSourceBytes+(1+kDirections*kSteps)*kVertices*sizeof(Vertex));
}
