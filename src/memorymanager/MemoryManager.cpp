// Copyright (c) 2018-2020 LG Electronics, Inc.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// SPDX-License-Identifier: Apache-2.0

#include "MemoryManager.h"

#include <chrono>
#include <map>
#include <thread>

#include "MMBus.h"
#include "setting/SettingManager.h"
#include "util/Logger.h"
#include "util/Proc.h"

MemoryLevelNormal::MemoryLevelNormal()
{
    setClassName("MemoryLevelNormal");
}

string MemoryLevelNormal::toString()
{
    return "normal";
}

bool MemoryLevelNormal::keepLevel(long memAvail)
{
    if (memAvail > SettingManager::getMemoryLevelLowEnter())
        return true;
    else
        return false;
}

void MemoryLevelNormal::action(string& /*errorText*/)
{

}

MemoryLevelLow::MemoryLevelLow()
{
    setClassName("MemoryLevelLow");
}

string MemoryLevelLow::toString()
{
    return "low";
}

bool MemoryLevelLow::keepLevel(long memAvail)
{
    if (memAvail < SettingManager::getMemoryLevelLowExit() &&
            memAvail > SettingManager::getMemoryLevelCriticalEnter())
        return true;
    else
        return false;
}

void MemoryLevelLow::action(string& errorText)
{
    MemoryManager* mm = MemoryManager::getInstance();
    auto sessions = mm->getSessionMonitor().getSessions();
    int allAppCount = 0;

    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it) {
        it->second->m_runtime->reclaimMemory(false);
        allAppCount += it->second->m_runtime->countApp();
    }

    if (allAppCount == 0) {
        errorText = "Failed to reclaim required memory. All apps were closed";
    }
}

MemoryLevelCritical::MemoryLevelCritical()
{
    setClassName("MemoryLevelCritical");
}

string MemoryLevelCritical::toString()
{
    return "critical";
}

bool MemoryLevelCritical::keepLevel(long memAvail)
{
    if (memAvail < SettingManager::getMemoryLevelCriticalExit())
        return true;
    else
        return false;
}

void MemoryLevelCritical::action(string& errorText)
{
    MemoryManager* mm = MemoryManager::getInstance();
    auto sessions = mm->getSessionMonitor().getSessions();
    int allAppCount = 0;

    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it) {
        it->second->m_runtime->reclaimMemory(true);
        allAppCount += it->second->m_runtime->countApp();
    }

    if (allAppCount == 0) {
        errorText = "Failed to reclaim required memory. All apps were closed";
    }

}

#ifdef SUPPORT_LEGACY_API
const string MemoryManager::m_oldServiceName = "com.webos.memorymanager";
#endif
const string MemoryManager::m_serviceName = "com.webos.service.memorymanager";

void MemoryManager::run()
{
    initialize();

    Logger::normal("Start mainLoop", getClassName());
    g_main_loop_run(m_mainLoop);
}

void MemoryManager::initialize()
{
    m_memoryLevel = new MemoryLevelNormal;

    m_memoryMonitor = new MemoryMonitor();
    Logger::normal("MemoryMonitor Initialized", getClassName());

    m_lunaServiceProvider = new LunaServiceProvider();
    Logger::normal("LunaServiceProvider Initialized", getClassName());

    m_sessionMonitor = new SessionMonitor();
    Logger::normal("SessionMonitor Initialized", getClassName());
}

void MemoryManager::handleMemoryMonitorEvent(MonitorEvent& event)
{
    string errorText = "";

    // Currently we use AvailMemMonitor only
    if (typeid(event) != typeid(AvailMemMonitor))
        return;

    AvailMemMonitor& m = static_cast<AvailMemMonitor&>(event);

    updateMemoryLevel(m.getAvailable());
    m_memoryLevel->action(errorText);
}

bool MemoryManager::updateMemoryLevel(long memAvail)
{
    if (m_memoryLevel->keepLevel(memAvail))
        return false;

    /*
     * At a level's own value the device is in that level, as keepLevel() has
     * it: "<" here sent a device at exactly lowEnter from normal to normal.
     */
    MemoryLevel *next;
    if (memAvail <= SettingManager::getMemoryLevelCriticalEnter())
        next = new MemoryLevelCritical;
    else if (memAvail <= SettingManager::getMemoryLevelLowEnter())
        next = new MemoryLevelLow;
    else
        next = new MemoryLevelNormal;

    /* Can happen where scaling left a level's enter and exit values equal */
    if (next->toString() == m_memoryLevel->toString()) {
        delete next;
        return false;
    }

    MemoryLevel *prev = m_memoryLevel;
    m_memoryLevel = next;

    Logger::normal("MemoryLevel changed from " + prev->toString() +
            " to " + m_memoryLevel->toString(), getClassName());

    m_lunaServiceProvider->postMemoryStatus();
    m_lunaServiceProvider->raiseSignalLevelChanged(prev->toString(), m_memoryLevel->toString());

    delete prev;
    return true;
}

string MemoryManager::getMemoryLevelName() const
{
    return m_memoryLevel ? m_memoryLevel->toString() : "";
}

void MemoryManager::print(JValue& printOut)
{
    /* Get Meminfo */
    map<string, string> mInfo;
    Proc::getMemInfo(mInfo);

    /* MiB of a machine's memory fit an int with room to spare; JValue has no long */
    int total = static_cast<int>(Proc::getMiB(mInfo, "MemTotal"));
    int available = static_cast<int>(Proc::getAvailableMiB(mInfo));

    /* Organize "system" */
    JValue current = pbnjson::Object();
    current.put("level", m_memoryLevel->toString());
    current.put("total", total);
    current.put("available", available);
    printOut.put("system", current);

    /* Organize "threshold" */
    JValue threshold = pbnjson::Object();

    JValue low = pbnjson::Object();
    low.put("enter", SettingManager::getMemoryLevelLowEnter());
    low.put("exit", SettingManager::getMemoryLevelLowExit());

    JValue critical = pbnjson::Object();
    critical.put("enter", SettingManager::getMemoryLevelCriticalEnter());
    critical.put("exit", SettingManager::getMemoryLevelCriticalExit());

    threshold.put("low", low);
    threshold.put("critical", critical);
    printOut.put("threshold", threshold);

    /* Organize "applications" */
    JValue apps = pbnjson::Array();
    printOut.put("applications", apps);
    auto sessions = m_sessionMonitor->getSessions();
    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it) {
        if (it->second->m_runtime->countApp() > 0)
            it->second->m_runtime->printApp(apps);
    }
}

void MemoryManager::handleRuntimeChange(const string& appId, const string& instanceId,
                                        const enum RuntimeChange& change)
{
    if (change == RuntimeChange::APP_CLOSE)
        m_lunaServiceProvider->postManagerEventKilling(appId, instanceId);
    else
        m_lunaServiceProvider->postMemoryStatus();
}

bool MemoryManager::onMemoryPressured(MMBusComWebosMemoryManager1* /*object*/, guint var)
{
    const guint type_swap = 0, type_psi = 1;
    if (var == type_psi) { // we will handle PSI only
        MemoryManager* self = MemoryManager::getInstance();
        auto sessions = self->getSessionMonitor().getSessions();
        int allAppCount = 0;

        auto it = sessions.cbegin();
        if (it != sessions.cend()) {
            it->second->m_runtime->reclaimMemory(true);
            allAppCount += it->second->m_runtime->countApp();
            Logger::normal("reclaimMemory called by PSI : allApp" + std::to_string(allAppCount));
        }
        if (allAppCount == 0) {
            Logger::normal("Failed to reclaim required memory. No more app to be closed");
        }
    } else if (var == type_swap) {// we will ignore TYPE_SWAP now
        Logger::normal("Received SWAP Pressure");
    }

    return true;
}

bool MemoryManager::onRequireMemory(const int requiredMemory, string& errorText)
{
    MemoryLevel *level = NULL;
    map<string, string> mInfo;
    int i, requested;
    bool ret = false;

    if (SettingManager::getSingleAppPolicy()) {
        Logger::normal("SingleAppPolicy, Skip memory level check", getClassName());
        return true;
    }

    if (requiredMemory <= 0)
        requested = m_defaultRequiredMemory;
    else
        requested = requiredMemory;

    /* Get Meminfo */
    Proc::getMemInfo(mInfo);
    long available = Proc::getAvailableMiB(mInfo);

    if (available - requested > SettingManager::getMemoryLevelCriticalEnter())
        return true;

    level = new MemoryLevelCritical;
    for (i = 0; i < m_retryCount; ++i) {
        /*
         * An app leaves the lists when SAM reports it stopped, so with none
         * listed there is nothing left that closing could free. One more look
         * at the memory then, not the rest of the retries: they kept the main
         * loop, and with it the launch that asked, waiting for four seconds.
         */
        const bool nothingToClose = (countAllApps() == 0);

        level->action(errorText);
        /* TODO : wait progess... */
        this_thread::sleep_for(chrono::milliseconds(200));

        /* Get Meminfo */
        Proc::getMemInfo(mInfo);
        available = Proc::getAvailableMiB(mInfo);

        if (available - requested > SettingManager::getMemoryLevelCriticalEnter()) {
            ret = true;
            break;
        }

        if (nothingToClose)
            break;
    }
    delete level;

    /* "All apps were closed" is the reason of a failure; it is not one if that was enough */
    if (ret)
        errorText.clear();

    return ret;
}

int MemoryManager::countAllApps()
{
    auto sessions = m_sessionMonitor->getSessions();
    int allAppCount = 0;

    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it)
        allAppCount += it->second->m_runtime->countApp();

    return allAppCount;
}

bool MemoryManager::registerSignal()
{
    GDBusConnection *conn;
    GError *error = NULL;

    /* Once is enough; a second proxy would only leak the first */
    if (m_proxy != NULL)
        return true;

    conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (conn == NULL) {
        Logger::normal("Failed to get bus", getClassName());
        g_clear_error(&error);
        return false;
    }

    m_proxy = mmbus_com_webos_memory_manager1_proxy_new_sync(
                                  conn,
                                  G_DBUS_PROXY_FLAGS_NONE,
                                  "com.webos.MemoryManager1",
                                  "/com/webos/MemoryManager1",
                                  NULL,
                                  &error);
    /* The proxy holds its own reference to the connection */
    g_object_unref(conn);

    if (m_proxy == NULL) {
        Logger::normal("Failed to create proxy", getClassName());
        g_clear_error(&error);
        return false;
    }

    g_signal_connect(m_proxy, "memory-pressured", G_CALLBACK(MemoryManager::onMemoryPressured), NULL);
    Logger::normal("DBus Signal registered", getClassName());

    return true;
}

MemoryManager::MemoryManager()
{
    setClassName("MemoryManager");

    m_mainLoop = g_main_loop_new(NULL, FALSE);

    m_memoryLevel = nullptr;
    m_memoryMonitor = nullptr;
    m_sessionMonitor = nullptr;
    m_lunaServiceProvider = nullptr;
    m_proxy = nullptr;

    if (registerSignal() == false)
        Logger::normal("Failed to register dbus signal", getClassName());
}

MemoryManager::~MemoryManager()
{
    /* The session monitor's subscriptions and the monitor's timer go before what they call into */
    delete m_sessionMonitor;
    delete m_memoryMonitor;
    delete m_lunaServiceProvider;
    delete m_memoryLevel;

    g_clear_object(&m_proxy);
    g_main_loop_unref(m_mainLoop);
}
