#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "Records.h"
#include "Showtime.h"
#include "StuntXP.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace Drivables::Records
{
	using namespace RecordsPolicy;
	using RideControls::Ride;

	constexpr UInt32 kRecordVersion = 4;
	constexpr UInt32 kVehicleRecordVersion = 3;
	constexpr UInt32 kVehicleRecordLimit = 1024;
	constexpr UInt32 kLogRecordVersion = 1;
	constexpr UInt32 kLogEntryBytes = 4 + 2 + 1 + 1 + 4 * 4 + 4;
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kWarpUnits = 3000.0f;
	constexpr float kSustainSeconds = 0.5f;
	constexpr float kPeakDrop = 0.9f;
	constexpr float kLandCheckSeconds = 1.0f;
	constexpr float kMinJumpMetres = 1.0f;
	constexpr float kDiveMinimum = 5.0f;
	constexpr unsigned kSamples = 64;
	constexpr float kCardGap = 45.0f;
	constexpr float kCrashSettle = 2.0f;
	constexpr float kCrashUpright = 0.85f;
	constexpr float kBalloonFlightSeconds = 10.0f, kSoftLandingSeconds = 60.0f;

	static RecordsPolicy::Book s_book;
	static bool s_imperial = true;

	struct Sample { float t, speed; };
	static Sample s_samples[kSamples];
	static unsigned s_sampleCount = 0, s_sampleHead = 0;
	static float s_clock = 0, s_lastCard = -kCardGap;

	static bool s_riding = false;
	static Ride s_ride = Ride::OnFoot;
	static UInt32 s_vehicle = 0;
	static std::map<UInt32, Sheet> s_vehicleSheets;
	static std::map<UInt32, Logbook> s_logs;

	static float GlobalValue(TESGlobal* global) { return global ? global->data : 0; }
	static void SaveLogs(NVSESerializationInterface* ser);

	static Logbook& StartLog(UInt32 vehicle)
	{
		Logbook& log = s_logs[vehicle];
		if (!log.firstYear) {
			GameTimeGlobals* time = GameTimeGlobals::Get();
			log.firstYear = (UInt16)GlobalValue(time->year);
			log.firstMonth = (UInt8)GlobalValue(time->month);
			log.firstDay = (UInt8)GlobalValue(time->day);
		}
		return log;
	}
	static bool s_havePosition = false;
	static float s_lastX = 0, s_lastY = 0, s_lastZ = 0;
	static float s_rideDistance = 0;
	static float s_speedPeak = 0;
	static float s_altitudePeak = 0;
	static float s_divePeak = 0;
	static bool s_air = false, s_landing = false;
	static float s_airTime = 0, s_takeoffZ = 0, s_topZ = 0, s_turn = 0, s_landTimer = 0;
	static float s_lastUp[3] = { 0, 0, 1 };
	static float s_wheelie = 0, s_stoppie = 0, s_manual = 0, s_gallop = 0, s_glide = 0;
	static unsigned s_kickflips = 0;
	static std::set<UInt32> s_runOver;

	struct CrashEpisode
	{
		bool active = false;
		float impact = 0, damage = 0, pitch = 0, roll = 0, quiet = 0;
		float last[9] = {};
		bool haveLast = false;
	};
	static CrashEpisode s_crash;

	static void Offer(Ride ride, Stat stat, float value, JumpNews* news = nullptr)
	{
		StuntXP::Open();
		if (Applies(stat, ride)) StuntXP::StatFeat(ride, stat, value);
		bool vehicleRecord = false;
		if (s_vehicle && ride == s_ride && Applies(stat, ride) && std::isfinite(value) && value > 0
			&& value >= kStats[(unsigned)stat].floor) {
			Sheet& own = s_vehicleSheets[s_vehicle];
			unsigned s = (unsigned)stat;
			bool better = kStats[s].lowerBetter ? value < own.value[s] : value > own.value[s];
			if (!own.set[s] || better) {
				vehicleRecord = own.set[s] && StuntXPPolicy::VehicleRecord(stat, own.value[s], value);
				own.set[s] = true;
				own.value[s] = own.baseline[s] = value;
			}
		}
		float previous = 0;
		Offered result = RecordsPolicy::Offer(s_book, ride, stat, value, previous, news || s_clock - s_lastCard >= kCardGap);
		bool typeRecord = result == Offered::Celebrated || (result == Offered::Improved && kStats[(unsigned)stat].quiet
			&& (unsigned)ride < kRideCount && s_book.sheets[(unsigned)ride].settled >= kSettleSeconds
			&& StuntXPPolicy::QuietRecord(previous, value));
		if (typeRecord || vehicleRecord) StuntXP::Record(typeRecord);
		StuntXP::Close();
		if (result == Offered::Ignored) return;
		char now[32], before[32];
		Format(stat, value, s_imperial, ride, now, sizeof(now));
		Log("records: %s %s %s (%s)", RideControls::kRideLabels[(unsigned)ride], Label(stat, ride), now,
			result == Offered::First ? "first" : result == Offered::Celebrated ? "new record" : "improved");
		if (result != Offered::Celebrated) return;
		if (news) {
			if (news->count < 4) news->labels[news->count++] = Label(stat, ride);
			return;
		}
		s_lastCard = s_clock;
		Format(stat, previous, s_imperial, ride, before, sizeof(before));
		char title[96], body[128];
		snprintf(title, sizeof(title), "%s %s", Label(stat, ride), now);
		snprintf(body, sizeof(body), "%s, previous best %s", RideControls::kRideLabels[(unsigned)ride], before);
		Showtime::ShowCard("New record", title, body);
		Showtime::Play(Showtime::Cue::Record);
	}

	static void ResetAir()
	{
		s_air = s_landing = false;
		s_airTime = s_turn = s_landTimer = 0;
	}

	static void BeginCrash()
	{
		if (s_crash.active) return;
		s_crash = CrashEpisode();
		s_crash.active = true;
		if (s_vehicle) s_logs[s_vehicle].crashes++;
	}

	static void FinishCrash()
	{
		if (!s_crash.active) return;
		StuntXP::Open();
		if (s_crash.impact > 0) Offer(s_ride, Stat::CrashImpact, s_crash.impact);
		if (s_crash.damage > 0) Offer(s_ride, Stat::CrashDamage, s_crash.damage);
		unsigned rolls = JumpJudge::Turns(s_crash.roll) + JumpJudge::Turns(s_crash.pitch);
		if (rolls) Offer(s_ride, Stat::CrashRolls, (float)rolls);
		StuntXP::Close();
		Log("records: crash over impact %.1f damage %.0f%% rolls %u", s_crash.impact, s_crash.damage, rolls);
		s_crash = CrashEpisode();
	}

	//rotation is counted through the whole tumble, the episode closes once the ride sits upright and quiet
	static void AdvanceCrash(const Inputs& in, float dt)
	{
		if (!s_crash.active && in.tumbling) BeginCrash();
		if (!s_crash.active) return;
		if (in.rotation) {
			float step[3];
			if (s_crash.haveLast && JumpJudge::RelativeRotation(s_crash.last, in.rotation, step)) {
				s_crash.roll += step[0];
				s_crash.pitch += step[1];
			}
			memcpy(s_crash.last, in.rotation, sizeof(s_crash.last));
			s_crash.haveLast = true;
		}
		bool settled = !in.tumbling && (!in.rotation || in.rotation[8] >= kCrashUpright);
		s_crash.quiet = settled ? s_crash.quiet + dt : 0;
		if (s_crash.quiet >= kCrashSettle) FinishCrash();
	}

	static void EndRide()
	{
		FinishCrash();
		if (s_speedPeak > 0) Offer(s_ride, Stat::TopSpeed, s_speedPeak);
		if (s_altitudePeak > 0) Offer(s_ride, Stat::Altitude, s_altitudePeak);
		if (s_divePeak > 0) Offer(s_ride, Stat::Dive, s_divePeak);
		if (s_glide > 0) Offer(s_ride, Stat::Glide, s_glide);
		if (s_gallop > 0) Offer(s_ride, Stat::Gallop, s_gallop);
		if (s_kickflips) Offer(s_ride, Stat::Kickflips, (float)s_kickflips);
		if (!s_runOver.empty()) Offer(s_ride, Stat::RunOver, (float)s_runOver.size());
		if (s_vehicle) s_logs[s_vehicle].runOver += (UInt32)s_runOver.size();
		if (s_rideDistance > 0) Offer(s_ride, Stat::LongestRide, s_rideDistance);
		s_speedPeak = s_altitudePeak = s_divePeak = s_glide = s_gallop = s_rideDistance = 0;
		s_wheelie = s_stoppie = s_manual = 0;
		s_kickflips = 0;
		s_runOver.clear();
		s_sampleCount = 0;
		ResetAir();
	}

	static float Sustained(float speed)
	{
		s_samples[s_sampleHead] = { s_clock, speed };
		s_sampleHead = (s_sampleHead + 1) % kSamples;
		if (s_sampleCount < kSamples) s_sampleCount++;
		float oldest = s_clock, low = speed;
		for (unsigned i = 0; i < s_sampleCount; i++) {
			const Sample& sample = s_samples[i];
			if (s_clock - sample.t > kSustainSeconds) continue;
			if (sample.t < oldest) oldest = sample.t;
			if (sample.speed < low) low = sample.speed;
		}
		return s_clock - oldest >= kSustainSeconds * 0.8f ? low : 0;
	}

	static void Timed(float& timer, bool active, Stat stat, float dt)
	{
		if (active) { timer += dt; return; }
		if (timer > 0) Offer(s_ride, stat, timer);
		timer = 0;
	}

	void Update(const Inputs& in, float dt)
	{
		s_imperial = in.imperial;
		if (!(dt > 0) || dt > 0.25f) return;
		s_clock += dt;
		StuntXP::Update(dt);
		Ride ride = in.riding ? in.ride : Ride::OnFoot;
		UInt32 vehicle = in.riding ? in.vehicle : 0;
		if (ride != s_ride || in.riding != s_riding || vehicle != s_vehicle) {
			if (s_riding) EndRide();
			s_riding = in.riding;
			s_ride = ride;
			s_vehicle = vehicle;
			if (s_riding && s_vehicle) StartLog(s_vehicle).rides++;
			s_havePosition = false;
		}
		if (!s_riding) return;
		if (s_vehicle) s_logs[s_vehicle].seconds += dt;
		if ((unsigned)s_ride < kRideCount) s_book.sheets[(unsigned)s_ride].settled += dt;

		float step = 0;
		bool warped = false;
		if (s_havePosition) {
			float dx = in.x - s_lastX, dy = in.y - s_lastY, dz = in.z - s_lastZ;
			step = sqrtf(dx * dx + dy * dy + dz * dz);
			warped = !std::isfinite(step) || step > kWarpUnits;
		}
		float verticalSpeed = s_havePosition && !warped ? (in.z - s_lastZ) / kUnitsPerMetre / dt : 0;
		s_lastX = in.x; s_lastY = in.y; s_lastZ = in.z;
		s_havePosition = true;
		if (warped) { s_sampleCount = 0; ResetAir(); return; }

		float metres = step / kUnitsPerMetre;
		s_rideDistance += metres;
		Sheet& sheet = s_book.sheets[(unsigned)s_ride];
		if (Applies(Stat::Distance, s_ride) && metres > 0) {
			float before = sheet.value[(unsigned)Stat::Distance];
			sheet.value[(unsigned)Stat::Distance] += metres;
			for (unsigned m = 0; m < StuntXPPolicy::kMilestones; m++)
				if (before < StuntXPPolicy::kMilestoneMetres[m] && sheet.value[(unsigned)Stat::Distance] >= StuntXPPolicy::kMilestoneMetres[m])
					StuntXP::Feat(0, StuntXPPolicy::kMilestoneXP[m]);
			sheet.set[(unsigned)Stat::Distance] = true;
			if (s_vehicle) {
				Sheet& own = s_vehicleSheets[s_vehicle];
				own.value[(unsigned)Stat::Distance] += metres;
				own.set[(unsigned)Stat::Distance] = true;
			}
		}

		float sustained = Sustained(metres / dt);
		if (sustained > s_speedPeak) s_speedPeak = sustained;
		else if (s_speedPeak > 0 && sustained < s_speedPeak * kPeakDrop) {
			Offer(s_ride, Stat::TopSpeed, s_speedPeak);
			s_speedPeak = 0;
		}

		if (in.aircraft && in.altitude >= 0) {
			if (in.altitude > s_altitudePeak) s_altitudePeak = in.altitude;
			else if (s_altitudePeak > 0 && in.altitude < s_altitudePeak * kPeakDrop) {
				Offer(s_ride, Stat::Altitude, s_altitudePeak);
				s_altitudePeak = 0;
			}
			float dive = in.airborne ? -verticalSpeed : 0;
			if (dive > kDiveMinimum && dive > s_divePeak) s_divePeak = dive;
			else if (s_divePeak > 0 && dive < s_divePeak * 0.5f) {
				Offer(s_ride, Stat::Dive, s_divePeak);
				s_divePeak = 0;
			}
			Timed(s_glide, in.airborne && !in.engineOn, Stat::Glide, dt);
		}

		Timed(s_wheelie, in.wheelie, Stat::Wheelie, dt);
		Timed(s_stoppie, in.stoppie, Stat::Stoppie, dt);
		Timed(s_manual, in.manual, Stat::Manual, dt);
		Timed(s_gallop, in.gallop && metres / dt > 1.5f, Stat::Gallop, dt);

		AdvanceCrash(in, dt);
		if (!in.aircraft && !in.judged) {
			if (in.airborne && !in.tumbling) {
				if (!s_air) {
					ResetAir();
					s_air = true;
					s_takeoffZ = s_topZ = in.z;
					if (in.haveUp) { s_lastUp[0] = in.upX; s_lastUp[1] = in.upY; s_lastUp[2] = in.upZ; }
				}
				s_airTime += dt;
				if (in.z > s_topZ) s_topZ = in.z;
				if (in.haveUp) {
					float dot = s_lastUp[0] * in.upX + s_lastUp[1] * in.upY + s_lastUp[2] * in.upZ;
					dot = dot > 1 ? 1 : dot < -1 ? -1 : dot;
					s_turn += acosf(dot);
					s_lastUp[0] = in.upX; s_lastUp[1] = in.upY; s_lastUp[2] = in.upZ;
				}
			}
			else if (s_air && !s_landing) {
				if (in.tumbling) ResetAir();
				else { s_landing = true; s_landTimer = 0; }
			}
			if (s_landing) {
				s_landTimer += dt;
				if (in.tumbling) ResetAir();
				else if (s_landTimer >= kLandCheckSeconds) {
					float height = (s_topZ - s_takeoffZ) / kUnitsPerMetre;
					if (height >= kMinJumpMetres) {
						if (s_vehicle) s_logs[s_vehicle].jumps++;
						StuntXP::Open();
						Offer(s_ride, Stat::Airtime, s_airTime);
						Offer(s_ride, Stat::JumpHeight, height);
						unsigned flips = (unsigned)((s_turn + 0.35f) / 6.2831853f);
						if (flips) Offer(s_ride, Stat::Flips, (float)flips);
						StuntXP::Close();
					}
					ResetAir();
				}
			}
		}
	}

	void Kickflip() { if (s_riding) s_kickflips++; }

	void Crash(float impactSpeed, float damageFraction)
	{
		if (!s_riding) return;
		BeginCrash();
		s_crash.quiet = 0;
		if (std::isfinite(impactSpeed) && impactSpeed > s_crash.impact) s_crash.impact = impactSpeed;
		if (std::isfinite(damageFraction) && damageFraction > 0) s_crash.damage += damageFraction * 100.0f;
	}

	JumpNews Jump(const JumpJudge::Result& jump, bool readout)
	{
		JumpNews news;
		if (!s_riding) return news;
		if (s_vehicle) s_logs[s_vehicle].jumps++;
		if (jump.grade == JumpJudge::kWipeout) return news;
		JumpNews* sink = readout ? &news : nullptr;
		StuntXP::Open(StuntXPPolicy::JumpGrade(jump.grade));
		Offer(s_ride, Stat::Airtime, jump.airtime, sink);
		if (jump.height >= kMinJumpMetres) Offer(s_ride, Stat::JumpHeight, jump.height, sink);
		Offer(s_ride, Stat::LongestJump, jump.distance, sink);
		if (jump.drop > 0) Offer(s_ride, Stat::BiggestDrop, jump.drop, sink);
		if (unsigned flips = JumpJudge::Turns(jump.pitch)) Offer(s_ride, Stat::Flips, (float)flips, sink);
		if (unsigned rolls = JumpJudge::Turns(jump.roll)) Offer(s_ride, Stat::BarrelRolls, (float)rolls, sink);
		if (unsigned halves = JumpJudge::HalfTurns(jump.yaw)) Offer(s_ride, Stat::Spin, halves * 180.0f, sink);
		StuntXP::Close();
		return news;
	}

	const Logbook* VehicleLog(UInt32 profile)
	{
		auto found = s_logs.find(profile);
		return found == s_logs.end() ? nullptr : &found->second;
	}

	void Knockdowns(unsigned count)
	{
		if (s_riding && count) Offer(s_ride, Stat::Knockdowns, (float)count);
	}

	void RunOver(UInt32 refID) { if (s_riding && refID) s_runOver.insert(refID); }

	JumpNews Stunt(Stat stat, float value)
	{
		JumpNews news;
		if (s_riding) Offer(s_ride, stat, value, &news);
		return news;
	}

	void ParachuteLanded(float heightMetres)
	{
		if (heightMetres > 0) Offer(Ride::Parachute, Stat::LowestPull, heightMetres);
	}

	void BalloonLanded(float seconds, float metres, float sink)
	{
		if (!s_riding || s_ride != Ride::Balloon || !(seconds >= kBalloonFlightSeconds)) return;
		StuntXP::Open();
		Offer(s_ride, Stat::BalloonFlight, seconds);
		if (metres > 0) Offer(s_ride, Stat::BalloonDistance, metres);
		//a hop off the ground and back is no landing to judge
		if (seconds >= kSoftLandingSeconds && sink > 0) Offer(s_ride, Stat::SoftLanding, sink);
		StuntXP::Close();
	}

	const RecordsPolicy::Book& Sheets() { return s_book; }
	Ride CurrentRide() { return s_riding ? s_ride : Ride::OnFoot; }
	bool Imperial() { return s_imperial; }

	const Sheet* VehicleSheet(UInt32 profile)
	{
		auto found = s_vehicleSheets.find(profile);
		return found == s_vehicleSheets.end() ? nullptr : &found->second;
	}

	float VehicleBest(UInt32 profile)
	{
		const Sheet* sheet = VehicleSheet(profile);
		unsigned top = (unsigned)Stat::TopSpeed;
		return sheet && sheet->set[top] ? sheet->value[top] : 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord(kRecordType, kRecordVersion)) return;
		ser->WriteRecord32(kRideCount);
		ser->WriteRecord32(kStatCount);
		for (unsigned r = 0; r < kRideCount; r++) {
			ser->WriteRecordData(&s_book.sheets[r].settled, sizeof(float));
			for (unsigned s = 0; s < kStatCount; s++) {
				ser->WriteRecord8(s_book.sheets[r].set[s] ? 1 : 0);
				ser->WriteRecordData(&s_book.sheets[r].value[s], sizeof(float));
				ser->WriteRecordData(&s_book.sheets[r].baseline[s], sizeof(float));
			}
		}
		SaveLogs(ser);
		StuntXP::Save(ser);
		if (s_vehicleSheets.empty() || !ser->OpenRecord(kVehicleRecordType, kVehicleRecordVersion)) return;
		ser->WriteRecord32((UInt32)s_vehicleSheets.size());
		ser->WriteRecord32(kStatCount);
		for (const auto& vehicle : s_vehicleSheets) {
			ser->WriteRecord32(vehicle.first);
			for (unsigned s = 0; s < kStatCount; s++) {
				ser->WriteRecord8(vehicle.second.set[s] ? 1 : 0);
				ser->WriteRecordData(&vehicle.second.value[s], sizeof(float));
			}
		}
	}

	static void SaveLogs(NVSESerializationInterface* ser)
	{
		if (s_logs.empty() || !ser->OpenRecord(kLogRecordType, kLogRecordVersion)) return;
		ser->WriteRecord32((UInt32)s_logs.size());
		for (const auto& entry : s_logs) {
			const Logbook& log = entry.second;
			ser->WriteRecord32(entry.first);
			ser->WriteRecordData(&log.firstYear, 2);
			ser->WriteRecord8(log.firstMonth);
			ser->WriteRecord8(log.firstDay);
			ser->WriteRecord32(log.rides);
			ser->WriteRecord32(log.jumps);
			ser->WriteRecord32(log.crashes);
			ser->WriteRecord32(log.runOver);
			ser->WriteRecordData(&log.seconds, sizeof(float));
		}
	}

	void LoadLogs(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version != kLogRecordVersion || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		if (count > kVehicleRecordLimit || length != 4 + count * kLogEntryBytes) {
			Log("records: rejected malformed logbooks, %u entries length %u", count, length);
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			UInt32 saved = ser->ReadRecord32(), profile = 0;
			Logbook log;
			ser->ReadRecordData(&log.firstYear, 2);
			ser->ReadRecordData(&log.firstMonth, 1);
			ser->ReadRecordData(&log.firstDay, 1);
			log.rides = ser->ReadRecord32();
			log.jumps = ser->ReadRecord32();
			log.crashes = ser->ReadRecord32();
			log.runOver = ser->ReadRecord32();
			ser->ReadRecordData(&log.seconds, sizeof(float));
			if (!std::isfinite(log.seconds) || log.seconds < 0) log.seconds = 0;
			if (ser->ResolveRefID(saved, &profile) && profile) s_logs[profile] = log;
		}
	}

	void LoadVehicles(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version < 1 || version > kVehicleRecordVersion || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		UInt32 stats = version == 1 ? 1 : ser->ReadRecord32();
		UInt32 entry = version == 1 ? 8 : 4 + stats * 5;
		if (count > kVehicleRecordLimit || stats > 64 || length != (version == 1 ? 4 : 8) + count * entry) {
			Log("records: rejected malformed vehicle records, %u entries length %u", count, length);
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			UInt32 saved = ser->ReadRecord32(), profile = 0;
			Sheet sheet;
			for (UInt32 s = 0; s < stats; s++) {
				UInt8 set = 1;
				float value = 0;
				if (version != 1) ser->ReadRecordData(&set, 1);
				ser->ReadRecordData(&value, sizeof(float));
				//version 1 held top speed alone
				UInt32 stat = version == 1 ? (UInt32)Stat::TopSpeed : s;
				if (stat < kStatCount && set && std::isfinite(value) && value > 0) {
					sheet.set[stat] = true;
					sheet.value[stat] = sheet.baseline[stat] = value;
				}
			}
			//older saves counted rolls and wobble as flips, those can never be beaten honestly
			if (version < 3) {
				sheet.set[(unsigned)Stat::Flips] = false;
				sheet.value[(unsigned)Stat::Flips] = sheet.baseline[(unsigned)Stat::Flips] = 0;
			}
			//profiles are ESP base forms, the load order may have moved them
			if (ser->ResolveRefID(saved, &profile) && profile) s_vehicleSheets[profile] = sheet;
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version < 1 || version > kRecordVersion || length < 8) return;
		UInt32 entry = version == 1 ? 5 : 9, perRide = version >= 3 ? 4 : 0;
		UInt32 rides = ser->ReadRecord32(), stats = ser->ReadRecord32();
		if (rides > 64 || stats > 64 || length != 8 + rides * (perRide + stats * entry)) {
			Log("records: rejected malformed record %u x %u length %u", rides, stats, length);
			return;
		}
		for (UInt32 r = 0; r < rides; r++) {
			if (version >= 3) {
				float settled = 0;
				ser->ReadRecordData(&settled, sizeof(float));
				if (r < kRideCount && std::isfinite(settled) && settled >= 0) s_book.sheets[r].settled = settled;
			}
			for (UInt32 s = 0; s < stats; s++) {
				UInt8 set = 0;
				float value = 0, baseline = 0;
				ser->ReadRecordData(&set, 1);
				ser->ReadRecordData(&value, sizeof(float));
				if (version == 1) baseline = value;
				else ser->ReadRecordData(&baseline, sizeof(float));
				if (r < kRideCount && s < kStatCount && std::isfinite(value) && std::isfinite(baseline)) {
					if (value < kStats[s].floor) set = 0;
					s_book.sheets[r].set[s] = set != 0;
					s_book.sheets[r].value[s] = value;
					s_book.sheets[r].baseline[s] = baseline;
				}
			}
		}
		if (version < 4)
			for (UInt32 r = 0; r < kRideCount; r++) {
				Sheet& sheet = s_book.sheets[r];
				unsigned flips = (unsigned)Stat::Flips;
				sheet.set[flips] = false;
				sheet.value[flips] = sheet.baseline[flips] = 0;
			}
	}

	void Clear()
	{
		s_book = RecordsPolicy::Book();
		s_riding = false;
		s_ride = Ride::OnFoot;
		s_vehicle = 0;
		s_vehicleSheets.clear();
		s_logs.clear();
		s_havePosition = false;
		s_speedPeak = s_altitudePeak = s_divePeak = s_glide = s_gallop = s_rideDistance = 0;
		s_wheelie = s_stoppie = s_manual = 0;
		s_kickflips = 0;
		s_runOver.clear();
		s_sampleCount = 0;
		s_crash = CrashEpisode();
		ResetAir();
		StuntXP::Clear();
	}
}
