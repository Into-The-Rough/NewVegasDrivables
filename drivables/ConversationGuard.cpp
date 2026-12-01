#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameProcess.h"
#include "ConversationGuard.h"

namespace Drivables {
	constexpr char kDialoguePackageType = 0x1C;
	constexpr unsigned kDialoguePartnerOffset = 0xB0;
	constexpr unsigned kConversationScan = 512;

	//a dialogue package keeps a raw pointer to its partner, HighProcess::Update reads it each pass (0x8F0C83 via 0x9EE040
	//at +0xB0 for package type 0x1C), so an actor someone is talking to is never deleted from under them
	bool InConversationWith(Actor* doomed)
	{
		ProcessManager* pm = ProcessManager::Get();
		if (!pm || !doomed) return false;
		unsigned walked = 0;
		for (auto n = pm->highActors.Head(); n && walked++ < kConversationScan; n = n->next) {
			Actor* other = n->data;
			if (!other || other == doomed || !other->baseProcess) continue;
			TESPackage* package = other->baseProcess->GetCurrentPackage();
			if (package && package->type == kDialoguePackageType
				&& *reinterpret_cast<Actor**>(reinterpret_cast<UInt8*>(package) + kDialoguePartnerOffset) == doomed)
				return true;
		}
		return false;
	}
}
