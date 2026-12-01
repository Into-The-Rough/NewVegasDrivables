#include <windows.h>
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/SkidMarks.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/RiderAnim.h"
#include "drivables/RiderVisualDiag.h"
#include "drivables/Log.h"
#include <intrin.h>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace RiderVisualDiag {
	using Drivables::BicycleRider;

	constexpr float kDistantBone = 256.0f;
	constexpr float kRootGap = 64.0f;
	constexpr float kPivotReach = 256.0f;
	constexpr float kOrthoError = 0.01f;
	constexpr float kSpinPerPass = 25.0f;
	constexpr float kForeignNudge = 15.0f;
	constexpr double kSummarySeconds = 1.0;
	constexpr double kEpisodeDumpSeconds = 1.0;
	constexpr unsigned kEpisodeBurst = 16;
	constexpr unsigned kDistantBoneList = 8;
	constexpr unsigned kRiders = 8;
	constexpr unsigned kTracked = 24;
	constexpr unsigned kSkinShapes = 24;
	constexpr unsigned kBoneLines = 64;

	struct Tracked {
		NiAVObject* node = nullptr;
		NiMatrix33 relPre = {}, relPost = {};
		bool preValid = false, postValid = false;
	};

	struct NodeStat {
		const char* name = nullptr;
		unsigned count[kBoneOutcomes] = {};
		float maxForeign = 0;
		float maxOrtho = 0;
		unsigned logged = 0;
	};

	struct State {
		const BicycleRider* rider = nullptr;
		UInt32 refID = 0;
		UInt64 passes = 0;
		LARGE_INTEGER lastPass = {};
		double sinceSummary = 0;
		double sinceEpisodeDump = 0;
		double lastPassMs = 0;
		void* caller = nullptr;
		UInt32 poseFrame = 0;
		bool baselineLogged = false;
		Tracked tracked[kTracked];
		NodeStat nodes[Drivables::kRiderLedgerBones + 2];
		unsigned nodeCount = 0;
		unsigned notApplied = 0;
		float maxSpread = 0;
		const char* maxSpreadBone = nullptr;
		float maxSpin = 0;
		const char* maxSpinNode = nullptr;
		float maxRootGap = 0, maxPivot = 0, maxOrtho = 0;
		unsigned anomalyPasses = 0;
		unsigned episodePasses = 0;
		unsigned episodeDumps = 0;
		bool inEpisode = false;
		char episodeWhy[160] = {};
	};

	static State s_states[kRiders];
	static LARGE_INTEGER s_frequency = {};

	static State* Find(const BicycleRider& r, bool create)
	{
		for (State& s : s_states)
			if (s.rider == &r) return &s;
		if (!create) return nullptr;
		for (State& s : s_states)
			if (!s.rider) {
				s = State();
				s.rider = &r;
				return &s;
			}
		return nullptr;
	}

	static const char* Name(const NiAVObject* object)
	{
		const char* name = object ? object->GetName() : nullptr;
		return name && name[0] ? name : "?";
	}

	static bool Finite(const NiVector3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

	static float Distance(const NiVector3& a, const NiVector3& b)
	{
		float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
		return sqrtf(x * x + y * y + z * z);
	}

	static float Length(const NiVector3& v) { return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z); }

	//world rotate is row major, local axis i is column i
	static float OrthoError(const NiMatrix33& m)
	{
		float worst = 0;
		for (int i = 0; i < 3; i++)
			for (int j = i; j < 3; j++) {
				float dot = m.cr[0][i] * m.cr[0][j] + m.cr[1][i] * m.cr[1][j] + m.cr[2][i] * m.cr[2][j];
				float error = fabsf(dot - (i == j ? 1.0f : 0.0f));
				if (!(error <= worst)) worst = std::isfinite(error) ? error : 1e30f;
			}
		return worst;
	}

	static float ColumnScale(const NiMatrix33& m, int column)
	{
		return sqrtf(m.cr[0][column] * m.cr[0][column] + m.cr[1][column] * m.cr[1][column]
			+ m.cr[2][column] * m.cr[2][column]);
	}

	static void TransposeMul(const NiMatrix33& a, const NiMatrix33& b, NiMatrix33& out)
	{
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++)
				out.cr[row][col] = a.cr[0][row] * b.cr[0][col] + a.cr[1][row] * b.cr[1][col] + a.cr[2][row] * b.cr[2][col];
	}

	float AngleDegrees(const NiMatrix33& a, const NiMatrix33& b)
	{
		float trace = 0;
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++) trace += a.cr[row][col] * b.cr[row][col];
		float c = (trace - 1.0f) * 0.5f;
		if (!std::isfinite(c)) return 999.0f;
		if (c > 1) c = 1;
		if (c < -1) c = -1;
		return acosf(c) * 57.2957795f;
	}

	static float RotationDegrees(const NiMatrix33& m)
	{
		static const NiMatrix33 identity = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		return AngleDegrees(m, identity);
	}

	static bool UnderRoot(const NiAVObject* object, const NiAVObject* root, unsigned& depth)
	{
		depth = 0;
		for (const NiAVObject* at = object; at && depth < 96; at = at->m_parent, depth++)
			if (at == root) return true;
		return false;
	}

	static void Chain(char* out, size_t size, const NiAVObject* object, const NiAVObject* root)
	{
		int n = 0;
		out[0] = 0;
		unsigned steps = 0;
		for (const NiAVObject* at = object; at && steps < 8; at = at->m_parent, steps++) {
			const NiVector3& t = at->m_transformLocal.translate;
			n += sprintf_s(out + n, size - n, "%s%s[l %.1f/%.1f/%.1f s%.3f f%08X]", steps ? " < " : "", Name(at),
				t.x, t.y, t.z, at->m_transformLocal.scale, at->m_flags);
			if (at == root || n >= (int)size - 96) break;
		}
	}

	//cached nodes are only trusted under the root they were found in
	static void CollectTracked(const BicycleRider& r, const NiNode* root, NiAVObject** out, unsigned& count)
	{
		count = 0;
		auto add = [&](NiAVObject* node) {
			if (node && count < kTracked) out[count++] = node;
		};
		if (root == r.sceneRoot) {
			add(r.visualPivot);
			add(r.motorcycleNonAccum);
		}
		if (root == r.nodesRoot) {
			const NiAVObject* const* nodes = (const NiAVObject* const*)&r.nodes;
			for (unsigned i = 0; i < sizeof(r.nodes) / sizeof(NiAVObject*); i++) add((NiAVObject*)nodes[i]);
		}
		if (root == r.legSceneRoot) {
			const NiAVObject* const* legs = (const NiAVObject* const*)&r.legNodes;
			for (unsigned i = 0; i < sizeof(r.legNodes) / sizeof(NiAVObject*); i++) add((NiAVObject*)legs[i]);
		}
	}

	struct DistantBone {
		const NiAVObject* bone;
		const NiGeometry* shape;
		float fromRoot;
		float fromCamera;
		bool orphan;
	};

	struct SkinScan {
		unsigned shapes = 0, bones = 0, orphans = 0, nonFinite = 0, distantCount = 0;
		float worst = 0;
		const NiAVObject* worstBone = nullptr;
		DistantBone distant[kDistantBoneList];
		const NiGeometry* shape[kSkinShapes];
		const NiAVObject* skinRoot[kSkinShapes];
		unsigned shapeBones[kSkinShapes];
	};

	static void ScanSkins(const NiAVObject* object, const NiNode* root, const NiVector3& camera, SkinScan& scan, unsigned depth)
	{
		if (!object || depth > 64) return;
		if (NiGeometry* shape = ((NiAVObject*)object)->GetNiGeometry()) {
			NiSkinInstance* skin = shape->skinInstance;
			if (!skin || !skin->skinData || !skin->pBones) return;
			//NiSkinData +0x44 bone count, verified at 0xA853C0
			UInt32 bones = *(UInt32*)((UInt8*)skin->skinData + 0x44);
			if (bones > 256) bones = 256;
			if (scan.shapes < kSkinShapes) {
				scan.shape[scan.shapes] = shape;
				scan.skinRoot[scan.shapes] = skin->actorRoot;
				scan.shapeBones[scan.shapes] = bones;
			}
			scan.shapes++;
			for (UInt32 i = 0; i < bones; i++) {
				const NiAVObject* bone = skin->pBones[i];
				if (!bone) continue;
				scan.bones++;
				const NiVector3& at = bone->m_transformWorld.translate;
				unsigned chain = 0;
				bool orphan = !UnderRoot(bone, root, chain);
				if (orphan) scan.orphans++;
				if (!Finite(at) || !std::isfinite(bone->m_transformWorld.scale)) {
					scan.nonFinite++;
					orphan = true;
				}
				float fromRoot = Finite(at) ? Distance(at, root->m_transformWorld.translate) : 1e30f;
				if (fromRoot > scan.worst) {
					scan.worst = fromRoot;
					scan.worstBone = bone;
				}
				if ((fromRoot > kDistantBone || orphan) && scan.distantCount < kDistantBoneList)
					scan.distant[scan.distantCount++] = {bone, shape, fromRoot, Finite(at) ? Distance(at, camera) : 1e30f, orphan};
			}
			return;
		}
		NiNode* node = ((NiAVObject*)object)->GetNiNode();
		if (!node) return;
		for (auto iter = node->m_children.Begin(); iter; ++iter) ScanSkins(*iter, root, camera, scan, depth + 1);
	}

	static NiVector3 CameraWorld()
	{
		auto sceneGraph = *(SceneGraph**)0x11DEB7C;
		NiCamera* camera = sceneGraph ? sceneGraph->camera : nullptr;
		return camera ? camera->m_transformWorld.translate : NiVector3(0, 0, 0);
	}

	static UInt32 CallerRva(void* caller) { return (UInt32)caller - (UInt32)&__ImageBase; }

	static void DumpFull(State& s, const BicycleRider& r, Actor* actor, NiNode* root, const char* phase,
		const SkinScan& scan, NiAVObject** tracked, unsigned trackedCount, const char* why)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		NiVector3 camera = CameraWorld();
		BaseProcess* process = actor->baseProcess;
		const NiVector3& rootAt = root->m_transformWorld.translate;
		Log("riderdiag dump %08X %s pass %llu frame %u site +%X dt %.2fms why [%s]", actor->refID, phase,
			s.passes, s.poseFrame, CallerRva(s.caller), s.lastPassMs, why);
		Log("riderdiag   actor pos %.1f/%.1f/%.1f root %.1f/%.1f/%.1f gap %.1f rootflags %08X rootscale %.3f proc %d parentCell %p 3d %p",
			actor->position.x, actor->position.y, actor->position.z, rootAt.x, rootAt.y, rootAt.z,
			Distance(actor->position, rootAt), root->m_flags, root->m_transformWorld.scale,
			process ? (int)process->processLevel : -1, actor->parentCell, actor->GetRefNiNode());
		Log("riderdiag   target %.1f/%.1f/%.1f valid %d frameLive %d vehicle %08X frame %p visualActive %d ledger %u player %.0f camera %.0f cam %.1f/%.1f/%.1f",
			r.world.x, r.world.y, r.world.z, r.worldValid ? 1 : 0, r.vehicleFrameLive ? 1 : 0, r.vehicleRefID,
			r.vehicleFrame, r.visualActive ? 1 : 0, (unsigned)__popcnt(r.ledger.committed), pc ? Distance(pc->position, rootAt) : -1,
			Distance(camera, rootAt), camera.x, camera.y, camera.z);
		if (r.vehicleFrame) {
			const NiVector3& f = r.vehicleFrame->m_transformWorld.translate;
			Log("riderdiag   vehicle frame %.1f/%.1f/%.1f from target %.1f from root %.1f", f.x, f.y, f.z,
				Distance(f, r.world), Distance(f, rootAt));
		}
		if (r.visualPivot && root == r.sceneRoot) {
			NiNode* pivot = r.visualPivot;
			NiAVObject* parent = pivot->m_parent;
			const NiVector3& l = pivot->m_transformLocal.translate;
			const NiVector3& w = pivot->m_transformWorld.translate;
			Log("riderdiag   pivot %p local %.1f/%.1f/%.1f |%.1f| rot %.1fdeg ortho %.5f scale %.3f world %.1f/%.1f/%.1f parent %s %p world %.1f/%.1f/%.1f from root %.1f ortho %.5f scale %.3f",
				pivot, l.x, l.y, l.z, Length(l), RotationDegrees(pivot->m_transformLocal.rotate),
				OrthoError(pivot->m_transformLocal.rotate), pivot->m_transformLocal.scale, w.x, w.y, w.z,
				Name(parent), parent, parent ? parent->m_transformWorld.translate.x : 0,
				parent ? parent->m_transformWorld.translate.y : 0, parent ? parent->m_transformWorld.translate.z : 0,
				parent ? Distance(parent->m_transformWorld.translate, rootAt) : -1,
				parent ? OrthoError(parent->m_transformWorld.rotate) : -1, parent ? parent->m_transformWorld.scale : -1);
		}
		for (unsigned i = 0; i < trackedCount; i++) {
			NiAVObject* node = tracked[i];
			unsigned depth = 0;
			bool under = UnderRoot(node, root, depth);
			const NiVector3& l = node->m_transformLocal.translate;
			const NiVector3& w = node->m_transformWorld.translate;
			NiMatrix33 rel;
			TransposeMul(root->m_transformWorld.rotate, node->m_transformWorld.rotate, rel);
			Log("riderdiag   node %-18s %p under %d/%u local %.2f/%.2f/%.2f s%.3f rot %.1fdeg ortho %.5f world-target %.1f world-root %.1f wscale %.3f wortho %.5f rel %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f",
				Name(node), node, under ? 1 : 0, depth, l.x, l.y, l.z, node->m_transformLocal.scale,
				RotationDegrees(node->m_transformLocal.rotate), OrthoError(node->m_transformLocal.rotate),
				Distance(w, r.world), Distance(w, rootAt), node->m_transformWorld.scale,
				OrthoError(node->m_transformWorld.rotate), rel.cr[0][0], rel.cr[0][1], rel.cr[0][2], rel.cr[1][0],
				rel.cr[1][1], rel.cr[1][2], rel.cr[2][0], rel.cr[2][1], rel.cr[2][2]);
		}
		const Drivables::RiderBoneLedger& ledger = r.ledger;
		for (unsigned id = 0; id < Drivables::kRiderLedgerBones; id++) {
			UInt32 bit = 1u << id;
			if (!((ledger.claimed | ledger.committed | ledger.previous) & bit)) continue;
			NiAVObject* node = Drivables::RiderLedgerNode(r, id);
			bool fresh = false;
			for (unsigned t = 0; t < trackedCount && !fresh; t++) fresh = node && tracked[t] == node;
			if (!fresh) {
				Log("riderdiag   bone %2u %p not under the current root", id, node);
				continue;
			}
			const NiMatrix33& now = node->m_transformLocal.rotate;
			Log("riderdiag   bone %2u %-18s frame %u (now %u) claimed %d committed %d previous %d restored %d foreign %.2fdeg now-written %.2fdeg now-base %.2fdeg base %.1fdeg ortho base %.5f written %.5f now %.5f",
				id, Name(node), ledger.frame, s.poseFrame, ledger.claimed & bit ? 1 : 0, ledger.committed & bit ? 1 : 0,
				ledger.previous & bit ? 1 : 0, ledger.restored & bit ? 1 : 0, ledger.foreign[id],
				AngleDegrees(now, ledger.written[id]), AngleDegrees(now, ledger.base[id]), RotationDegrees(ledger.base[id]),
				OrthoError(ledger.base[id]), OrthoError(ledger.written[id]), OrthoError(now));
		}
		for (unsigned i = 0; i < s.nodeCount; i++) {
			const NodeStat& n = s.nodes[i];
			Log("riderdiag   bone %-18s restored %u fresh %u sameframe %u new %u untracked %u maxForeign %.2fdeg maxOrtho %.5f",
				n.name ? n.name : "?", n.count[kBoneRestored], n.count[kBoneFresh], n.count[kBoneSameFrame],
				n.count[kBoneNew], n.count[kBoneUntracked], n.maxForeign, n.maxOrtho);
		}
		Log("riderdiag   skin shapes %u bones %u orphans %u nonfinite %u worst %.1f at %s", scan.shapes, scan.bones,
			scan.orphans, scan.nonFinite, scan.worst, Name(scan.worstBone));
		for (unsigned i = 0; i < scan.shapes && i < kSkinShapes; i++) {
			const NiGeometry* shape = scan.shape[i];
			const NiAVObject* skinRoot = scan.skinRoot[i];
			unsigned depth = 0;
			const NiVector3& g = shape->m_transformWorld.translate;
			Log("riderdiag   shape %-28s %p bones %u flags %08X world %.1f/%.1f/%.1f from root %.1f skinroot %s %p under %d from root %.1f",
				Name(shape), shape, scan.shapeBones[i], shape->m_flags, g.x, g.y, g.z, Distance(g, rootAt), Name(skinRoot),
				skinRoot, skinRoot && UnderRoot(skinRoot, root, depth) ? 1 : (skinRoot == root ? 1 : 0),
				skinRoot ? Distance(skinRoot->m_transformWorld.translate, rootAt) : -1);
		}
		char chain[1024];
		for (unsigned i = 0; i < scan.distantCount; i++) {
			const DistantBone& f = scan.distant[i];
			const NiVector3& at = f.bone->m_transformWorld.translate;
			Chain(chain, sizeof chain, f.bone, root);
			Log("riderdiag   distant bone %s %p shape %s from root %.1f from camera %.1f orphan %d world %.1f/%.1f/%.1f s%.3f ortho %.5f chain %s",
				Name(f.bone), f.bone, Name(f.shape), f.fromRoot, f.fromCamera, f.orphan ? 1 : 0, at.x, at.y, at.z,
				f.bone->m_transformWorld.scale, OrthoError(f.bone->m_transformWorld.rotate), chain);
		}
	}

	static void Sample(State& s, BicycleRider& r, Actor* actor, bool post, bool applied)
	{
		NiNode* root = actor->GetRefNiNode();
		const char* phase = post ? (applied ? "post" : "post-skipped") : "pre";
		if (!root) {
			Log("riderdiag %08X %s pass %llu no 3d", actor->refID, phase, s.passes);
			return;
		}
		NiAVObject* tracked[kTracked];
		unsigned trackedCount = 0;
		CollectTracked(r, root, tracked, trackedCount);
		SkinScan scan;
		ScanSkins(root, root, CameraWorld(), scan, 0);
		char why[160];
		int n = 0;
		why[0] = 0;
		auto reason = [&](const char* fmt, auto... args) {
			if (n >= (int)sizeof why - 40) return;
			if (n) why[n++] = ' ';
			n += sprintf_s(why + n, sizeof why - n, fmt, args...);
		};
		float rootGap = Distance(actor->position, root->m_transformWorld.translate);
		if (rootGap > s.maxRootGap) s.maxRootGap = rootGap;
		if (rootGap > kRootGap) reason("rootgap %.0f", rootGap);
		if (scan.worst > s.maxSpread) {
			s.maxSpread = scan.worst;
			s.maxSpreadBone = Name(scan.worstBone);
		}
		if (scan.worst > kDistantBone) reason("farbone %s %.0f", Name(scan.worstBone), scan.worst);
		if (scan.orphans) reason("orphans %u", scan.orphans);
		if (scan.nonFinite) reason("nonfinite %u", scan.nonFinite);
		if (r.visualPivot && root == r.sceneRoot) {
			float pivot = Length(r.visualPivot->m_transformLocal.translate);
			if (!std::isfinite(pivot)) pivot = 1e30f;
			if (pivot > s.maxPivot) s.maxPivot = pivot;
			if (pivot > kPivotReach) reason("pivot %.0f", pivot);
		}
		for (unsigned i = 0; i < trackedCount; i++) {
			NiAVObject* node = tracked[i];
			float ortho = OrthoError(node->m_transformLocal.rotate);
			float worldOrtho = OrthoError(node->m_transformWorld.rotate);
			if (worldOrtho > ortho) ortho = worldOrtho;
			if (ortho > s.maxOrtho) s.maxOrtho = ortho;
			if (ortho > kOrthoError) reason("ortho %s %.3f", Name(node), ortho);
			if (!Finite(node->m_transformWorld.translate)) reason("nan %s", Name(node));
			Tracked* slot = nullptr;
			for (Tracked& t : s.tracked)
				if (t.node == node) {
					slot = &t;
					break;
				}
			if (!slot)
				for (Tracked& t : s.tracked)
					if (!t.node) {
						t = Tracked();
						t.node = node;
						slot = &t;
						break;
					}
			if (!slot) continue;
			NiMatrix33 rel;
			TransposeMul(root->m_transformWorld.rotate, node->m_transformWorld.rotate, rel);
			NiMatrix33& last = post ? slot->relPost : slot->relPre;
			bool& valid = post ? slot->postValid : slot->preValid;
			//a second pass in the frame samples our own output, only the published pose is compared
			if (valid && post) {
				float spin = AngleDegrees(last, rel);
				if (spin > s.maxSpin) {
					s.maxSpin = spin;
					s.maxSpinNode = Name(node);
				}
				if (spin > kSpinPerPass) reason("spin %s %.0f", Name(node), spin);
			}
			last = rel;
			valid = true;
		}
		bool anomaly = n > 0;
		if (anomaly) {
			s.anomalyPasses++;
			if (!s.inEpisode) {
				s.inEpisode = true;
				s.episodePasses = 0;
				s.episodeDumps = 0;
				s.sinceEpisodeDump = kEpisodeDumpSeconds;
				Log("riderdiag %08X episode begins at pass %llu %s [%s]", actor->refID, s.passes, phase, why);
			}
			s.episodePasses++;
			strncpy_s(s.episodeWhy, why, _TRUNCATE);
			if (s.episodeDumps < kEpisodeBurst || s.sinceEpisodeDump >= kEpisodeDumpSeconds) {
				s.episodeDumps++;
				s.sinceEpisodeDump = 0;
				DumpFull(s, r, actor, root, phase, scan, tracked, trackedCount, why);
			}
		} else if (s.inEpisode && post) {
			s.inEpisode = false;
			Log("riderdiag %08X episode ends at pass %llu after %u anomalous passes, last [%s]", actor->refID, s.passes,
				s.episodePasses, s.episodeWhy);
		}
		if (!s.baselineLogged && post && applied) {
			s.baselineLogged = true;
			DumpFull(s, r, actor, root, "baseline", scan, tracked, trackedCount, why[0] ? why : "first applied pass");
		}
	}

	static void Summary(State& s, Actor* actor)
	{
		Log("riderdiag %08X summary passes %llu anomalous %u notApplied %u maxSpread %.1f at %s maxSpin %.1fdeg at %s maxRootGap %.1f maxPivot %.1f maxOrtho %.5f lastdt %.2fms site +%X",
			actor ? actor->refID : s.refID, s.passes, s.anomalyPasses, s.notApplied, s.maxSpread,
			s.maxSpreadBone ? s.maxSpreadBone : "-", s.maxSpin, s.maxSpinNode ? s.maxSpinNode : "-", s.maxRootGap, s.maxPivot,
			s.maxOrtho, s.lastPassMs, CallerRva(s.caller));
		for (unsigned i = 0; i < s.nodeCount; i++) {
			NodeStat& n = s.nodes[i];
			unsigned total = 0;
			for (unsigned c : n.count) total += c;
			if (!total) continue;
			Log("riderdiag %08X   bone %-18s restored %u fresh %u sameframe %u new %u untracked %u maxForeign %.2fdeg maxOrtho %.5f",
				actor ? actor->refID : s.refID, n.name ? n.name : "?", n.count[kBoneRestored], n.count[kBoneFresh],
				n.count[kBoneSameFrame], n.count[kBoneNew], n.count[kBoneUntracked], n.maxForeign, n.maxOrtho);
			unsigned logged = n.logged;
			n = NodeStat{n.name};
			n.logged = logged;
		}
		s.anomalyPasses = 0;
		s.notApplied = 0;
		s.maxSpread = s.maxSpin = s.maxRootGap = s.maxPivot = s.maxOrtho = 0;
		s.maxSpreadBone = s.maxSpinNode = nullptr;
	}

	void PassBegin(BicycleRider& r, Actor* actor, void* caller)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!actor || actor == (Actor*)PlayerCharacter::GetSingleton()) return;
		State* s = Find(r, true);
		if (!s) return;
		if (!s_frequency.QuadPart) QueryPerformanceFrequency(&s_frequency);
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		if (s->refID != actor->refID) {
			if (s->refID) Log("riderdiag rider slot %p changes %08X -> %08X", &r, s->refID, actor->refID);
			*s = State();
			s->rider = &r;
			s->refID = actor->refID;
			Log("riderdiag %08X watch begins, slot %p", actor->refID, &r);
		}
		double elapsed = s->lastPass.QuadPart
			? (double)(now.QuadPart - s->lastPass.QuadPart) / (double)s_frequency.QuadPart
			: 0;
		s->lastPass = now;
		s->lastPassMs = elapsed * 1000.0;
		s->sinceSummary += elapsed;
		s->sinceEpisodeDump += elapsed;
		s->caller = caller;
		s->passes++;
		Sample(*s, r, actor, false, false);
		if (s->sinceSummary >= kSummarySeconds) {
			s->sinceSummary = 0;
			Summary(*s, actor);
		}
	}

	void PassEnd(BicycleRider& r, Actor* actor, bool applied)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!actor || actor == (Actor*)PlayerCharacter::GetSingleton()) return;
		State* s = Find(r, false);
		if (!s || s->refID != actor->refID) return;
		if (!applied) s->notApplied++;
		Sample(*s, r, actor, true, applied);
	}

	void Bone(BicycleRider& r, NiAVObject* node, BoneOutcome outcome, float foreignDegrees, UInt32 poseFrame)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		State* s = Find(r, false);
		if (!s || !node || outcome >= kBoneOutcomes) return;
		s->poseFrame = poseFrame;
		const char* name = Name(node);
		NodeStat* stat = nullptr;
		for (unsigned i = 0; i < s->nodeCount; i++)
			if (s->nodes[i].name == name || (s->nodes[i].name && !strcmp(s->nodes[i].name, name))) {
				stat = &s->nodes[i];
				break;
			}
		if (!stat && s->nodeCount < sizeof s->nodes / sizeof s->nodes[0]) {
			stat = &s->nodes[s->nodeCount++];
			*stat = NodeStat();
			stat->name = name;
		}
		if (!stat) return;
		stat->count[outcome]++;
		if (foreignDegrees > stat->maxForeign) stat->maxForeign = foreignDegrees;
		float ortho = OrthoError(node->m_transformLocal.rotate);
		if (ortho > stat->maxOrtho) stat->maxOrtho = ortho;
		//a small refused restore is someone nudging our written bone, the stacking signature
		bool nudged = outcome == kBoneFresh && foreignDegrees > 0.001f && foreignDegrees < kForeignNudge;
		if ((nudged || outcome == kBoneUntracked || ortho > kOrthoError) && stat->logged < kBoneLines) {
			stat->logged++;
			Log("riderdiag %08X bone %s outcome %u foreign %.3fdeg local now %.1fdeg ortho %.5f frame %u",
				s->refID, name, (unsigned)outcome, foreignDegrees, RotationDegrees(node->m_transformLocal.rotate), ortho,
				poseFrame);
		}
	}

	void Forget(BicycleRider& r)
	{
		State* s = Find(r, false);
		if (!s) return;
		if (s->refID) {
			Summary(*s, nullptr);
			Log("riderdiag %08X watch ends after %llu passes", s->refID, s->passes);
		}
		*s = State();
	}
}
