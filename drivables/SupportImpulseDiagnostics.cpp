#ifndef SUPPORT_IMPULSE_DIAGNOSTICS_TEST
#include "internal/prefix.h"
#include "internal/havok.h"
#include "nvse/nvse/SafeWrite.h"
#endif
#include "SupportImpulseDiagnostics.h"
#include "drivables/SupportDiagnostics.h"
#include "internal/SupportImpulseLayout.h"
#include "dynamics/SupportImpulseDiagnostic.h"
#include "dynamics/HavokUnits.h"
#include "Log.h"
#include <cmath>
#include <cstring>

namespace Drivables::SupportImpulseDiagnostics
{
	using namespace SupportImpulseDiagnostic;
	using namespace Layout;
	using Export = int(__cdecl*)(const void*, const float*, const std::uint8_t*, const void*);
	static CallDetour s_detours[3];
	static Export s_original[3] = {};
	static Mailbox s_mail;
	static std::atomic<bool> s_ready{false};
	static unsigned s_exportID = 0;
	static bool s_attempted = false;
	static Frame s_totals;

	static void Save(Frame& frame, const Row& row)
	{
		for (unsigned i = 0; i < 3; ++i) {
			if (!std::isfinite(row.position[i]) || !std::isfinite(row.normal[i])
				|| !std::isfinite(row.impulse[i]) || !std::isfinite(row.linear[i])
				|| !std::isfinite(row.angularJacobian[i]) || !std::isfinite(row.gap)) {
				++frame.invalid;
				return;
			}
		}
		if (row.kind == kNormal) { ++frame.normals; frame.normalSum += std::fabs(row.impulse[0]); }
		else { ++frame.friction; frame.frictionSum += std::hypot(row.impulse[0], row.impulse[1]); }
		for (unsigned i = 0; i < 3; ++i) {
			frame.linear[i] += row.linear[i];
			frame.angularJacobian[i] += row.angularJacobian[i];
		}
		if (frame.count < kRows) frame.rows[frame.count++] = row;
		else ++frame.truncated;
	}

	static void Resolve(Row& row, const Normal& schema, float impulse)
	{
		const float* angular = row.oursIsA ? schema.angularA : schema.angularB;
		for (unsigned i = 0; i < 3; ++i) {
			row.linear[i] += schema.linear[i] * impulse * (row.oursIsA ? 1 : -1);
			row.angularJacobian[i] += angular[i] * impulse;
		}
	}

	static const Atom* Select(const Header& header, const Binding& binding, Row& row, Frame& frame)
	{
		const auto* constraint = header.constraint;
		if (!constraint) return nullptr;
		const auto* a = constraint->body[0];
		const auto* b = constraint->body[1];
		if (reinterpret_cast<std::uintptr_t>(a) != binding.body
			&& reinterpret_cast<std::uintptr_t>(b) != binding.body) return nullptr;
		const auto* ours = reinterpret_cast<const hkpRigidBody*>(binding.body);
		const auto* ground = ours == a ? b : a;
		if (!ground || ground == ours || reinterpret_cast<std::uintptr_t>(ours->pWorld) != binding.world
			|| ground->pWorld != ours->pWorld || ground->motion.type != hkpMotion::kMotionType_FixedRigid)
			return nullptr;
		const auto* data = constraint->data;
		if (!data || data->vtable != kContactDataVtbl) { ++frame.unsupported; return nullptr; }
		const auto* atom = data->atom;
		if (!atom || !atom->count || atom->count > atom->capacity || atom->capacity > kContactLimit
			|| atom->stride < 0x14 || atom->stride != header.stride || header.results != atom->Properties()) {
			++frame.invalid;
			return nullptr;
		}
		row.constraint = reinterpret_cast<std::uintptr_t>(constraint);
		row.ground = reinterpret_cast<std::uintptr_t>(ground);
		row.oursIsA = ours == a;
		row.points = atom->count;
		++frame.matched;
		return atom;
	}

	//the contact data's native getsolverresults returns null; follow the export stream itself
	static void Scan(const Binding& binding, Frame& frame, const float* impulses,
		const std::uint8_t* stream, const std::uint8_t* sizes, const std::uint8_t* counts)
	{
		++frame.exports;
		const unsigned exportID = ++s_exportID;
		const Atom* atom = nullptr;
		Row common;
		unsigned point = 0;
		for (unsigned scanned = 0; scanned < kSchemaBudget; ++scanned) {
			const unsigned type = *stream;
			if (!type) return;
			if (type == 1) {
				common = Row();
				common.exportID = exportID;
				atom = Select(*reinterpret_cast<const Header*>(stream), binding, common, frame);
				point = 0;
				stream += sizeof(Header);
				continue;
			}
			if (type == 2) {
				stream += reinterpret_cast<const Jump*>(stream)->offset;
				continue;
			}
			if (type == 3) { point += stream[4]; stream += sizeof(Header); continue; }
			if (type == 0x1D || type == 0x1E || type == 0x1F) {
				if (atom) { ++frame.unsupported; atom = nullptr; }
				if (type == 0x1F) {
					const auto& chain = *reinterpret_cast<const PoweredChain*>(stream);
					impulses += 6 * chain.count;
					stream += chain.size;
				} else {
					const auto& chain = *reinterpret_cast<const Chain*>(stream);
					impulses += chain.count * (type == 0x1D ? 1 : 3);
					stream += chain.size;
				}
				continue;
			}
			if (type >= 32 || sizes[type] == 255 || counts[type] == 255) { ++frame.unsupported; return; }
			if (atom) {
				if (type == 0x10 || type == 0x12 || type == 0x14) {
					const unsigned n = type == 0x14 ? 2 : 1;
					for (unsigned j = 0; j < n; ++j, ++point) {
						if (point >= atom->count) { ++frame.invalid; break; }
						Row row = common;
						row.point = point;
						row.schema = type;
						const auto& p = atom->Points()[point];
						std::memcpy(row.position, p.position, sizeof(row.position));
						std::memcpy(row.normal, p.normal, sizeof(row.normal));
						row.gap = p.normal[3];
						row.impulse[0] = impulses[j];
						Resolve(row, reinterpret_cast<const Normal*>(stream)[j], impulses[j]);
						Save(frame, row);
					}
				} else if (type == 0x16 || type == 0x17) {
					Row row = common;
					row.kind = kFriction;
					row.schema = type;
					const auto* tangent = reinterpret_cast<const Normal*>(stream);
					const auto* results = type == 0x16 ? reinterpret_cast<const Friction2*>(stream)->results
						: reinterpret_cast<const Friction3*>(stream)->results;
					if (results != atom->frictionResults) { ++frame.invalid; atom = nullptr; }
					else {
						for (unsigned j = 0; j < atom->count; ++j)
							for (unsigned i = 0; i < 3; ++i) row.position[i] += atom->Points()[j].position[i] / atom->count;
						for (unsigned j = 0; j < 2; ++j) { row.impulse[j] = impulses[j]; Resolve(row, tangent[j], impulses[j]); }
						if (type == 0x17) {
							const auto& spin = *reinterpret_cast<const Friction3*>(stream);
							row.impulse[2] = impulses[2];
							const float* angular = row.oursIsA ? spin.angularA : spin.angularB;
							for (unsigned i = 0; i < 3; ++i) row.angularJacobian[i] += angular[i] * impulses[2];
						}
						Save(frame, row);
					}
				} else { ++frame.unsupported; atom = nullptr; }
			}
			impulses += counts[type];
			stream += sizes[type];
		}
		++frame.budget;
	}

	template<unsigned Site>
	static int __cdecl Hook(const void* info, const float* impulses, const std::uint8_t* stream, const void* accumulators)
	{
		if (s_ready.load(std::memory_order_acquire) && s_mail.Active())
			s_mail.Write(GetTickCount(), [&](const Binding& binding, Frame& frame) {
				//0xdef570 exports these solved values before overwriting the stream header
				Scan(binding, frame, impulses, stream,
					reinterpret_cast<const std::uint8_t*>(0x11B9414), reinterpret_cast<const std::uint8_t*>(0x11B9434));
			});
		return s_original[Site](info, impulses, stream, accumulators);
	}

	bool InitHooks()
	{
		if (s_attempted) return s_ready.load(std::memory_order_acquire);
		s_attempted = true;
		if (!SupportDiagnostics::Enabled()) return false;
		constexpr UInt32 sites[] = {0xD8922A, 0xD9478C, 0xD94950};
		const Export hooks[] = {Hook<0>, Hook<1>, Hook<2>};
		for (auto site : sites) {
			if (*reinterpret_cast<const UInt8*>(site) != 0xE8) {
				Log("support impulses: disabled, unexpected call at %08X", site);
				return false;
			}
		}
		for (unsigned i = 0; i < 3; ++i) {
			if (!s_detours[i].ReplaceCall(sites[i], reinterpret_cast<UInt32>(hooks[i]))) {
				for (unsigned j = 0; j < i; ++j) {
					const auto site = sites[j];
					if (*reinterpret_cast<const UInt8*>(site) == 0xE8
						&& site + 5 + *reinterpret_cast<const SInt32*>(site + 1) == reinterpret_cast<UInt32>(hooks[j]))
						WriteRelCall(site, s_detours[j].GetOverwrittenAddr());
				}
				Log("support impulses: disabled, failed call at %08X", sites[i]);
				return false;
			}
			s_original[i] = reinterpret_cast<Export>(s_detours[i].GetOverwrittenAddr());
		}
		s_ready.store(true, std::memory_order_release);
		Log("support impulses: solved contact recorder ready, export targets %08X/%08X/%08X",
			reinterpret_cast<UInt32>(s_original[0]), reinterpret_cast<UInt32>(s_original[1]), reinterpret_cast<UInt32>(s_original[2]));
		return true;
	}

	void Reset() { s_mail.Reset(); s_totals = Frame(); }

	void Begin(unsigned frame, std::uintptr_t body, std::uintptr_t world, unsigned vehicle, unsigned proxy, Frame& out)
	{
		s_mail.Advance({body, world, vehicle, proxy, frame}, GetTickCount(), out);
		s_totals.exports += out.exports;
		s_totals.matched += out.matched;
		s_totals.normals += out.normals;
		s_totals.friction += out.friction;
		s_totals.truncated += out.truncated;
		s_totals.budget += out.budget;
		s_totals.unsupported += out.unsupported;
		s_totals.invalid += out.invalid;
		s_totals.busy += out.busy;
		s_totals.stale += out.stale;
	}

	void Report(unsigned vehicle, unsigned lossFrame, const Frame& worst)
	{
		const auto& t = s_totals;
		Log("support impulses: %08X exports %u matched %u normals %u friction %u row_drop %u scan_budget %u unsupported %u invalid %u busy %u stale %u ready %u",
			vehicle, t.exports, t.matched, t.normals, t.friction, t.truncated, t.budget, t.unsupported, t.invalid, t.busy, t.stale,
			unsigned(s_ready.load(std::memory_order_acquire)));
		s_totals = Frame();
		Log("support impulses worst: %08X loss_frame %u bind_frame %u available %u age_ms %u exports %u matched %u normals %u friction %u kept %u row_drop %u scan_budget %u unsupported %u invalid %u busy %u stale %u normal_sum %.3f friction_sum %.3f linear %.3f/%.3f/%.3f angular_jacobian %.3f/%.3f/%.3f",
			vehicle, lossFrame, worst.bindFrame, unsigned(worst.available), worst.ageMs, worst.exports, worst.matched, worst.normals,
			worst.friction, worst.count, worst.truncated, worst.budget, worst.unsupported, worst.invalid, worst.busy, worst.stale,
			worst.normalSum, worst.frictionSum, worst.linear[0], worst.linear[1], worst.linear[2],
			worst.angularJacobian[0], worst.angularJacobian[1], worst.angularJacobian[2]);
		for (unsigned i = 0; i < worst.count; ++i) {
			const auto& r = worst.rows[i];
			constexpr float units = HavokUnits::kGameUnitsPerPosition;
			Log("support impulse: %08X loss_frame %u export %u pair %p ground %p kind %s point %u/%u schema %u side %c gap_u %.3f position %.3f/%.3f/%.3f normal %.5f/%.5f/%.5f coefficients %.3f/%.3f/%.3f linear %.3f/%.3f/%.3f angular_jacobian %.3f/%.3f/%.3f",
				vehicle, lossFrame, r.exportID, reinterpret_cast<void*>(r.constraint), reinterpret_cast<void*>(r.ground),
				r.kind == kNormal ? "normal" : "friction", r.point, r.points, r.schema, r.oursIsA ? 'A' : 'B', r.gap * units,
				r.position[0] * units, r.position[1] * units, r.position[2] * units, r.normal[0], r.normal[1], r.normal[2],
				r.impulse[0], r.impulse[1], r.impulse[2], r.linear[0], r.linear[1], r.linear[2],
				r.angularJacobian[0], r.angularJacobian[1], r.angularJacobian[2]);
		}
	}
}
