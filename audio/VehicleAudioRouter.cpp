#include "VehicleAudioRouter.h"

#include <cmath>

namespace VehicleAudio
{
	bool ShouldSubmitGain(float last, float next, bool force, bool first)
	{
		if (force || first) return true;
		bool nextMute = next <= kMuteThreshold;
		bool lastMute = last <= kMuteThreshold;
		if (nextMute != lastMute) return true;
		if (nextMute) return false;
		float ratio = next > last ? next / last : last / next;
		return ratio > kGainDeadbandRatio;
	}

	bool ShouldSubmitSpeed(float last, float next, bool force, bool first)
	{
		if (force || first) return true;
		if (!(last > 0)) return true;
		return fabsf(next - last) / last > kSpeedDeadband;
	}

	void VoiceRouter::Configure(const AudioDevice& device)
	{
		m_device = device;
		m_loopGain = 1.0f;
		for (int slot = 0; slot < kMaxSlots; slot++) m_slots[slot] = Slot();
		for (int drain = 0; drain < kDrainSlots; drain++) m_drainSlots[drain] = Drain();
		m_retainedSlot = -1;
		m_lastFailedPath = nullptr;
		ResetCounters();
	}

	void VoiceRouter::ResetCounters()
	{
		m_peakVoices = 0;
		m_submissions = 0;
		m_acquisitions = 0;
		m_failures = 0;
		m_continuousFailures = 0;
		m_audibleCuts = 0;
		m_audibleStarts = 0;
		m_drains = 0;
	}

	void VoiceRouter::Stop(int slot, float lastGain)
	{
		if (slot < kMaxVoices && lastGain > kAudibleCutGain) m_audibleCuts++;
		if (m_device.stop) m_device.stop(m_device.context, slot);
	}

	//a loop that was audible is held silent in a drain slot until DirectSound has mixed out zero
	void VoiceRouter::Release(int slot)
	{
		Slot& entry = m_slots[slot];
		if (entry.live) {
			int drain = -1;
			bool needsDrain = slot < kMaxVoices && m_device.move && m_device.setGain
				&& (entry.lastGain > kMuteThreshold
					|| (entry.wasAudible && entry.silentSeconds < kDrainSeconds));
			if (needsDrain)
				for (int index = 0; index < kDrainSlots && drain < 0; index++)
					if (!m_drainSlots[index].live) drain = index;
			if (drain >= 0) {
				float alreadySilent = entry.silentSeconds;
				if (entry.lastGain > kMuteThreshold) {
					m_device.setGain(m_device.context, slot, 0);
					m_submissions++;
					alreadySilent = 0;
				}
				m_device.move(m_device.context, slot, kMaxSlots + drain);
				m_drainSlots[drain].live = true;
				m_drainSlots[drain].settled = false;
				m_drainSlots[drain].elapsed = alreadySilent;
				m_drains++;
			}
			else Stop(slot, entry.lastGain);
		}
		const char* failed = entry.failedPath;
		float retryCooldown = entry.retryCooldown;
		unsigned char retryStage = entry.retryStage;
		entry = Slot();
		entry.failedPath = failed;
		entry.retryCooldown = retryCooldown;
		entry.retryStage = retryStage;
		if (m_retainedSlot == slot) m_retainedSlot = -1;
	}

	//both two calls and kDrainSeconds of silence must pass before stopping a drained voice
	void VoiceRouter::SettleDrains(float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		for (int index = 0; index < kDrainSlots; index++) {
			Drain& drain = m_drainSlots[index];
			if (!drain.live) continue;
			drain.elapsed += dt;
			if (!drain.settled) {
				drain.settled = true;
				continue;
			}
			if (drain.elapsed < kDrainSeconds) continue;
			Stop(kMaxSlots + index, 0);
			drain = Drain();
		}
	}

	void VoiceRouter::RefreshPlaying()
	{
		for (int slot = 0; slot < kMaxVoices; slot++) {
			Slot& entry = m_slots[slot];
			if (!entry.live || entry.playingObserved) continue;
			if (!m_device.isPlaying || m_device.isPlaying(m_device.context, slot)) {
				entry.playingObserved = true;
				entry.arrivalRamp = 0;
			}
		}
	}

	unsigned VoiceRouter::PlayingMask() const
	{
		unsigned mask = 0;
		for (int slot = 0; slot < kMaxVoices; slot++)
			if (m_slots[slot].live && m_slots[slot].playingObserved)
				mask |= 1u << slot;
		return mask;
	}

	int VoiceRouter::PendingDrains() const
	{
		int count = 0;
		for (int index = 0; index < kDrainSlots; index++)
			if (m_drainSlots[index].live) count++;
		return count;
	}

	void VoiceRouter::ReleaseAll()
	{
		for (int slot = 0; slot < kMaxSlots; slot++) Release(slot);
		m_retainedSlot = -1;
	}

	void VoiceRouter::StopAll()
	{
		for (int slot = 0; slot < kMaxSlots; slot++) {
			if (m_slots[slot].live) Stop(slot, m_slots[slot].lastGain);
			m_slots[slot] = Slot();
		}
		for (int index = 0; index < kDrainSlots; index++) {
			if (m_drainSlots[index].live) Stop(kMaxSlots + index, 0);
			m_drainSlots[index] = Drain();
		}
		m_retainedSlot = -1;
	}

	int VoiceRouter::ActiveVoices() const
	{
		int count = 0;
		for (int slot = 0; slot < kMaxVoices; slot++)
			if (m_slots[slot].live) count++;
		return count;
	}

	bool VoiceRouter::RetainedPlaying()
	{
		if (m_retainedSlot < 0 || !m_device.isPlaying) return false;
		return m_device.isPlaying(m_device.context, m_retainedSlot);
	}

	void VoiceRouter::Apply(const Frame& frame, float loopGain, float dt, bool settleDrains)
	{
		if (!std::isfinite(loopGain)) loopGain = 0;
		loopGain = fmaxf(0, fminf(1.0f, loopGain));
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		bool envelopeChanged = loopGain != m_loopGain;
		m_loopGain = loopGain;
		if (settleDrains) SettleDrains(dt);
		for (int slot = 0; slot < kMaxVoices; slot++) {
			Slot& entry = m_slots[slot];
			if (entry.live && entry.lastGain <= kMuteThreshold && entry.silentSeconds < 10.0f)
				entry.silentSeconds += dt;
		}
		if (frame.retainedGainValid && m_retainedSlot >= 0) {
			Slot& retained = m_slots[m_retainedSlot];
			if (ShouldSubmitGain(retained.lastGain, frame.retainedGain, false, false)) {
				if (m_device.setGain) m_device.setGain(m_device.context, m_retainedSlot, frame.retainedGain);
				retained.lastGain = frame.retainedGain;
				m_submissions++;
			}
		}
		if (frame.releaseRetained && m_retainedSlot >= 0) Release(m_retainedSlot);

		for (int slot = 0; slot < kMaxVoices; slot++) {
			const Voice& voice = frame.voices[slot];
			Slot& entry = m_slots[slot];
			if (!voice.active || !voice.path) {
				if (entry.live) Release(slot);
				entry.failedPath = nullptr;
				entry.retryCooldown = 0;
				entry.retryStage = 0;
				continue;
			}
			if (!entry.live || entry.path != voice.path) {
				if (entry.live) Release(slot);
				//quick first retry catches one-off blips, then slow capped backoff recovers longer outages
				if (entry.failedPath == voice.path) {
					entry.retryCooldown -= dt;
					if (entry.retryCooldown > 0) continue;
				} else {
					entry.failedPath = nullptr;
					entry.retryCooldown = 0;
					entry.retryStage = 0;
				}
				if (!m_device.acquire || !m_device.acquire(m_device.context, slot, voice.path, true)) {
					entry.failedPath = voice.path;
					if (entry.retryStage == 0) {
						entry.retryStage = 1;
						entry.retryCooldown = kAcquireRetryFastSeconds;
					} else if (entry.retryStage == 1) {
						entry.retryStage = 2;
						entry.retryCooldown = kAcquireRetrySlowSeconds;
					} else {
						entry.retryCooldown = kAcquireRetryMaxSeconds;
					}
					m_lastFailedPath = voice.path;
					m_failures++;
					m_continuousFailures++;
					continue;
				}
				entry.failedPath = nullptr;
				entry.retryCooldown = 0;
				entry.retryStage = 0;
				entry.live = true;
				entry.fresh = true;
				entry.path = voice.path;
				entry.lastGain = 0;
				entry.lastSpeed = voice.speed;
				entry.silentSeconds = 0;
				entry.wasAudible = false;
				m_acquisitions++;
				if (m_device.setGain) m_device.setGain(m_device.context, slot, 0);
				if (m_device.setSpeed) m_device.setSpeed(m_device.context, slot, voice.speed);
				if (m_device.play) m_device.play(m_device.context, slot);
				m_submissions += 2;
				bool playingNow = !m_device.isPlaying || m_device.isPlaying(m_device.context, slot);
				entry.playingObserved = playingNow;
				entry.speedConfirmed = playingNow;
				entry.arrivalRamp = playingNow ? 1.0f : 0;
			} else if (!entry.playingObserved) {
				if (!m_device.isPlaying || m_device.isPlaying(m_device.context, slot)) {
					entry.playingObserved = true;
					entry.arrivalRamp = 0;
				}
			}
			if (!entry.playingObserved) {
				entry.fresh = false;
				continue;
			}
			//0xadf080 case 65 drops SetSpeed before open finishes, resend once the voice is live
			if (!entry.speedConfirmed) {
				entry.speedConfirmed = true;
				if (m_device.setSpeed) m_device.setSpeed(m_device.context, slot, voice.speed);
				entry.lastSpeed = voice.speed;
				m_submissions++;
			}
			float gain = voice.gain * loopGain;
			//a queued voice still at zero starts on the mixer's own fade
			if (entry.arrivalRamp == 0 && voice.gain == 0) entry.arrivalRamp = 1;
			if (entry.arrivalRamp < 1.0f) {
				gain *= entry.arrivalRamp;
				entry.arrivalRamp = fminf(1.0f, entry.arrivalRamp + fminf(kMaxFadeStep, dt / kArrivalRampSeconds));
			}
			if (entry.fresh && gain > kAudibleCutGain) m_audibleStarts++;
			entry.fresh = false;
			if (ShouldSubmitGain(entry.lastGain, gain, voice.force || envelopeChanged, false)) {
				if (m_device.setGain) m_device.setGain(m_device.context, slot, gain);
				entry.lastGain = gain;
				m_submissions++;
			}
			if (entry.lastGain > kMuteThreshold) {
				entry.wasAudible = true;
				entry.silentSeconds = 0;
			}
			if (ShouldSubmitSpeed(entry.lastSpeed, voice.speed, voice.force, false)) {
				if (m_device.setSpeed) m_device.setSpeed(m_device.context, slot, voice.speed);
				entry.lastSpeed = voice.speed;
				m_submissions++;
			}
		}

		for (int index = 0; index < kTransient_Count; index++) {
			const TransientRequest& request = frame.transients[index];
			if (!request.valid || !request.path) continue;
			int slot = kMaxVoices + index;
			if (m_slots[slot].live) Release(slot);
			if (!m_device.acquire || !m_device.acquire(m_device.context, slot, request.path, false)) {
				m_lastFailedPath = request.path;
				m_failures++;
				continue;
			}
			Slot& entry = m_slots[slot];
			entry.live = true;
			entry.path = request.path;
			entry.lastGain = request.gain;
			entry.lastSpeed = 1.0f;
			m_acquisitions++;
			if (m_device.setGain) m_device.setGain(m_device.context, slot, request.gain);
			if (m_device.play) m_device.play(m_device.context, slot);
			m_submissions++;
			if (request.retain) m_retainedSlot = slot;
		}

		int active = ActiveVoices();
		if (active > m_peakVoices) m_peakVoices = active;
	}
}
