#pragma once

#include <ISmmPlugin.h>

#include <engine2/isource2server.h>
#include <engine2/ivengineserver2.h>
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

class AutoRestartPlugin : public ISmmPlugin, public IMetamodListener
{
public:
	AutoRestartPlugin();

	bool Load(PluginId id, ISmmAPI *ismm, char *error, size_t maxlen, bool late) override;
	bool Unload(char *error, size_t maxlen) override;

	KHook::Return<void> Hook_GameFrame(ISource2Server *, bool simulating, bool bFirstTick, bool bLastTick);
	KHook::Return<void> Hook_StartupServer(INetworkServerService *, const GameSessionConfiguration_t &config, ISource2WorldSession *, const char *);
	KHook::Return<void> Hook_ClientDisconnect(ISource2GameClients *, CPlayerSlot slot, ENetworkDisconnectionReason reason, const char *pszName,
											  uint64 xuid, const char *pszNetworkID);
	KHook::Return<void> Hook_ServerHibernationUpdate(ISource2Server *, bool bHibernating);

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
	void CheckAndRestart();
	// Unthrottled: map changes and disconnects are rare.
	bool RestartPending();
	// Thread-safe.
	bool IsServerOutOfDate() const;
	bool CheckDailyRestart() const;
	int CountHumanPlayers(int excludeSlot = -1) const;
	void PrintToChatAll(const char *msg);
	void Quit(const char *reason);

	std::map<std::string, std::string> ReadPluginVersions() const;

	// Restarts a hibernating server, where GameFrame is frozen. Never calls into the engine.
	void WatcherLoop();

	std::string m_buildVersion;
	std::map<std::string, std::string> m_pluginVersions; // snapshot taken at load

	// Reset by Load: -z nodelete keeps this object across reloads.
	bool m_warned = false; // players told about the pending restart
	bool m_quitting = false;
	std::atomic<bool> m_scheduledRestartNeeded {false};

	bool m_outOfDate = false;
	double m_lastVersionCheckTime = 0.0; // Plat_FloatTime()

	bool m_hasDailyRestart = false;
	int m_dailyRestartSeconds = 0;               // seconds since UTC midnight
	std::atomic<int> m_lastDailyRestartDay {-1}; // days since unix epoch

	double m_lastCheckTime = 0.0; // Plat_FloatTime()
	int m_startupCount = 0;       // the first is the boot map

	// Stays set when players carry over a map change: GameFrame clears it, m_lastFrameTime confirms frames stopped.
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
