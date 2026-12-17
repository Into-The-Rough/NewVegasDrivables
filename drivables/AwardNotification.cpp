#include "AwardNotification.h"
#include "Config.h"
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstring>

namespace Drivables {
	extern Config s_cfgGlobal;
}

namespace Drivables::AwardNotification {
	struct Entry {
		uint32_t token = 0;
		Card card;
	};

	static Entry s_queue[16], s_current;
	static uint32_t s_count, s_shown;
	static uint64_t s_serial;
	static float s_age;
	static bool s_acknowledged;
	static Card s_published;
	static SRWLOCK s_lock = SRWLOCK_INIT;
	static std::atomic<uint64_t> s_rendered{0};

	static void Publish(const Card& card)
	{
		AcquireSRWLockExclusive(&s_lock);
		s_published = card;
		ReleaseSRWLockExclusive(&s_lock);
	}

	bool Enqueue(uint32_t token, const char* name, const char* detail)
	{
		if (DismissIfDisabled()) return false;
		if (!token || !name || !detail || s_count == 16 || s_current.token == token) return false;
		for (uint32_t i = 0; i < s_count; ++i)
			if (s_queue[i].token == token) return false;
		Entry entry;
		entry.token = token;
		strncpy_s(entry.card.name, name, _TRUNCATE);
		strncpy_s(entry.card.detail, detail, _TRUNCATE);
		s_queue[s_count++] = entry;
		return true;
	}

	uint32_t TakeShown()
	{
		uint32_t token = s_shown;
		s_shown = 0;
		return token;
	}

	void Update(float dt, bool allowed)
	{
		if (DismissIfDisabled()) return;
		uint64_t rendered = s_rendered.exchange(0);
		if (s_current.token && rendered == s_current.card.serial && !s_acknowledged && !s_shown) {
			s_acknowledged = true;
			s_shown = s_current.token;
		}
		if (!allowed) {
			Publish({});
			return;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (dt > .1f) dt = .1f;
		if (s_current.token && rendered == s_current.card.serial && s_acknowledged) s_age += dt;
		if (s_age >= 6.f) s_current = {};
		if (!s_current.token && s_count && !s_shown) {
			s_current = s_queue[0];
			for (uint32_t i = 1; i < s_count; ++i) s_queue[i - 1] = s_queue[i];
			--s_count;
			s_current.card.serial = ++s_serial;
			s_age = 0;
			s_acknowledged = false;
		}
		if (!s_current.token) {
			Publish({});
			return;
		}
		s_current.card.alpha = s_age > 5.5f ? (6.f - s_age) * 2.f : 1.f;
		Publish(s_current.card);
	}

	bool CurrentCard(Card& card)
	{
		AcquireSRWLockShared(&s_lock);
		card = s_published;
		ReleaseSRWLockShared(&s_lock);
		return card.serial != 0;
	}

	bool HasCard()
	{
		Card card;
		return CurrentCard(card);
	}

	void Rendered(uint64_t serial) { s_rendered.store(serial); }

	bool DismissIfDisabled()
	{
		if (s_cfgGlobal.ridePopups) return false;
		if (s_count || s_current.token || s_shown) Reset();
		return true;
	}

	void Reset()
	{
		s_count = s_shown = 0;
		s_current = {};
		s_age = 0;
		s_acknowledged = false;
		s_rendered.store(0);
		Publish({});
	}
}
