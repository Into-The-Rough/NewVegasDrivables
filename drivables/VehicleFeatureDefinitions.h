#pragma once

#include "../dynamics/CarAnimPolicy.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Drivables::VehicleFeatures
{
	struct Source { std::string file, section, key; unsigned line = 0; };
	struct Field { std::string key, value; unsigned line = 0; };
	struct Section { std::string kind, id, file; unsigned line = 0; std::vector<Field> fields; };
	struct Error { Source source; std::string message; };
	using Vector = std::array<float, 3>;
	using Matrix = std::array<float, 9>;
	struct Bounds { Vector minimum{}, maximum{}; };
	struct Form { std::string reference; std::uint32_t id = 0; };
	enum class FormKind { MovableStatic, Container };
	using ResolveForm = bool (*)(const std::string&, FormKind, std::uint32_t&, std::string&, void*);

	struct Clip { std::string path; float seconds = 0; bool loop = false; };
	struct DriverPack
	{
		std::string id, folder;
		Source source;
		std::array<Clip, CarAnimPolicy::kGroupCount> clips{};
	};
	struct Transition
	{
		std::string id;
		Source source;
		Clip mount, dismount;
		std::string mountSequence, dismountSequence;
		Vector standing{};
		float mountSeatSeconds = 1.65f, dismountSeatSeconds = 0.90f;
		std::uint8_t authoredDoors = 0;
		bool requiresDriverDoor = false;
	};
	struct PartIdentity { std::string id, parts; Source source; };
	struct Bonnet : PartIdentity
	{
		Form prop;
		std::string node, marker;
		Vector centerOffset{};
		float contactMinimumX = 0, liftScale = 1;
		bool containerProp = false;
		unsigned latchGraceMs = 0;
	};
	struct Boot : PartIdentity
	{
		Form prop;
		std::string node, marker;
		Vector centerOffset{};
		float fullDamageHalfWidth = 0, contactFront = 0;
	};
	struct Door : PartIdentity
	{
		Form prop;
		std::string node, marker;
		Bounds bounds;
		Vector centerOffset{};
		unsigned side = 0;
	};
	struct Bumper : PartIdentity
	{
		Form prop;
		std::string node, marker;
		Vector pivot{}, centerOffset{};
		Bounds bounds;
		Matrix looseRotation{};
		float health = 0, contactInset = 16, debrisScale = 1;
		bool fixedTrim = false;
		unsigned slot = 0;
	};
	struct Glass : PartIdentity
	{
		std::string shape;
		std::uint8_t group = 0;
		bool meshPicking = false;
	};
	struct RearLamp : PartIdentity
	{
		Bounds bounds;
		std::array<std::string, 2> glows, intact, dead;
		std::array<std::string, 2> parents{{"BrakeLights", "ReverseLights"}};
		unsigned slot = 0;
		bool intactLayers = false;
	};
	struct SteeringWheel : PartIdentity {
		std::string node;
		float lockDegrees = 0;
	};
	struct Gauge : PartIdentity {
		std::string node;
		unsigned reading = 0, units = 0;
		float maximum = 0, start = -135, sweep = 270;
		bool slide = false;
	};
	struct Definitions
	{
		std::vector<DriverPack> drivers;
		std::vector<Transition> transitions;
		std::vector<Bonnet> bonnets;
		std::vector<Boot> boots;
		std::vector<Door> doors;
		std::vector<Bumper> bumpers;
		std::vector<Glass> glass;
		std::vector<RearLamp> rearLamps;
		std::vector<SteeringWheel> steeringWheels;
		std::vector<Gauge> gauges;
	};

	//call during candidate construction; publish only after all relationships resolve
	bool Parse(const std::string& packID, const std::vector<Section>& sections,
		ResolveForm resolve, void* context, Definitions& output, std::vector<Error>& errors);
	const char* GroupName(unsigned group);
}
