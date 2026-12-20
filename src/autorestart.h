#pragma once

#include <ISmmPlugin.h>

#include <engine2/isource2server.h>
#include <engine2/gamesessionconfiguration.h>
#include <engine2/inetworkserverservice.h>
#include <playerslot.h>

#include "version_gen.h"

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>

class AutoRestartPlugin : public ISmmPlugin
{
public:
	AutoRestartPlugin();

	bool Load(PluginId id, ISmmAPI *ismm, char *error, size_t maxlen, bool late) override;
	bool Unload(char *error, size_t maxlen) override;

	const char *GetAuthor() override
	{
		return PLUGIN_AUTHOR;
	}

	const char *GetName() override
	{
		return PLUGIN_DISPLAY_NAME;
	}

	const char *GetDescription() override
	{
		return PLUGIN_DESCRIPTION;
	}

	const char *GetURL() override
	{
		return PLUGIN_URL;
	}

	const char *GetLicense() override
	{
		return PLUGIN_LICENSE;
	}

	const char *GetVersion() override
	{
		return PLUGIN_FULL_VERSION;
	}

	const char *GetDate() override
	{
		return __DATE__;
	}

	const char *GetLogTag() override
	{
		return PLUGIN_LOGTAG;
	}

private:
	struct UtcTime
	{
		int day;      // days since the unix epoch
		int secOfDay; // seconds since UTC midnight
	};

	static UtcTime NowUtc();

	KHook::Return<void> Hook_GameFrame(ISource2Server *, bool simulating, bool bFirstTick, bool bLastTick);
	KHook::Return<void> Hook_StartupServer(INetworkServerService *, const GameSessionConfiguration_t &config, ISource2WorldSession *, const char *);
	KHook::Return<void> Hook_ClientDisconnect(ISource2GameClients *, CPlayerSlot slot, ENetworkDisconnectionReason reason, const char *pszName,
											  uint64 xuid, const char *pszNetworkID);
	KHook::Return<void> Hook_ServerHibernationUpdate(ISource2Server *, bool bHibernating);

	void CheckAndRestart();
	// Latches the daily and update flags; without forceVersionCheck the files are read at most every kVersionCheckInterval.
	bool RestartPending(bool forceVersionCheck);
	int CountHumanPlayers(int excludeSlot = -1) const;
	void Quit(const char *reason);

	// Thread-safe: the watcher thread calls these too.
	bool IsServerOutOfDate() const;
	bool IsDailyRestartDue(UtcTime now) const;

	// Restarts a hibernating server, where GameFrame is frozen. Never calls into the engine.
	void WatcherLoop();

	std::string m_buildVersion;
	// latest.txt path to version. Read by the constructor, so once per process (nodelete): an update before a reload still counts.
	const std::map<std::string, std::string> m_layerVersions;

	// Reset by Load: -z nodelete keeps this object across reloads.
	bool m_warned = false; // players told about the pending restart
	bool m_quitting = false;
	std::atomic<bool> m_scheduledRestartNeeded {false};

	bool m_outOfDate = false;
	double m_lastVersionCheckTime = 0.0; // Plat_FloatTime()

	bool m_hasDailyRestart = false;
	int m_dailyRestartSeconds = 0; // seconds since UTC midnight
	std::atomic<int> m_lastDailyRestartDay {-1};

	double m_lastCheckTime = 0.0; // Plat_FloatTime()

	// Stays set when players carry over a map change: GameFrame clears it, m_lastFrameTime confirms frames stopped.
	std::atomic<bool> m_hibernating {false};
	std::atomic<double> m_lastFrameTime {0.0};
	bool m_stopWatcher = false; // guarded by m_watcherMutex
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
