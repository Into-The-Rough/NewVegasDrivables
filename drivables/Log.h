#pragma once

//defined in Drivables.cpp. declared on its own so a module can report without
//pulling in the game headers, which keeps it host buildable
void Log(const char* fmt, ...);
void LogRaw(const char* data, unsigned length);

//every build logs while a player-started action holds a scope
inline unsigned g_logHolds = 0;

struct LogScope {
	LogScope() { ++g_logHolds; }
	~LogScope() { --g_logHolds; }
	LogScope(const LogScope&) = delete;
	LogScope& operator=(const LogScope&) = delete;
};
