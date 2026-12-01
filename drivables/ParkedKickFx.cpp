#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "ParkedKickFx.h"
#include "ParkedKick.h"
#include "VehicleDamageFrame.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "Log.h"
#include <map>
#include <cmath>

namespace Drivables
{
	bool AnySessionDriving(UInt32 refID);
	//a parked hull is keyframed, nothing copies the body back into the node, so a
	//roll or pitch written on the root local rotation is purely visual. the base is
	//recaptured whenever someone else rewrote the root so the kick never compounds
	namespace ParkedKickFx
	{
		struct Entry
		{
			ParkedKick::State spring;
			NiMatrix33 base;
			NiMatrix33 written;
			bool haveBase = false;
		};

		static std::map<UInt32, Entry> s_entries;
		static UInt32 s_logs = 0;

		//ownership needs exact equality; the sdk comparison tolerates small foreign edits
		static bool SameRotation(const NiMatrix33& a, const NiMatrix33& b)
		{
			for (int r = 0; r < 3; r++)
				for (int c = 0; c < 3; c++)
					if (a.cr[r][c] != b.cr[r][c]) return false;
			return true;
		}

		static bool Eligible(TESObjectREFR* veh)
		{
			return veh && veh->parentCell && !veh->GetDisabled()
				&& OneBody::IsHull(veh->refID) && !AnySessionDriving(veh->refID)
				&& !OneBody::IsBumped(veh->refID);
		}

		float Strength(float hitDamage)
		{
			if (!(hitDamage > 0)) return 0;
			float strength = hitDamage / 40.0f;
			return strength < 0.15f ? 0.15f : strength > 1.0f ? 1.0f : strength;
		}

		void Hit(TESObjectREFR* veh, const NiVector3& pos, float strength)
		{
			if (!Eligible(veh) || !(strength > 0)) return;
			DamageFrame frame;
			if (!BuildDamageFrame(veh, frame)) return;
			NiVector3 local = DamageFrameLocal(frame, pos, true);
			Entry& entry = s_entries[veh->refID];
			ParkedKick::Hit(entry.spring, local.x, local.y, strength,
				(frame.box.maxX - frame.box.minX) * 0.5f, frame.box.maxY);
			s_logs++;
			if (s_logs <= 40 || (s_logs % 50) == 0)
				Log("kick: %08X strength %.2f local %.0f/%.0f rates %.2f/%.2f", veh->refID,
					strength, local.x, local.y, entry.spring.rollRate, entry.spring.pitchRate);
		}

		void Update(float dt)
		{
			if (s_entries.empty()) return;
			for (auto it = s_entries.begin(); it != s_entries.end();) {
				TESForm* form = LookupForm(it->first);
				TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)form : nullptr;
				NiAVObject* root = veh ? (NiAVObject*)GetVehicleNode(veh) : nullptr;
				Entry& entry = it->second;
				if (!root || !Eligible(veh)) {
					if (root && entry.haveBase
						&& SameRotation(root->m_transformLocal.rotate, entry.written)) {
						root->m_transformLocal.rotate = entry.base;
						UpdateSceneObject((UInt8*)root);
					}
					it = s_entries.erase(it);
					continue;
				}
				NiMatrix33& rotate = root->m_transformLocal.rotate;
				if (!entry.haveBase || !SameRotation(rotate, entry.written)) {
					entry.base = rotate;
					entry.haveBase = true;
				}
				if (!ParkedKick::Update(entry.spring, dt)) {
					rotate = entry.base;
					UpdateSceneObject((UInt8*)root);
					it = s_entries.erase(it);
					continue;
				}
				//pitch about the left axis, roll about the forward axis, both in the car frame
				float cp = cosf(-entry.spring.pitch), sp = sinf(-entry.spring.pitch);
				float cr = cosf(-entry.spring.roll), sr = sinf(-entry.spring.roll);
				NiMatrix33 pitch, roll, kick, result;
				pitch.cr[0][0] = cp; pitch.cr[0][1] = 0; pitch.cr[0][2] = sp;
				pitch.cr[1][0] = 0; pitch.cr[1][1] = 1; pitch.cr[1][2] = 0;
				pitch.cr[2][0] = -sp; pitch.cr[2][1] = 0; pitch.cr[2][2] = cp;
				roll.cr[0][0] = 1; roll.cr[0][1] = 0; roll.cr[0][2] = 0;
				roll.cr[1][0] = 0; roll.cr[1][1] = cr; roll.cr[1][2] = -sr;
				roll.cr[2][0] = 0; roll.cr[2][1] = sr; roll.cr[2][2] = cr;
				kick = roll;
				kick *= pitch;
				result = entry.base;
				result *= kick;
				rotate = result;
				entry.written = result;
				UpdateSceneObject((UInt8*)root);
				++it;
			}
		}

		void Forget(UInt32 refID)
		{
			s_entries.erase(refID);
		}

		void Reset()
		{
			s_entries.clear();
		}
	}

}
