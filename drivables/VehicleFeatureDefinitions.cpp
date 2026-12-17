#include "VehicleFeatureDefinitions.h"
#include "RoadInstrumentPolicy.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <map>
#include <set>

namespace Drivables::VehicleFeatures
{
	static constexpr const char* kGroups[] = {
		"Idle", "SteerLStart", "SteerLLoop", "SteerLEnd", "SteerRStart",
		"SteerRLoop", "SteerREnd", "ReverseStart", "ReverseLoop", "ReverseEnd",
		"Brake", "Ignition", "Gear", "Radio", "Horn"
	};
	static_assert(sizeof(kGroups) / sizeof(*kGroups) == CarAnimPolicy::kGroupCount);
	//index order is the RoadInstrumentPolicy reading enum
	static constexpr const char* kReadings[] = {"speed", "rpm", "fuel", "condition", "throttle"};
	static_assert(RoadInstrumentPolicy::kThrottle + 1 == sizeof(kReadings) / sizeof(*kReadings));
	const char* GroupName(unsigned group)
	{
		return group < CarAnimPolicy::kGroupCount ? kGroups[group] : nullptr;
	}

	static bool ID(const std::string& value, bool qualified)
	{
		if (value.empty() || value.size() > 95) return false;
		auto initial = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
		if (!initial(value.front())) return false;
		unsigned colons = 0;
		for (char c : value) {
			if (c == ':') ++colons;
			else if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')
				&& c != '.' && c != '-' && c != '_') return false;
		}
		auto colon = value.find(':');
		return colons == (qualified ? 1u : 0u)
			&& (!qualified || (colon + 1 < value.size() && initial(value[colon + 1])));
	}

	static bool Path(const std::string& path)
	{
		if (path.empty() || path.size() > 240 || path.front() == '/' || path.front() == '\\') return false;
		std::string part;
		for (unsigned i = 0; i <= path.size(); ++i) {
			char c = i == path.size() ? '/' : path[i];
			if (c == '/' || c == '\\') {
				if (part == "." || part == ".." || (part.empty() && i != path.size())) return false;
				part.clear();
			}
			else {
				if (static_cast<unsigned char>(c) < 32 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
				part += c;
			}
		}
		return true;
	}

	class Reader
	{
		const Section& section;
		std::vector<Error>& errors;
		std::set<std::string> used;
	public:
		Reader(const Section& s, std::vector<Error>& e) : section(s), errors(e)
		{
			std::set<std::string> keys;
			for (const auto& f : s.fields)
				if (!keys.insert(f.key).second) Fail(f.key, "duplicate field");
		}
		Source Location(const std::string& key = {}) const
		{
			unsigned line = section.line;
			for (const auto& f : section.fields) if (f.key == key) { line = f.line; break; }
			return {section.file, section.kind + " " + section.id, key, line};
		}
		void Fail(const std::string& key, const std::string& message) { errors.push_back({Location(key), message}); }
		const Field* Find(const std::string& key, bool required = true)
		{
			used.insert(key);
			for (const auto& f : section.fields) if (f.key == key) return &f;
			if (required) Fail(key, "required field is missing");
			return nullptr;
		}
		bool Has(const std::string& key) const
		{
			for (const auto& f : section.fields) if (f.key == key) return true;
			return false;
		}
		std::string Text(const std::string& key, bool required = true, unsigned limit = 127)
		{
			auto f = Find(key, required);
			if (!f) return {};
			if (f->value.empty() || f->value.size() > limit
				|| std::any_of(f->value.begin(), f->value.end(), [](unsigned char c) { return c < 32; }))
				Fail(key, "empty, overlong or invalid text");
			return f->value;
		}
		std::string Resource(const std::string& key, bool required = true)
		{
			auto result = Text(key, required, 240);
			if (!result.empty() && !Path(result)) Fail(key, "expected a relative resource path without traversal");
			std::replace(result.begin(), result.end(), '/', '\\');
			return result;
		}
		std::string ClipPath(const std::string& key)
		{
			auto result = Resource(key);
			if (result.size() < 4 || result[result.size() - 3] != '.'
				|| (result[result.size() - 2] != 'k' && result[result.size() - 2] != 'K')
				|| (result.back() != 'f' && result.back() != 'F')) Fail(key, "expected a KF animation path");
			return result;
		}
		std::string Ref(const std::string& key)
		{
			auto result = Text(key, true, 95);
			if (!ID(result, true)) Fail(key, "expected namespace:local-id");
			return result;
		}
		float Number(const std::string& key, float fallback = 0, bool required = true)
		{
			auto f = Find(key, required);
			if (!f) return fallback;
			char* end = nullptr;
			errno = 0;
			float value = std::strtof(f->value.c_str(), &end);
			if (end == f->value.c_str() || *end || errno == ERANGE || !std::isfinite(value)) {
				Fail(key, "expected a finite number"); return fallback;
			}
			return value;
		}
		float Positive(const std::string& key, float fallback = 0, bool required = true)
		{
			float value = Number(key, fallback, required);
			if (!(value > 0)) Fail(key, "must be greater than zero");
			return value;
		}
		unsigned Integer(const std::string& key, unsigned maximum, unsigned fallback = 0, bool required = true)
		{
			auto f = Find(key, required);
			if (!f) return fallback;
			if (f->value.empty() || f->value.find_first_not_of("0123456789") != std::string::npos) {
				Fail(key, "expected an unsigned decimal integer"); return fallback;
			}
			char* end = nullptr;
			errno = 0;
			unsigned long value = std::strtoul(f->value.c_str(), &end, 10);
			if (*end || errno == ERANGE || value > maximum) {
				Fail(key, "integer exceeds supported range"); return fallback;
			}
			return static_cast<unsigned>(value);
		}
		bool Boolean(const std::string& key, bool fallback = false) { return Integer(key, 1, fallback ? 1 : 0, false) != 0; }
		template<std::size_t N> std::array<float, N> Values(const std::string& key)
		{
			std::array<float, N> result{};
			auto f = Find(key);
			if (!f) return result;
			const char* at = f->value.c_str();
			for (unsigned i = 0; i < N; ++i) {
				char* end = nullptr;
				errno = 0;
				float value = std::strtof(at, &end);
				if (end == at || errno == ERANGE || !std::isfinite(value)) {
					Fail(key, "expected comma-separated finite components"); return {};
				}
				result[i] = value;
				while (*end == ' ' || *end == '\t') ++end;
				if ((i + 1 < N && *end != ',') || (i + 1 == N && *end)) {
					Fail(key, "wrong component count or separator"); return {};
				}
				at = end + (i + 1 < N ? 1 : 0);
			}
			return result;
		}
		Bounds Box()
		{
			Bounds box{Values<3>("vMinimum"), Values<3>("vMaximum")};
			for (unsigned i = 0; i < 3; ++i) if (box.minimum[i] > box.maximum[i]) {
				Fail("vMaximum", "maximum precedes minimum"); break;
			}
			return box;
		}
		Form Prop(ResolveForm resolve, void* context, FormKind kind)
		{
			Form form{Text("sProp", true, 260), 0};
			auto bar = form.reference.find('|');
			if (bar == std::string::npos || !bar || bar + 7 != form.reference.size()
				|| form.reference.find_first_not_of("0123456789abcdefABCDEF", bar + 1) != std::string::npos
				|| form.reference.substr(bar + 1) == "000000"
				|| form.reference.substr(0, bar).find_first_of("/\\:") != std::string::npos) {
				Fail("sProp", "expected Plugin.esp|123456 with a nonzero local ID"); return form;
			}
			std::string reason;
			if (!resolve || !resolve(form.reference, kind, form.id, reason, context) || !form.id)
				Fail("sProp", reason.empty() ? "prop could not be resolved to the required record type" : reason);
			return form;
		}
		void Finish()
		{
			for (const auto& field : section.fields)
				if (!used.count(field.key)) Fail(field.key, "unknown field for this feature");
		}
	};

	static PartIdentity Identity(Reader& r, const std::string& id)
	{
		return {id, r.Ref("sParts"), r.Location()};
	}

	static bool Rotation(const Matrix& m)
	{
		for (unsigned row = 0; row < 3; ++row) for (unsigned other = row; other < 3; ++other) {
			float dot = 0;
			for (unsigned col = 0; col < 3; ++col) dot += m[row * 3 + col] * m[other * 3 + col];
			if (std::fabs(dot - (row == other ? 1.0f : 0.0f)) > 0.005f) return false;
		}
		float determinant = m[0] * (m[4] * m[8] - m[5] * m[7])
			- m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
		return std::fabs(determinant - 1.0f) <= 0.005f;
	}

	bool Parse(const std::string& packID, const std::vector<Section>& sections,
		ResolveForm resolve, void* context, Definitions& output, std::vector<Error>& errors)
	{
		const auto before = errors.size();
		Definitions candidate;
		std::set<std::string> identities;
		std::map<std::string, unsigned> counts;
		std::map<std::string, bool> picking, lampLayers;
		for (const auto& section : sections) {
			Reader r(section, errors);
			std::string id = packID + ":" + section.id;
			if (!ID(packID, false) || !ID(section.id, false) || !ID(id, true)) r.Fail({}, "invalid or overlong feature ID");
			if (!identities.insert(section.kind + " " + id).second) r.Fail({}, "duplicate feature ID");
			if (section.kind == "DriverPack") {
				DriverPack p;
				p.id = id;
				p.source = r.Location();
				p.folder = r.Resource("sFolder");
				if (!p.folder.empty() && p.folder.back() != '/' && p.folder.back() != '\\') p.folder += '\\';
				for (unsigned g = 0; g < CarAnimPolicy::kGroupCount; ++g) {
					std::string pathKey = "s" + std::string(kGroups[g]) + "Path";
					std::string timeKey = "f" + std::string(kGroups[g]) + "Seconds";
					bool present = r.Has(pathKey) || r.Has(timeKey) || g == CarAnimPolicy::kGIdle;
					if (!present) continue;
					auto& clip = p.clips[g];
					clip.path = r.ClipPath(pathKey);
					clip.seconds = r.Positive(timeKey);
					clip.loop = g == CarAnimPolicy::kGIdle || g == CarAnimPolicy::kGSteerLLoop
						|| g == CarAnimPolicy::kGSteerRLoop || g == CarAnimPolicy::kGReverseLoop;
					if (p.folder.size() + clip.path.size() > 240) r.Fail(pathKey, "combined animation resource path exceeds 240 bytes");
				}
				candidate.drivers.push_back(std::move(p));
			}
			else if (section.kind == "Transition") {
				Transition p;
				p.id = id;
				p.source = r.Location();
				p.mount = {r.ClipPath("sMountPath"), r.Positive("fMountSeconds"), false};
				p.dismount = {r.ClipPath("sDismountPath"), r.Positive("fDismountSeconds"), false};
				p.mountSequence = r.Text("sMountSequence");
				p.dismountSequence = r.Text("sDismountSequence");
				p.standing = r.Values<3>("vStanding");
				p.mountSeatSeconds = r.Number("fMountSeatSeconds", 1.65f, false);
				p.dismountSeatSeconds = r.Number("fDismountSeatSeconds", 0.90f, false);
				if (p.mountSeatSeconds < 0 || p.mountSeatSeconds > p.mount.seconds)
					r.Fail("fMountSeatSeconds", "seat transfer must lie within the mount clip");
				if (p.dismountSeatSeconds < 0 || p.dismountSeatSeconds > p.dismount.seconds)
					r.Fail("fDismountSeatSeconds", "seat transfer must lie within the dismount clip");
				p.authoredDoors = static_cast<std::uint8_t>(r.Integer("iAuthoredDoors", 3));
				p.requiresDriverDoor = r.Boolean("bRequiresDriverDoor");
				if (p.requiresDriverDoor && !(p.authoredDoors & 1)) r.Fail("bRequiresDriverDoor", "requires an authored left door");
				candidate.transitions.push_back(std::move(p));
			}
			else {
				PartIdentity identity = Identity(r, id);
				unsigned count = ++counts[section.kind + " " + identity.parts];
				if (section.kind == "Bonnet") {
					Bonnet p; static_cast<PartIdentity&>(p) = identity;
					p.containerProp = r.Boolean("bContainerProp");
					p.prop = r.Prop(resolve, context, p.containerProp ? FormKind::Container : FormKind::MovableStatic);
					p.node = r.Text("sNode"); p.marker = r.Text("sMarker");
					p.centerOffset = r.Values<3>("vCenterOffset");
					p.contactMinimumX = r.Number("fContactMinimumX");
					p.liftScale = r.Positive("fLiftScale", 1, false);
					p.latchGraceMs = r.Integer("iLatchGraceMs", (std::numeric_limits<unsigned>::max)(), 0, false);
					if (count > 1) r.Fail("sParts", "only one bonnet is supported per parts set");
					candidate.bonnets.push_back(std::move(p));
				}
				else if (section.kind == "Boot") {
					Boot p; static_cast<PartIdentity&>(p) = identity;
					p.prop = r.Prop(resolve, context, FormKind::MovableStatic);
					p.node = r.Text("sNode"); p.marker = r.Text("sMarker");
					p.centerOffset = r.Values<3>("vCenterOffset");
					p.fullDamageHalfWidth = r.Positive("fFullDamageHalfWidth");
					p.contactFront = r.Number("fContactFront");
					if (count > 1) r.Fail("sParts", "only one boot is supported per parts set");
					candidate.boots.push_back(std::move(p));
				}
				else if (section.kind == "Door") {
					Door p; static_cast<PartIdentity&>(p) = identity;
					p.side = r.Integer("iSide", 1);
					p.prop = r.Prop(resolve, context, FormKind::MovableStatic);
					p.node = r.Text("sNode"); p.marker = r.Text("sMarker");
					p.centerOffset = r.Values<3>("vCenterOffset"); p.bounds = r.Box();
					for (const auto& old : candidate.doors) if (old.parts == p.parts && old.side == p.side) r.Fail("iSide", "duplicate door side in parts set");
					candidate.doors.push_back(std::move(p));
				}
				else if (section.kind == "Bumper") {
					Bumper p; static_cast<PartIdentity&>(p) = identity;
					p.slot = r.Integer("iSlot", 1);
					p.prop = r.Prop(resolve, context, FormKind::MovableStatic);
					p.node = r.Text("sNode"); p.marker = r.Text("sMarker");
					p.pivot = r.Values<3>("vPivot"); p.centerOffset = r.Values<3>("vCenterOffset"); p.bounds = r.Box();
					p.looseRotation = r.Values<9>("mLooseRotation");
					if (!Rotation(p.looseRotation)) r.Fail("mLooseRotation", "expected an orthonormal rotation with positive determinant");
					p.health = r.Positive("fHealth");
					p.contactInset = r.Number("fContactInset", 16, false);
					if (p.contactInset < 0) r.Fail("fContactInset", "must be nonnegative");
					p.debrisScale = r.Positive("fDebrisScale", 1, false);
					p.fixedTrim = r.Boolean("bFixedTrim");
					for (const auto& old : candidate.bumpers) if (old.parts == p.parts && old.slot == p.slot) r.Fail("iSlot", "duplicate bumper slot in parts set");
					candidate.bumpers.push_back(std::move(p));
				}
				else if (section.kind == "Glass") {
					Glass p; static_cast<PartIdentity&>(p) = identity;
					p.shape = r.Text("sShape");
					std::string group = r.Text("sGroup");
					if (group == "primary") p.group = 1;
					else if (group == "secondary") p.group = 2;
					else if (group == "body") p.group = 4;
					else r.Fail("sGroup", "expected primary, secondary or body");
					p.meshPicking = r.Boolean("bMeshPicking");
					if (count > 16) r.Fail("sParts", "glass panel capacity is 16 per parts set");
					if (count > 1 && picking[p.parts] != p.meshPicking) r.Fail("bMeshPicking", "all glass in a parts set must use the same picking mode");
					picking[p.parts] = p.meshPicking;
					for (const auto& old : candidate.glass) if (old.parts == p.parts && old.shape == p.shape) r.Fail("sShape", "duplicate glass shape in parts set");
					candidate.glass.push_back(std::move(p));
				}
				else if (section.kind == "RearLamp") {
					RearLamp p; static_cast<PartIdentity&>(p) = identity;
					p.slot = r.Integer("iSlot", 1); p.bounds = r.Box();
					p.glows = {r.Text("sBrakeGlow"), r.Text("sReverseGlow")};
					if (r.Has("sBrakeParent")) p.parents[0] = r.Text("sBrakeParent");
					if (r.Has("sReverseParent")) p.parents[1] = r.Text("sReverseParent");
					if (p.parents[0] == p.parents[1]) r.Fail("sReverseParent", "brake and reverse parents must differ");
					p.dead = {r.Text("sDeadBrake"), r.Text("sDeadReverse")};
					p.intactLayers = r.Boolean("bIntactLayers");
					if (p.intactLayers) p.intact = {r.Text("sIntactLens"), r.Text("sIntactGlow")};
					if (count > 1 && lampLayers[p.parts] != p.intactLayers) r.Fail("bIntactLayers", "all lamps in a parts set must use the same intact-layer mode");
					lampLayers[p.parts] = p.intactLayers;
					for (const auto& old : candidate.rearLamps) if (old.parts == p.parts && old.slot == p.slot) r.Fail("iSlot", "duplicate lamp slot in parts set");
					candidate.rearLamps.push_back(std::move(p));
				} else if (section.kind == "SteeringWheel") {
					SteeringWheel p;
					static_cast<PartIdentity&>(p) = identity;
					p.node = r.Text("sNode");
					p.lockDegrees = r.Positive("fLockDegrees");
					if (p.lockDegrees > 1080) r.Fail("fLockDegrees", "must not exceed 1080 degrees");
					if (count > 1) r.Fail("sParts", "only one steering wheel is supported per parts set");
					candidate.steeringWheels.push_back(std::move(p));
				} else if (section.kind == "Gauge") {
					Gauge p;
					static_cast<PartIdentity&>(p) = identity;
					p.node = r.Text("sNode");
					const std::string reading = r.Text("sReading");
					const auto named = std::find(std::begin(kReadings), std::end(kReadings), reading);
					if (named == std::end(kReadings)) r.Fail("sReading", "expected speed, rpm, fuel, condition or throttle");
					else p.reading = static_cast<unsigned>(named - std::begin(kReadings));
					p.maximum = r.Positive("fMaximum");
					if (r.Has("sUnits")) {
						const std::string units = r.Text("sUnits", false);
						if (units == "kmh") p.units = DashboardPolicy::kKmh;
						else if (units != "mph") r.Fail("sUnits", "expected mph or kmh");
						if (p.reading != RoadInstrumentPolicy::kSpeed) r.Fail("sUnits", "units apply to speed gauges only");
					}
					const std::string motion = r.Has("sMotion") ? r.Text("sMotion", false) : "turn";
					if (motion != "turn" && motion != "slide") r.Fail("sMotion", "expected turn or slide");
					p.slide = motion == "slide";
					p.start = r.Number("fStart", -135, false);
					p.sweep = r.Number("fSweep", 270, false);
					for (const char* key : {"fStart", "fSweep"})
						if (p.slide && !r.Has(key)) r.Fail(key, "slide gauges require fStart and fSweep");
					if (count > RoadInstrumentPolicy::kMaxDials) r.Fail("sParts", "gauge capacity is 7 per parts set");
					for (const auto& old : candidate.gauges)
						if (old.parts == p.parts && old.node == p.node) r.Fail("sNode", "duplicate gauge node in parts set");
					candidate.gauges.push_back(std::move(p));
				} else r.Fail({}, "unsupported feature section");
			}
			r.Finish();
		}
		if (errors.size() != before) return false;
		output = std::move(candidate);
		return true;
	}
}
