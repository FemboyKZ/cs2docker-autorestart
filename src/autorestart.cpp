#include "autorestart.h"
#include "recipientfilter.h"
#include "shareddefs.h"

#include "engine2/igameeventsystem.h"
#include "engine2/ivengineserver2.h"
#include "interfaces/interfaces.h"
#include "networksystem/inetworkmessages.h"

#include "tier0/dbg.h"
#include "tier0/platform.h"

#include "usermessages.pb.h"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace fs = std::filesystem;

#include "tier0/memdbgon.h"

#define LOG_PREFIX "[" PLUGIN_LOGTAG "] "

AutoRestartPlugin g_AutoRestartPlugin;

IGameEventSystem *g_pGameEventSystem = nullptr;

PLUGIN_EXPOSE(AutoRestartPlugin, g_AutoRestartPlugin);

static const char *kBuildVersionFile = "/watchdog/cs2/latest.txt";
static const char *kLayersDir = "/watchdog/layers";
static const double kCheckInterval = 10.0;        // seconds
static const double kVersionCheckInterval = 60.0; // seconds
static const int kWatcherIntervalSeconds = 30;
static const double kFrameStallSeconds = 30.0;
static const int kQuitTimeoutSeconds = 60;

// Shutdown can wedge after plugins unload, and cs2docker relaunches only on exit. Survives unload: the .so is nodelete.
static void ArmQuitWatchdog()
{
	static std::atomic<bool> armed {false};
	if (armed.exchange(true))
	{
		return;
	}
	std::thread(
		[]
		{
			std::this_thread::sleep_for(std::chrono::seconds(kQuitTimeoutSeconds));
			static const char msg[] = LOG_PREFIX "Shutdown stalled, forcing exit.\n";
			std::fwrite(msg, 1, sizeof(msg) - 1, stderr);
			std::fflush(stderr);
			std::_Exit(0);
		})
		.detach();
}

static std::string Trim(const std::string &s)
{
	size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
	{
		return "";
	}
	size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

static std::string ReadFileTrimmed(const std::string &path)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
	{
		return "";
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	return Trim(ss.str());
}

static std::map<std::string, std::string> ReadLayerVersions()
{
	std::map<std::string, std::string> versions;
	std::error_code ec;
	// increment(ec): a range-for's operator++ throws, which -fno-exceptions turns into terminate.
	for (fs::directory_iterator it(kLayersDir, ec), end; !ec && it != end; it.increment(ec))
	{
		if (!it->is_directory(ec))
		{
			continue;
		}
		std::string path = (it->path() / "latest.txt").string();
		std::string latest = ReadFileTrimmed(path);
		if (!latest.empty())
		{
			versions[path] = latest;
		}
	}
	return versions;
}

static void PrintToChatAll(const char *msg)
{
	NetMessageInfo_t *pNetMsg = g_pNetworkMessages->FindNetworkMessagePartial("TextMsg");
	if (!pNetMsg)
	{
		return;
	}

	auto data = pNetMsg->AllocateMessage()->ToPB<CUserMessageTextMsg>();
	data->set_dest(HUD_PRINTTALK);
	data->add_param(msg);

	CBroadcastRecipientFilter filter;
	filter.MakeReliable();

	g_pGameEventSystem->PostEventAbstract(-1, false, &filter, pNetMsg, data, 0);

	delete data;
}

AutoRestartPlugin::AutoRestartPlugin()
	: m_layerVersions(ReadLayerVersions()), m_GameFrame(&ISource2Server::GameFrame, this, nullptr, &AutoRestartPlugin::Hook_GameFrame),
	  m_StartupServer(&INetworkServerService::StartupServer, this, nullptr, &AutoRestartPlugin::Hook_StartupServer),
	  m_ClientDisconnect(&ISource2GameClients::ClientDisconnect, this, nullptr, &AutoRestartPlugin::Hook_ClientDisconnect),
	  m_ServerHibernationUpdate(&ISource2Server::ServerHibernationUpdate, this, nullptr, &AutoRestartPlugin::Hook_ServerHibernationUpdate)
{
}

AutoRestartPlugin::UtcTime AutoRestartPlugin::NowUtc()
{
	std::time_t now = std::time(nullptr);
	return {static_cast<int>(now / 86400), static_cast<int>(now % 86400)};
}

bool AutoRestartPlugin::Load(PluginId id, ISmmAPI *ismm, char *error, size_t maxlen, bool late)
{
	PLUGIN_SAVEVARS();

	GET_V_IFACE_CURRENT(GetEngineFactory, g_pEngineServer, IVEngineServer2, SOURCE2ENGINETOSERVER_INTERFACE_VERSION);
	GET_V_IFACE_ANY(GetServerFactory, g_pSource2Server, ISource2Server, SOURCE2SERVER_INTERFACE_VERSION);
	GET_V_IFACE_ANY(GetServerFactory, g_pSource2GameClients, IServerGameClients, SOURCE2GAMECLIENTS_INTERFACE_VERSION);
	GET_V_IFACE_ANY(GetEngineFactory, g_pNetworkServerService, INetworkServerService, NETWORKSERVERSERVICE_INTERFACE_VERSION);
	GET_V_IFACE_ANY(GetEngineFactory, g_pGameEventSystem, IGameEventSystem, GAMEEVENTSYSTEM_INTERFACE_VERSION);
	GET_V_IFACE_ANY(GetEngineFactory, g_pNetworkMessages, INetworkMessages, NETWORKMESSAGES_INTERFACE_VERSION);

	const char *buildVer = std::getenv("build_ver");
	if (!buildVer || !*buildVer)
	{
		V_snprintf(error, maxlen, "Environment variable 'build_ver' was not found, this plugin is meant to be used with cs2docker!");
		return false;
	}
	m_buildVersion = Trim(buildVer);

	m_warned = false;
	m_quitting = false;
	m_scheduledRestartNeeded = false;
	m_outOfDate = false;
	m_hasDailyRestart = false;
	m_dailyRestartSeconds = 0;
	m_lastDailyRestartDay = -1;
	// Hibernation is reported only on change.
	m_hibernating = late && CountHumanPlayers() == 0;
	m_lastFrameTime = 0.0;
	m_stopWatcher = false;
	m_lastCheckTime = -kCheckInterval;
	m_lastVersionCheckTime = -kVersionCheckInterval;

	const char *dailyStr = std::getenv("daily_restart_time");
	if (dailyStr && *dailyStr)
	{
		std::string daily = Trim(dailyStr);
		int hh = 0, mm = 0, ss = 0, used = 0;
		int n = std::sscanf(daily.c_str(), "%d:%d%n:%d%n", &hh, &mm, &used, &ss, &used);
		if (n >= 2 && daily[used] == '\0' && hh >= 0 && hh < 24 && mm >= 0 && mm < 60 && ss >= 0 && ss < 60)
		{
			m_dailyRestartSeconds = hh * 3600 + mm * 60 + ss;
			m_hasDailyRestart = true;

			UtcTime now = NowUtc();
			m_lastDailyRestartDay = (now.secOfDay >= m_dailyRestartSeconds) ? now.day : now.day - 1;
		}
		else
		{
			Warning(LOG_PREFIX "daily_restart_time '%s' is not HH:mm or HH:mm:ss (UTC), daily restart is off.\n", daily.c_str());
		}
	}

	if (late)
	{
		Msg(LOG_PREFIX "Late load detected; %d player(s) currently connected.\n", CountHumanPlayers());
	}

	m_GameFrame.Add(g_pSource2Server);
	m_StartupServer.Add(g_pNetworkServerService);
	m_ClientDisconnect.Add(g_pSource2GameClients);
	m_ServerHibernationUpdate.Add(g_pSource2Server);

	m_watcherThread = std::thread(&AutoRestartPlugin::WatcherLoop, this);

	Msg(LOG_PREFIX "Loaded. build_ver=%s, daily_restart=%s, layers watched=%zu\n", m_buildVersion.c_str(), m_hasDailyRestart ? "on" : "off",
		m_layerVersions.size());

	return true;
}

bool AutoRestartPlugin::Unload(char *error, size_t maxlen)
{
	{
		std::lock_guard<std::mutex> lock(m_watcherMutex);
		m_stopWatcher = true;
	}
	m_watcherCv.notify_all();
	if (m_watcherThread.joinable())
	{
		m_watcherThread.join();
	}

	m_GameFrame.Remove(g_pSource2Server);
	m_StartupServer.Remove(g_pNetworkServerService);
	m_ClientDisconnect.Remove(g_pSource2GameClients);
	m_ServerHibernationUpdate.Remove(g_pSource2Server);
	return true;
}

// Logs what changed: true here starts a restart, and a mismatch that persists after it is a restart loop.
bool AutoRestartPlugin::IsServerOutOfDate() const
{
	std::string latestBuild = ReadFileTrimmed(kBuildVersionFile);
	if (!latestBuild.empty() && m_buildVersion != latestBuild)
	{
		Msg(LOG_PREFIX "Game build changed: build_ver=%s, %s=%s\n", m_buildVersion.c_str(), kBuildVersionFile, latestBuild.c_str());
		return true;
	}

	for (const auto &[path, startupVer] : m_layerVersions)
	{
		std::string current = ReadFileTrimmed(path);
		if (!current.empty() && current != startupVer)
		{
			Msg(LOG_PREFIX "Layer changed: %s %s -> %s\n", path.c_str(), startupVer.c_str(), current.c_str());
			return true;
		}
	}
	return false;
}

bool AutoRestartPlugin::IsDailyRestartDue(UtcTime now) const
{
	return m_hasDailyRestart && !m_scheduledRestartNeeded && now.day > m_lastDailyRestartDay && now.secOfDay >= m_dailyRestartSeconds;
}

bool AutoRestartPlugin::RestartPending(bool forceVersionCheck)
{
	UtcTime now = NowUtc();
	if (IsDailyRestartDue(now))
	{
		m_scheduledRestartNeeded = true;
		m_lastDailyRestartDay = now.day;
	}

	if (!m_outOfDate)
	{
		double t = Plat_FloatTime();
		if (forceVersionCheck || t - m_lastVersionCheckTime >= kVersionCheckInterval)
		{
			m_lastVersionCheckTime = t;
			m_outOfDate = IsServerOutOfDate();
		}
	}

	return m_scheduledRestartNeeded || m_outOfDate;
}

int AutoRestartPlugin::CountHumanPlayers(int excludeSlot) const
{
	int count = 0;
	for (int i = 0; i < ABSOLUTE_PLAYER_LIMIT; i++)
	{
		if (i != excludeSlot && g_pEngineServer->GetPlayerNetInfo(CPlayerSlot(i)) != nullptr)
		{
			count++;
		}
	}
	return count;
}

void AutoRestartPlugin::Quit(const char *reason)
{
	if (m_quitting)
	{
		return;
	}
	m_quitting = true;
	Msg(LOG_PREFIX "%s, shutting down server.\n", reason);
	ArmQuitWatchdog();
	g_pEngineServer->ServerCommand("quit");
}

void AutoRestartPlugin::CheckAndRestart()
{
	if (!RestartPending(false))
	{
		return;
	}

	int numPlayers = CountHumanPlayers();
	if (numPlayers == 0)
	{
		Quit(m_scheduledRestartNeeded ? "Scheduled daily restart, server empty" : "Server update, server empty");
	}
	else if (!m_warned)
	{
		m_warned = true;
		Msg(LOG_PREFIX "%s: %d player(s) online, will restart once empty or at next map change.\n",
			m_scheduledRestartNeeded ? "Scheduled daily restart" : "Server update", numPlayers);
		PrintToChatAll("The server will restart once the server is empty or at the next map change!");
	}
}

KHook::Return<void> AutoRestartPlugin::Hook_GameFrame(ISource2Server *, bool simulating, bool bFirstTick, bool bLastTick)
{
	double now = Plat_FloatTime();
	m_lastFrameTime.store(now);

	if (now - m_lastCheckTime < kCheckInterval)
	{
		return {KHook::Action::Ignore};
	}

	m_lastCheckTime = now;
	if (m_hibernating && CountHumanPlayers() > 0)
	{
		m_hibernating = false;
	}
	CheckAndRestart();

	return {KHook::Action::Ignore};
}

KHook::Return<void> AutoRestartPlugin::Hook_StartupServer(INetworkServerService *, const GameSessionConfiguration_t &config, ISource2WorldSession *,
														  const char *)
{
	if (RestartPending(true))
	{
		Quit("Restart pending at map change");
	}

	return {KHook::Action::Ignore};
}

KHook::Return<void> AutoRestartPlugin::Hook_ClientDisconnect(ISource2GameClients *, CPlayerSlot slot, ENetworkDisconnectionReason reason,
															 const char *pszName, uint64 xuid, const char *pszNetworkID)
{
	if (CountHumanPlayers(slot.Get()) == 0 && RestartPending(true))
	{
		Quit("Last player left with restart pending");
	}

	return {KHook::Action::Ignore};
}

KHook::Return<void> AutoRestartPlugin::Hook_ServerHibernationUpdate(ISource2Server *, bool bHibernating)
{
	m_hibernating.store(bHibernating);
	return {KHook::Action::Ignore};
}

void AutoRestartPlugin::WatcherLoop()
{
	for (;;)
	{
		{
			std::unique_lock<std::mutex> lock(m_watcherMutex);
			if (m_watcherCv.wait_for(lock, std::chrono::seconds(kWatcherIntervalSeconds), [this] { return m_stopWatcher; }))
			{
				return;
			}
		}

		// Hibernating means empty; frames still running means the signal is stale.
		bool framesStopped = Plat_FloatTime() - m_lastFrameTime >= kFrameStallSeconds;
		if (m_hibernating && framesStopped && (m_scheduledRestartNeeded || IsDailyRestartDue(NowUtc()) || IsServerOutOfDate()))
		{
			Msg(LOG_PREFIX "Restart due while hibernating, restarting idle server.\n");
			ArmQuitWatchdog();
			// The engine's own SIGTERM handler requests a quit, and it runs while hibernating.
			kill(getpid(), SIGTERM);
			return;
		}
	}
}
