#include "HorseResumeTrace.h"

#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "ActorAnimationApi.h"
#include "Log.h"
#include <chrono>
#include <initializer_list>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>

namespace Drivables {
	UInt32 DrivablesFrame();
}

namespace HorseResumeTrace {
	constexpr unsigned kFrames = 2048, kClips = 96, kLayers = 8;
	constexpr float kSeconds = 10;
	using Token = std::uintptr_t;

	struct Point {
		float x, y, z;
	};

	struct Physics {
		Token controller;
		unsigned support;
		float gravity, fall;
		Point velocity;
	};

	struct Joint {
		Token node;
		Point world;
		float local[9];
	};

	enum Bone {
		ThighL,
		ThighR,
		CalfL,
		CalfR,
		HockL,
		HockR,
		FootL,
		FootR,
		ToeL,
		ToeR,
		FrontL,
		FrontR,
		Saddle,
		Bones
	};

	struct Pose {
		Token root;
		Joint joints[Bones];
	};

	struct Contribution {
		unsigned priority;
		float normalized, ease;
	};

	struct Layer {
		Token sequence;
		unsigned clip, state;
		float sample, weight;
		Contribution joints[HockL];
	};

	struct Stack {
		Token manager, idle;
		unsigned count, truncated;
		Layer layers[kLayers];
	};

	struct FootPlacement {
		Token controller;
		unsigned available, enabled, active, easing, pending;
		float offset;
	};

	static FootPlacement Feet(const Actor* actor)
	{
		const auto* foot = actor->ragDollController;
		if (!foot) return {};
		return {Token(foot), foot->footIKAvailable, foot->footIKEnabled, foot->footIKActive,
			foot->footIKEasingOut, foot->footIKPendingEaseOut, foot->footIKPelvisOffset};
	}

	struct Frame {
		unsigned number, initial, holds, corrections, visuals, beforeCalls, afterCalls;
		float elapsed, dt;
		Physics player, horse;
		FootPlacement horseFeet, riderFeet;
		Point origin, rider, pelvis;
		Pose before, after;
		Stack mountLayers, riderLayers;
	};

	static unsigned s_horse, s_rider, s_count, s_serial, s_clips;
	static float s_elapsed;
	static Frame s_rows[kFrames];
	static char s_names[kClips][260];

	bool Active(unsigned horse)
	{
		return s_horse && s_horse == horse;
	}

	static Frame* Current()
	{
		if (!s_horse) return nullptr;
		unsigned frame = Drivables::DrivablesFrame();
		if (s_count && !s_rows[s_count - 1].initial && s_rows[s_count - 1].number == frame) return &s_rows[s_count - 1];
		if (s_count == kFrames) return nullptr;
		auto& row = s_rows[s_count++];
		row = {};
		row.number = frame;
		row.elapsed = s_elapsed;
		return &row;
	}

	static Physics Read(const bhkCharacterController* cc)
	{
		if (!cc) return {};
		return {Token(cc), cc->surfaceInfo.supportedState, cc->gravityMult, cc->fallTimeElapsed,
			{cc->velocity.x, cc->velocity.y, cc->velocity.z}};
	}

	void Controller(unsigned rider, const bhkCharacterController* cc)
	{
		if (!s_horse || rider != s_rider || !cc) return;
		if (auto* row = Current()) {
			if (!row->holds || cc->gravityMult != 0) row->player = Read(cc);
			++row->holds;
			if (cc->gravityMult != 0) ++row->corrections;
		}
	}

	void Update(TESObjectREFR* horse, float dt)
	{
		if (!s_horse || !horse || horse->refID != s_horse) return;
		if (s_elapsed >= kSeconds || s_count == kFrames) {
			End(s_elapsed >= kSeconds ? "complete" : "capacity");
			return;
		}
		if (auto* row = Current()) {
			if (horse->IsActor())
				row->horse = Read((bhkCharacterController*)Drivables::GetCharCtrl((Actor*)horse));
			row->dt = dt;
			if (std::isfinite(dt) && dt > 0) s_elapsed += dt;
		}
	}

	static NiFixedString* Names()
	{
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 L Thigh"), NiFixedString::Intern("Bip01 R Thigh"),
			NiFixedString::Intern("Bip01 L Calf"), NiFixedString::Intern("Bip01 R Calf"),
			NiFixedString::Intern("Bip01 L HorseLink"), NiFixedString::Intern("Bip01 R HorseLink"),
			NiFixedString::Intern("Bip01 L Foot"), NiFixedString::Intern("Bip01 R Foot"),
			NiFixedString::Intern("Bip01 L Toe0"), NiFixedString::Intern("Bip01 R Toe0"),
			NiFixedString::Intern("Bip01 L Finger0"), NiFixedString::Intern("Bip01 R Finger0"),
			NiFixedString::Intern("DrvHorseSaddle")};
		static_assert(sizeof(names) / sizeof(*names) == Bones);
		return names;
	}

	static Point Position(const NiVector3& v)
	{
		return {v.x, v.y, v.z};
	}

	void Terrain(unsigned horse, NiNode* root, bool after)
	{
		if (!s_horse || horse != s_horse || !root) return;
		auto* row = Current();
		if (!row) return;
		//keep the first incoming pose and the last published one across repeated camera calls
		if (after) ++row->afterCalls;
		else if (row->beforeCalls++) return;
		auto& pose = after ? row->after : row->before;
		pose.root = Token(root);
		auto* names = Names();
		for (unsigned i = 0; i < Bones; ++i) {
			auto& joint = pose.joints[i];
			auto* node = root->GetObjectByName(&names[i]);
			if (!node) {
				joint = {};
				continue;
			}
			joint.node = Token(node);
			joint.world = Position(node->m_transformWorld.translate);
			std::memcpy(joint.local, node->m_transformLocal.rotate.cr, sizeof(joint.local));
		}
	}

	static unsigned Clip(const char* name)
	{
		if (!name) return 0;
		constexpr auto limit = sizeof(s_names[0]) - 1;
		for (unsigned i = 1; i < s_clips; ++i)
			if (!std::strncmp(s_names[i], name, limit)) return i;
		if (s_clips == kClips) return 0;
		auto id = s_clips++;
		std::strncpy(s_names[id], name, limit);
		s_names[id][limit] = 0;
		return id;
	}

	static void Layers(Stack& out, AnimData* data, TESObjectREFR* owner)
	{
		out = {};
		if (!data || data->actor != owner || !data->controllerMngr) return;
		auto* manager = data->controllerMngr;
		out.manager = Token(manager);
		if (data->idleAnim) out.idle = Token(data->idleAnim->agSequence);
		//the private idle layers share the leg blend but have no movement slot
		const auto& sequences = manager->sequences;
		if (!sequences.data || sequences.firstFreeEntry > sequences.capacity || sequences.firstFreeEntry > 2048) {
			out.truncated = 1;
			return;
		}
		auto* names = Names();
		unsigned active = 0;
		for (unsigned i = 0; i < sequences.firstFreeEntry; ++i) {
			auto* seq = sequences.data[i];
			if (!seq || seq->manager != manager || !seq->state) continue;
			if (++active > 32) {
				out.truncated = 1;
				return;
			}
			if (!seq->controlledBlocks || !seq->idTags || seq->numControlledBlocks > 256) {
				out.truncated = 1;
				continue;
			}
			Layer* layer = nullptr;
			for (unsigned b = 0; b < seq->numControlledBlocks; ++b) {
				auto* name = seq->idTags[b].m_kAVObjectName.Get();
				unsigned bone = 0;
				while (bone < HockL && names[bone].Get() != name) ++bone;
				if (bone == HockL) continue;
				if (!layer) {
					if (out.count == kLayers) {
						out.truncated = 1;
						return;
					}
					layer = &out.layers[out.count++];
					layer->sequence = Token(seq);
					layer->clip = Clip(seq->sequenceName);
					layer->state = seq->state;
					layer->sample = seq->lastScaledTime;
					layer->weight = seq->weight;
					for (auto& joint : layer->joints) joint = {0, -1, -1};
				}
				const auto& block = seq->controlledBlocks[b];
				auto* blend = block.blendInterpolator;
				if (!blend || !blend->interpArray || blend->arraySize > 32 || block.blendIdx >= blend->arraySize) continue;
				const auto& item = blend->interpArray[block.blendIdx];
				if (!item.interpolator || item.interpolator != block.interpolator) continue;
				layer->joints[bone] = {item.priority, item.normalizedWeight, item.easeSpinner};
			}
		}
	}

	void Visual(TESObjectREFR* horse, Actor* rider, AnimData* mount, AnimData* body)
	{
		if (!horse || !rider || !s_horse || horse->refID != s_horse || rider->refID != s_rider) return;
		auto* row = Current();
		if (!row) return;
		++row->visuals;
		if (horse->IsActor()) row->horseFeet = Feet((Actor*)horse);
		row->riderFeet = Feet(rider);
		row->origin = Position(horse->position);
		row->rider = Position(rider->position);
		Layers(row->mountLayers, mount, horse);
		Layers(row->riderLayers, body, rider);
		static NiFixedString pelvis = NiFixedString::Intern("Bip01 Pelvis");
		auto* node = body && body->actor == rider && body->nSceneRoot ? body->nSceneRoot->GetObjectByName(&pelvis) : nullptr;
		row->pelvis = node ? Position(node->m_transformWorld.translate) : Point{};
	}

	static void WritePoint(FILE* file, Point point)
	{
		std::fprintf(file, ",%.5f,%.5f,%.5f", point.x, point.y, point.z);
	}

	static void Write(FILE* file, const Frame& row, bool header)
	{
		constexpr const char* labels[] = {"thigh_l", "thigh_r", "calf_l", "calf_r", "hock_l", "hock_r", "foot_l", "foot_r", "toe_l", "toe_r", "front_l", "front_r", "saddle"};
		static_assert(sizeof(labels) / sizeof(*labels) == Bones);
		if (header)
			std::fputs("frame,initial,seconds,dt,visuals,before_calls,after_calls,holds,gravity_corrections,horse_x,horse_y,horse_z,rider_x,rider_y,rider_z,pelvis_x,pelvis_y,pelvis_z", file);
		else {
			std::fprintf(file, "%u,%u,%.6f,%.6f,%u,%u,%u,%u,%u", row.number, row.initial, row.elapsed, row.dt, row.visuals,
				row.beforeCalls, row.afterCalls, row.holds, row.corrections);
			WritePoint(file, row.origin);
			WritePoint(file, row.rider);
			WritePoint(file, row.pelvis);
		}
		for (unsigned i = 0; i < 2; ++i) {
			const char* tag = i ? "rider" : "horse";
			const auto& physics = i ? row.player : row.horse;
			const auto& feet = i ? row.riderFeet : row.horseFeet;
			const auto& stack = i ? row.riderLayers : row.mountLayers;
			if (header) {
				for (auto* key : {"controller", "support", "gravity", "fall", "vx", "vy", "vz", "manager", "special", "layers", "truncated",
						 "ik_controller", "ik_available", "ik_enabled", "ik_active", "ik_easing", "ik_pending", "ik_offset"})
					std::fprintf(file, ",%s_%s", tag, key);
			} else {
				std::fprintf(file, ",%llu,%u,%.5f,%.5f", (unsigned long long)physics.controller, physics.support, physics.gravity, physics.fall);
				WritePoint(file, physics.velocity);
				std::fprintf(file, ",%llu,%llu,%u,%u", (unsigned long long)stack.manager, (unsigned long long)stack.idle, stack.count, stack.truncated);
				std::fprintf(file, ",%llu,%u,%u,%u,%u,%u,%.6f", (unsigned long long)feet.controller, feet.available,
					feet.enabled, feet.active, feet.easing, feet.pending, feet.offset);
			}
			for (unsigned j = 0; j < kLayers; ++j) {
				const auto& layer = stack.layers[j];
				if (header) {
					for (auto* key : {"sequence", "clip", "state", "sample", "weight"})
						std::fprintf(file, ",%s_%u_%s", tag, j, key);
				} else
					std::fprintf(file, ",%llu,%u,%u,%.6g,%.6g", (unsigned long long)layer.sequence,
						layer.clip, layer.state, layer.sample, layer.weight);
				for (unsigned bone = 0; bone < HockL; ++bone) {
					const auto& joint = layer.joints[bone];
					if (header) {
						for (auto* key : {"priority", "normalized", "ease"})
							std::fprintf(file, ",%s_%u_%s_%s", tag, j, labels[bone], key);
					} else
						std::fprintf(file, ",%u,%.6g,%.6g", joint.priority, joint.normalized, joint.ease);
				}
			}
		}
		for (unsigned i = 0; i < 2; ++i) {
			const char* tag = i ? "after" : "before";
			const auto& pose = i ? row.after : row.before;
			if (header) std::fprintf(file, ",%s_root", tag);
			else std::fprintf(file, ",%llu", (unsigned long long)pose.root);
			for (unsigned j = 0; j < Bones; ++j) {
				if (header) {
					for (auto* key : {"node", "x", "y", "z", "r00", "r01", "r02", "r10", "r11", "r12", "r20", "r21", "r22"})
						std::fprintf(file, ",%s_%s_%s", tag, labels[j], key);
				} else {
					const auto& joint = pose.joints[j];
					std::fprintf(file, ",%llu", (unsigned long long)joint.node);
					WritePoint(file, joint.world);
					for (float value : joint.local) std::fprintf(file, ",%.7g", value);
				}
			}
		}
		std::fputc('\n', file);
	}

	void End(const char* reason)
	{
		if (!s_horse) return;
		unsigned id = s_horse;
		s_horse = 0;
		auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		char path[128];
		std::snprintf(path, sizeof(path), "drivables_horse_resume_%lld_%u.csv", (long long)stamp, ++s_serial);
		bool saved = false;
		if (FILE* file = std::fopen(path, "w")) {
			std::fprintf(file, "#horse_resume,2\n#horse,%08X\n#rider,%08X\n#end,%s\n#rows,%u\n", id, s_rider, reason, s_count);
			for (unsigned i = 1; i < s_clips; ++i) {
				std::fprintf(file, "#clip,%u,\"", i);
				for (const char* p = s_names[i]; *p; ++p) {
					if (*p == '"') std::fputc('"', file);
					std::fputc(*p == '\r' || *p == '\n' ? ' ' : *p, file);
				}
				std::fputs("\"\n", file);
			}
			Write(file, s_rows[0], true);
			for (unsigned i = 0; i < s_count; ++i) Write(file, s_rows[i], false);
			bool ok = !std::ferror(file);
			saved = std::fclose(file) == 0 && ok;
		}
		Log("horse resume: %s %s rows %u end %s", saved ? "saved" : "SAVE FAILED", path, s_count, reason);
	}

	void Begin(TESObjectREFR* horse, unsigned rider)
	{
		End("replaced");
		s_horse = horse->refID;
		s_rider = rider;
		s_count = 0;
		s_clips = 1;
		s_elapsed = 0;
		Terrain(s_horse, horse->GetRefNiNode(), false);
		if (auto* row = Current()) {
			row->origin = Position(horse->position);
			if (horse->IsActor()) row->horseFeet = Feet((Actor*)horse);
			row->initial = 1;
		}
		Log("horse resume: recording %08X for %.0f seconds", s_horse, kSeconds);
	}
}
#endif
