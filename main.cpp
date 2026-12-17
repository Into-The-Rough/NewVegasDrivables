#include "nvse/PluginAPI.h"
#include "Drivables.h"
#include "src/BuildMode.h"
#include "src/Version.h"
#include "src/BuildIdentity.h"
#include "drivables/Log.h"
#include "drivables/UserSettings.h"
#include "src/HorseAnimationPreparation.h"
#include "drivables/PatrolRoads.h"
#include "drivables/JourneyContent.h"
#include "drivables/RiderFitness.h"
#include "drivables/RideControls.h"
#include "drivables/CarriedBoard.h"
#include "drivables/HangGlider.h"
#include "drivables/ViewAudit.h"
#include "drivables/HorseGunfire.h"
#include "drivables/MountLineOfSight.h"
#include "drivables/FollowStandoff.h"
#include "drivables/ObstacleDoorRace.h"
#include "drivables/VehiclePathing.h"
#include "drivables/RefDeleteWatch.h"
#include "drivables/SceneRootGuard.h"
#include "drivables/PackageLoadWatch.h"
#include "drivables/MountProxyPair.h"
#include "drivables/HorseWalkingCollision.h"
#include "drivables/WalkerPush.h"
#include "drivables/MountCombat.h"
#include "drivables/MountDialogue.h"
#include "drivables/HorseFriendlyFire.h"
#include "drivables/HorseCrap.h"
#include "drivables/HorseReactions.h"
#include "drivables/HorseDroppings.h"
#include "drivables/HorsePresence.h"
#include "drivables/HitchingRails.h"
#include "drivables/MapIcons.h"
#include "drivables/RacePreparation.h"
#include "drivables/CompanionPositionCompat.h"
#include "drivables/HolsterPhysicsCompat.h"
#include "drivables/Trailer.h"
#if DRIVABLES_RAIL
#include "drivables/TrainRuntime.h"
#endif
#include "drivables/HorseGateTransit.h"
#include "commands/RampCommands.h"
#include "commands/TowCommands.h"
#if DRIVABLES_RAIL
#include "commands/TrainCommands.h"
#endif
#include "commands/DirtCommands.h"
#include "commands/GarageCommands.h"
#include "commands/PassengerCommands.h"
#include "commands/JourneyCommands.h"
#include "commands/SeatCommands.h"
#include "commands/TestDriveCommands.h"
#include "drivables/CrashMarker.h"
#include "drivables/BombSight.h"
#include "drivables/FlightPathMarker.h"
#include "drivables/CourseMarker.h"
#include "drivables/CrushArena.h"
#include "drivables/BalloonField.h"
#include "drivables/HorseAnimTrace.h"
#include "drivables/HorseHoofContact.h"
#include "commands/DrvCommands.h"
#include "commands/ModderCommands.h"
#include "drivables/ConfigMenu.h"
#include "drivables/HorseCommandMenu.h"
#include "drivables/HorseOwnership.h"
#include "drivables/BodyDeformation.h"
#include "drivables/GrassShield.h"
#include "drivables/CreosoteCrush.h"
#include "drivables/CarCrush.h"
#include "drivables/CarCrushClimb.h"
#include "drivables/RaceAssets.h"
#include "drivables/HordeDiagnostics.h"
#include "drivables/HordePerformance.h"
#include "drivables/SeatAim.h"
#include "camera/RideViews.h"
#include <cstdio>
#include <cstdarg>
#include <ctime>

#define PLUGIN_VERSION (DRIVABLES_VERSION_MAJOR * 100 + DRIVABLES_VERSION_MINOR * 10 + DRIVABLES_VERSION_PATCH)
constexpr UInt32 kPluginOpcodeBase = 0x40DF;	//serialization identity only
//reserved script command range for this plugin: 0x42D8-0x4317

static FILE* g_log = nullptr;
static FILE* g_logFile = nullptr;
static unsigned g_logEvents = 0;
static ULONGLONG g_logSettleUntil = 0;

constexpr ULONGLONG kLogSettleMs = 15000;

//production takes lines only inside an event or the settle time after a load or new game
static void LogGate()
{
	bool open = Drivables::BuildMode::Logging || g_logEvents || GetTickCount64() < g_logSettleUntil;
	g_log = open ? g_logFile : nullptr;
}

struct LogEvent {
	bool open;
	explicit LogEvent(bool open = true) : open(open)
	{
		if (!open) return;
		++g_logEvents;
		LogGate();
	}
	~LogEvent()
	{
		if (!open) return;
		--g_logEvents;
		LogGate();
	}
};

constexpr unsigned kPreviousLogs = 32;

struct LogRotation {
	char step[96] = {};
	DWORD error = 0;
};

static void LogSlotName(char (&name)[40], unsigned age)
{
	if (age == 0) strcpy_s(name, "new_vegas_drivables.log");
	else if (age == 1) strcpy_s(name, "new_vegas_drivables.prev.log");
	else sprintf_s(name, "new_vegas_drivables.prev.%u.log", age);
}

//the oldest is deleted, never replaced, MoveFileEx cannot replace a file another process holds open
static bool RotateLogs(LogRotation& rotation)
{
	char source[40], destination[40];
	LogSlotName(source, 0);
	if (GetFileAttributesA(source) == INVALID_FILE_ATTRIBUTES) {
		rotation.error = GetLastError();
		sprintf_s(rotation.step, "find %s", source);
		return rotation.error == ERROR_FILE_NOT_FOUND;
	}
	LogSlotName(destination, kPreviousLogs);
	if (!DeleteFileA(destination) && GetLastError() != ERROR_FILE_NOT_FOUND) {
		rotation.error = GetLastError();
		sprintf_s(rotation.step, "delete %s", destination);
		return false;
	}
	for (unsigned age = kPreviousLogs; age > 0; --age) {
		LogSlotName(source, age - 1);
		LogSlotName(destination, age);
		if (!MoveFileA(source, destination) && GetLastError() != ERROR_FILE_NOT_FOUND) {
			rotation.error = GetLastError();
			sprintf_s(rotation.step, "move %s to %s", source, destination);
			return false;
		}
	}
	return true;
}

void Log(const char* fmt, ...)
{
	FILE* log = g_log;
	if (!log && g_logHolds) log = g_logFile;
	if (!log) return;
	if (Drivables::HordeDiagnostics::Suppress(fmt)) return;
	va_list args;
	va_start(args, fmt);
	vfprintf(log, fmt, args);
	va_end(args);
	fputc('\n', log);
	fflush(log);
}

void LogRaw(const char* data, unsigned length)
{
	FILE* log = g_log;
	if (!log && g_logHolds) log = g_logFile;
	if (!log || !data || !length) return;
	fwrite(data, 1, length, log);
	fflush(log);
}

static PluginHandle g_pluginHandle = kPluginHandle_Invalid;
static NVSEMessagingInterface* g_messagingInterface = nullptr;
static NVSESerializationInterface* g_ser = nullptr;
static NVSEEventManagerInterface* g_eventInterface = nullptr;
static NVSECommandTableInterface* g_commandTableInterface = nullptr;
static bool g_hitEventRegistered = false;
static bool g_deathEventRegistered = false;
static bool g_combatEventRegistered = false;
static bool g_loadingSave = false;

static void SaveCallback(void*)
{
	LogEvent event;
	if (g_ser) Drivables::SerSave(g_ser);
}
static void LoadCallback(void*)
{
	LogEvent event;
	if (g_ser) Drivables::SerLoad(g_ser);
}
static void NewGameCallback(void*)
{
	LogEvent event;
	Drivables::ClearPersist(g_loadingSave);
}
static void OnHit(void*, void* parameters) { Drivables::OnHitEvent(parameters); }
static void OnDeath(void*, void* parameters) { Drivables::OnDeathEvent(parameters); }
static void OnStartCombat(void*, void* parameters) { Drivables::OnStartCombatEvent(parameters); }

static void MessageHandler(NVSEMessagingInterface::Message* msg)
{
	LogEvent event(msg->type != NVSEMessagingInterface::kMessage_MainGameLoop
		&& msg->type != NVSEMessagingInterface::kMessage_OnFramePresent);
	LogGate();
	if (msg->type == NVSEMessagingInterface::kMessage_DeferredInit) {
		Drivables::InitVehicleQueryPrimitives(g_commandTableInterface);
		Drivables::DrvCommandsInitEvents(g_eventInterface);
		Drivables::Init();
		Drivables::HordePerformance::InitHooks();
		Drivables::SeatAim::InitHooks();
		Drivables::RaceAssets::Init();
		Drivables::PatrolRoads::Prebuild();
		Drivables::JourneyContent::Prebuild();
#if DRIVABLES_RAIL
		Drivables::TrainRuntime::Init();
#endif
		Drivables::HorseCrap::Init();
		Drivables::CompanionPositionCompat::InitHooks(g_commandTableInterface);
		Drivables::HolsterPhysicsCompat::InitHooks(g_commandTableInterface);
		Drivables::HorseGateTransit::InitHooks();
		Drivables::HorseGunfire::InitHooks();
		Drivables::MountProxyPair::InitHooks();
		Drivables::HorseWalkingCollision::InitHooks();
		Drivables::WalkerPush::InitHooks();
		Drivables::MountLineOfSight::InitHooks();
		Drivables::FollowStandoff::InitHooks();
		Drivables::MountCombat::InitHooks();
		Drivables::ObstacleDoorRace::InitHooks();
		Drivables::RefDeleteWatch::InitHooks();
		Drivables::MapIcons::InitHooks();
		Drivables::SceneRootGuard::InitHooks();
		Drivables::PackageLoadWatch::InitHooks();
		Drivables::MountDialogue::InitHooks();
		Drivables::HorseFriendlyFire::InitHooks();
		Drivables::HorseCommandMenu::InitHooks();
		Drivables::HorseOwnership::InitDisplayNameHooks();
		Drivables::HorseOwnership::InstallConditionCommands(g_commandTableInterface);
		Drivables::CarriedBoard::Register(g_eventInterface);
		Drivables::HangGlider::Register(g_eventInterface);
		if (g_eventInterface) {
			if (!g_hitEventRegistered) {
				g_hitEventRegistered = g_eventInterface->SetNativeEventHandler("onhit", OnHit);
				Log("hit event handler %s", g_hitEventRegistered ? "registered" : "unavailable");
			}
			if (!g_deathEventRegistered) {
				g_deathEventRegistered = g_eventInterface->SetNativeEventHandler("ondeath", OnDeath);
				Log("death event handler %s", g_deathEventRegistered ? "registered" : "unavailable");
			}
			if (!g_combatEventRegistered) {
				g_combatEventRegistered = g_eventInterface->SetNativeEventHandler("onstartcombat", OnStartCombat);
				Log("combat event handler %s", g_combatEventRegistered ? "registered" : "unavailable");
			}
		}
		else if (!g_eventInterface) Log("combat event interface unavailable; using reconciliation");
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_MainGameLoop) {
		Drivables::CarCrush::BeginFrame();
		HorseAnimationPreparation::BeginFrame();
		using Drivables::HordePerformance::Scope;
		using Drivables::HordePerformance::Section;
		Scope plugin(Section::Plugin);
		Drivables::ConfigMenu::ProcessPending();
		{
			Scope deformation(Section::Deformation);
			Drivables::BodyDeformation::Update();
		}
		{
			Scope vehicle(Section::Vehicle);
			Drivables::Update();
		}
		Drivables::RaceAssets::Update();
		Drivables::RiderFitness::Update();
		Drivables::MountProxyPair::Update();
		Drivables::WalkerPush::Report();
		Drivables::MountLineOfSight::Update();
		Drivables::FollowStandoff::Update();
		Drivables::MountCombat::Update();
		Drivables::MountDialogue::Update();
		Drivables::HorseCrap::Update();
		Drivables::DrvCommandsUpdate();
		Drivables::GrassShield::Update();
		Drivables::CreosoteCrush::Update();
		Drivables::CarCrush::Update();
		Drivables::ViewAudit::Update();
		Drivables::MapIcons::Update();
		Drivables::VehiclePathing::Report();
		HorseAnimationPreparation::FinishFrame();
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_OnFramePresent) {
		bool loading = msg->data && *(int*)msg->data != 0;
		Drivables::ConfigMenu::QueueRender(loading);
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_PreLoadGame) {
		HorseAnimationPreparation::CancelFrame();
		g_loadingSave = true;
		Drivables::RaceAssets::Reset();
		Drivables::HorsePresence::Reset();
		Drivables::HitchingRails::Reset();
		Drivables::Trailer::Reset();
#if DRIVABLES_RAIL
		Drivables::TrainRuntime::Reset();
#endif
		Drivables::CrashMarker::Reset();
		Drivables::BombSight::Reset();
		Drivables::FlightPathMarker::Reset();
		Drivables::CourseMarker::Reset();
		Drivables::CrushArena::Reset();
		Drivables::BalloonField::Reset();
		Drivables::HorseCrap::Reset();
		Drivables::HorseReactions::Reset();
		Drivables::HorseDroppings::Reset();
		Drivables::RiderFitness::Reset();
		Drivables::BodyDeformation::Reset();
		Drivables::CreosoteCrush::Reset();
		Drivables::CarCrushClimb::Reset();
		Drivables::CarCrush::Reset();
		Drivables::ConfigMenu::Close();
		Drivables::OnWorldReset(true);
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_ExitGame
		|| msg->type == NVSEMessagingInterface::kMessage_ExitGame_Console)
	{
		HorseAnimTrace::End("game exit");
		Drivables::RideViews::Flush();
		HorseHoofContact::Reset("game exit");
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_ExitToMainMenu) {
		Drivables::RiderFitness::Reset();
		HorseAnimationPreparation::CancelFrame();
		HorseAnimationPreparation::Report();
		Drivables::RaceAssets::Reset();
		Drivables::HorsePresence::Reset();
		Drivables::HitchingRails::Reset();
		Drivables::Trailer::Reset();
#if DRIVABLES_RAIL
		Drivables::TrainRuntime::Reset();
#endif
		Drivables::CrashMarker::Reset();
		Drivables::BombSight::Reset();
		Drivables::FlightPathMarker::Reset();
		Drivables::CourseMarker::Reset();
		Drivables::CrushArena::Reset();
		Drivables::BalloonField::Reset();
		Drivables::HorseCrap::Reset();
		Drivables::HorseReactions::Reset();
		Drivables::HorseDroppings::Reset();
		g_loadingSave = false;
		Drivables::ConfigMenu::Close();
		Drivables::BodyDeformation::Reset();
		Drivables::CreosoteCrush::Reset();
		Drivables::CarCrushClimb::Reset();
		Drivables::CarCrush::Reset();
		Drivables::OnWorldReset(false);
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_NewGame) {
		Drivables::RiderFitness::Reset();
		g_logSettleUntil = GetTickCount64() + kLogSettleMs;
		HorseAnimationPreparation::CancelFrame();
		Drivables::RaceAssets::Reset();
		Drivables::HorsePresence::Reset();
		Drivables::HitchingRails::PrepareLoad();
		Drivables::Trailer::PrepareLoad();
#if DRIVABLES_RAIL
		Drivables::TrainRuntime::PrepareLoad();
#endif
		Drivables::CrashMarker::Reset();
		Drivables::BombSight::Reset();
		Drivables::FlightPathMarker::Reset();
		Drivables::CourseMarker::Reset();
		Drivables::CrushArena::Reset();
		Drivables::BalloonField::Reset();
		Drivables::HorseCrap::Reset();
		Drivables::HorseReactions::Reset();
		Drivables::HorseDroppings::Reset();
		Drivables::BodyDeformation::Reset();
		Drivables::CreosoteCrush::Reset();
		Drivables::CarCrushClimb::Reset();
		Drivables::CarCrush::Reset();
		Drivables::ConfigMenu::Close();
		//xnvse also emits newgame when a loaded save has no readable cosave
		if (!g_loadingSave) {
			Drivables::OnWorldReset(false);
		}
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_PostLoadGame) {
		g_logSettleUntil = GetTickCount64() + kLogSettleMs;
		Drivables::RaceAssets::Reset();
		Drivables::OnPostLoad(msg->data != nullptr);
		g_loadingSave = false;
		Drivables::ViewAudit::OnPostLoad();
	}
	else if (msg->type == NVSEMessagingInterface::kMessage_ReloadConfig)
		Drivables::OnReloadConfig();
}

extern "C" IMAGE_DOS_HEADER __ImageBase;

static void LinkStamp(char (&stamp)[24])
{
	auto headers = (const IMAGE_NT_HEADERS*)((const char*)&__ImageBase + __ImageBase.e_lfanew);
	__time64_t linked = headers->FileHeader.TimeDateStamp;
	tm local{};
	if (_localtime64_s(&local, &linked) || !strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local))
		strcpy_s(stamp, "unknown");
}

//6.3.11, the first xnvse that sends kMessage_OnFramePresent
constexpr UInt32 kFramePresentNVSE = (6 << 24) | (3 << 16) | (11 << 4);

extern "C" {
__declspec(dllexport) bool NVSEPlugin_Query(const NVSEInterface* nvse, PluginInfo* info)
{
	info->infoVersion = PluginInfo::kInfoVersion;
	info->name = "NewVegasDrivables";
	info->version = PLUGIN_VERSION;
	if (nvse->isEditor) return false;
	if (nvse->nvseVersion < kFramePresentNVSE) {
		char text[320];
		snprintf(text, sizeof text,
			"New Vegas Drivables needs xNVSE 6.3.11 or newer. You have %u.%u.%u.\n\n"
			"On this version the F10 menu, hint cards, gauges and race standings are never drawn, "
			"and F10 locks the controls with nothing on screen.\n\n"
			"Update xNVSE before you play.",
			nvse->nvseVersion >> 24, nvse->nvseVersion >> 16 & 0xFF, nvse->nvseVersion >> 4 & 0xFFF);
		MessageBoxA(nullptr, text, "New Vegas Drivables - xNVSE is out of date",
			MB_OK | MB_ICONWARNING | MB_TASKMODAL | MB_SETFOREGROUND);
	}
	return true;
}

__declspec(dllexport) bool NVSEPlugin_Load(const NVSEInterface* nvse)
{
	Drivables::BuildIdentity::Write();
	LogRotation rotation;
	bool rotated = RotateLogs(rotation);
	g_logFile = fopen("new_vegas_drivables.log", rotated ? "w" : "a");
	LogEvent startup;
	char linked[24];
	LinkStamp(linked);
	Log("New Vegas Drivables %s (%s)", DRIVABLES_VERSION_TEXT, Drivables::BuildMode::Name);
	if (rotated) Log("log rotation: ready, retaining %u previous runs; linked %s", kPreviousLogs, linked);
	else
		Log("log rotation: failed to %s (error %lu), appending to current log, retaining %u previous runs; linked %s",
			rotation.step, rotation.error, kPreviousLogs, linked);
	Drivables::UserSettings::CarryOldNames();
	g_pluginHandle = nvse->GetPluginHandle();
	Log("xNVSE %u.%u.%u%s", nvse->nvseVersion >> 24, nvse->nvseVersion >> 16 & 0xFF, nvse->nvseVersion >> 4 & 0xFFF,
		nvse->nvseVersion < kFramePresentNVSE ? ", too old for frame present: the menu and HUD pass never draw" : "");
	//xNVSE records the FIRST SetOpcodeBase as the co-save identity (PluginManager.cpp
	//SetOpcodeBase, if(!baseOpcode) baseOpcode=opcode), so 0x40DF must be claimed before
	//the command block moves the cursor to 0x42D8
	nvse->SetOpcodeBase(kPluginOpcodeBase);
	if (!Drivables::RegisterDrvCommands(nvse)) Log("drv command registration failed");
	if (!Drivables::RegisterSeatCommands(nvse)) Log("seat command registration failed");
#if DRIVABLES_RAIL
	if (!Drivables::RegisterTrainCommands(nvse)) Log("train command registration failed");
#endif
	if (!Drivables::RegisterGarageCommands(nvse)) Log("garage command registration failed");
#if DRIVABLES_BUILD_MODE != 2
	Drivables::RegisterRampCommands(nvse);
	if (!Drivables::RegisterDirtCommands(nvse)) Log("dirt debug command registration failed");
	if (!Drivables::RegisterTestDriveCommands(nvse)) Log("test drive command registration failed");
	if (!Drivables::RegisterTowCommands(nvse)) Log("tow debug command registration failed");
	if (!Drivables::RegisterPassengerCommands(nvse)) Log("passenger debug command registration failed");
	if (!Drivables::RegisterJourneyCommands(nvse)) Log("journey debug command registration failed");
#endif
	Drivables::ViewAudit::Init(nvse);
	Drivables::RacePreparation::InitHooks();
	g_messagingInterface = (NVSEMessagingInterface*)nvse->QueryInterface(kInterface_Messaging);
	if (!g_messagingInterface) return false;
	g_messagingInterface->RegisterListener(g_pluginHandle, "NVSE", MessageHandler);
	g_eventInterface = (NVSEEventManagerInterface*)nvse->QueryInterface(kInterface_EventManager);
	g_commandTableInterface = (NVSECommandTableInterface*)nvse->QueryInterface(kInterface_CommandTable);
	g_ser = (NVSESerializationInterface*)nvse->QueryInterface(kInterface_Serialization);
	if (auto* data = (NVSEDataInterface*)nvse->QueryInterface(kInterface_Data))
		Drivables::RideControls::BindDeviceState(data->GetSingleton(NVSEDataInterface::kNVSEData_DIHookControl));
	if (g_ser) {
		g_ser->SetSaveCallback(g_pluginHandle, SaveCallback);
		g_ser->SetLoadCallback(g_pluginHandle, LoadCallback);
		g_ser->SetNewGameCallback(g_pluginHandle, NewGameCallback);
		Log("serialization registered opcode %04X interface %u", kPluginOpcodeBase, g_ser->version);
	}
	else Log("serialization interface unavailable");
	return true;
}
}
