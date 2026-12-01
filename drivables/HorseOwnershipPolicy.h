#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include "HorseExperiencePolicy.h"
#include "HorseAffinitySave.h"

namespace HorseOwnershipPolicy
{
	constexpr std::size_t kNameCapacity = 32;
	constexpr HorseAffinityPolicy::Stage kNamingStage = HorseAffinityPolicy::Familiar;

	enum Possession : std::uint8_t
	{
		kOwned = 1,
		kStolen = 2,
	};

	enum Interaction : std::uint8_t
	{
		kRide,
		kClaim,
		kSteal,
	};

	enum Command : std::uint8_t
	{
		kCommandFree,
		kCommandFollow,
		kCommandWait,
	};

	struct Entry
	{
		std::uint32_t originalOwnerID = 0;
		Possession possession = kOwned;
		char customName[kNameCapacity] = {};
		bool stabled = false;
		Command command = kCommandFree;
		HorseExperiencePolicy::State experience;
		HorseAffinityPolicy::State affinity;
	};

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

	inline bool SerializedPossessionValid(std::uint8_t value)
	{
		return value == kOwned || value == kStolen;
	}

	inline bool SerializedCommandValid(std::uint8_t value)
	{
		return value <= kCommandWait;
	}

	inline bool NameCharacterValid(unsigned char value)
	{
		return (value >= 'A' && value <= 'Z')
			|| (value >= 'a' && value <= 'z')
			|| (value >= '0' && value <= '9')
			|| value == ' ' || value == '\'' || value == '-' || value == '.';
	}

	inline bool CopyName(char (&output)[kNameCapacity], const char* input)
	{
		for (std::size_t i = 0; i < kNameCapacity; i++) output[i] = 0;
		if (!input) return true;
		while (*input == ' ') input++;
		std::size_t length = 0;
		for (; *input; input++) {
			if (!NameCharacterValid(static_cast<unsigned char>(*input))
				|| length + 1 >= kNameCapacity)
				return false;
			output[length++] = *input;
		}
		while (length && output[length - 1] == ' ') output[--length] = 0;
		return true;
	}

	inline bool RecordShapeValid(std::uint32_t version, std::uint32_t length,
		std::uint32_t count, std::uint32_t maxCount)
	{
		const std::uint32_t headerSize = version == 6 ? HorseAffinitySave::kHeaderBytes : version >= 3 ? 12 : 8;
		const std::uint32_t entrySize = version == 1 ? 9
			: version == 2 ? 9 + static_cast<std::uint32_t>(kNameCapacity)
			: version == 3 ? 10 + static_cast<std::uint32_t>(kNameCapacity)
			: version == 4 ? 11 + static_cast<std::uint32_t>(kNameCapacity)
			: version == 5 ? 26 + static_cast<std::uint32_t>(kNameCapacity)
			: version == 6 ? HorseAffinitySave::kRowBytes : 0;
		return entrySize && length >= headerSize && count <= maxCount
			&& count == (length - headerSize) / entrySize
			&& (length - headerSize) % entrySize == 0;
	}

	class State
	{
	public:
		Interaction Classify(std::uint32_t horseRefID, std::uint32_t ownerID,
			bool ownerAllowsPlayer) const
		{
			if (Known(horseRefID)) return kRide;
			if (!ownerID) return kClaim;
			if (ownerAllowsPlayer) return kRide;
			return kSteal;
		}

		bool RecordMount(std::uint32_t horseRefID, std::uint32_t ownerID,
			Possession possession)
		{
			if (!horseRefID) return false;
			auto found = m_horses.find(horseRefID);
			if (found != m_horses.end()) {
				m_lastRidden = horseRefID;
				return false;
			}
			Entry entry;
			entry.experience = HorseExperiencePolicy::Generate(horseRefID);
			entry.affinity = HorseAffinityPolicy::Migrate(entry.experience, m_clock, horseRefID);
			if (possession == kStolen) {
				entry.originalOwnerID = ownerID;
				entry.possession = kStolen;
			}
			m_horses[horseRefID] = entry;
			m_lastRidden = horseRefID;
			return true;
		}

		bool RecordOwned(std::uint32_t horseRefID)
		{
			if (!horseRefID) return false;
			auto found = m_horses.find(horseRefID);
			if (found == m_horses.end()) {
				m_horses[horseRefID] = Entry();
				m_horses[horseRefID].experience = HorseExperiencePolicy::Generate(horseRefID);
				m_horses[horseRefID].affinity = HorseAffinityPolicy::Migrate(m_horses[horseRefID].experience, m_clock, horseRefID);
				m_lastRidden = horseRefID;
				return true;
			}
			bool changed = found->second.possession != kOwned
				|| found->second.originalOwnerID != 0;
			found->second.possession = kOwned;
			found->second.originalOwnerID = 0;
			m_lastRidden = horseRefID;
			return changed;
		}

		bool Import(std::uint32_t horseRefID, std::uint32_t originalOwnerID,
			std::uint8_t possession, const char* customName = nullptr,
			bool stabled = false, std::uint8_t command = kCommandFree)
		{
			if (!horseRefID || !SerializedPossessionValid(possession)
				|| !SerializedCommandValid(command)
				|| m_horses.find(horseRefID) != m_horses.end())
				return false;
			Entry entry;
			entry.experience = HorseExperiencePolicy::Generate(horseRefID);
			entry.affinity = HorseAffinityPolicy::Migrate(entry.experience, m_clock, horseRefID);
			entry.originalOwnerID = originalOwnerID;
			entry.possession = static_cast<Possession>(possession);
			if (entry.possession == kOwned && !CopyName(entry.customName, customName))
				entry.customName[0] = 0;
			entry.stabled = stabled;
			m_horses[horseRefID] = entry;
			if (stabled && command != kCommandFree)
				SetCommand(horseRefID, static_cast<Command>(command));
			return true;
		}

		bool RegisterStable(std::uint32_t horseRefID, std::uint32_t originalOwnerID,
			Possession possession)
		{
			if (!horseRefID || !SerializedPossessionValid(possession)) return false;
			auto found = m_horses.find(horseRefID);
			if (found == m_horses.end()) {
				Entry entry;
				entry.experience = HorseExperiencePolicy::Generate(horseRefID);
				entry.affinity = HorseAffinityPolicy::Migrate(entry.experience, m_clock, horseRefID);
				entry.possession = possession;
				entry.originalOwnerID = possession == kStolen ? originalOwnerID : 0;
				found = m_horses.emplace(horseRefID, entry).first;
			}
			if (found->second.stabled) return false;
			found->second.stabled = true;
			if (!m_activeHorse) m_activeHorse = horseRefID;
			return true;
		}

		bool RemoveStable(std::uint32_t horseRefID)
		{
			auto found = m_horses.find(horseRefID);
			if (found == m_horses.end() || !found->second.stabled) return false;
			found->second.stabled = false;
			found->second.command = kCommandFree;
			if (m_followingHorse == horseRefID) m_followingHorse = 0;
			if (m_activeHorse == horseRefID) {
				m_activeHorse = 0;
				for (const auto& row : m_horses)
					if (row.second.stabled) {
						m_activeHorse = row.first;
						break;
					}
			}
			return true;
		}

		bool SetActiveHorse(std::uint32_t horseRefID)
		{
			if (horseRefID && !IsStabled(horseRefID)) return false;
			m_activeHorse = horseRefID;
			return true;
		}

		bool SetCommand(std::uint32_t horseRefID, Command command)
		{
			if (!SerializedCommandValid(static_cast<std::uint8_t>(command))) return false;
			auto found = m_horses.find(horseRefID);
			if (found == m_horses.end() || !found->second.stabled) return false;
			if (command == kCommandFollow && m_followingHorse
				&& m_followingHorse != horseRefID) {
				auto previous = m_horses.find(m_followingHorse);
				if (previous != m_horses.end()) previous->second.command = kCommandWait;
			}
			bool changed = found->second.command != command;
			found->second.command = command;
			if (command == kCommandFollow) m_followingHorse = horseRefID;
			else if (m_followingHorse == horseRefID) m_followingHorse = 0;
			return changed;
		}

		Command GetCommand(std::uint32_t horseRefID) const
		{
			const Entry* entry = Find(horseRefID);
			return entry && entry->stabled ? entry->command : kCommandFree;
		}

		bool SetCustomName(std::uint32_t horseRefID, const char* customName)
		{
			auto found = m_horses.find(horseRefID);
			if (found == m_horses.end() || found->second.possession != kOwned)
				return false;
			char value[kNameCapacity];
			if (!CopyName(value, customName)) return false;
			for (std::size_t i = 0; i < kNameCapacity; i++)
				found->second.customName[i] = value[i];
			return true;
		}

		bool AwaitsName(std::uint32_t horseRefID) const
		{
			const Entry* entry = Find(horseRefID);
			return entry && entry->stabled && entry->possession == kOwned && !entry->customName[0]
				&& entry->affinity.stage >= kNamingStage;
		}

		const char* CustomName(std::uint32_t horseRefID) const
		{
			const Entry* entry = Find(horseRefID);
			return entry && entry->possession == kOwned && entry->customName[0]
				? entry->customName : nullptr;
		}

		void SetLastRidden(std::uint32_t horseRefID)
		{
			m_lastRidden = horseRefID;
		}

		void ClearLastIf(std::uint32_t horseRefID)
		{
			if (m_lastRidden == horseRefID) m_lastRidden = 0;
		}

		bool Forget(std::uint32_t horseRefID)
		{
			ClearLastIf(horseRefID);
			bool wasActive = m_activeHorse == horseRefID;
			if (m_followingHorse == horseRefID) m_followingHorse = 0;
			if (!m_horses.erase(horseRefID)) return false;
			if (wasActive) {
				m_activeHorse = 0;
				for (const auto& row : m_horses)
					if (row.second.stabled) {
						m_activeHorse = row.first;
						break;
					}
			}
			return true;
		}

		bool Known(std::uint32_t horseRefID) const
		{
			return horseRefID && m_horses.find(horseRefID) != m_horses.end();
		}

		bool IsStolen(std::uint32_t horseRefID) const
		{
			auto found = m_horses.find(horseRefID);
			return found != m_horses.end() && found->second.possession == kStolen;
		}

		bool IsStabled(std::uint32_t horseRefID) const
		{
			const Entry* entry = Find(horseRefID);
			return entry && entry->stabled;
		}

		const Entry* Find(std::uint32_t horseRefID) const
		{
			auto found = m_horses.find(horseRefID);
			return found == m_horses.end() ? nullptr : &found->second;
		}

		void SetExperience(std::uint32_t refID, const HorseExperiencePolicy::State& value)
		{
			auto found = m_horses.find(refID);
			if (found != m_horses.end() && HorseExperiencePolicy::Valid(value)) {
				found->second.experience = value;
				found->second.affinity = HorseAffinityPolicy::Migrate(found->second.experience, m_clock, refID);
			}
		}

		bool SetAffinity(std::uint32_t refID, const HorseExperiencePolicy::State& horse,
			const HorseAffinityPolicy::State& value)
		{
			auto found = m_horses.find(refID);
			if (found == m_horses.end() || !HorseAffinityPolicy::Valid(horse, value, m_clock)) return false;
			found->second.experience = horse;
			found->second.affinity = value;
			return true;
		}

		bool SetBondForDebug(std::uint32_t refID, float percent)
		{
			const auto* entry = Find(refID);
			if (!entry || !entry->stabled || !std::isfinite(percent) || percent < 0 || percent > 100) return false;
			auto horse = entry->experience;
			auto affinity = entry->affinity;
			horse.bond = static_cast<std::uint32_t>(std::lround(double(percent) * 100));
			affinity.progress = 0;
			affinity.stage = HorseAffinityPolicy::StageAt(horse.bond);
			affinity.announced = (std::max)(affinity.announced, affinity.stage);
			return SetAffinity(refID, horse, affinity);
		}

		HorseAffinityPolicy::Change Travel(std::uint32_t refID, HorseAffinityPolicy::Clock units)
		{
			auto found = m_horses.find(refID);
			if (found == m_horses.end() || !found->second.stabled) return {};
			return HorseAffinityPolicy::Add(found->second.experience, found->second.affinity, units);
		}
		HorseAffinityPolicy::Change Care(std::uint32_t refID, HorseAffinityPolicy::Care kind,
			bool completed, bool restored, std::uint32_t gain)
		{
			auto found = m_horses.find(refID);
			if (found == m_horses.end() || !found->second.stabled) return {};
			return HorseAffinityPolicy::CommitCare(found->second.experience, found->second.affinity,
				m_clock, kind, completed, restored, gain);
		}
		HorseAffinityPolicy::Clock Clock() const { return m_clock; }
		bool ReserveSocial(std::uint32_t refID, HorseAffinityPolicy::Clock duration)
		{
			auto found = m_horses.find(refID);
			if (found == m_horses.end() || !found->second.stabled || !duration
				|| duration > HorseAffinityPolicy::kCareCooldown) return false;
			auto& affinity = found->second.affinity;
			if (m_clock < affinity.socialAt || m_clock < affinity.waryUntil) return false;
			affinity.socialAt = m_clock + duration;
			return true;
		}
		void AdvanceClock(HorseAffinityPolicy::Clock elapsed)
		{
			if (elapsed <= HorseAffinityPolicy::kMaximumClock - m_clock) m_clock += elapsed;
		}
		bool SetClock(HorseAffinityPolicy::Clock clock)
		{
			if (clock > HorseAffinityPolicy::kMaximumClock) return false;
			m_clock = clock;
			return true;
		}

		std::uint32_t LastRidden() const { return m_lastRidden; }
		std::uint32_t ActiveHorse() const { return m_activeHorse; }
		std::uint32_t FollowingHorse() const { return m_followingHorse; }
		std::size_t Size() const { return m_horses.size(); }
		std::size_t StableSize() const
		{
			std::size_t count = 0;
			for (const auto& row : m_horses) if (row.second.stabled) count++;
			return count;
		}
		const std::map<std::uint32_t, Entry>& Horses() const { return m_horses; }

		void Clear()
		{
			m_horses.clear();
			m_lastRidden = 0;
			m_activeHorse = 0;
			m_followingHorse = 0;
			m_clock = 0;
		}

	private:
		std::map<std::uint32_t, Entry> m_horses;
		std::uint32_t m_lastRidden = 0;
		std::uint32_t m_activeHorse = 0;
		std::uint32_t m_followingHorse = 0;
		HorseAffinityPolicy::Clock m_clock = 0;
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
		writer.Write32(state.LastRidden());
		writer.Write32(state.ActiveHorse());
		writer.Write32(static_cast<std::uint32_t>(state.Size()));
		HorseAffinitySave::WriteClock(writer, state.Clock());
		for (const auto& row : state.Horses()) {
			writer.Write32(row.first);
			writer.Write32(row.second.originalOwnerID);
			writer.Write8(static_cast<std::uint8_t>(row.second.possession));
			for (std::size_t i = 0; i < kNameCapacity; i++)
				writer.Write8(static_cast<std::uint8_t>(row.second.customName[i]));
			writer.Write8(row.second.stabled ? 1 : 0);
			writer.Write8(static_cast<std::uint8_t>(row.second.command));
			const auto& experience = row.second.experience;
			writer.Write8(experience.speed);
			writer.Write8(experience.endurance);
			writer.Write8(experience.nerve);
			writer.Write32(experience.bond);
			writer.Write32(experience.careCooldownMS);
			writer.Write32(experience.rideMS);
			HorseAffinitySave::Write(writer, row.second.affinity);
		}
	}

	template <class Reader>
	inline RecordLoadResult ReadRecordBody(Reader& reader, LoadState& loadState,
		State& state, std::uint32_t version, std::uint32_t length,
		std::uint32_t maxCount)
	{
		if (!loadState.ClaimRecord()) return { kRecordDuplicate, 0, 0 };
		if (version < 1 || version > HorseAffinitySave::kVersion)
			return { kRecordUnsupported, 0, 0 };
		if (length < (version == 6 ? HorseAffinitySave::kHeaderBytes : version >= 3 ? 12u : 8u))
			return { kRecordMalformed, 0, 0 };
		std::uint32_t lastRidden = reader.Read32();
		std::uint32_t activeHorse = version >= 3 ? reader.Read32() : lastRidden;
		std::uint32_t count = reader.Read32();
		auto clock = version == 6 ? HorseAffinitySave::ReadClock(reader) : 0;
		if (!RecordShapeValid(version, length, count, maxCount))
			return { kRecordMalformed, 0, count };
		if (!state.SetClock(clock)) return { kRecordMalformed, 0, count };
		std::uint32_t resolvedLast = 0;
		if (lastRidden) reader.ResolveRefID(lastRidden, resolvedLast);
		std::uint32_t resolvedActive = 0;
		if (activeHorse) reader.ResolveRefID(activeHorse, resolvedActive);
		std::uint32_t loaded = 0;
		for (std::uint32_t i = 0; i < count; i++) {
			std::uint32_t horseRefID = reader.Read32();
			std::uint32_t ownerID = reader.Read32();
			std::uint8_t possession = reader.Read8();
			char customName[kNameCapacity] = {};
			if (version >= 2) {
				for (std::size_t byte = 0; byte < kNameCapacity; byte++)
					customName[byte] = static_cast<char>(reader.Read8());
				customName[kNameCapacity - 1] = 0;
			}
			std::uint8_t stabled = version >= 3 ? reader.Read8() : 1;
			std::uint8_t command = version >= 4 ? reader.Read8() : kCommandFree;
			HorseExperiencePolicy::State experience = HorseExperiencePolicy::Generate(horseRefID);
			if (version >= 5) {
				experience.speed = reader.Read8();
				experience.endurance = reader.Read8();
				experience.nerve = reader.Read8();
				experience.bond = reader.Read32();
				experience.careCooldownMS = reader.Read32();
				experience.rideMS = reader.Read32();
			}
			HorseAffinityPolicy::State affinity;
			bool affinityValid = true;
			if (version == 6) {
				affinityValid = HorseAffinitySave::Read(reader, affinity)
					&& HorseAffinityPolicy::Valid(experience, affinity, clock);
			} else if (HorseExperiencePolicy::Valid(experience)) {
				affinity = HorseAffinityPolicy::Migrate(experience, clock, horseRefID);
			} else affinityValid = false;
			std::uint32_t resolvedHorse = 0;
			if (!reader.ResolveRefID(horseRefID, resolvedHorse) || !resolvedHorse
				|| !SerializedPossessionValid(possession) || stabled > 1
				|| !SerializedCommandValid(command)
				|| !affinityValid)
				continue;
			std::uint32_t resolvedOwner = 0;
			if (ownerID) reader.ResolveRefID(ownerID, resolvedOwner);
			if (state.Size() >= maxCount) continue;
			if (state.Import(resolvedHorse, resolvedOwner, possession, customName,
				stabled != 0, command)) {
				state.SetAffinity(resolvedHorse, experience, affinity);
				loaded++;
			}
		}
		state.SetLastRidden(resolvedLast);
		if (!state.SetActiveHorse(resolvedActive)) state.SetActiveHorse(0);
		if (!state.ActiveHorse()) {
			for (const auto& row : state.Horses())
				if (row.second.stabled) {
					state.SetActiveHorse(row.first);
					break;
				}
		}
		return { kRecordLoaded, loaded, count };
	}
}
