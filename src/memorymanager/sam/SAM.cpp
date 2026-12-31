// Copyright (c) 2018-2024 LG Electronics, Inc.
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

#include "setting/SettingManager.h"
#include "sam/SAM.h"
#include "MemoryManager.h"

#include "util/JValueUtil.h"
#include "util/Logger.h"
#include "util/Number.h"

#include <glib.h>

const string SAM::m_externalServiceName = "com.webos.service.applicationmanager";
const int SAM::m_closeTimeOutMs = 5000;

bool SAM::close(string appId, string instanceId)
{
    JValue payload = pbnjson::Object();
    payload.put("instanceId", instanceId);
    payload.put("id", appId);
    payload.put("tryToMakeScreenshot", true);

    const string uri = "luna://" + m_externalServiceName + "/close";
    JValue responsePayload;

    if (!LunaConnector::getInstance()->callSync(uri, payload, m_session.getSessionId(),
                                                m_closeTimeOutMs, responsePayload))
        return false;

    bool returnValue = false;

    JValueUtil::getValue(responsePayload, "returnValue", returnValue);
    if (returnValue != true) {
        Logger::error("Error: " + responsePayload.stringify(), getClassName());
        return false;
    }

    /* Successful response from SAM */
    return true;
}

/*
 * The pid SAM reports for an app: "webprocessid" if it has one, else
 * "processid". False if neither is a number, or the app has no process yet,
 * which SAM reports as -1.
 */
bool SAM::getPid(const JValue& item, int& pid)
{
    string text = "", webPid = "";

    JValueUtil::getValue(item, "processid", text);
    JValueUtil::getValue(item, "webprocessid", webPid);

    if (!webPid.empty())
        text = std::move(webPid);

    int parsed = -1;
    if (!Number::parse(text, parsed) || parsed <= 0)
        return false;

    pid = parsed;
    return true;
}

bool SAM::onGetAppLifeEvents(LSHandle* /*sh*/, LSMessage *msg, void *ctxt)
{
    SAM* p = static_cast<SAM*>(ctxt);
    Message response(msg);

    if (response.isHubError())
        return true;

    JValue payload = LunaUtil::parsePayload(response);
    LunaLogger::logSubscription("getAppLifeEvnets", payload, "SAM");

    p->handleAppLifeEvent(payload);
    return true;
}

void SAM::handleAppLifeEvent(const JValue& payload)
{
    string appId = "", instanceId = "", event = "";

    JValueUtil::getValue(payload, "appId", appId);
    JValueUtil::getValue(payload, "instanceId", instanceId);
    JValueUtil::getValue(payload, "event", event);

    if (appId.empty())
        return;

    /* Find App in Runtime */
    if (m_session.m_runtime->updateApp(appId, instanceId, event))
        return;

    /* If the app is not in runtime, search apps in list which wait to run */
    auto it = m_appsWaitToRun.begin();
    for (; it != m_appsWaitToRun.end(); ++it) {
        if (it->getAppId() == appId && it->getInstanceId() == instanceId)
            break;
    }

    /*
     * An app that stops before it was ever seen running, a failed launch for
     * one, will not come up in "running" any more. Keeping it would grow the
     * list by one entry for each of those, for as long as the service runs.
     */
    if (event == "stop") {
        if (it != m_appsWaitToRun.end())
            m_appsWaitToRun.erase(it);
        return;
    }

    if (it == m_appsWaitToRun.end())
        m_appsWaitToRun.push_back(Application(instanceId, appId, "", event, -1));
    else
        it->setStatus(event);
}

bool SAM::onRunning(LSHandle* /*sh*/, LSMessage *msg, void *ctxt)
{
    SAM* p = static_cast<SAM*>(ctxt);
    Message response(msg);

    if (response.isHubError())
        return true;

    JValue payload = LunaUtil::parsePayload(response);
    LunaLogger::logSubscription("running", payload, "SAM");

    p->handleRunning(payload);
    return true;
}

void SAM::handleRunning(const JValue& payload)
{
    JValue running;

    if (!JValueUtil::getValue(payload, "running", running) || !running.isArray())
        return;

    /* Make application vector with up-to-date runningList */
    m_session.m_runtime->clearReservedPid();
    for (JValue item : running.items()) {
        string appId = "", instanceId = "", appType = "", windowType = "";
        int pid = -1;

        JValueUtil::getValue(item, "id", appId);
        JValueUtil::getValue(item, "instanceId", instanceId);
        JValueUtil::getValue(item, "appType", appType);
        JValueUtil::getValue(item, "defaultWindowType", windowType);

        /* If pid not found, keep it in wait list (m_appsWaitToRun). It is 0 while
         * the renderer of a web app is still starting. */
        if (!getPid(item, pid))
            continue;

        /* To remove duplicated pid from Service list later */
        m_session.m_runtime->addReservedPid(pid);

        /* Not for closing: the launcher, the system UI, and what has to keep running.
         * Calls, also those of the Synergy connectors, only ring while the Phone app runs. */
        if (windowType == "system_ui" || SettingManager::isKeepAliveApp(appId))
            continue;

        m_session.m_runtime->updateAppPid(appId, instanceId, pid);

        /* Move complete app instance to Runtime */
        auto it = m_appsWaitToRun.begin();
        for (; it != m_appsWaitToRun.end(); ++it) {
            if (it->getAppId() == appId && it->getInstanceId() == instanceId)
                break;
        }

        if (it == m_appsWaitToRun.end())
            continue;

        it->setPid(pid);
        it->setType(appType);
        m_session.m_runtime->addApp(*it);
        m_session.m_runtime->printApp();
        m_appsWaitToRun.erase(it);
    }
}

void SAM::initAppWaitToRun()
{
    JValue payload = pbnjson::Object();
    payload.put("subscribe", true);

    const string uri = "luna://" + m_externalServiceName + "/running";
    JValue responsePayload;

    if (!LunaConnector::getInstance()->callSync(uri, payload, m_session.getSessionId(),
                                                m_closeTimeOutMs, responsePayload))
        return;

    handleInitialRunning(responsePayload);
}

void SAM::handleInitialRunning(const JValue& responsePayload)
{
    JValue running;

    if (!JValueUtil::getValue(responsePayload, "running", running) || !running.isArray())
        return;

    /* SAM is (back) up: what it reports now replaces what was waiting before */
    m_appsWaitToRun.clear();
    m_session.m_runtime->clearReservedPid();
    for (JValue item : running.items()) {
        string instanceId = "", appType = "", appId = "";
        int pid = -1;

        JValueUtil::getValue(item, "instanceId", instanceId);
        JValueUtil::getValue(item, "id", appId);
        JValueUtil::getValue(item, "appType", appType);

        /* To remove duplicated pid from Service list later */
        if (getPid(item, pid))
            m_session.m_runtime->addReservedPid(pid);

        m_appsWaitToRun.push_back(Application(instanceId, appId, appType, "", pid));
    }
}

void SAM::initDefaultStatus()
{
    JValue payload = pbnjson::Object();
    payload.put("subscribe", true);

    const string uri = "luna://" + m_externalServiceName + "/getForegroundAppInfo";
    JValue responsePayload;

    if (!LunaConnector::getInstance()->callSync(uri, payload, m_session.getSessionId(),
                                                m_closeTimeOutMs, responsePayload))
        return;

    handleForegroundAppInfo(responsePayload);
}

void SAM::handleForegroundAppInfo(const JValue& responsePayload)
{
    string appId = "";
    JValueUtil::getValue(responsePayload, "appId", appId);
    m_session.m_runtime->setAppDefaultStatus(appId);

    /*
     * The apps initAppWaitToRun() found are still waiting for the first
     * "running" reply and have no status yet. Give them one here as well, or
     * the foreground app enters the runtime as one that may be closed.
     */
    for (auto it = m_appsWaitToRun.begin(); it != m_appsWaitToRun.end(); ++it) {
        if (it->getStatus().empty())
            it->setStatus(it->getAppId() == appId ? "foreground" : "background");
    }
}

void SAM::onConnected()
{
    string uri;

    initAppWaitToRun();

    uri = "luna://" + m_externalServiceName + "/running";
    startSubscribe(uri, onRunning, this, m_session.getSessionId());

    uri = "luna://" + m_externalServiceName + "/getAppLifeEvents";
    startSubscribe(uri, onGetAppLifeEvents, this, m_session.getSessionId());

    initDefaultStatus();

    Logger::normal(getSubscribeServiceName() + " is up", getClassName());
}

void SAM::onDisconnected()
{
    Logger::normal(getSubscribeServiceName() + " is down", getClassName());
}

SAM::SAM(Session& session)
    : LunaSubscriber(SAM::m_externalServiceName, session.getSessionId()),
      m_session(session)
{
    setClassName("SAM");
}

SAM::~SAM()
{

}
