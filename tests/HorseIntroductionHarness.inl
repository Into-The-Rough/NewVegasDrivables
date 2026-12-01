namespace I = Drivables::HorseIntroduction;
namespace P = Drivables::HorseIntroductionPolicy;
static Drivables::Hints::Inputs inputs;

static void Tick(unsigned frames = 30)
{
	for (unsigned i = 0; i < frames; ++i) I::Update(inputs, .1f);
}

static void Reset()
{
	++world;
	completed = 0;
	learned.clear();
	enabled = still = true;
	pad = wheel = mounting = action = petting = horde = untamed = hostile = changeWorld = nativeMenu = choice = false;
	horse = Actor();
	inputs = {};
	inputs.riding = inputs.calm = inputs.viewSteer = true;
	inputs.horseRefID = horse.refID;
}

static std::string Open()
{
	assert(I::Pending());
	const char* text = I::Open();
	assert(text && I::Active() && !I::Pending());
	assert(!I::Open());
	return text;
}

int main()
{
	Reset();
	Tick(10);
	assert(!I::Pending());
	Tick();
	assert(I::Pending() && !I::Active() && !completed);
	auto text = Open();
	assert(text.find("MOUSE 4") != text.npos && text.find("F8") != text.npos);
	assert(text.find("APPLY") != text.npos && text.find("save") == text.npos && text.find("remount") == text.npos);
	inputs.calm = false;
	Tick(100);
	assert(I::Active());
	I::Dismiss(I::Reason::Acknowledged);
	I::Dismiss(I::Reason::Interrupted);
	Tick(1);
	assert(completed == P::Steering && !I::Active());
	inputs.calm = true;
	Tick(100);
	assert(!I::Pending());
	still = false;
	Tick();
	still = true;
	Tick();
	assert(!I::Pending());
	inputs.riding = false;
	Tick();
	assert(!I::Pending());
	I::CommandsUsed();
	assert(completed & P::Commands);
	I::StableRegistered();
	assert(completed & P::Stable);
	completed = 0;
	Tick();
	assert(!I::Pending());
	inputs.riding = true;
	pad = true;
	Tick();
	text = Open();
	assert(text.find("L3 + R3") != text.npos && text.find("LB") != text.npos);
	I::Dismiss(I::Reason::Interrupted);
	Tick(100);
	assert(!I::Pending() && !completed);
	still = false;
	Tick();
	still = true;
	Tick();
	assert(I::Pending());
	Open();
	I::Dismiss(I::Reason::Postponed);
	Tick(100);
	still = false;
	Tick();
	still = true;
	Tick(100);
	assert(!I::Pending() && !completed); //esc waits for the next ride, not the next stop
	inputs.calm = false;
	Tick();
	inputs.calm = true;
	Tick(100);
	assert(!I::Pending());
	inputs.riding = false;
	Tick(1);
	inputs.riding = true;
	Tick();
	assert(I::Pending() && !completed);
	Open();
	I::Dismiss(I::Reason::Postponed);
	++world;
	Tick();
	assert(I::Pending()); //a new world is a new ride

	for (bool* blocked : {&wheel, &mounting, &action, &petting, &horde, &untamed, &hostile, &nativeMenu, &choice,
			 &inputs.fighting, &inputs.inRace, &inputs.airborne, &inputs.inTrouble,
			 &horse.dead, &horse.knocked, &horse.deleted, &horse.isInCombat}) {
		Reset();
		*blocked = true;
		Tick(60);
		assert(!I::Pending());
		*blocked = false;
		Tick();
		assert(I::Pending());
		*blocked = true;
		Tick(1);
		assert(!I::Pending() && !I::Open());
	}
	for (bool* required : {&enabled, &still, &inputs.calm, &inputs.riding, &inputs.viewSteer, &horse.actor}) {
		Reset();
		*required = false;
		Tick();
		assert(!I::Pending());
		*required = true;
		Tick();
		assert(I::Pending());
		*required = false;
		Tick(1);
		assert(!I::Pending());
	}

	Reset();
	changeWorld = true;
	Tick(100);
	assert(!I::Pending());
	changeWorld = false;
	Tick();
	Open();
	++world;
	assert(!I::Active());
	I::Dismiss(I::Reason::Acknowledged);
	Tick(1);
	assert(!completed);
	Tick();
	Open();
	I::Dismiss(I::Reason::Acknowledged);
	++world;
	Tick(1);
	assert(!completed);

	Reset();
	Tick();
	++world;
	assert(!I::Pending() && !I::Open());
	Tick();
	Open();
	inputs.fighting = true;
	Tick(1);
	assert(!I::Active() && !completed);
	Reset();
	inputs.horseRefID = 99;
	Tick(100);
	assert(!I::Pending());
	std::puts("PASS steering guide timing, context loss, bindings, acknowledged, interrupted and next-ride postponed dismissal, command and stable guides");
}
