// Copyright (c) 2020 LG Electronics, Inc.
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

#include <boost/algorithm/string.hpp>
#include <chrono>
#include <thread>

#include <fstream>

#include "MemoryManager.h"
#include "audio/AudioStreams.h"
#include "base/Runtime.h"
#include "sam/SAM.h"

#include "util/Proc.h"
#include "util/Logger.h"
#include "util/Cgroup.h"
#include "util/Number.h"

const string Runtime::WAM_SERVICE_ID = "webapp-mgr.service";
const string Runtime::SAM_SERVICE_ID = "sam.service";

// How long an app gets to close before the next one is asked, and before it is
// asked again itself. SAM ends an app that does not close by itself.
gint64 Runtime::s_closeWaitUs = 2 * G_USEC_PER_SEC;
gint64 Runtime::s_closeRetryUs = 15 * G_USEC_PER_SEC;
// Its buffers in the compositor are freed a little after the process: how long
// to wait once the process is gone.
gint64 Runtime::s_settleUs = G_USEC_PER_SEC / 2;

void Runtime::setCloseTiming(const gint64 closeWaitUs, const gint64 closeRetryUs, const gint64 settleUs)
{
    s_closeWaitUs = closeWaitUs;
    s_closeRetryUs = closeRetryUs;
    s_settleUs = settleUs;
}

long BaseProcess::getPssValue(const int pid)
{
    map<string, string> smaps;

    if (!Proc::getSmapsRollup(pid, smaps))
        return -1;

    auto it_pss = smaps.find("Pss");
    long pss = 0;

    if (it_pss == smaps.end() || !Number::parse(it_pss->second, pss) || pss < 0)
        return 0;

    return pss;
}

void Application::updateMemStat()
{
    long ret = getPssValue(m_pid);

    if (ret > 0 || ret == 0)
        m_pssKb = static_cast<unsigned long>(ret);
    else
        m_pssKb = 0;
}

void Application::print()
{
    char buf[1024];
    snprintf(buf, 1024, "%6.6s %-30.30s: %10lu kb: %5d %10.10s %10s",
             m_instanceId.c_str(), m_appId.c_str(),
             m_pssKb, m_pid,
             m_status.c_str(), m_type.c_str());

    Logger::verbose(buf, getClassName());
}

void Application::print(JValue& json)
{
    json.put("instanceId", m_instanceId);
    json.put("appId", m_appId);
    json.put("status", m_status);
    json.put("type", m_type);
    json.put("pid", m_pid);
    json.put("pss", to_string(m_pssKb));
}

void Application::setPid(const int pid)
{
    m_pid = pid;
}

void Application::setStatus(const string& status)
{
    m_status = status;
    if (status == "foreground" || status == "launch")
        m_closeRequested = 0;
}

bool Application::isInBackground() const
{
    return m_status == "background" || m_status == "pause" || m_status == "preload";
}

bool Application::isAudioActive() const
{
    return AudioStreams::getInstance()->isActive(m_pid, m_type);
}

void Application::setCloseRequested()
{
    m_closeRequested = g_get_monotonic_time();
}

bool Application::isCloseRequested() const
{
    return m_closeRequested != 0 &&
           g_get_monotonic_time() - m_closeRequested < Runtime::getCloseRetryUs();
}

void Application::setType(const string& type)
{
    m_type = type;
}

bool Application::operator==(const Application& compare)
{
    if (m_appId == compare.getAppId() && m_instanceId == compare.getInstanceId())
        return true;
    else
        return false;
}

Application::Application(const string& instanceId, const string& appId,
                         const string& type, const string& status,
                         const int pid)
    :m_instanceId(instanceId),
     m_appId(appId),
     m_type(type),
     m_status(status),
     m_pid(pid)
{
    setClassName("Application");
    m_pssKb = 0;
    m_closeRequested = 0;
}

template<typename T, typename U>
void Service::toString(map<T, U>& pMap, string& str1, string& str2)
{
    string ret1 = "", ret2 = "";

    auto it = pMap.cbegin();
    for (; it != pMap.cend(); ++it) {
        ret1 += to_string(it->first) + " ";
        ret2 += to_string(it->second) + " ";
    }

    boost::trim(ret1);
    boost::trim(ret2);

    str1 = std::move(ret1);
    str2 = std::move(ret2);
}

void Service::updateMemStat()
{
    auto it = m_pidPss.begin();
    while (it != m_pidPss.end()) {
        long localPss = getPssValue(it->first);

        if (localPss < 0) {
            it = m_pidPss.erase(it);
            continue;
        } else {
            it->second = (unsigned long)localPss;
            ++it;
        }
    }
}

void Service::print()
{
    char buf[1024];
    unsigned long pssSum = 0;
    string pss = "", pid = "";

    for (auto it = m_pidPss.cbegin(); it != m_pidPss.cend(); ++it)
        pssSum += it->second;

    toString(m_pidPss, pid, pss);
    snprintf(buf, 1024, "%41.41s: %10lu kb: %s",
             m_serviceId.c_str(), pssSum, pid.c_str());

    Logger::verbose(buf, getClassName());
}

void Service::print(JValue& json)
{
    string pss = "", pid = "";
    toString(m_pidPss, pid, pss);

    json.put("serviceId", m_serviceId);
    json.put("pid", pid.c_str());
    json.put("pss", pss.c_str());
}

Service::Service(const string& serviceId, const list<int>& pids)
    : m_serviceId(serviceId)
{
    setClassName("Service");

    for (int pid : pids)
        m_pidPss.insert(make_pair(pid, 0));
}

void Runtime::updateMemStat()
{
    /* Update Service Memory Stat */
    auto it = m_services.begin();
    while (it != m_services.end()) {
        (*it)->updateMemStat();

        /* If pid is fully empty, remove Service object */
        if ((*it)->getPidPss().empty()) {
            delete (*it);
            it = m_services.erase(it);
        } else {
            ++it;
        }
    }

    /* Update Application Memory Stat */
    for (auto it = m_applications.begin(); it != m_applications.end(); ++it)
        it->updateMemStat();
}

bool Runtime::reclaimMemory()
{
    // Memory comes back when the app is gone, not when it is asked to close.
    // Without waiting for that, several apps would be closed where one is enough.
    if (isClosing())
        return true;

    for (auto& app : m_applications) {
        if (!app.isInBackground() || app.isCloseRequested() || app.isAudioActive())
            continue;

        // The list may change while SAM is called.
        const string appId = app.getAppId();
        const string instanceId = app.getInstanceId();
        app.setCloseRequested();
        m_lastClose = g_get_monotonic_time();
        m_closingPid = app.getPid();
        m_goneSince = 0;

        if (m_session.m_sam->close(appId, instanceId)) {
            Logger::normal("Close " + appId + " to free memory", getClassName());
            MemoryManager::getInstance()->handleRuntimeChange(appId, instanceId,
                                                              RuntimeChange::APP_CLOSE);
        }
        return true;
    }

    return false;
}

// A web app's renderer stays a zombie until WebAppMgr collects it, seconds later
// at times. Its memory is free by then, but kill(pid, 0) still finds it.
static bool hasEnded(const int pid)
{
    ifstream file("/proc/" + to_string(pid) + "/stat");
    string line;
    if (!getline(file, line))
        return true;

    // The name, in brackets, may hold anything: the state follows the last one.
    const size_t end = line.rfind(')');
    if (end == string::npos || end + 2 >= line.size())
        return false;
    const char state = line[end + 2];
    return state == 'Z' || state == 'X';
}

bool Runtime::isClosing()
{
    if (m_lastClose == 0)
        return false;

    const gint64 now = g_get_monotonic_time();

    if (m_closingPid > 0 && hasEnded(m_closingPid)) {
        if (m_goneSince == 0)
            m_goneSince = now;
        if (now - m_goneSince < s_settleUs)
            return true;
    } else if (now - m_lastClose < s_closeWaitUs) {
        return true;
    }

    // Gone and settled, or it takes too long: the next one may be asked.
    m_lastClose = 0;
    return false;
}

void Runtime::clearReservedPid(void)
{
    m_reservedPids.clear();
}

void Runtime::addReservedPid(const int pid)
{
    m_reservedPids.push_back(pid);
}

void Runtime::addService(Service* service)
{
    m_services.push_back(service);
}

void Runtime::updateService(const string& serviceId, const int pid)
{
    auto it = m_services.begin();
    for (; it != m_services.end(); ++it) {
        if ((*it)->getServiceId() == serviceId)
            break;
    }

    if (it == m_services.end())
        return;

    /* Erase matching pid from map (m_pidPss) */
    ((*it)->getPidPss()).erase(pid);
}

void Runtime::createService(Session *session)
{
    const string p = session->getPath();
    map<string, list<int>> comm_pids;

    Cgroup::iterateDir(comm_pids, p);

    /* Destroy previous service list */
    for (auto &svc:m_services)
        delete svc;
    m_services.clear();

    /* Create service list again */
    for (const auto& mcp : comm_pids) {
        string comm = mcp.first;
        list<int> pids = mcp.second;
        Service* svc = new Service(comm, pids);
        addService(svc);
    }

    /*
     * Forked proecss from WAM or SAM may exist in both Service and
     * Application list. Remove duplicated pid from Service list.
     */
    for (auto it = m_reservedPids.begin(); it != m_reservedPids.end(); ++it) {
        updateService(SAM_SERVICE_ID, *it);
        updateService(WAM_SERVICE_ID, *it);
    }
}

int Runtime::countService()
{
    return m_services.size();
}

void Runtime::printService(JValue& json)
{
    for (auto it = m_services.cbegin(); it != m_services.cend(); ++it) {
        JValue obj = pbnjson::Object();
        (*it)->print(obj);
        json.append(obj);
    }
}

void Runtime::printService()
{
    for (auto it = m_services.cbegin(); it != m_services.cend(); ++it)
        (*it)->print();
}

void Runtime::updateAppPid(const string& appId, const string& instanceId, const int pid)
{
    // A web app gets another renderer when its own one ended.
    for (auto& app : m_applications) {
        if (app.getAppId() == appId && app.getInstanceId() == instanceId)
            app.setPid(pid);
    }
}

void Runtime::addApp(Application& app)
{
    list<Application>::reverse_iterator insertPos = findFirstForeground();

    if (app.getStatus() == "foreground") {
        m_applications.push_back(app);
    } else {
        if (insertPos != m_applications.rend()) {
            if (m_applications.size() == 1) {
                m_applications.push_front(app);
            } else {
                m_applications.insert(--insertPos.base(), app);
            }
        } else {
            m_applications.push_back(app);
        }
    }

    MemoryManager* mm = MemoryManager::getInstance();
    mm->handleRuntimeChange(app.getAppId(), app.getInstanceId(),
                            RuntimeChange::APP_ADD);
}

bool Runtime::updateApp(const string& appId, const string& instanceId,
                        const string& event)
{
    auto it = m_applications.begin();
    for (; it != m_applications.end(); ++it) {
        if (it->getAppId() == appId && it->getInstanceId() == instanceId)
            break;
    }

    if (it == m_applications.end())
        return false;

    enum RuntimeChange change;

    if (event == "stop") {
        /* The ids are parameters, not read back through it: erase() ends its life */
        m_applications.erase(it);
        change = RuntimeChange::APP_REMOVE;
    } else {
        if (event == "foreground") {
            m_applications.splice(m_applications.end(), m_applications, it);
        } else {
            /*
             * In front of the last foreground app; at the end, as the most
             * recently used one, if nothing is in the foreground.
             */
            list<Application>::reverse_iterator rit = findFirstForeground();
            list<Application>::iterator pos = m_applications.end();
            if (rit != m_applications.rend())
                pos = --rit.base();
            if (pos != it)
                m_applications.splice(pos, m_applications, it);
        }

        it->setStatus(event);
        change = RuntimeChange::APP_UPDATE;
    }

    MemoryManager* mm = MemoryManager::getInstance();
    mm->handleRuntimeChange(appId, instanceId, change);
    return true;
}

list<Application>::reverse_iterator Runtime::findFirstForeground()
{
    list<Application>::reverse_iterator rit = m_applications.rbegin();
    for (; rit != m_applications.rend(); ++rit) {
        if (rit->getStatus() == "foreground") {
            break;
        }
    }

    return rit;
}

const string Runtime::findFirstForegroundAppId()
{
    list<Application>::reverse_iterator rit = m_applications.rbegin();
    for (; rit != m_applications.rend(); ++rit) {
        if (rit->getStatus() == "foreground") {
            return rit->getAppId();
        }
    }

    return "";
}

int Runtime::countApp()
{
    return m_applications.size();
}

void Runtime::printApp(JValue& json)
{
    for (auto it = m_applications.begin(); it != m_applications.end(); ++it) {
        JValue obj = pbnjson::Object();
        it->print(obj);
        json.append(obj);
    }
}

void Runtime::printApp()
{
    for (auto it = m_applications.begin(); it != m_applications.end(); ++it)
        it->print();
}

void Runtime::setAppDefaultStatus(const string& foregroundAppId)
{
    for (auto it = m_applications.begin(); it != m_applications.end(); ++it) {
        if (it->getAppId() == foregroundAppId)
            it->setStatus("foreground");
        else
            it->setStatus("background");
    }
}

Runtime::Runtime(Session &session)
    : m_session(session), m_lastClose(0), m_closingPid(0), m_goneSince(0)
{
    setClassName("Runtime");
}

Runtime::~Runtime()
{
}
