#pragma once

#include <algorithm>
#include <cstdint>

namespace Drivables::CowboyLasso {
	//toggling the whole skeleton back on would also enable collisions suppressed before pickup
	class CarryState {
		static constexpr UInt32 kNodes = 512;
		static constexpr UInt32 kDraw = NiAVObject::kNiFlag_AlwaysDraw | NiAVObject::kNiFlag_IgnoreFade;
		static constexpr UInt8 kNoCollision = hkpWorldObject::kFilterFlag_NoCollision;

		struct Change {
			NiAVObject* object;
			bhkWorldObject* shell;
			std::uintptr_t body;
			UInt32 added;
			UInt32 removed;
		};

		Change changes[kNodes];
		UInt32 count = 0;
		NiNode* root = nullptr;
		bhkCharacterController* controller = nullptr;
		bhkWorldObject* proxy = nullptr;
		std::uintptr_t phantom = 0;
		float gravity = 0;
		bool hidden = false;

		//hold changed objects until restoration so replacements cannot reuse their addresses
		void ForgetTree()
		{
			while (count) {
				auto& entry = changes[--count];
				NiReplaceObject(&entry.object, nullptr);
				NiReplaceObject(&entry.shell, nullptr);
			}
			NiReplaceObject(&root, nullptr);
		}

		static std::uintptr_t Suppress(bhkWorldObject* shell)
		{
			auto* body = shell ? (hkpWorldObject*)shell->refObject : nullptr;
			if (!body || (body->filterFlags & kNoCollision)) return 0;
			body->filterFlags |= kNoCollision;
			if (body->pWorld) shell->UpdateCollisionFilter();
			return (std::uintptr_t)body;
		}

		static void Restore(bhkWorldObject* shell, std::uintptr_t owned)
		{
			auto* body = shell ? (hkpWorldObject*)shell->refObject : nullptr;
			if (!owned || (std::uintptr_t)body != owned || !(body->filterFlags & kNoCollision)) return;
			body->filterFlags &= ~kNoCollision;
			if (body->pWorld) shell->UpdateCollisionFilter();
		}

		void Visit(NiAVObject* object, unsigned depth, bool release)
		{
			if (!object || depth > 12 || (!release && count == kNodes)) return;
			NiNode* node = object->GetNiNode();
			auto* shell = node && node->m_collisionObject ? node->m_collisionObject->worldObj : nullptr;
			auto id = (std::uintptr_t)object;
			if (release) {
				auto* item = std::lower_bound(changes, changes + count, id,
					[](const Change& change, std::uintptr_t key) { return (std::uintptr_t)change.object < key; });
				if (item != changes + count && item->object == object) {
					object->m_flags = (object->m_flags & ~item->added) | item->removed;
					if (shell == item->shell) Restore(shell, item->body);
				}
			} else {
				UInt32 add = hidden ? (depth ? 0 : NiAVObject::kNiFlag_Hidden) : kDraw;
				UInt32 remove = hidden ? 0 : NiAVObject::kNiFlag_Culled;
				Change change = {nullptr, nullptr, 0, add & ~object->m_flags, remove & object->m_flags};
				object->m_flags = (object->m_flags | add) & ~remove;
				change.body = Suppress(shell);
				if (change.added || change.removed || change.body) {
					NiReplaceObject(&change.object, object);
					if (change.body) NiReplaceObject(&change.shell, shell);
					changes[count++] = change;
				}
			}
			if (node) {
				for (UInt16 i = 0; i < node->m_children.Size(); ++i)
					Visit(node->m_children[i], depth + 1, release);
			}
		}

	public:
		void Hold(Actor* actor, bool hide)
		{
			NiNode* live = actor->GetRefNiNode();
			if (!live) return;
			if (root != live || hidden != hide) {
				if (root == live) Visit(live, 0, true);
				ForgetTree();
				NiReplaceObject(&root, live);
				hidden = hide;
				Visit(live, 0, false);
				std::sort(changes, changes + count, [](const Change& a, const Change& b) { return (std::uintptr_t)a.object < (std::uintptr_t)b.object; });
			}
			auto* cc = (bhkCharacterController*)GetCharCtrl(actor);
			if (!cc) return;
			auto* shell = cc->chrPhantom;
			if (shell != proxy || (shell && (std::uintptr_t)shell->refObject != phantom)) {
				NiReplaceObject(&proxy, shell);
				phantom = Suppress(shell);
			}
			if (actor->GetDead()) return;
			if (controller != cc || cc->gravityMult != 0) {
				NiReplaceObject(&controller, cc);
				gravity = cc->gravityMult;
			}
			cc->velocity.x = cc->velocity.y = cc->velocity.z = 0;
			ResetFallTime(actor, (UInt8*)cc);
			cc->gravityMult = 0;
		}

		void Release(Actor* actor)
		{
			if (!root) return;
			if (actor) {
				NiNode* live = actor->GetRefNiNode();
				if (root == live) Visit(live, 0, true);
				auto* cc = (bhkCharacterController*)GetCharCtrl(actor);
				if (cc && controller == cc && cc->gravityMult == 0)
					cc->gravityMult = gravity;
				if (cc && cc->chrPhantom == proxy) Restore(proxy, phantom);
			}
			ForgetTree();
			NiReplaceObject(&controller, nullptr);
			NiReplaceObject(&proxy, nullptr);
			phantom = 0;
		}
	};
}
