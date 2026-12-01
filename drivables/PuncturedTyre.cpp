#include "internal/prefix.h"
#include "drivables/PuncturedTyre.h"
#include "drivables/SceneApi.h"
#include "dynamics/TyreDeformation.h"

namespace Drivables::PuncturedTyre
{
	static NiNode* FindNode(NiAVObject* root, NiFixedString& name)
	{
		NiAVObject* object = root ? root->GetObjectByName(&name) : nullptr;
		return object ? object->GetNiNode() : nullptr;
	}

	static NiNode* Measurements(NiNode* rig)
	{
		static NiFixedString name = NiFixedString::Intern("DrvTyreFLRest");
		static NiFixedString generic = NiFixedString::Intern("DrvTyreRest");
		NiNode* rest = FindNode(rig, generic);
		if (!rest) rest = FindNode(rig, name);
		return rest && rest->m_parent == rig
			&& TyreDeformation::Valid(rest->LocalTranslate().x, rest->LocalTranslate().y)
			? rest : nullptr;
	}

	NiNode* Find(NiAVObject* wheel)
	{
		NiNode* node = wheel ? wheel->GetNiNode() : nullptr;
		if (!node) return nullptr;
		static NiFixedString name = NiFixedString::Intern("DrvTyreFLv1");
		static NiFixedString generic = NiFixedString::Intern("DrvTyrev1");
		NiNode* rig = FindNode(node, generic);
		if (!rig) rig = FindNode(node, name);
		return rig && rig->m_parent == node && Measurements(rig) ? rig : nullptr;
	}

	NiNode* FindOnVehicle(NiAVObject* root, int wheel)
	{
		static NiFixedString names[6] = {
			NiFixedString::Intern("WheelFL"), NiFixedString::Intern("WheelFR"),
			NiFixedString::Intern("WheelRL"), NiFixedString::Intern("WheelRR"),
			NiFixedString::Intern("WheelR2L"), NiFixedString::Intern("WheelR2R")
		};
		return wheel >= 0 && wheel < 6 ? Find(FindNode(root, names[wheel])) : nullptr;
	}

	NiNode* FindTruckRig(NiAVObject* root)
	{
		static NiFixedString name = NiFixedString::Intern("WheelFL");
		static NiFixedString legacy = NiFixedString::Intern("DrvTyreFLv1");
		NiNode* wheel = FindNode(root, name);
		NiNode* rig = FindNode(wheel, legacy);
		//the six-wheel parking corrections belong only to the original truck
		return rig && rig->m_parent == wheel && Measurements(rig) ? rig : nullptr;
	}

	float Drop(NiNode* rig, float flat)
	{
		NiNode* rest = Measurements(rig);
		return rest ? TyreDeformation::Drop(rest->LocalTranslate().x,
			rest->LocalTranslate().y, flat) : 0;
	}

	bool WheelRest(NiAVObject* wheel, float& z)
	{
		static NiFixedString name = NiFixedString::Intern("DrvWheelRest");
		NiNode* rest = FindNode(wheel, name);
		if (!rest || rest->m_parent != wheel || !std::isfinite(rest->LocalTranslate().z))
			return false;
		z = rest->LocalTranslate().z;
		return true;
	}

	static TyreDeformation::Shape ShapeOf(NiNode* rig)
	{
		static NiFixedString name = NiFixedString::Intern("DrvTyreShape");
		static NiFixedString droop = NiFixedString::Intern("DrvTyreDroop");
		TyreDeformation::Shape out = TyreDeformation::shape;
		NiNode* node = FindNode(rig, name);
		if (node && node->m_parent == rig) {
			const NiVector3& t = node->LocalTranslate();
			if (std::isfinite(t.x) && t.x >= 0) out.bulge = t.x;
			if (std::isfinite(t.y) && t.y >= 0) out.pinch = t.y;
			if (std::isfinite(t.z) && t.z >= 0) out.flop = t.z;
		}
		node = FindNode(rig, droop);
		if (node && node->m_parent == rig && std::isfinite(node->LocalTranslate().x)
			&& node->LocalTranslate().x >= 0)
			out.droop = node->LocalTranslate().x;
		return out;
	}

	float HalfWidth(NiNode* rig)
	{
		NiNode* rest = Measurements(rig);
		float width = rest ? rest->LocalTranslate().z : 0;
		return std::isfinite(width) && width > 0 ? width : 0;
	}

	static NiNode* State(NiNode* rig)
	{
		static NiFixedString name = NiFixedString::Intern("DrvTyreFLState");
		static NiFixedString generic = NiFixedString::Intern("DrvTyreState");
		NiNode* state = FindNode(rig, generic);
		if (!state) state = FindNode(rig, name);
		return state && state->m_parent == rig ? state : nullptr;
	}

	float CurrentDrop(NiAVObject* wheel)
	{
		NiNode* rig = Find(wheel);
		NiNode* state = State(rig);
		return state ? Drop(rig, state->LocalTranslate().x) : 0;
	}

	float SupportRadius(NiAVObject* wheel, float radius, float)
	{
		NiNode* rig = Find(wheel);
		NiNode* rest = Measurements(rig);
		NiNode* state = State(rig);
		if (!rest || !state) return radius;
		//read the published pose, including relaxation, not the requested damage state
		float authored = rest->LocalTranslate().x;
		float angle = state->LocalTranslate().z;
		const auto& rotation = wheel->WorldRotate();
		return radius - authored + TyreDeformation::RadialSupport(authored,
			rest->LocalTranslate().y, state->LocalTranslate().x, state->LocalTranslate().y,
			std::sin(angle), std::cos(angle), rotation.cr[2][0], rotation.cr[2][2]);
	}

	float Contact(NiNode* rig, float flat, const NiVector3& point, const NiVector3& normal)
	{
		NiNode* rest = Measurements(rig);
		NiNode* wheel = rig ? rig->m_parent : nullptr;
		if (!rest || !wheel) return 0;
		float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
		float scale = wheel->m_transformWorld.scale;
		if (!std::isfinite(length) || length < 0.1f || !std::isfinite(scale) || scale < 0.001f)
			return 0;
		NiVector3 up = { normal.x / length, normal.y / length, normal.z / length };
		const NiMatrix33& rotation = wheel->WorldRotate();
		float local[3];
		for (int i = 0; i < 3; i++)
			local[i] = rotation.cr[0][i] * up.x + rotation.cr[1][i] * up.y + rotation.cr[2][i] * up.z;
		float radial = std::hypot(local[0], local[2]);
		if (!std::isfinite(radial) || radial < 0.1f) return 0;
		const NiVector3& axle = wheel->m_transformWorld.translate;
		float distance = ((axle.x - point.x) * up.x + (axle.y - point.y) * up.y
			+ (axle.z - point.z) * up.z) / scale;
		//project the ground plane into the tyre's radial plane, including the lower sidewall
		distance = (distance - std::fabs(local[1]) * rest->LocalTranslate().z) / radial;
		return TyreDeformation::Contact(rest->LocalTranslate().x, rest->LocalTranslate().y, flat, distance);
	}

	bool Apply(NiNode* rig, float flat, float contact, const NiVector3& normal)
	{
		NiNode* rest = Measurements(rig);
		NiNode* wheel = rig ? rig->m_parent : nullptr;
		NiNode* state = State(rig);
		if (!rest || !wheel || !state) return false;
		static NiFixedString legacy[TyreDeformation::kSegments] = {
			NiFixedString::Intern("DrvTyreFL00"), NiFixedString::Intern("DrvTyreFL01"),
			NiFixedString::Intern("DrvTyreFL02"), NiFixedString::Intern("DrvTyreFL03"),
			NiFixedString::Intern("DrvTyreFL04"), NiFixedString::Intern("DrvTyreFL05"),
			NiFixedString::Intern("DrvTyreFL06"), NiFixedString::Intern("DrvTyreFL07"),
			NiFixedString::Intern("DrvTyreFL08"), NiFixedString::Intern("DrvTyreFL09"),
			NiFixedString::Intern("DrvTyreFL10"), NiFixedString::Intern("DrvTyreFL11"),
			NiFixedString::Intern("DrvTyreFL12"), NiFixedString::Intern("DrvTyreFL13"),
			NiFixedString::Intern("DrvTyreFL14"), NiFixedString::Intern("DrvTyreFL15")
		};
		static NiFixedString generic[TyreDeformation::kSegments] = {
			NiFixedString::Intern("DrvTyre00"), NiFixedString::Intern("DrvTyre01"),
			NiFixedString::Intern("DrvTyre02"), NiFixedString::Intern("DrvTyre03"),
			NiFixedString::Intern("DrvTyre04"), NiFixedString::Intern("DrvTyre05"),
			NiFixedString::Intern("DrvTyre06"), NiFixedString::Intern("DrvTyre07"),
			NiFixedString::Intern("DrvTyre08"), NiFixedString::Intern("DrvTyre09"),
			NiFixedString::Intern("DrvTyre10"), NiFixedString::Intern("DrvTyre11"),
			NiFixedString::Intern("DrvTyre12"), NiFixedString::Intern("DrvTyre13"),
			NiFixedString::Intern("DrvTyre14"), NiFixedString::Intern("DrvTyre15")
		};
		NiNode* bones[TyreDeformation::kSegments] = {};
		bones[0] = FindNode(rig, generic[0]);
		NiFixedString* names = bones[0] ? generic : legacy;
		if (!bones[0]) bones[0] = FindNode(rig, names[0]);
		if (!bones[0] || bones[0]->m_parent != rig) return false;
		//every deformed pose scales this bone; an untouched or repaired rig needs no pass
		if (TyreDeformation::Unit(flat) == 0 && bones[0]->m_transformLocal.scale == 1) {
			state->LocalTranslate() = { 0, 0, 0 };
			return true;
		}
		for (int i = 1; i < TyreDeformation::kSegments; i++) {
			bones[i] = FindNode(rig, names[i]);
			if (!bones[i] || bones[i]->m_parent != rig) return false;
		}
		//the engine's world rotation includes steering, wheel spin and the hull's slope
		const NiMatrix33& rotation = wheel->WorldRotate();
		float upX = rotation.cr[0][0] * normal.x + rotation.cr[1][0] * normal.y
			+ rotation.cr[2][0] * normal.z;
		float upZ = rotation.cr[0][2] * normal.x + rotation.cr[1][2] * normal.y
			+ rotation.cr[2][2] * normal.z;
		float normalLength = std::hypot(upX,upZ);
		if (!std::isfinite(normalLength) || normalLength < .1f) { contact = 0; upX = 0; upZ = 1; }
		float radius = rest->LocalTranslate().x, bead = rest->LocalTranslate().y;
		TyreDeformation::Shape tyre = ShapeOf(rig);
		for (int i = 0; i < TyreDeformation::kSegments; i++) {
			auto pose = TyreDeformation::Segment(i, radius, bead, flat, contact, upX, upZ, tyre);
			bones[i]->LocalTranslate() = { pose.x, pose.y, pose.z };
			bones[i]->m_transformLocal.scale = pose.scale;
		}
		state->LocalTranslate() = { TyreDeformation::Unit(flat),
			TyreDeformation::Unit(flat) > 0 ? TyreDeformation::Unit(contact) : 0, std::atan2(upX,upZ) };
		UpdateSceneObject((UInt8*)rig);
		return true;
	}

	bool Blend(NiNode* rig, float flat, float contact, const NiVector3& normal, float dt)
	{
		NiNode* state = State(rig);
		if (!state) return false;
		return Apply(rig, flat, TyreDeformation::BlendContact(state->LocalTranslate().y, contact, dt), normal);
	}
}
