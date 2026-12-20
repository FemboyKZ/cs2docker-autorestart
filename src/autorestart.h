#pragma once

#include <ISmmPlugin.h>

#include <engine2/isource2server.h>
#include <engine2/ivengineserver2.h>
#include <engine2/inetworkserverservice.h>
#include <engine2/networkgameserverbase.h>
#include <playerslot.h>
#include "networksystem/inetworkserializer.h"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>

class AutoRestartPlugin : public ISmmPlugin, public IMetamodListener
{
public:
	bool Load(PluginId id, ISmmAPI *ismm, char *error, size_t maxlen, bool late) override;
	bool Unload(char *error, size_t maxlen) override;

public:
	AutoRestartPlugin();

public:
	KHook::Return<void> Hook_GameFrame(ISource2Server *, bool simulating, bool bFirstTick, bool bLastTick);
	KHook::Return<void> Hook_StartupServer(INetworkServerService *, const GameSessionConfiguration_t &config, ISource2WorldSession *, const char *);
	KHook::Return<void> Hook_ClientDisconnect(ISource2GameClients *, CPlayerSlot slot, ENetworkDisconnectionReason reason, const char *pszName,
											  uint64 xuid, const char *pszNetworkID);
	KHook::Return<void> Hook_ServerHibernationUpdate(ISource2Server *, bool bHibernating);

public:
	const char *GetAuthor() override
	{
		return "jvnipers";
	}

	const char *GetName() override
	{
		return "Auto Restart";
	}

	const char *GetDescription() override
	{
		return "Auto restart the server when a game/plugin update is detected, or at a configured daily time. Meant to be used with cs2docker.";
	}

	const char *GetURL() override
	{
		return "https://github.com/FemboyKZ/cs2docker-autorestart";
	}

	const char *GetLicense() override
	{
		return "AGPL-3.0";
	}

	const char *GetVersion() override
	{
		return "1.4.12";
	}

	const char *GetDate() override
	{
		return __DATE__;
	}

	const char *GetLogTag() override
	{
		return "AutoRestart";
	}

private:
	void CheckAndRestart();
	bool IsServerOutOfDate();
	bool CheckDailyRestart() const;
	int CountHumanPlayers() const;
	void PrintToChatAll(const char *msg);

	std::map<std::string, std::string> ReadPluginVersions() const;

	// Records the current mtime.
	bool VersionFileUnchanged(const std::string &path);

	// Restarts a hibernating server, where GameFrame is frozen. Never calls into the engine.
	void WatcherLoop();

	// Thread-safe: skips the mtime cache.
	bool IsOutOfDateSnapshot() const;

	std::string m_buildVersion;
	std::map<std::string, std::string> m_pluginVersions; // snapshot taken at load

	bool m_restartNeeded = false;
	std::atomic<bool> m_scheduledRestartNeeded {false};

	bool m_outOfDate = false;
	double m_lastVersionCheckTime = 0.0;                                    // Plat_FloatTime()
	std::map<std::string, std::filesystem::file_time_type> m_versionMtimes; // path -> last-seen mtime

	bool m_hasDailyRestart = false;
	int m_dailyRestartSeconds = 0;               // seconds since UTC midnight
	std::atomic<int> m_lastDailyRestartDay {-1}; // days since unix epoch

	double m_lastCheckTime = 0.0; // Plat_FloatTime()
	int m_startupCount = 0;       // the first is the boot map

	// The engine never reports the wake-up when players carry over a map change: m_lastFrameTime confirms frames stopped.
	std::atomic<bool> m_hibernating {false};
	std::atomic<double> m_lastFrameTime {0.0};
	std::atomic<bool> m_stopWatcher {false};
	std::thread m_watcherThread;
	std::mutex m_watcherMutex;
	std::condition_variable m_watcherCv;

	KHook::Virtual<ISource2Server, void, bool, bool, bool> m_GameFrame;
	KHook::Virtual<INetworkServerService, void, const GameSessionConfiguration_t &, ISource2WorldSession *, const char *> m_StartupServer;
	KHook::Virtual<ISource2GameClients, void, CPlayerSlot, ENetworkDisconnectionReason, const char *, uint64, const char *> m_ClientDisconnect;
	KHook::Virtual<ISource2Server, void, bool> m_ServerHibernationUpdate;
};

extern AutoRestartPlugin g_AutoRestartPlugin;

PLUGIN_GLOBALVARS();
