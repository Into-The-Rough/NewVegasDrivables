#include "nvse/GameAPI.h"
#include "CrowdSprites.h"
#include "CrowdSpriteLayout.h"
#include "SpriteBatch.h"
#include <cmath>
#include <cstdio>

namespace Drivables::CrowdSprites
{
	using namespace CrowdSpriteLayout;
	using CrowdFigures::Role;

	constexpr float kShadowSize = 95.0f;
	constexpr unsigned kShadowQuads = 3000;

	static SpriteBatch* s_sheets[kSheets] = {};
	static char s_paths[kSheets][64] = {};
	static unsigned s_prepared = 0;
	static SpriteBatch s_shadow("meshes\\drivables\\crowd\\crowd_shadow.nif", { 1, 1, 1.0f, 0.0f, 0.0f }, kShadowQuads);

	static SpriteBatch& Sheet(unsigned i)
	{
		if (!s_sheets[i]) {
			snprintf(s_paths[i], sizeof s_paths[i], "meshes\\drivables\\crowd\\crowd_sheet_%u.nif", i);
			s_sheets[i] = new SpriteBatch(s_paths[i], { kColumns, kColumns, kCellWorld, kPivotV, kCellStep }, kQuadsPerSheet);
		}
		return *s_sheets[i];
	}

	bool Prepare()
	{
		while (s_prepared < kSheets) {
			if (!Sheet(s_prepared).Prepare()) return false;
			++s_prepared;
		}
		if (s_prepared == kSheets) {
			s_shadow.Prepare();
			++s_prepared;
		}
		return true;
	}

	bool Attach(NiNode* parent)
	{
		if (!parent) return false;
		if (s_prepared <= kSheets) {
			if (s_prepared < kSheets) {
				if (Sheet(s_prepared).Attach(parent)) ++s_prepared;
			} else {
				s_shadow.Attach(parent);
				++s_prepared;
			}
			return false;
		}
		bool ok = true;
		for (unsigned i = 0; i < kSheets; i++) ok &= Sheet(i).Attach(parent);
		s_shadow.Attach(parent);
		return ok;
	}

	void Begin()
	{
		for (unsigned i = 0; i < kSheets; i++) Sheet(i).Begin();
		s_shadow.Begin();
	}

	//the far sprites carry idle, cheer, sit and rise; sitting down is the rise played backwards,
	//running and ducking only happen near the camera, so far away they read as idle
	void Draw(const Spectator& s)
	{
		if (s.figure >= kFigures) return;
		Role role = s.role;
		bool reverse = false;
		if (role == CrowdFigures::SitDown) { role = CrowdFigures::Rise; reverse = true; }
		const Run* run = &kRuns[s.figure][role];
		if (!run->frames) run = &kRuns[s.figure][CrowdFigures::Idle];
		if (!run->frames || !(run->seconds > 0)) return;
		bool loop = role == CrowdFigures::Idle || role == CrowdFigures::Cheer || role == CrowdFigures::Sit || run == &kRuns[s.figure][CrowdFigures::Idle];
		float t = std::isfinite(s.time) ? s.time / run->seconds : 0;
		unsigned frame;
		if (loop) {
			t -= floorf(t);
			frame = (unsigned)(t * run->frames) % run->frames;
		}
		else {
			t = t < 0 ? 0 : t > 1 ? 1 : t;
			frame = (unsigned)(t * (run->frames - 1) + 0.5f);
			if (reverse) frame = run->frames - 1 - frame;
		}
		float turns = Sheet(0).ViewTurns(s.position, s.heading);
		unsigned angle = (unsigned)floorf(turns * kAngles + 0.5f) % kAngles;
		unsigned cell = run->base + frame * kAngles + angle;
		unsigned sheet = cell / kCellsPerSheet;
		if (sheet < kSheets) Sheet(sheet).Add(s.position, cell % kCellsPerSheet, s.scale);
	}

	void Shadow(const NiVector3& position, float scale)
	{
		s_shadow.AddGround(position, 0, kShadowSize * scale);
	}

	void End()
	{
		for (unsigned i = 0; i < kSheets; i++) Sheet(i).End();
		s_shadow.End();
	}

	void Clear()
	{
		s_prepared = 0;
		for (unsigned i = 0; i < kSheets; i++) if (s_sheets[i]) s_sheets[i]->Clear();
		s_shadow.Clear();
	}
}
