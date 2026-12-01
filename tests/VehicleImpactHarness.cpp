#include "../audio/VehicleImpactProfile.h"
#include "../audio/VehicleImpactMixer.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace VehicleImpact;

namespace
{
	bool Near(float value, float expected, float tolerance)
	{
		return fabsf(value - expected) <= tolerance;
	}

	float DbToLin(float db)
	{
		return powf(10.0f, db * 0.05f);
	}

	const char* Flag(bool ok)
	{
		return ok ? "ok" : "FAIL";
	}

	ImpactProfile TestProfile()
	{
		ImpactProfile profile;
		profile.tapMinimumSpeed = 50.0f;
		profile.hitSpeed = 200.0f;
		profile.fullGainSpeed = 400.0f;
		profile.chassisEnergyKJ = 20.0f;
		profile.banks[kClass_Wood].tapFolder = "Data\\snd\\wood\\tap\\";
		profile.banks[kClass_Wood].hitFolder = "Data\\snd\\wood\\hit\\";
		profile.banks[kClass_Wood].breakFolder = "Data\\snd\\wood\\break\\";
		profile.banks[kClass_Vegetation].hitFolder = "Data\\snd\\veg\\hit\\";
		profile.banks[kClass_Organic].hitFolder = "Data\\snd\\flesh\\";
		profile.banks[kClass_GenericRigid].tapFolder = "Data\\snd\\gen\\tap\\";
		profile.banks[kClass_GenericRigid].hitFolder = "Data\\snd\\gen\\hit\\";
		profile.banks[kClass_GenericRigid].gainDb = -6.0f;
		profile.materialClass[9] = kClass_Wood;
		return profile;
	}

	Contact RigidContact(unsigned refID, float speed, float energy, int material = 9)
	{
		Contact contact;
		contact.refID = refID;
		contact.rawMaterial = material;
		contact.inwardSpeed = speed;
		contact.energyKJ = energy;
		return contact;
	}

	int CountReason(const Frame& frame, SuppressReason reason)
	{
		int count = 0;
		for (int i = 0; i < frame.suppressedCount; i++)
			if (frame.suppressed[i].reason == reason) count++;
		return count;
	}

	bool ParserGeneralGate()
	{
		ParseResult result;
		bool defaults = ParseImpactText("[General]\nfSameTargetCooldownSeconds=0.5\n"
			"iMaximumImpactVoices=3\nfTapMinimumSpeed=80\n", result);
		bool values = defaults && Near(result.profile.sameTargetCooldown, 0.5f, 0.001f)
			&& result.profile.maxVoices == 3 && Near(result.profile.tapMinimumSpeed, 80.0f, 0.001f)
			&& Near(result.profile.globalCooldown, 0.06f, 0.001f);

		ParseResult badNumber;
		bool rejectsText = !ParseImpactText("[General]\nfHitSpeed=fast\n", badNumber)
			&& badNumber.rejected.size() == 1 && badNumber.rejected[0].reason == "bad-number";
		ParseResult badRange;
		bool rejectsRange = !ParseImpactText("[General]\niMaximumImpactVoices=9\n", badRange)
			&& !badRange.valid;
		ParseResult badInf;
		bool rejectsInf = !ParseImpactText("[General]\nfHitSpeed=inf\n", badInf);
		ParseResult unknown;
		bool countsUnknown = ParseImpactText("[General]\nfNotAKey=1\n", unknown)
			&& unknown.unknownKeys == 1 && unknown.valid;
		ParseResult badSection;
		bool rejectsSection = !ParseImpactText("[Nonsense]\nkey=1\n", badSection)
			&& badSection.rejected[0].reason == "unknown-section";

		bool pass = values && rejectsText && rejectsRange && rejectsInf && countsUnknown && rejectsSection;
		printf("parser general: values %s bad-number %s range %s inf %s unknown %s section %s -> %s\n",
			Flag(values), Flag(rejectsText), Flag(rejectsRange), Flag(rejectsInf),
			Flag(countsUnknown), Flag(rejectsSection), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool ParserBankGate()
	{
		ParseResult good;
		bool banks = ParseImpactText(
			"[MaterialMap]\n17=thin_metal\n"
			"[ImpactBank.thin_metal]\n"
			"sTapFolder=Data\\Sound\\fx\\drivables\\impacts\\thin_metal\\tap\\\n"
			"fGainDb=-4\n"
			"[ImpactOverrides]\nSign25MPH01=thin_metal\n", good);
		banks = banks && good.profile.materialClass[17] == kClass_ThinMetal
			&& good.profile.banks[kClass_ThinMetal].tapFolder
				== "Data\\Sound\\fx\\drivables\\impacts\\thin_metal\\tap\\"
			&& Near(good.profile.banks[kClass_ThinMetal].gainDb, -4.0f, 0.001f)
			&& good.profile.OverrideClass("sign25mph01") == kClass_ThinMetal
			&& good.profile.OverrideClass("NotThere") == kClass_None;

		ParseResult badClass;
		bool rejectsClass = !ParseImpactText("[ImpactBank.granite]\nfGainDb=0\n", badClass)
			&& badClass.rejected[0].reason == "unknown-class";
		ParseResult badMap;
		bool rejectsMap = !ParseImpactText("[MaterialMap]\n99=wood\n", badMap)
			&& badMap.rejected[0].reason == "bad-material-index";
		ParseResult badMapClass;
		bool rejectsMapClass = !ParseImpactText("[MaterialMap]\n5=granite\n", badMapClass)
			&& badMapClass.rejected[0].reason == "unknown-class";

		std::string reason;
		bool paths = !CheckFolderPath("Sound\\fx\\x\\", reason)
			&& !CheckFolderPath("Data\\Sound/fx\\x\\", reason)
			&& !CheckFolderPath("Data\\Sound\\..\\x\\", reason)
			&& !CheckFolderPath("Data\\Sound\\fx\\x", reason)
			&& !CheckFolderPath("C:\\Data\\Sound\\x\\", reason)
			&& CheckFolderPath("Data\\Sound\\fx\\x\\", reason)
			&& CheckFolderPath("fx\\phy\\stone\\concrete_small\\", reason)
			&& !CheckFolderPath("fx\\phy\\stone\\concrete_small", reason);

		ParseResult dupe;
		bool rejectsDupe = !ParseImpactText(
			"[ImpactOverrides]\nCrate01=wood\nCrate01=stone\n", dupe)
			&& dupe.rejected[0].reason == "duplicate-key"
			&& dupe.profile.OverrideClass("Crate01") == kClass_Stone;

		bool pass = banks && rejectsClass && rejectsMap && rejectsMapClass && paths && rejectsDupe;
		printf("parser banks: sections %s class %s map %s map-class %s paths %s dupe %s -> %s\n",
			Flag(banks), Flag(rejectsClass), Flag(rejectsMap), Flag(rejectsMapClass),
			Flag(paths), Flag(rejectsDupe), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool DestructibleValueGate()
	{
		float breakKJ = 0, workKJ = 0;
		int cls = kClass_None;
		std::string reason;
		bool two = ParseDestructibleValue("4,2", breakKJ, workKJ, cls, reason)
			&& Near(breakKJ, 4.0f, 0.001f) && Near(workKJ, 2.0f, 0.001f) && cls == kClass_None;
		bool three = ParseDestructibleValue("1.5, 0.6, thin_metal", breakKJ, workKJ, cls, reason)
			&& Near(breakKJ, 1.5f, 0.001f) && Near(workKJ, 0.6f, 0.001f) && cls == kClass_ThinMetal;
		bool badClass = !ParseDestructibleValue("1.5,0.6,granite", breakKJ, workKJ, cls, reason)
			&& reason == "unknown-class";
		bool badOrder = !ParseDestructibleValue("2,4", breakKJ, workKJ, cls, reason);
		bool badCount = !ParseDestructibleValue("1,1,wood,extra", breakKJ, workKJ, cls, reason);
		bool badText = !ParseDestructibleValue("abc,1", breakKJ, workKJ, cls, reason);

		bool pass = two && three && badClass && badOrder && badCount && badText;
		printf("destructible value: two %s three %s class %s order %s count %s text %s -> %s\n",
			Flag(two), Flag(three), Flag(badClass), Flag(badOrder), Flag(badCount), Flag(badText),
			pass ? "PASS" : "FAIL");
		return pass;
	}

	bool ClassifyGate()
	{
		ImpactProfile profile = TestProfile();
		ParseResult parsed;
		ParseImpactText("[ImpactOverrides]\nSign25MPH01=thin_metal\n", parsed);
		parsed.profile.materialClass[9] = kClass_Wood;

		Contact actor;
		actor.isActor = true;
		actor.editorID = "Sign25MPH01";
		actor.rawMaterial = 9;
		bool actorFirst = Classify(actor, parsed.profile) == kClass_Organic;

		Contact overridden;
		overridden.editorID = "Sign25MPH01";
		overridden.destructibleClass = kClass_Wood;
		overridden.rawMaterial = 9;
		bool overrideBeats = Classify(overridden, parsed.profile) == kClass_ThinMetal;

		Contact destructible;
		destructible.destructibleClass = kClass_Vegetation;
		destructible.rawMaterial = 9;
		bool destructibleBeats = Classify(destructible, parsed.profile) == kClass_Vegetation;

		Contact mapped;
		mapped.rawMaterial = 9;
		bool mappedMaterial = Classify(mapped, parsed.profile) == kClass_Wood;

		Contact unmapped;
		unmapped.rawMaterial = 16;
		bool engineTier = Classify(unmapped, parsed.profile) == kClass_EngineMaterial;

		Contact outOfRange;
		outOfRange.rawMaterial = 99;
		bool rangeGeneric = Classify(outOfRange, parsed.profile) == kClass_GenericRigid;

		Contact unknown;
		bool noMaterial = Classify(unknown, parsed.profile) == kClass_GenericRigid;

		bool pass = actorFirst && overrideBeats && destructibleBeats && mappedMaterial
			&& engineTier && rangeGeneric && noMaterial;
		printf("classify: actor %s override %s destructible %s material %s engine %s range %s none %s -> %s\n",
			Flag(actorFirst), Flag(overrideBeats), Flag(destructibleBeats), Flag(mappedMaterial),
			Flag(engineTier), Flag(rangeGeneric), Flag(noMaterial), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool SeverityGate()
	{
		ImpactProfile profile = TestProfile();
		Contact slow = RigidContact(1, 100.0f, 1.0f);
		Contact fast = RigidContact(1, 250.0f, 10.0f);
		Contact broke = RigidContact(1, 30.0f, 10.0f);
		broke.broke = true;
		Contact actor = RigidContact(1, 300.0f, 10.0f);
		actor.isActor = true;
		Contact landing = RigidContact(1, 300.0f, 10.0f);
		landing.isLanding = true;

		bool kinds = SeverityKind(slow, profile) == kImpact_Tap
			&& SeverityKind(fast, profile) == kImpact_Hit
			&& SeverityKind(broke, profile) == kImpact_Break
			&& SeverityKind(actor, profile) == kImpact_Actor
			&& SeverityKind(landing, profile) == kImpact_Landing;
		bool gains = Near(SeverityGain(400.0f, profile), 1.0f, 0.001f)
			&& Near(SeverityGain(4000.0f, profile), 1.0f, 0.001f)
			&& Near(SeverityGain(200.0f, profile), 0.5f, 0.001f)
			&& Near(SeverityGain(1.0f, profile), kMinSeverityGain, 0.001f);

		bool pass = kinds && gains;
		printf("severity: kinds %s gains %s -> %s\n", Flag(kinds), Flag(gains), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool FloorGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x100, 20.0f, 0.5f));
		dispatcher.EndFrame(frame);
		bool floored = frame.requestCount == 0 && CountReason(frame, kSuppress_BelowFloor) == 1;

		dispatcher.BeginFrame(0.016f);
		Contact slowBreak = RigidContact(0x100, 20.0f, 5.0f);
		slowBreak.broke = true;
		dispatcher.Submit(slowBreak);
		dispatcher.EndFrame(frame);
		bool breakExempt = frame.requestCount == 1 && frame.requests[0].kind == kImpact_Break;

		bool pass = floored && breakExempt;
		printf("floor: below %s break-exempt %s -> %s\n", Flag(floored), Flag(breakExempt),
			pass ? "PASS" : "FAIL");
		return pass;
	}

	bool DedupGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		for (int ray = 0; ray < 5; ray++)
			dispatcher.Submit(RigidContact(0x200, 250.0f, 4.0f + ray));
		dispatcher.EndFrame(frame);
		bool oneEvent = frame.requestCount == 1 && CountReason(frame, kSuppress_DuplicateRay) == 4;
		bool strongest = frame.requestCount == 1 && Near(frame.requests[0].energyKJ, 8.0f, 0.001f);

		dispatcher.Clear();
		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x201, 250.0f, 4.0f));
		Contact broke = RigidContact(0x201, 250.0f, 2.0f);
		broke.broke = true;
		dispatcher.Submit(broke);
		dispatcher.Submit(RigidContact(0x201, 250.0f, 9.0f));
		dispatcher.EndFrame(frame);
		bool breakWins = frame.requestCount == 1 && frame.requests[0].kind == kImpact_Break
			&& CountReason(frame, kSuppress_BreakSuppressedHit) == 2;

		bool pass = oneEvent && strongest && breakWins;
		printf("dedup: one-event %s strongest %s break-wins %s -> %s\n",
			Flag(oneEvent), Flag(strongest), Flag(breakWins), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool CooldownGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x300, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		bool first = frame.requestCount == 1;

		dispatcher.BeginFrame(0.1f);
		dispatcher.Submit(RigidContact(0x300, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		bool held = frame.requestCount == 0
			&& CountReason(frame, kSuppress_SameTargetCooldown) == 1;

		dispatcher.BeginFrame(0.5f);
		dispatcher.Submit(RigidContact(0x300, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		bool released = frame.requestCount == 1;

		dispatcher.BeginFrame(0.016f);
		Contact broke = RigidContact(0x300, 250.0f, 4.0f);
		broke.broke = true;
		dispatcher.Submit(broke);
		dispatcher.EndFrame(frame);
		bool breakThrough = frame.requestCount == 1 && frame.requests[0].kind == kImpact_Break;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x300, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		dispatcher.Clear();
		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x300, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		bool cleared = frame.requestCount == 1;

		bool pass = first && held && released && breakThrough && cleared;
		printf("cooldown: first %s held %s released %s break %s cleared %s -> %s\n",
			Flag(first), Flag(held), Flag(released), Flag(breakThrough), Flag(cleared),
			pass ? "PASS" : "FAIL");
		return pass;
	}

	bool OwnerlessGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		Contact wall = RigidContact(0, 250.0f, 4.0f, 0);
		wall.x = 10.0f; wall.y = 10.0f; wall.z = 10.0f;
		Contact near = wall;
		near.x = 12.0f;
		Contact far = wall;
		far.x = 500.0f;
		far.energyKJ = 3.0f;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(wall);
		dispatcher.Submit(near);
		dispatcher.Submit(far);
		dispatcher.EndFrame(frame);
		bool merged = frame.requestCount == 2 && CountReason(frame, kSuppress_DuplicateRay) == 1;

		dispatcher.BeginFrame(0.1f);
		dispatcher.Submit(wall);
		dispatcher.EndFrame(frame);
		bool held = frame.requestCount == 0
			&& CountReason(frame, kSuppress_SameTargetCooldown) == 1;

		dispatcher.BeginFrame(1.0f);
		dispatcher.Submit(wall);
		dispatcher.EndFrame(frame);
		bool expired = frame.requestCount == 1;

		bool keys = OwnerlessKey(0, 10.0f, 10.0f, 10.0f, 64.0f) == OwnerlessKey(0, 12.0f, 10.0f, 10.0f, 64.0f)
			&& OwnerlessKey(0, 10.0f, 10.0f, 10.0f, 64.0f) != OwnerlessKey(0, 500.0f, 10.0f, 10.0f, 64.0f)
			&& OwnerlessKey(0, 10.0f, 10.0f, 10.0f, 64.0f) != OwnerlessKey(5, 10.0f, 10.0f, 10.0f, 64.0f);

		bool pass = merged && held && expired && keys;
		printf("ownerless: merged %s held %s expired %s keys %s -> %s\n",
			Flag(merged), Flag(held), Flag(expired), Flag(keys), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool RankBudgetGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x400, 100.0f, 1.0f));
		dispatcher.Submit(RigidContact(0x401, 250.0f, 5.0f));
		Contact broke = RigidContact(0x402, 250.0f, 3.0f);
		broke.broke = true;
		dispatcher.Submit(broke);
		Contact actor = RigidContact(0x403, 250.0f, 2.0f);
		actor.isActor = true;
		dispatcher.Submit(actor);
		dispatcher.EndFrame(frame);

		bool capped = frame.requestCount == 2;
		bool order = capped && frame.requests[0].kind == kImpact_Break
			&& frame.requests[1].kind == kImpact_Actor;
		bool logged = CountReason(frame, kSuppress_VoiceBudget) == 2;

		bool pass = capped && order && logged;
		printf("rank/budget: capped %s order %s logged %s -> %s\n",
			Flag(capped), Flag(order), Flag(logged), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool ActorBudgetGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		for (unsigned victim = 0; victim < 3; victim++) {
			Contact actor = RigidContact(0x500 + victim, 250.0f, 2.0f + victim);
			actor.isActor = true;
			dispatcher.Submit(actor);
		}
		dispatcher.EndFrame(frame);
		bool one = frame.requestCount == 1 && frame.requests[0].kind == kImpact_Actor;
		bool strongest = one && Near(frame.requests[0].energyKJ, 4.0f, 0.001f);
		bool logged = CountReason(frame, kSuppress_ActorBudget) == 2;
		bool folder = one && frame.requests[0].folder
			&& !strcmp(frame.requests[0].folder, "Data\\snd\\flesh\\");

		bool pass = one && strongest && logged && folder;
		printf("actor budget: one %s strongest %s logged %s folder %s -> %s\n",
			Flag(one), Flag(strongest), Flag(logged), Flag(folder), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool LandingGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		Contact landing;
		landing.refID = 0x600;
		landing.isLanding = true;
		landing.inwardSpeed = 300.0f;
		landing.energyKJ = 30.0f;
		dispatcher.Submit(landing);
		dispatcher.Submit(RigidContact(0x601, 250.0f, 5.0f));
		Contact broke = RigidContact(0x602, 250.0f, 3.0f);
		broke.broke = true;
		dispatcher.Submit(broke);
		dispatcher.EndFrame(frame);

		bool suppressed = CountReason(frame, kSuppress_LandingSuppressed) == 1;
		bool kept = frame.requestCount == 2
			&& frame.requests[0].kind == kImpact_Break
			&& frame.requests[1].kind == kImpact_Landing;
		bool shape = kept && !frame.requests[1].folder && !frame.requests[1].engineTier;

		bool pass = suppressed && kept && shape;
		printf("landing: suppressed %s kept %s shape %s -> %s\n",
			Flag(suppressed), Flag(kept), Flag(shape), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool MissingBankGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		//vegetation has no tap folder, generic does
		dispatcher.BeginFrame(0.016f);
		Contact veg = RigidContact(0x700, 100.0f, 1.0f);
		veg.rawMaterial = -1;
		veg.destructibleClass = kClass_Vegetation;
		dispatcher.Submit(veg);
		dispatcher.EndFrame(frame);
		bool generic = frame.requestCount == 1
			&& frame.requests[0].folder
			&& !strcmp(frame.requests[0].folder, "Data\\snd\\gen\\tap\\")
			&& Near(frame.requests[0].gain, DbToLin(-6.0f) * SeverityGain(100.0f, profile), 0.002f);

		//vegetation break has no folder anywhere, silent with a logged reason and a cooldown
		dispatcher.BeginFrame(0.016f);
		Contact vegBreak = veg;
		vegBreak.refID = 0x701;
		vegBreak.broke = true;
		dispatcher.Submit(vegBreak);
		dispatcher.EndFrame(frame);
		bool silent = frame.requestCount == 0 && CountReason(frame, kSuppress_MissingBank) == 1;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x701, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		bool cooled = frame.requestCount == 0
			&& CountReason(frame, kSuppress_SameTargetCooldown) == 1;

		bool pass = generic && silent && cooled;
		printf("missing bank: generic %s silent %s cooled %s -> %s\n",
			Flag(generic), Flag(silent), Flag(cooled), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool EngineTierGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x800, 250.0f, 4.0f, 16));
		dispatcher.EndFrame(frame);
		bool tier = frame.requestCount == 1 && frame.requests[0].engineTier
			&& !frame.requests[0].folder && frame.requests[0].rawMaterial == 16
			&& frame.requests[0].kind == kImpact_Hit;

		dispatcher.BeginFrame(0.016f);
		Contact broke = RigidContact(0x801, 250.0f, 4.0f, 16);
		broke.broke = true;
		dispatcher.Submit(broke);
		dispatcher.EndFrame(frame);
		bool downgraded = frame.requestCount == 1 && frame.requests[0].engineTier
			&& frame.requests[0].kind == kImpact_Hit;

		bool pass = tier && downgraded;
		printf("engine tier: request %s break-downgrade %s -> %s\n",
			Flag(tier), Flag(downgraded), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool MaterialBankGate()
	{
		ImpactProfile profile = TestProfile();
		profile.materialBanks[16].hitFolder = "Data\\snd\\mat16\\hit\\";
		profile.materialBanks[16].gainDb = -6.0f;
		profile.materialBanks[9].hitFolder = "Data\\snd\\mat9\\hit\\";
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		//unmapped material with a material bank stops being an engine-tier request
		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0xB00, 250.0f, 4.0f, 16));
		dispatcher.EndFrame(frame);
		bool overEngine = frame.requestCount == 1 && !frame.requests[0].engineTier
			&& frame.requests[0].folder
			&& !strcmp(frame.requests[0].folder, "Data\\snd\\mat16\\hit\\")
			&& Near(frame.requests[0].gain, DbToLin(-6.0f) * SeverityGain(250.0f, profile), 0.002f);

		//material bank wins over the class map at the material tier
		dispatcher.BeginFrame(1.0f);
		dispatcher.Submit(RigidContact(0xB01, 250.0f, 4.0f, 9));
		dispatcher.EndFrame(frame);
		bool overClass = frame.requestCount == 1 && frame.requests[0].folder
			&& !strcmp(frame.requests[0].folder, "Data\\snd\\mat9\\hit\\");

		//authored destructible class ignores the material bank
		dispatcher.BeginFrame(1.0f);
		Contact veg = RigidContact(0xB02, 250.0f, 4.0f, 9);
		veg.destructibleClass = kClass_Vegetation;
		dispatcher.Submit(veg);
		dispatcher.EndFrame(frame);
		bool classWins = frame.requestCount == 1 && frame.requests[0].folder
			&& !strcmp(frame.requests[0].folder, "Data\\snd\\veg\\hit\\");

		//missing tap kind in the material bank falls through to the engine tier
		dispatcher.BeginFrame(1.0f);
		dispatcher.Submit(RigidContact(0xB03, 100.0f, 1.0f, 16));
		dispatcher.EndFrame(frame);
		bool fallThrough = frame.requestCount == 1 && frame.requests[0].engineTier
			&& frame.requests[0].kind == kImpact_Tap;

		ParseResult parsed;
		bool sections = ParseImpactText(
			"[ImpactBank.16]\nsHitFolder=Data\\snd\\m\\hit\\\nfGainDb=-3\n", parsed)
			&& parsed.profile.materialBanks[16].hitFolder == "Data\\snd\\m\\hit\\"
			&& Near(parsed.profile.materialBanks[16].gainDb, -3.0f, 0.001f);
		ParseResult badIndex;
		bool rejects = !ParseImpactText("[ImpactBank.99]\nfGainDb=0\n", badIndex)
			&& badIndex.rejected[0].reason == "bad-material-index";

		bool pass = overEngine && overClass && classWins && fallThrough && sections && rejects;
		printf("material bank: engine %s class-map %s class-wins %s fallthrough %s parse %s reject %s -> %s\n",
			Flag(overEngine), Flag(overClass), Flag(classWins), Flag(fallThrough),
			Flag(sections), Flag(rejects), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool GlobalCooldownGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x900, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		bool first = frame.requestCount == 1;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0x901, 250.0f, 4.0f));
		Contact broke = RigidContact(0x902, 250.0f, 3.0f);
		broke.broke = true;
		dispatcher.Submit(broke);
		dispatcher.EndFrame(frame);
		bool gated = CountReason(frame, kSuppress_GlobalCooldown) == 1
			&& frame.requestCount == 1 && frame.requests[0].kind == kImpact_Break;

		dispatcher.BeginFrame(0.2f);
		dispatcher.Submit(RigidContact(0x903, 250.0f, 4.0f));
		dispatcher.EndFrame(frame);
		bool released = frame.requestCount == 1;

		bool pass = first && gated && released;
		printf("global cooldown: first %s gated %s released %s -> %s\n",
			Flag(first), Flag(gated), Flag(released), pass ? "PASS" : "FAIL");
		return pass;
	}

	bool ChassisGate()
	{
		ImpactProfile profile = TestProfile();
		Dispatcher dispatcher;
		dispatcher.SetProfile(&profile);
		Frame frame;

		dispatcher.BeginFrame(0.016f);
		dispatcher.Submit(RigidContact(0xA00, 300.0f, 25.0f));
		dispatcher.EndFrame(frame);
		bool heavy = frame.requestCount == 1 && frame.chassis && frame.chassisGain > 0
			&& frame.vehicleCrash && frame.vehicleCrashGain > 0 && !frame.vehicleKnock;

		dispatcher.BeginFrame(1.0f);
		dispatcher.Submit(RigidContact(0xA01, 250.0f, 5.0f));
		dispatcher.EndFrame(frame);
		bool light = frame.requestCount == 1 && !frame.chassis && !frame.vehicleCrash;

		dispatcher.BeginFrame(1.0f);
		dispatcher.Submit(RigidContact(0xA03, 100.0f, 2.0f));
		dispatcher.EndFrame(frame);
		bool knock = frame.requestCount == 1 && frame.vehicleKnock
			&& frame.vehicleKnockGain > 0 && !frame.vehicleCrash;

		profile.banks[kClass_GenericRigid].tapFolder.clear();
		dispatcher.BeginFrame(1.0f);
		Contact genericTap = RigidContact(0xA05, 100.0f, 2.0f);
		genericTap.rawMaterial = -1;
		dispatcher.Submit(genericTap);
		dispatcher.EndFrame(frame);
		bool genericKnock = frame.requestCount == 0 && frame.vehicleKnock
			&& CountReason(frame, kSuppress_MissingBank) == 1;

		dispatcher.BeginFrame(1.0f);
		Contact generic = RigidContact(0xA04, 300.0f, 25.0f);
		generic.rawMaterial = -1;
		dispatcher.Submit(generic);
		dispatcher.EndFrame(frame);
		bool genericCrash = frame.requestCount == 1 && !frame.chassis
			&& frame.vehicleCrash && frame.vehicleCrashGain > 0;

		dispatcher.BeginFrame(1.0f);
		Contact actor = RigidContact(0xA02, 300.0f, 50.0f);
		actor.isActor = true;
		dispatcher.Submit(actor);
		dispatcher.EndFrame(frame);
		bool actorNo = frame.requestCount == 1 && !frame.chassis
			&& !frame.vehicleKnock && !frame.vehicleCrash;

		bool pass = heavy && light && knock && genericKnock && genericCrash && actorNo;
		printf("chassis: heavy %s light %s knock %s generic-knock %s generic-crash %s actor %s -> %s\n",
			Flag(heavy), Flag(light), Flag(knock), Flag(genericKnock), Flag(genericCrash), Flag(actorNo),
			pass ? "PASS" : "FAIL");
		return pass;
	}
}

int main()
{
	bool pass = true;
	if (!ParserGeneralGate()) pass = false;
	if (!ParserBankGate()) pass = false;
	if (!DestructibleValueGate()) pass = false;
	if (!ClassifyGate()) pass = false;
	if (!SeverityGate()) pass = false;
	if (!FloorGate()) pass = false;
	if (!DedupGate()) pass = false;
	if (!CooldownGate()) pass = false;
	if (!OwnerlessGate()) pass = false;
	if (!RankBudgetGate()) pass = false;
	if (!ActorBudgetGate()) pass = false;
	if (!LandingGate()) pass = false;
	if (!MissingBankGate()) pass = false;
	if (!EngineTierGate()) pass = false;
	if (!MaterialBankGate()) pass = false;
	if (!GlobalCooldownGate()) pass = false;
	if (!ChassisGate()) pass = false;
	printf("vehicle impact harness: %s\n", pass ? "PASS" : "FAIL");
	return pass ? 0 : 1;
}
