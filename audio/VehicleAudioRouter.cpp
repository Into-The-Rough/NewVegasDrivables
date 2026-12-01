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

	//a loop is never stopped while its last gain was audible, it is zeroed and handed to a
	//drain slot that stops it on a later frame, after the zero has reached the buffer
	void VoiceRouter::Release(int slot)
	{
		Slot& entry = m_slots[slot];
		if (entry.live) {
			int drain = -1;
			if (slot < kMaxVoices && entry.lastGain > kMuteThreshold && m_device.move && m_device.setGain)
				for (int index = 0; index < kDrainSlots && drain < 0; index++)
					if (!m_drainSlots[index].live) drain = index;
			if (drain >= 0) {
				m_device.setGain(m_device.context, slot, 0);
				m_device.move(m_device.context, slot, kMaxSlots + drain);
				m_drainSlots[drain].live = true;
				m_drainSlots[drain].settled = false;
				m_submissions++;
				m_drains++;
			}
			else Stop(slot, entry.lastGain);
		}
		const char* failed = entry.failedPath;
		entry = Slot();
		entry.failedPath = failed;
		if (m_retainedSlot == slot) m_retainedSlot = -1;
	}

	//two calls must pass after a drain begins, so its stop never shares a frame with its zero
	void VoiceRouter::SettleDrains()
	{
		for (int index = 0; index < kDrainSlots; index++) {
			Drain& drain = m_drainSlots[index];
			if (!drain.live) continue;
			if (!drain.settled) {
				drain.settled = true;
				continue;
			}
			Stop(kMaxSlots + index, 0);
			drain = Drain();
		}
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

	void VoiceRouter::Apply(const Frame& frame, float loopGain)
	{
		if (!std::isfinite(loopGain)) loopGain = 0;
		loopGain = fmaxf(0, fminf(1.0f, loopGain));
		bool envelopeChanged = loopGain != m_loopGain;
		m_loopGain = loopGain;
		SettleDrains();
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
				continue;
			}
			if (!entry.live || entry.path != voice.path) {
				if (entry.live) Release(slot);
				//a failed path is retried only when the mixer asks for a different node
				if (entry.failedPath == voice.path) continue;
				entry.failedPath = nullptr;
				if (!m_device.acquire || !m_device.acquire(m_device.context, slot, voice.path, true)) {
					entry.failedPath = voice.path;
					m_lastFailedPath = voice.path;
					m_failures++;
					m_continuousFailures++;
					continue;
				}
				entry.live = true;
				entry.fresh = true;
				entry.path = voice.path;
				entry.lastGain = 0;
				entry.lastSpeed = voice.speed;
				m_acquisitions++;
				if (m_device.setGain) m_device.setGain(m_device.context, slot, 0);
				if (m_device.setSpeed) m_device.setSpeed(m_device.context, slot, voice.speed);
				if (m_device.play) m_device.play(m_device.context, slot);
				m_submissions += 2;
			}
			float gain = voice.gain * loopGain;
			if (entry.fresh && gain > kAudibleCutGain) m_audibleStarts++;
			entry.fresh = false;
			if (ShouldSubmitGain(entry.lastGain, gain, voice.force || envelopeChanged, false)) {
				if (m_device.setGain) m_device.setGain(m_device.context, slot, gain);
				entry.lastGain = gain;
				m_submissions++;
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
