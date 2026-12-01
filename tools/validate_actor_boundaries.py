from pathlib import Path


root = Path(__file__).resolve().parents[1]
sources = [root / "Drivables.cpp", *sorted((root / "drivables").glob("*.cpp")),
	*sorted((root / "drivables").glob("*.h"))]
text = "\n".join(path.read_text(encoding="utf-8") for path in sources)

for forbidden in (
	"IsRegisteredVehicle(",
	"StartAiRide(Actor*",
	"StartChase(Actor*",
	"AiDriveActions(Actor*",
	"AiNpcSeatFrame(Actor*",
	"ChaseDriverBegin(Actor*",
	"TeleportActor((Actor*)ref",
	"StartAiRide((Actor*)",
	"s_aiDriving && veh->IsActor()",
):
	assert forbidden not in text, f"actor-only vehicle boundary returned: {forbidden}"

for required in (
	"IsRegisteredVehicleActor(",
	"StartAiRide(TESObjectREFR*",
	"StartChase(TESObjectREFR*",
	"AiDriveActions(TESObjectREFR*",
	"AdvanceHoverGlide(TESObjectREFR*",
	"TraceHoverGlidePublication(TESObjectREFR*",
	"Actor* source = CurrentDriverActor();",
):
	assert required in text, f"one-body vehicle boundary missing: {required}"

print("actor boundaries passed")
