#include "VehicleAudioMixer.h"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace VehicleAudio
{
	namespace
	{
		float Clamp(float value, float low, float high)
		{
			return value < low ? low : (value > high ? high : value);
		}

		float Clamp01(float value)
		{
			return Clamp(value, 0, 1.0f);
		}

		bool Finite(float value)
		{
			return std::isfinite(value) != 0;
		}

		unsigned NextRandom(unsigned& state)
		{
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			return state ? state : (state = 1u);
		}

		const OneShot* SelectShot(const std::vector<OneShot>& shots, unsigned& rng)
		{
			if (shots.empty()) return nullptr;
			if (shots.size() == 1) return &shots[0];
			float total = 0;
			for (const OneShot& shot : shots) total += shot.weight;
			if (!(total > 0)) return &shots[0];
			float pick = (float)(NextRandom(rng) % 100000u) / 100000.0f * total;
			float walked = 0;
			for (const OneShot& shot : shots) {
				walked += shot.weight;
				if (pick < walked) return &shot;
			}
			return &shots.back();
		}

		float BankGainFor(const Profile& profile, int bank)
		{
			switch (bank) {
			case 0: return profile.engineOffGain;
			case 1: return profile.engineOnGain;
			case 2: return profile.exhaustOffGain;
			default: return profile.exhaustOnGain;
			}
		}

		float HysteresisBand(const std::vector<RpmNode>& nodes, int lower, int upper)
		{
			float span = 0;
			int count = (int)nodes.size();
			if (lower != upper) span = nodes[upper].rpm - nodes[lower].rpm;
			else if (upper + 1 < count) span = nodes[upper + 1].rpm - nodes[upper].rpm;
			else if (lower > 0) span = nodes[lower].rpm - nodes[lower - 1].rpm;
			float band = span * kHysteresisFraction;
			if (band > kHysteresisMaxRPM) band = kHysteresisMaxRPM;
			return band > 0 ? band : 0;
		}

		float SmoothStep(float start, float end, float value)
		{
			if (!(end > start)) return value >= end ? 1.0f : 0;
			float t = Clamp01((value - start) / (end - start));
			return t * t * (3.0f - 2.0f * t);
		}

		//choose recordings in source rpm and bend only the playback speed
		float PlaybackRPM(const Profile& profile, float rpm)
		{
			if (profile.pitchRise <= 0) return rpm;
			float rise = SmoothStep(profile.pitchRiseStartRPM, profile.pitchRiseEndRPM, rpm);
			return rpm * (1.0f + profile.pitchRise * rise);
		}

		bool Represents(const Profile& profile, const RpmNode& node, float rpm)
		{
			if (!(node.rpm > 0) || !(rpm >= 0)) return false;
			float ratio = PlaybackRPM(profile, rpm) / node.rpm;
			return ratio >= profile.pitchMin && ratio <= profile.pitchMax;
		}

		int NearestRepresentable(const Profile& profile, const std::vector<RpmNode>& nodes, float rpm)
		{
			int best = -1;
			float bestDistance = FLT_MAX;
			for (int index = 0; index < (int)nodes.size(); index++) {
				if (!Represents(profile, nodes[index], rpm)) continue;
				float distance = fabsf(logf(rpm / nodes[index].rpm));
				if (distance < bestDistance) {
					best = index;
					bestDistance = distance;
				}
			}
			if (best >= 0) return best;
			for (int index = 0; index < (int)nodes.size(); index++) {
				float distance = fabsf(rpm - nodes[index].rpm);
				if (distance < bestDistance) {
					best = index;
					bestDistance = distance;
				}
			}
			return best;
		}

		int CoverageNode(const Profile& profile, const std::vector<RpmNode>& nodes, float rpm, bool rising)
		{
			int wanted = -1;
			for (int index = 0; index < (int)nodes.size(); index++) {
				if (!Represents(profile, nodes[index], rpm)) continue;
				if (wanted < 0 || (rising ? nodes[index].rpm > nodes[wanted].rpm
					: nodes[index].rpm < nodes[wanted].rpm))
					wanted = index;
			}
			return wanted >= 0 ? wanted : NearestRepresentable(profile, nodes, rpm);
		}

		//prefer a donor spanning the whole remaining glide, highest reference wins the next gear rise
		int ShiftCoverageNode(const Profile& profile, const std::vector<RpmNode>& nodes,
			float rpm, float destination, bool rising)
		{
			int both = -1;
			for (int index = 0; index < (int)nodes.size(); index++) {
				if (!Represents(profile, nodes[index], rpm)
					|| !Represents(profile, nodes[index], destination))
					continue;
				if (both < 0 || nodes[index].rpm > nodes[both].rpm) both = index;
			}
			if (both >= 0) return both;
			return CoverageNode(profile, nodes, rpm, rising);
		}
	}

	float DbToLinear(float db)
	{
		if (db <= -60.0f) return 0;
		float linear = powf(10.0f, db / 20.0f);
		return linear > 1.0f ? 1.0f : linear;
	}

	float IdleBoostGain(const Profile& profile, float physicalRPM)
	{
		if (!(profile.idleBoostDb > 0) || !Finite(physicalRPM)) return 1.0f;
		float fade = 1.0f - SmoothStep(profile.idleBoostStartRPM,
			profile.idleBoostEndRPM, physicalRPM);
		return powf(10.0f, profile.idleBoostDb * fade / 20.0f);
	}

	float CurveWeight(CurveID curve, float t)
	{
		t = Clamp01(t);
		return curve == kCurve_EqualPower ? sqrtf(t) : t;
	}

	//a full-width blend leaves two nodes a few percent apart audible at every steady RPM, which beats
	float NarrowBlend(float t, float width)
	{
		if (!(width > 0) || width >= 1.0f) return Clamp01(t);
		return Clamp01((Clamp01(t) - 0.5f) / width + 0.5f);
	}

	float ComputeLoad(float throttle, float torqueNorm, float clutch)
	{
		//throttle carries the free-rev case, delivered torque only counts while the clutch is engaged
		float commanded = Clamp01(fabsf(throttle));
		float delivered = Clamp01(torqueNorm) * Clamp01(clutch);
		return Clamp01(0.6f * commanded + 0.4f * delivered);
	}

	void LoadBlend(CurveID curve, float load, bool hasOff, bool hasOn, bool useOnLoadFallback,
		float width, float& offWeight, float& onWeight)
	{
		if (!hasOff && !hasOn) {
			offWeight = 0;
			onWeight = 0;
			return;
		}
		if (!hasOff) {
			offWeight = 0;
			//omit means the layer simply loses its off-load contribution, it is not substituted
			onWeight = useOnLoadFallback ? 1.0f : Clamp01(load);
			return;
		}
		if (!hasOn) {
			offWeight = 1.0f;
			onWeight = 0;
			return;
		}
		float value = NarrowBlend(load, width);
		offWeight = CurveWeight(curve, 1.0f - value);
		onWeight = CurveWeight(curve, value);
	}

	float ShiftAttenuation(float elapsed, float duration, float minGain, float attack, float release)
	{
		if (duration <= 0 || elapsed < 0 || elapsed >= duration) return 1.0f;
		minGain = Clamp01(minGain);
		float attackTime = duration * Clamp01(attack);
		float releaseTime = duration * Clamp01(release);
		float releaseStart = duration - releaseTime;
		if (attackTime > 0 && elapsed < attackTime)
			return 1.0f + (minGain - 1.0f) * (elapsed / attackTime);
		if (releaseTime > 0 && elapsed > releaseStart)
			return minGain + (1.0f - minGain) * ((elapsed - releaseStart) / releaseTime);
		return minGain;
	}

	float PitchRatio(float rpm, float referenceRPM, float minimum, float maximum)
	{
		if (referenceRPM <= 0 || minimum <= 0 || maximum < minimum) return 1.0f;
		return Clamp(rpm / referenceRPM, minimum, maximum);
	}

	//a donor bank that cannot reach the physical redline within the pitch bounds is mapped onto it
	float MapSourceRPM(const Profile& profile, float rpm)
	{
		if (!profile.MapsRPM()) return rpm;
		float physicalSpan = profile.physicalRedlineRPM - profile.physicalIdleRPM;
		float sourceSpan = profile.sourceRedlineRPM - profile.sourceIdleRPM;
		float t = (rpm - profile.physicalIdleRPM) / physicalSpan;
		if (profile.midrangeLift > 0 && t > 0.2f && t < 1.0f) {
			//zero slope at both joins keeps the low revs and redline on the original curve
			float x = (t - 0.2f) * 1.25f;
			float hump = 4.0f * x * (1.0f - x);
			t += profile.midrangeLift * hump * hump;
		}
		return profile.sourceIdleRPM + t * sourceSpan;
	}

	float SmoothTowards(float current, float target, float tau, float dt)
	{
		if (!(dt > 0)) return current;
		if (!(tau > 0)) return target;
		float alpha = 1.0f - expf(-dt / tau);
		return current + (target - current) * alpha;
	}

	void SelectInterval(const std::vector<RpmNode>& nodes, float rpm, int& lower, int& upper, float& blend)
	{
		lower = upper = -1;
		blend = 0;
		if (nodes.empty()) return;
		int last = (int)nodes.size() - 1;
		if (rpm <= nodes[0].rpm) {
			lower = upper = 0;
			return;
		}
		if (rpm >= nodes[last].rpm) {
			lower = upper = last;
			return;
		}
		for (int index = 1; index <= last; index++) {
			if (rpm > nodes[index].rpm) continue;
			lower = index - 1;
			upper = index;
			float span = nodes[upper].rpm - nodes[lower].rpm;
			blend = span > 0 ? (rpm - nodes[lower].rpm) / span : 0;
			return;
		}
		lower = upper = last;
	}

	void Mixer::Reset()
	{
		m_profile = nullptr;
		for (int bank = 0; bank < kMixedBanks; bank++) m_banks[bank] = BankState();
		m_state = kState_Stopped;
		m_retained = kRetained_Idle;
		m_exhaust = false;
		m_engineVoicesCut = false;
		m_startPending = false;
		m_startupHandoff = false;
		m_seeded = false;
		m_rpm = 0;
		m_rpmTrend = 0;
		m_load = 0;
		m_physicalRPM = 0;
		m_mappedPhysicalRPM = 0;
		m_rawLoad = 0;
		m_filteredLoad = 0;
		m_authoritativeShiftProgress = 1.0f;
		m_rawShiftTargetRPM = 0;
		m_centsPerSecond = 0;
		m_shiftEntryRPM = 0;
		m_shiftDestinationRPM = 0;
		m_shiftReadyPhase = 0;
		m_shiftDuration = 0;
		m_shiftCaptured = false;
		m_shiftTargetReady = false;
		m_shiftTargetUnavailable = false;
		m_shiftWasActive = false;
		m_shiftReversal = false;
		m_shiftFinishing = false;
		m_shiftClamps = 0;
		m_shiftGain = 1.0f;
		m_fade = 1.0f;
		m_cutFade = 1.0f;
		m_pauseGain = 1.0f;
		m_retainedTimer = 0;
		m_retainedTimeout = 0;
		m_startupHandoffTimer = 0;
		m_engineEntryGain = 1.0f;
		m_intervalChanges = 0;
		m_nodeSwaps = 0;
		for (int voice = 0; voice < kMaxVoices; voice++) {
			m_lastSpeed[voice] = 0;
			m_emittedPath[voice] = nullptr;
			m_emittedSpeed[voice] = 0;
		}
		m_playingMask = 0;
		m_gateByPlaying = false;
	}

	void Mixer::Begin(const Profile* profile, bool exhaustEnabled, bool cranking,
		bool playStartSample)
	{
		Reset();
		m_profile = profile;
		if (!profile) return;
		m_exhaust = exhaustEnabled;
		//cranking owns the one startup edge while the loops prewarm silently
		m_state = cranking ? kState_Cranking : kState_Running;
		m_startPending = cranking && playStartSample && !profile->startSample.empty();
		m_engineEntryGain = cranking ? 0 : 1.0f;
		m_retained = kRetained_Idle;
	}

	void Mixer::NotifyEngineRunning()
	{
		if (m_state != kState_Cranking) return;
		m_state = kState_Running;
		m_startPending = false;
		if (m_startupHandoffTimer > 0) return;
		m_startupHandoff = !m_engineVoicesCut;
		m_engineEntryGain = m_startupHandoff ? 0 : 1.0f;
	}

	void Mixer::RequestStop()
	{
		if (!m_profile || (m_state != kState_Running && m_state != kState_Cranking)) return;
		m_state = kState_PostDriveFade;
		m_startupHandoff = false;
	}

	void Mixer::NotifyCut()
	{
		if (!m_profile) return;
		m_engineVoicesCut = true;
		m_startupHandoff = false;
	}

	float Mixer::LifecycleGain() const
	{
		return Clamp01(m_fade) * Clamp01(m_cutFade) * Clamp01(m_engineEntryGain);
	}

	void Mixer::CommitInterval(BankState& state, int lower, int upper)
	{
		if (state.lower >= 0) m_intervalChanges++;
		int needed[kSlotsPerBank];
		int count = 0;
		needed[count++] = lower;
		if (upper != lower) needed[count++] = upper;
		for (int slot = 0; slot < kSlotsPerBank; slot++) {
			bool keep = false;
			for (int index = 0; index < count; index++)
				if (state.slotNode[slot] == needed[index]) keep = true;
			if (!keep) {
				state.slotNode[slot] = -1;
				state.slotRamp[slot] = 0;
			}
		}
		for (int index = 0; index < count; index++) {
			bool present = false;
			for (int slot = 0; slot < kSlotsPerBank; slot++)
				if (state.slotNode[slot] == needed[index]) present = true;
			if (present) continue;
			for (int slot = 0; slot < kSlotsPerBank; slot++) {
				if (state.slotNode[slot] >= 0) continue;
				state.slotNode[slot] = needed[index];
				state.slotRamp[slot] = 0;
				break;
			}
		}
		state.lower = lower;
		state.upper = upper;
		if (!m_profile || !m_profile->switchNodes) state.primary = -1;
		else if (state.primary >= 0 && state.slotNode[state.primary] < 0) state.primary = -1;
		state.candidateLower = -1;
		state.candidateUpper = -1;
		state.dwell = 0;
	}

	//each voice keeps its own level, so a swap never resets the outgoing one and a slot
	//still fading out is never overwritten
	bool Mixer::StartSwitchFade(BankState& state, int wanted, float fadeSeconds)
	{
		if (state.primary < 0 || wanted < 0 || state.slotNode[state.primary] == wanted) return false;
		int other = state.primary == 0 ? 1 : 0;
		if (state.slotNode[other] != wanted) {
			if (state.slotNode[other] >= 0) {
				state.swapBlocked = true;
				return false;
			}
			state.slotNode[other] = wanted;
			state.slotLevel[other] = 0;
		}
		state.primary = other;
		state.swapFadeSeconds = fadeSeconds;
		state.swapWait = 0;
		m_nodeSwaps++;
		return true;
	}

	bool Mixer::PathPlaying(const char* path) const
	{
		if (!m_gateByPlaying) return true;
		if (!path) return false;
		for (int slot = 0; slot < kMaxVoices; slot++) {
			if ((m_playingMask & (1u << slot)) == 0) continue;
			if (m_emittedPath[slot] && strcmp(m_emittedPath[slot], path) == 0) return true;
		}
		return false;
	}

	//the overlap spans a fixed share of the shift, so a quick shift's glide cannot outrun the tail
	float Mixer::ShiftSwapFadeSeconds() const
	{
		if (!(m_shiftDuration > 0)) return kSwapFadeSeconds;
		return Clamp(m_profile->shiftNodeFadeScale * m_shiftDuration, kMinSwapFadeSeconds, kSwapFadeSeconds);
	}

	//off-load and on-load banks share nodes, a duplicate path must reuse the voice, never double it,
	//and a merged voice stays on the slot that played it when the bank owning that slot lets go
	void Mixer::AssignVoiceSlots(Frame& frame)
	{
		Voice wanted[kMaxVoices];
		int home[kMaxVoices];
		int count = 0;
		for (int voice = 0; voice < kMaxVoices; voice++) {
			if (!frame.voices[voice].active || !frame.voices[voice].path) continue;
			for (int other = voice + 1; other < kMaxVoices; other++) {
				//separate banks own separate strings, identity has to be by content
				if (!frame.voices[other].active || !frame.voices[other].path
					|| strcmp(frame.voices[other].path, frame.voices[voice].path) != 0)
					continue;
				//same file at a different reference RPM is a different sound, leave both alone
				if (fabsf(frame.voices[other].speed - frame.voices[voice].speed) > 0.001f) continue;
				frame.voices[voice].gain = Clamp01(frame.voices[voice].gain + frame.voices[other].gain);
				frame.voices[other] = Voice();
			}
			wanted[count] = frame.voices[voice];
			home[count++] = voice;
		}

		Voice placed[kMaxVoices];
		bool taken[kMaxVoices] = {};
		bool done[kMaxVoices] = {};
		auto continues = [&](int slot, const Voice& voice) {
			return m_emittedPath[slot] && strcmp(m_emittedPath[slot], voice.path) == 0;
		};
		auto place = [&](int index, int slot) {
			placed[slot] = wanted[index];
			if (continues(slot, wanted[index])) placed[slot].path = m_emittedPath[slot];
			taken[slot] = true;
			done[index] = true;
		};
		for (int index = 0; index < count; index++)
			if (!taken[home[index]] && continues(home[index], wanted[index])) place(index, home[index]);
		for (int index = 0; index < count; index++) {
			if (done[index]) continue;
			int best = -1;
			for (int slot = 0; slot < kMaxVoices; slot++) {
				if (taken[slot] || !continues(slot, wanted[index])) continue;
				if (best < 0 || fabsf(m_emittedSpeed[slot] - wanted[index].speed)
					< fabsf(m_emittedSpeed[best] - wanted[index].speed))
					best = slot;
			}
			if (best >= 0) place(index, best);
		}
		//an entering voice prefers its own slot, then one that was silent last frame
		for (int index = 0; index < count; index++) {
			if (done[index]) continue;
			int slot = taken[home[index]] ? -1 : home[index];
			for (int candidate = 0; candidate < kMaxVoices && slot < 0; candidate++)
				if (!taken[candidate] && !m_emittedPath[candidate]) slot = candidate;
			for (int candidate = 0; candidate < kMaxVoices && slot < 0; candidate++)
				if (!taken[candidate]) slot = candidate;
			place(index, slot);
		}

		for (int slot = 0; slot < kMaxVoices; slot++) {
			frame.voices[slot] = placed[slot];
			bool live = placed[slot].active && placed[slot].path;
			m_emittedPath[slot] = live ? placed[slot].path : nullptr;
			m_emittedSpeed[slot] = live ? placed[slot].speed : 0;
			m_lastSpeed[slot] = live ? placed[slot].speed : 0;
		}
	}

	float Mixer::ShiftPlannedRPM(float phase) const
	{
		float glideStart = fmaxf(m_profile->shiftGlideStart, m_shiftReadyPhase);
		float glide = SmoothStep(glideStart, m_profile->shiftGlideEnd, phase);
		float planned = m_shiftEntryRPM + (m_shiftDestinationRPM - m_shiftEntryRPM) * glide;
		//the bike rev curves amplify a dip to road rpm while the clutch is still slipping
		if (m_profile->MapsRPM() && m_shiftDestinationRPM < m_shiftEntryRPM)
			planned = fmaxf(planned, fminf(m_shiftEntryRPM, m_mappedPhysicalRPM));
		float settle = SmoothStep(kShiftSettleStart, kShiftSettleEnd, phase);
		return planned + (m_mappedPhysicalRPM - planned) * settle;
	}

	void Mixer::UpdateBank(int bank, BankID id, float bankWeight, float layerGain, Frame& frame)
	{
		BankState& state = m_banks[bank];
		const std::vector<RpmNode>& nodes = m_profile->banks[id];
		int base = bank * kSlotsPerBank;
		if (nodes.empty() || m_state == kState_ShutdownWait
			|| (m_engineVoicesCut && m_cutFade <= 0)) {
			state = BankState();
			for (int slot = 0; slot < kSlotsPerBank; slot++) m_lastSpeed[base + slot] = 0;
			return;
		}
		int lower = -1, upper = -1;
		float blend = 0;
		SelectInterval(nodes, m_rpm, lower, upper, blend);
		if (lower < 0) {
			state = BankState();
			return;
		}
		//a narrow load blend can cross its entire range in one clutch update
		float loadStep = fminf(kMaxLoadStep, m_dt / kSwapFadeSeconds);
		if (state.lower < 0) state.loadWeight = bankWeight;
		else state.loadWeight = Clamp(bankWeight, state.loadWeight - loadStep, state.loadWeight + loadStep);
		bankWeight = state.loadWeight * BankGainFor(*m_profile, bank);
		float lifecycle = LifecycleGain() * m_pauseGain * m_shiftGain;
		float playbackRPM = PlaybackRPM(*m_profile, m_rpm);
		if (m_profile->switchNodes) {
			if (state.lower >= 0 && (lower != state.lower || upper != state.upper)) m_intervalChanges++;
			state.lower = lower;
			state.upper = upper;
			if (state.primary < 0) {
				state.primary = 0;
				state.slotNode[0] = NearestRepresentable(*m_profile, nodes, m_rpm);
				state.slotLevel[0] = 0;
				state.slotNode[1] = -1;
				state.slotLevel[1] = 0;
				state.swapFadeSeconds = kEntryRampSeconds;
				state.swapWait = 0;
			}

			int currentNode = state.slotNode[state.primary];
			bool captured = m_shiftCaptured && !m_shiftReversal;
			bool glideOwned = captured && m_shiftTargetReady;
			bool holding = captured && !m_shiftTargetReady && !m_shiftTargetUnavailable;
			state.swapBlocked = false;
			if (currentNode >= 0 && currentNode < (int)nodes.size() && !holding) {
				if (glideOwned) {
					//swap one fade early so the departing donor never rides into its pitch clamp
					float fade = ShiftSwapFadeSeconds();
					float fadeSpan = m_shiftDuration > 0 ? fmaxf(fade, kMinFadeUpdates * m_dt) / m_shiftDuration : 0;
					float ahead = ShiftPlannedRPM(Clamp01(m_authoritativeShiftProgress + fadeSpan));
					if (!Represents(*m_profile, nodes[currentNode], m_rpm)
						|| !Represents(*m_profile, nodes[currentNode], ahead)) {
						int wanted = ShiftCoverageNode(*m_profile, nodes, m_rpm,
							m_shiftDestinationRPM, ahead >= m_rpm);
						if (StartSwitchFade(state, wanted, fade) && frame.shiftSwapCount < kMixedBanks) {
							ShiftSwap& swap = frame.shiftSwaps[frame.shiftSwapCount++];
							swap.bank = bank;
							swap.fromRPM = nodes[currentNode].rpm;
							swap.toRPM = nodes[wanted].rpm;
							swap.ratio = nodes[wanted].rpm > 0 ? playbackRPM / nodes[wanted].rpm : 0;
							swap.phase = m_authoritativeShiftProgress;
						}
					}
				}
				else {
					//direction from the slow trend, a bumpy road flips the per-frame delta
					bool rising = m_rpm >= m_rpmTrend;
					float currentRatio = playbackRPM / nodes[currentNode].rpm;
					bool nearLimit = rising ? currentRatio >= m_profile->pitchMax * 0.98f
						: currentRatio <= m_profile->pitchMin * 1.02f;
					bool covered = Represents(*m_profile, nodes[currentNode], m_rpm);
					int previous = state.slotNode[1 - state.primary];
					if (!covered && previous >= 0 && previous < (int)nodes.size() && Represents(*m_profile, nodes[previous], m_rpm))
						StartSwitchFade(state, previous, kSwapFadeSeconds);
					else if (!covered || nearLimit)
						StartSwitchFade(state, NearestRepresentable(*m_profile, nodes, m_rpm), kSwapFadeSeconds);
					else if (m_profile->nodeSwitchFraction > 0) {
						//opposite thresholds leave a dead band around each midpoint
						float threshold = m_profile->nodeSwitchFraction;
						int wanted = currentNode;
						if (currentNode < lower || currentNode > upper)
							wanted = blend < 0.5f ? lower : upper;
						else if (currentNode == lower && blend >= threshold)
							wanted = upper;
						else if (currentNode == upper && blend <= 1.0f - threshold)
							wanted = lower;
						if (wanted != currentNode && Represents(*m_profile, nodes[wanted], m_rpm))
							StartSwitchFade(state, wanted, kSwapFadeSeconds);
					}
				}
			}

			//hold the outgoing node alive and the incoming node silent while the incoming ogg decodes
			bool waitingForPrimary = false;
			if (m_gateByPlaying && m_state != kState_PostDriveFade && !m_engineVoicesCut
				&& state.primary >= 0 && state.slotNode[state.primary] >= 0
				&& state.slotNode[state.primary] < (int)nodes.size()
				&& state.slotLevel[state.primary] <= 0) {
				if (!PathPlaying(nodes[state.slotNode[state.primary]].path.c_str())
					&& state.swapWait < kMaxSwapWaitSeconds) {
					waitingForPrimary = true;
					state.swapWait += m_dt;
				}
			}

			//levels are emitted before they advance, so a voice enters at zero and leaves after a zero frame
			int tail = state.slotNode[1 - state.primary];
			bool outrun = state.swapBlocked || (tail >= 0 && tail < (int)nodes.size() && !Represents(*m_profile, nodes[tail], m_rpm));
			float step = fminf(kMaxFadeStep, m_dt / (outrun ? kMinSwapFadeSeconds : state.swapFadeSeconds));
			float levels[kSlotsPerBank] = { 0, 0 };
			bool retire[kSlotsPerBank] = { false, false };
			for (int slot = 0; slot < kSlotsPerBank; slot++) {
				int node = state.slotNode[slot];
				if (node < 0) continue;
				levels[slot] = state.slotLevel[slot];
				if (waitingForPrimary) continue;
				if (slot == state.primary) {
					state.slotLevel[slot] = fminf(1.0f, levels[slot] + step);
					continue;
				}
				if (levels[slot] <= 0) {
					retire[slot] = true;
					continue;
				}
				state.slotLevel[slot] = fmaxf(0, levels[slot] - step);
			}

			for (int slot = 0; slot < kSlotsPerBank; slot++) {
				Voice& voice = frame.voices[base + slot];
				int node = state.slotNode[slot];
				if (node < 0 || node >= (int)nodes.size()) {
					m_lastSpeed[base + slot] = 0;
					continue;
				}
				float level = levels[slot];
				if (captured && level > kRepresentabilityFloor
					&& !Represents(*m_profile, nodes[node], m_rpm))
					m_shiftClamps++;
				voice.path = nodes[node].path.c_str();
				voice.active = true;
				voice.gain = Clamp01(nodes[node].gain * level * bankWeight * layerGain * lifecycle);
				voice.speed = PitchRatio(playbackRPM, nodes[node].rpm, m_profile->pitchMin, m_profile->pitchMax);
				m_lastSpeed[base + slot] = voice.speed;
			}
			for (int slot = 0; slot < kSlotsPerBank; slot++) {
				if (!retire[slot]) continue;
				state.slotNode[slot] = -1;
				state.slotLevel[slot] = 0;
			}
			return;
		}

		if (state.lower < 0) {
			CommitInterval(state, lower, upper);
		}
		else if (lower != state.lower || upper != state.upper) {
			float low = nodes[state.lower].rpm;
			float high = nodes[state.upper].rpm;
			float band = HysteresisBand(nodes, state.lower, state.upper);
			bool inside = m_rpm >= low - band && m_rpm <= high + band;
			if (inside) {
				state.candidateLower = -1;
				state.candidateUpper = -1;
				state.dwell = 0;
			}
			else if (lower == state.candidateLower && upper == state.candidateUpper) {
				state.dwell += m_dt;
				if (state.dwell >= kNodeDwellSeconds) CommitInterval(state, lower, upper);
			}
			else {
				state.candidateLower = lower;
				state.candidateUpper = upper;
				state.dwell = 0;
			}
		}
		else {
			state.candidateLower = -1;
			state.candidateUpper = -1;
			state.dwell = 0;
		}
		float span = nodes[state.upper].rpm - nodes[state.lower].rpm;
		float t = span > 0 ? Clamp01((m_rpm - nodes[state.lower].rpm) / span) : 0;
		for (int slot = 0; slot < kSlotsPerBank; slot++) {
			Voice& voice = frame.voices[base + slot];
			int node = state.slotNode[slot];
			if (node < 0 || node >= (int)nodes.size()) {
				m_lastSpeed[base + slot] = 0;
				continue;
			}
			float weight = 1.0f;
			if (state.lower != state.upper) {
				float blend = NarrowBlend(t, m_profile->crossfadeWidth);
				weight = node == state.lower ? CurveWeight(m_profile->nodeCurve, 1.0f - blend)
					: CurveWeight(m_profile->nodeCurve, blend);
			}
			//the ramp is applied before it advances, so an entering node is always acquired at zero gain
			float ramp = state.slotRamp[slot];
			voice.path = nodes[node].path.c_str();
			voice.active = true;
			voice.gain = Clamp01(nodes[node].gain * weight * bankWeight * layerGain * lifecycle * ramp);
			if (ramp < 1.0f) {
				ramp += fminf(kMaxFadeStep, m_dt / kEntryRampSeconds);
				state.slotRamp[slot] = ramp > 1.0f ? 1.0f : ramp;
			}
			voice.speed = PitchRatio(playbackRPM, nodes[node].rpm, m_profile->pitchMin, m_profile->pitchMax);
			m_lastSpeed[base + slot] = voice.speed;
		}
	}

	bool Mixer::RequestTransient(Frame& frame, TransientID slot, const char* path, float gain,
		bool retain, ShiftKind shift)
	{
		TransientRequest& request = frame.transients[slot];
		if (request.valid) return false;
		request.valid = true;
		request.path = path;
		request.gain = gain;
		request.retain = retain && path != nullptr;
		request.shift = shift;
		if (request.retain) {
			if (m_retained == kRetained_PendingStart || m_retained == kRetained_ObservedPlaying)
				frame.releaseRetained = true;
			m_retained = kRetained_PendingStart;
			m_retainedTimer = 0;
			float measured = m_state == kState_ShutdownWait ? m_profile->shutdownSeconds : m_profile->startSeconds;
			if (!Finite(measured) || measured < 0) measured = 0;
			m_retainedTimeout = Clamp(measured + kRetainedTimeoutPad, kRetainedTimeoutMin, kRetainedTimeoutMax);
		}
		return true;
	}

	void Mixer::UpdateRetained(const Controls& controls, Frame& frame)
	{
		if (m_retained != kRetained_PendingStart && m_retained != kRetained_ObservedPlaying) return;
		m_retainedTimer += m_dt;
		if (m_retained == kRetained_PendingStart) {
			//Play only queues a command, so an immediate false is expected and must not end the state
			if (controls.retainedPlaying) {
				m_retained = kRetained_ObservedPlaying;
				//cold file loading must not consume the sample's playback allowance
				m_retainedTimer = 0;
				return;
			}
			if (m_retainedTimer >= m_retainedTimeout) {
				m_retained = kRetained_Done;
				frame.releaseRetained = true;
			}
			return;
		}
		if (!controls.retainedPlaying || m_retainedTimer >= m_retainedTimeout) {
			m_retained = kRetained_Done;
			frame.releaseRetained = true;
		}
	}

	void Mixer::UpdateStartupHandoff(Frame& frame)
	{
		if (!m_startupHandoff) {
			//short starters can finish before ignition, time the overlap from observed playback
			if (m_state != kState_Cranking || m_engineVoicesCut || m_retained != kRetained_ObservedPlaying
				|| !(m_profile->startSeconds > 0) || m_retainedTimer + kStartupHandoffSeconds < m_profile->startSeconds)
				return;
			m_startupHandoff = true;
			if (!m_seeded && m_profile->MapsRPM()) m_rpm = m_profile->sourceIdleRPM;
		}
		m_startupHandoffTimer += m_dt;
		float phase = kStartupHandoffSeconds > 0
			? Clamp01(m_startupHandoffTimer / kStartupHandoffSeconds) : 1.0f;
		m_engineEntryGain = CurveWeight(kCurve_EqualPower, phase);
		if (m_retained == kRetained_PendingStart || m_retained == kRetained_ObservedPlaying) {
			frame.retainedGainValid = true;
			frame.retainedGain = CurveWeight(kCurve_EqualPower, 1.0f - phase);
		}
		if (phase < 1.0f) return;
		m_startupHandoff = false;
		m_engineEntryGain = 1.0f;
		if (m_retained == kRetained_PendingStart || m_retained == kRetained_ObservedPlaying) {
			m_retained = kRetained_Done;
			frame.releaseRetained = true;
		}
	}

	void Mixer::Update(const Controls& controls, Frame& frame)
	{
		frame = Frame();
		if (!m_profile) return;
		float dt = controls.dt;
		if (!Finite(dt) || dt < 0) dt = 0;
		if (dt > 0.1f) dt = 0.1f;

		float pauseTarget = controls.paused ? 0 : 1.0f;
		float pauseStep = kPauseFadeSeconds > 0 ? dt / kPauseFadeSeconds : 1.0f;
		if (m_pauseGain < pauseTarget) m_pauseGain = fminf(pauseTarget, m_pauseGain + pauseStep);
		else if (m_pauseGain > pauseTarget) m_pauseGain = fmaxf(pauseTarget, m_pauseGain - pauseStep);

		m_dt = controls.paused ? 0 : dt;
		m_playingMask = controls.playingMask;
		m_gateByPlaying = controls.gateByPlaying;

		if (!controls.paused) {
			bool physicalValid = controls.rpmValid && Finite(controls.rpm) && controls.rpm >= 0;
			m_shiftFinishing = controls.rpmValid && m_shiftWasActive && !controls.shiftActive;
			if (controls.rpmValid && controls.shiftStarted) {
				m_shiftCaptured = !controls.shiftIsReversal
					&& controls.pendingGear != controls.sourceGear;
				m_shiftReversal = controls.shiftIsReversal;
				m_shiftTargetReady = false;
				m_shiftTargetUnavailable = false;
				m_shiftEntryRPM = m_seeded ? m_rpm
					: (physicalValid ? MapSourceRPM(*m_profile, controls.rpm) : 0);
				m_shiftDestinationRPM = 0;
				m_shiftReadyPhase = 0;
				m_shiftDuration = Finite(controls.shiftDuration) && controls.shiftDuration > 0
					? controls.shiftDuration : 0;
			}
			if (physicalValid) m_physicalRPM = controls.rpm;
			if (controls.rpmValid) {
				m_authoritativeShiftProgress = Finite(controls.shiftProgress)
					? Clamp01(controls.shiftProgress) : 0;
				m_rawShiftTargetRPM = Finite(controls.shiftTargetRPM) ? controls.shiftTargetRPM : 0;
			}
			if (m_shiftCaptured && controls.shiftActive && !m_shiftTargetUnavailable) {
				float deadline = m_profile->shiftGlideEnd - kMinimumGlideSpan;
				bool targetValid = controls.shiftTargetValid && Finite(controls.shiftTargetRPM)
					&& controls.shiftTargetRPM > 0;
				if (!m_shiftTargetReady && targetValid
					&& m_authoritativeShiftProgress <= deadline) {
					m_shiftTargetReady = true;
					m_shiftReadyPhase = m_authoritativeShiftProgress;
					m_shiftDestinationRPM = MapSourceRPM(*m_profile, controls.shiftTargetRPM);
				}
				else if (!m_shiftTargetReady && m_authoritativeShiftProgress > deadline) {
					m_shiftTargetUnavailable = true;
				}
				else if (m_shiftTargetReady && targetValid) {
					m_shiftDestinationRPM = SmoothTowards(m_shiftDestinationRPM,
						MapSourceRPM(*m_profile, controls.shiftTargetRPM), kShiftTargetFollowTau, m_dt);
				}
			}
			if (physicalValid) {
				float mapped = MapSourceRPM(*m_profile, controls.rpm);
				m_mappedPhysicalRPM = mapped;
				if (!m_seeded) {
					m_rpm = mapped;
					m_seeded = true;
				}
				else {
					float previous = m_rpm;
					bool guided = m_shiftCaptured && (controls.shiftActive || m_shiftFinishing);
					float phase = m_shiftFinishing ? 1.0f : m_authoritativeShiftProgress;
					if (guided && m_shiftTargetReady) m_rpm = ShiftPlannedRPM(phase);
					else if (guided && m_shiftTargetUnavailable) {
						float smoothed = SmoothTowards(m_rpm, mapped, m_profile->rpmSmoothing, m_dt);
						float settle = SmoothStep(kShiftSettleStart, kShiftSettleEnd, phase);
						m_rpm = smoothed + (mapped - smoothed) * settle;
					}
					else if (!guided || m_shiftFinishing)
						m_rpm = SmoothTowards(m_rpm, mapped, m_profile->rpmSmoothing, m_dt);
					//guided before readiness holds the captured audible value
					if (m_dt > 0 && previous > 0 && m_rpm > 0)
						m_centsPerSecond = 1200.0f * logf(m_rpm / previous) / logf(2.0f) / m_dt;
					else m_centsPerSecond = 0;
				}
				m_rpmTrend = m_rpmTrend > 0 ? SmoothTowards(m_rpmTrend, m_rpm, kRpmTrendSeconds, m_dt) : m_rpm;
			}
			if (controls.rpmValid && Finite(controls.throttle) && Finite(controls.torqueNorm)
				&& Finite(controls.clutch)) {
				float torqueScale = controls.shiftActive && Finite(controls.shiftTorqueScale)
					? Clamp01(controls.shiftTorqueScale) : 1.0f;
				m_rawLoad = ComputeLoad(controls.throttle * torqueScale,
					controls.torqueNorm, controls.clutch);
				m_filteredLoad = SmoothTowards(m_filteredLoad, m_rawLoad,
					m_profile->loadSmoothing, m_dt);
				if (m_shiftCaptured && (controls.shiftActive || m_shiftFinishing)) {
					float settle = SmoothStep(kShiftSettleStart, kShiftSettleEnd, m_authoritativeShiftProgress);
					m_load = m_filteredLoad + (m_rawLoad - m_filteredLoad) * settle;
					if (m_authoritativeShiftProgress >= kShiftSettleEnd || m_shiftFinishing)
						m_filteredLoad = m_load = m_rawLoad;
				}
				else m_load = m_filteredLoad;
			}

			if (m_state == kState_Cranking && m_startPending && !m_engineVoicesCut
				&& m_retained == kRetained_Idle) {
				RequestTransient(frame, kTransient_Lifecycle, m_profile->startSample.c_str(),
					1.0f, true, kShift_None);
				m_startPending = false;
			}

			if (controls.shiftStarted && m_state == kState_Running && !m_engineVoicesCut) {
				//only a real direction edge is a reversal, any other tie stays silent
				ShiftKind kind = kShift_None;
				if (controls.shiftIsReversal) kind = kShift_Reversal;
				else if (controls.pendingGear > controls.sourceGear) kind = kShift_Up;
				else if (controls.pendingGear < controls.sourceGear) kind = kShift_Down;
				const std::vector<OneShot>* shots = nullptr;
				if (kind == kShift_Up) shots = &m_profile->shots[kShot_Upshift];
				else if (kind == kShift_Down) shots = &m_profile->shots[kShot_Downshift];
				else if (kind == kShift_Reversal) shots = &m_profile->shots[kShot_Reversal];
				const OneShot* shot = shots ? SelectShot(*shots, m_rng) : nullptr;
				if (kind != kShift_None)
					RequestTransient(frame, kTransient_Shift, shot ? shot->path.c_str() : nullptr,
						shot ? shot->gain : 1.0f, false, kind);
			}
			m_shiftGain = 1.0f;

			if (m_engineVoicesCut && m_cutFade > 0)
				m_cutFade = fmaxf(0, m_cutFade - (kCutFadeSeconds > 0 ? m_dt / kCutFadeSeconds : 1.0f));

			if (m_state == kState_PostDriveFade) {
				m_fade = fmaxf(0, m_fade - (kPostDriveFadeSeconds > 0 ? m_dt / kPostDriveFadeSeconds : 1.0f));
				if (m_fade <= 0) {
					for (int bank = 0; bank < kMixedBanks; bank++) m_banks[bank] = BankState();
					if (!m_profile->shutdownSample.empty()) {
						m_state = kState_ShutdownWait;
						RequestTransient(frame, kTransient_Lifecycle, m_profile->shutdownSample.c_str(),
							1.0f, true, kShift_None);
					} else {
						m_state = kState_Stopped;
						frame.sessionFinished = true;
						if (m_retained == kRetained_PendingStart || m_retained == kRetained_ObservedPlaying) {
							m_retained = kRetained_Done;
							frame.releaseRetained = true;
						}
					}
				}
			}

			UpdateRetained(controls, frame);
			UpdateStartupHandoff(frame);

			if (m_state == kState_ShutdownWait && m_retained == kRetained_Done) {
				m_state = kState_Stopped;
				frame.sessionFinished = true;
			}
		}

		if (m_state == kState_Stopped) {
			AssignVoiceSlots(frame);
			return;
		}

		float offWeight = 0, onWeight = 0;
		LoadBlend(m_profile->loadCurve, m_load, m_profile->HasBank(kBank_EngineOff),
			m_profile->HasBank(kBank_EngineOn), m_profile->useOnLoadForMissingOff,
			m_profile->loadCrossfadeWidth, offWeight, onWeight);
		float engineGain = DbToLinear(m_profile->engineGainDb + m_profile->busTrimDb)
			* IdleBoostGain(*m_profile, m_physicalRPM);
		UpdateBank(0, kBank_EngineOff, offWeight, engineGain, frame);
		UpdateBank(1, kBank_EngineOn, onWeight, engineGain, frame);

		if (m_exhaust) {
			float exhaustOff = 0, exhaustOn = 0;
			LoadBlend(m_profile->loadCurve, m_load, m_profile->HasBank(kBank_ExhaustOff),
				m_profile->HasBank(kBank_ExhaustOn), m_profile->useOnLoadForMissingOff,
				m_profile->loadCrossfadeWidth, exhaustOff, exhaustOn);
			float exhaustGain = DbToLinear(m_profile->exhaustGainDb + m_profile->busTrimDb);
			UpdateBank(2, kBank_ExhaustOff, exhaustOff, exhaustGain, frame);
			UpdateBank(3, kBank_ExhaustOn, exhaustOn, exhaustGain, frame);
		}
		else {
			for (int bank = 2; bank < kMixedBanks; bank++) m_banks[bank] = BankState();
		}

		AssignVoiceSlots(frame);
		if (!controls.paused && controls.rpmValid) {
			if (m_shiftFinishing) {
				m_shiftCaptured = false;
				m_shiftTargetReady = false;
				m_shiftTargetUnavailable = false;
				m_shiftReversal = false;
				m_shiftFinishing = false;
			}
			m_shiftWasActive = controls.shiftActive;
		}

		if (m_state != kState_Running || m_engineVoicesCut)
			for (int voice = 0; voice < kMaxVoices; voice++)
				frame.voices[voice].force = true;
	}
}
