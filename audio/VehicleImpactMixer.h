#pragma once

#include "VehicleImpactProfile.h"

namespace VehicleImpact
{
	constexpr int kMaxPending = 16;
	constexpr int kMaxRequests = 4;
	constexpr int kMaxSuppressed = 24;
	constexpr int kMaxCooldowns = 32;
	constexpr float kMinSeverityGain = 0.25f;

	enum SuppressReason
	{
		kSuppress_BelowFloor,
		kSuppress_SameTargetCooldown,
		kSuppress_GlobalCooldown,
		kSuppress_DuplicateRay,
		kSuppress_BreakSuppressedHit,
		kSuppress_LandingSuppressed,
		kSuppress_ActorBudget,
		kSuppress_VoiceBudget,
		kSuppress_MissingBank,
		kSuppress_TableFull
	};
	const char* SuppressName(int reason);

	struct Contact
	{
		unsigned refID = 0;			//0 = ownerless world geometry
		unsigned baseFormID = 0;
		const char* editorID = nullptr;		//only read during Submit, never retained
		int rawMaterial = -1;
		bool isActor = false;
		bool isLanding = false;
		bool broke = false;
		int destructibleClass = kClass_None;
		float inwardSpeed = 0;
		float energyKJ = 0;
		float distance = 0;			//to the vehicle, ranking tiebreak
		float x = 0, y = 0, z = 0;
	};

	struct VoiceRequest
	{
		int cls = kClass_None;
		ImpactKind kind = kImpact_Tap;
		int rawMaterial = -1;
		bool engineTier = false;
		const char* folder = nullptr;		//owned by the profile, null for the engine tier
		float gain = 1.0f;
		float speed = 0;
		float energyKJ = 0;
		unsigned key = 0;
		float x = 0, y = 0, z = 0;
	};

	struct Suppressed
	{
		SuppressReason reason = kSuppress_BelowFloor;
		ImpactKind kind = kImpact_Tap;
		int cls = kClass_None;
		unsigned key = 0;
	};

	struct Frame
	{
		VoiceRequest requests[kMaxRequests];
		int requestCount = 0;
		bool vehicleKnock = false;
		float vehicleKnockGain = 0;
		bool vehicleCrash = false;
		float vehicleCrashGain = 0;
		bool chassis = false;
		float chassisGain = 0;
		Suppressed suppressed[kMaxSuppressed];
		int suppressedCount = 0;
	};

	unsigned OwnerlessKey(int material, float x, float y, float z, float grid);
	int Classify(const Contact& contact, const ImpactProfile& profile);
	ImpactKind SeverityKind(const Contact& contact, const ImpactProfile& profile);
	float SeverityGain(float speed, const ImpactProfile& profile);

	class Dispatcher
	{
	public:
		void SetProfile(const ImpactProfile* profile);
		void SetBanks(const ImpactProfile* banks, unsigned classMask) { m_banks = banks; m_classMask = classMask; }
		const ImpactProfile& Banks(int cls) const { return m_banks && cls >= 0 && cls < kClass_BankCount && (m_classMask & (1u << cls)) ? *m_banks : *m_profile; }
		void BeginFrame(float dt);
		void Submit(const Contact& contact);
		void EndFrame(Frame& frame);
		void Clear();

		const ImpactProfile* Profile() const { return m_profile; }
		int PendingCount() const { return m_pendingCount; }

	private:
		struct Pending
		{
			unsigned key = 0;
			int cls = kClass_None;
			ImpactKind kind = kImpact_Tap;
			int rawMaterial = -1;
			bool materialTier = false;		//classified by material alone, per-material banks may win
			float speed = 0;
			float energyKJ = 0;
			float distance = 0;
			float x = 0, y = 0, z = 0;
		};

		struct Cooldown
		{
			unsigned key = 0;
			float remaining = 0;
		};

		bool CooldownActive(unsigned key) const;
		void StartCooldown(unsigned key);
		void AddSuppressed(SuppressReason reason, ImpactKind kind, int cls, unsigned key);
		static int Rank(const Pending& event);

		const ImpactProfile* m_profile = nullptr;
		const ImpactProfile* m_banks = nullptr;
		unsigned m_classMask = 0;
		Pending m_pending[kMaxPending];
		int m_pendingCount = 0;
		Cooldown m_cooldowns[kMaxCooldowns];
		float m_globalRemaining = 0;
		Suppressed m_suppressed[kMaxSuppressed];
		int m_suppressedCount = 0;
	};
}
