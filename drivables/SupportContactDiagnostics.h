#pragma once
#include <cstdint>

class TESObjectREFR;
class hkpRigidBody;
namespace HavokContact { struct Point; }
namespace SupportContactDiagnostic { struct FrameContacts; }

namespace Drivables::SupportContactDiagnostics
{
	void Bind(TESObjectREFR* vehicle, unsigned proxyRefID, hkpRigidBody* body,
		unsigned frame, unsigned filterInfo);
	void Reset();
	void Capture(const hkpRigidBody* ours, const hkpRigidBody* ground,
		const HavokContact::Point* point, bool oursIsA, bool baselineReject,
		bool priorReject, bool toi);
	void Update(unsigned frame);
	void CopyFrame(unsigned frame, std::uintptr_t body, std::uintptr_t world,
		unsigned vehicle, unsigned proxy, SupportContactDiagnostic::FrameContacts& out);
}
