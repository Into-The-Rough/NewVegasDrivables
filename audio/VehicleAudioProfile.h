#pragma once

#include <string>
#include <vector>

namespace VehicleAudio
{
	constexpr int kMaxNodes = 32;			//selected pack peaks at 31 nodes in one bank
	constexpr int kMaxPathChars = 200;		//BSGameSound::filePath holds 254 bytes

	enum BankID
	{
		kBank_EngineOff,
		kBank_EngineOn,
		kBank_ExhaustOff,
		kBank_ExhaustOn,
		kBank_Transmission,
		kBank_Chain,
		kBank_Count
	};

	enum ShotID
	{
		kShot_Limiter,
		kShot_Upshift,
		kShot_Downshift,
		kShot_Reversal,
		kShot_TurboRelease,
		kShot_Backfire,
		kShot_Count
	};

	enum CurveID
	{
		kCurve_Linear,
		kCurve_EqualPower
	};

	struct RpmNode
	{
		float rpm = 0;
		float gain = 1.0f;
		std::string path;
	};

	struct OneShot
	{
		std::string path;
		float gain = 1.0f;
		float weight = 1.0f;
	};

	struct Profile
	{
		std::string id;
		std::string vehicleProfile;
		std::vector<RpmNode> banks[kBank_Count];
		std::vector<OneShot> shots[kShot_Count];
		std::string idleSample;			//provenance only, every donor idle is already one of the bank nodes
		std::string startSample;
		std::string shutdownSample;
		float startSeconds = 0;
		float shutdownSeconds = 0;
		float pitchMin = 0.75f;
		float pitchMax = 1.35f;
		float rpmSmoothing = 0.08f;
		float loadSmoothing = 0.12f;
		float shiftMinGain = 0.55f;
		float shiftAttack = 0.15f;
		float shiftRelease = 0.45f;
		float shiftGlideStart = 0.10f;
		float shiftGlideEnd = 0.80f;
		float shiftNodeFadeScale = 0.45f;
		float engineGainDb = 0;
		float exhaustGainDb = 0;
		float engineOffGain = 1.0f;
		float engineOnGain = 1.0f;
		float exhaustOffGain = 1.0f;
		float exhaustOnGain = 1.0f;
		float busTrimDb = -6.0f;
		float idleBoostDb = 0;
		float idleBoostStartRPM = 0;
		float idleBoostEndRPM = 0;
		//fraction of a node interval spent blending, the rest plays a single node
		float crossfadeWidth = 1.0f;
		float loadCrossfadeWidth = 1.0f;
		//switch plays one node per bank and swaps with a short timed fade, never a sustained blend
		bool switchNodes = false;
		float nodeSwitchFraction = 0;
		//set only when the donor bank cannot cover the physical rev range within the pitch bounds
		float sourceIdleRPM = 0;
		float sourceRedlineRPM = 0;
		float midrangeLift = 0;
		float pitchRise = 0;
		float pitchRiseStartRPM = 0;
		float pitchRiseEndRPM = 0;
		float physicalIdleRPM = 0;
		float physicalRedlineRPM = 0;
		bool MapsRPM() const { return sourceRedlineRPM > sourceIdleRPM && physicalRedlineRPM > physicalIdleRPM; }
		CurveID nodeCurve = kCurve_Linear;
		CurveID loadCurve = kCurve_Linear;
		bool useOnLoadForMissingOff = true;

		bool HasBank(BankID bank) const { return !banks[bank].empty(); }
	};

	struct Rejection
	{
		std::string profile;
		std::string reason;		//stable code shared with tools/beamng_audio_import/profile_model.py
		std::string field;
	};

	struct ParseResult
	{
		std::vector<Profile> profiles;
		std::vector<Rejection> rejected;
		int unknownKeys = 0;
	};

	//a rejected section never aborts the file, its vehicle simply stays on legacy audio
	bool ParseProfileText(const char* text, ParseResult& out);
	bool ParseProfileFile(const char* path, ParseResult& out);
	const Profile* FindProfile(const std::vector<Profile>& profiles, const char* id);

	//runtime paths must be exactly what the direct-file call sites already accept
	bool CheckRuntimePath(const std::string& path, std::string& reason);
}
