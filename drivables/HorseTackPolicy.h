#pragma once

#include <cstdint>
#include <map>

namespace HorseTackPolicy
{
	enum LoadFinishAction : std::uint8_t
	{
		kLoadFinishNone,
		kLoadFinishKeep,
		kLoadFinishClear,
		kLoadFinishRestore,
	};

	class LoadState
	{
	public:
		void BeginAttempt()
		{
			m_attempt = true;
			m_callback = false;
			m_record = false;
		}

		void CallbackStarted()
		{
			m_callback = true;
			m_record = false;
		}

		bool ClaimRecord()
		{
			if (m_record) return false;
			m_record = true;
			return true;
		}

		bool SyntheticNewGame()
		{
			if (!m_attempt) return false;
			m_callback = false;
			m_record = false;
			return true;
		}

		LoadFinishAction Finish(bool succeeded)
		{
			if (!m_attempt) return kLoadFinishNone;
			LoadFinishAction action = !succeeded ? kLoadFinishRestore
				: m_callback ? kLoadFinishKeep : kLoadFinishClear;
			Reset();
			return action;
		}

		void Reset()
		{
			m_attempt = false;
			m_callback = false;
			m_record = false;
		}

	private:
		bool m_attempt = false;
		bool m_callback = false;
		bool m_record = false;
	};

	inline std::uint32_t RecordEntrySize(std::uint32_t version)
	{
		return version == 1 ? 4 : version == 2 ? 5 : 0;
	}

	inline bool RecordShapeValid(std::uint32_t version, std::uint32_t length,
		std::uint32_t count, std::uint32_t maxCount)
	{
		std::uint32_t entrySize = RecordEntrySize(version);
		return entrySize && length >= 4 && count <= maxCount
			&& count == (length - 4) / entrySize
			&& (length - 4) % entrySize == 0;
	}

	inline bool SerializedVisibilityValid(std::uint32_t version, std::uint8_t value)
	{
		return version == 1 || (version == 2 && value <= 1);
	}

	inline bool RootPublished(std::uint32_t expected, std::uint32_t current)
	{
		return expected && current == expected;
	}

	class State
	{
	public:
		bool SetTack(std::uint32_t refID, bool visible, bool defaultVisible)
		{
			if (!refID) return false;
			if (visible == defaultVisible) return m_overrides.erase(refID) != 0;
			auto found = m_overrides.find(refID);
			if (found != m_overrides.end() && found->second == visible) return false;
			m_overrides[refID] = visible;
			return true;
		}

		bool Import(std::uint32_t refID, bool visible)
		{
			if (!refID) return false;
			auto found = m_overrides.find(refID);
			if (found != m_overrides.end() && found->second == visible) return false;
			m_overrides[refID] = visible;
			return true;
		}

		bool Visible(std::uint32_t refID, bool defaultVisible) const
		{
			auto found = m_overrides.find(refID);
			return found == m_overrides.end() ? defaultVisible : found->second;
		}

		bool HasOverride(std::uint32_t refID) const
		{
			return m_overrides.find(refID) != m_overrides.end();
		}

		bool OverrideVisible(std::uint32_t refID, bool& visible) const
		{
			auto found = m_overrides.find(refID);
			if (found == m_overrides.end()) return false;
			visible = found->second;
			return true;
		}

		bool Forget(std::uint32_t refID)
		{
			return m_overrides.erase(refID) != 0;
		}

		void Clear() { m_overrides.clear(); }
		std::size_t Size() const { return m_overrides.size(); }
		const std::map<std::uint32_t, bool>& Overrides() const { return m_overrides; }

	private:
		std::map<std::uint32_t, bool> m_overrides;
	};

	enum RecordLoadStatus : std::uint8_t
	{
		kRecordLoaded,
		kRecordDuplicate,
		kRecordUnsupported,
		kRecordMalformed,
	};

	struct RecordLoadResult
	{
		RecordLoadStatus status = kRecordUnsupported;
		std::uint32_t loaded = 0;
		std::uint32_t count = 0;
	};

	template <class Writer>
	inline void WriteRecordBody(Writer& writer, const State& state)
	{
		writer.Write32(static_cast<std::uint32_t>(state.Size()));
		for (const auto& entry : state.Overrides()) {
			writer.Write32(entry.first);
			writer.Write8(entry.second ? 1 : 0);
		}
	}

	template <class Reader, class Remember>
	inline RecordLoadResult ReadRecordBody(Reader& reader, LoadState& loadState,
		State& state, std::uint32_t version, std::uint32_t length,
		std::uint32_t maxCount, Remember remember)
	{
		if (!loadState.ClaimRecord())
			return { kRecordDuplicate, 0, 0 };
		if (version != 1 && version != 2)
			return { kRecordUnsupported, 0, 0 };
		if (length < 4)
			return { kRecordMalformed, 0, 0 };
		std::uint32_t count = reader.Read32();
		if (!RecordShapeValid(version, length, count, maxCount))
			return { kRecordMalformed, 0, count };
		std::uint32_t loaded = 0;
		for (std::uint32_t i = 0; i < count; i++) {
			std::uint32_t refID = reader.Read32();
			std::uint8_t visible = version == 1 ? 0 : reader.Read8();
			if (!SerializedVisibilityValid(version, visible)) continue;
			std::uint32_t resolved = 0;
			if (!reader.ResolveRefID(refID, resolved) || !resolved) continue;
			if (!state.HasOverride(resolved) && state.Size() >= maxCount) continue;
			if (state.Import(resolved, visible != 0)) loaded++;
			remember(resolved);
		}
		return { kRecordLoaded, loaded, count };
	}
}
