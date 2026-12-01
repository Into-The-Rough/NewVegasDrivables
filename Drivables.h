#pragma once

#include "nvse/PluginAPI.h"

#include "drivables/Log.h"

namespace Drivables
{
	void Init();
	void Update();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void OnSaveGame();
	void OnReloadConfig();
	void OnHitEvent(void* parameters);
	void OnDeathEvent(void* parameters);
	void OnStartCombatEvent(void* parameters);
	void SerSave(NVSESerializationInterface* ser);
	void SerLoad(NVSESerializationInterface* ser);
	void ClearPersist(bool loadingSave = false);
}
