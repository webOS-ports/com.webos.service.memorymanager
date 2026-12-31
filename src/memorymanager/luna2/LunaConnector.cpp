// Copyright (c) 2020-2024 LG Electronics, Inc.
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
#include "luna2/LunaConnector.h"

#include "util/Logger.h"
#include "util/JValueUtil.h"

#include <glib.h>

const vector<string> LunaServiceProvider::errorCode{"No Error",         // 0
                                                    "Unknown Error",    // 1
                                                    "Wrong Json Format Error",  // 2
                                                    "No Required Parameters Error", // 3
                                                    "Invalid Parameters Error", // 4
                                                    "LS2 Internal Error",       // 5
                                                    "Unsupported API"};

const string LunaServiceProvider::nameService = "com.webos.service.memorymanager";
const string LunaServiceProvider::nameSignal = "com/webos/service/memorymanager";
#ifdef SUPPORT_LEGACY_API
const string LunaServiceProvider::nameOldService = "com.webos.memorymanager";
const string LunaServiceProvider::nameOldSignal = "com/webos/memory";
#endif

/*
 * The one place LunaSubscriber touches the bus. A subscription that cannot be
 * made is logged and reported, not thrown: this runs inside bus callbacks.
 */
bool LunaSubscriber::callMultiReply(const string& uri, JValue& payload, LSFilterFunc callback,
                                    void *ctxt, const string& sessionId, Call& port)
{
    LS::Handle *handle = LunaConnector::getInstance()->getHandle();

    if (!handle) {
        Logger::error("Not connected, cannot subscribe to " + uri, "LunaSubscriber");
        return false;
    }

    try {
#if defined(ENABLE_SESSION)
        port = handle->callMultiReply(uri.c_str(), payload.stringify().c_str(), callback, ctxt,
                                      nullptr, sessionId.empty() ? nullptr : sessionId.c_str());
#else
        (void)sessionId;
        port = handle->callMultiReply(uri.c_str(), payload.stringify().c_str(), callback, ctxt,
                                      nullptr);
#endif
    } catch (const LS::Error& e) {
        Logger::error("Failed to subscribe to " + uri + ": " + e.what(), "LunaSubscriber");
        return false;
    }

    return true;
}

LSMethod LunaServiceProvider::methods[] = {
    {"requireMemory", LunaServiceProvider::requireMemory, LUNA_METHOD_FLAGS_NONE},
    {"getMemoryStatus", LunaServiceProvider::getMemoryStatus, LUNA_METHOD_FLAGS_NONE},
    {"getManagerEvent", LunaServiceProvider::getManagerEvent, LUNA_METHOD_FLAGS_NONE},
    {nullptr, nullptr, LUNA_METHOD_FLAGS_NONE}
};

LSSignal LunaServiceProvider::signals[] = {
    {"levelChanged", LUNA_SIGNAL_FLAGS_NONE},
    {nullptr, LUNA_SIGNAL_FLAGS_NONE}
};

bool LunaServiceProvider::requireMemory(LSHandle* /*sh*/, LSMessage* msg, void* /*ctxt*/)
{
    MemoryManager* mm = MemoryManager::getInstance();

    Message request(msg);
    JValue requestPayload = LunaUtil::parsePayload(request);
    JValue responsePayload = pbnjson::Object();
    LunaLogger::logRequest(request, requestPayload, mm->getServiceName());

    /* Request handling */
    int requiredMemory = 0;
    bool returnValue = true;
    string errorText = "";

    if (!JValueUtil::getValue(requestPayload, "requiredMemory", requiredMemory)) {
        int err = 3;
        responsePayload.put("errorCode", err);
        responsePayload.put("errorText", errorCode[err]);
        returnValue = false;
        goto out;
    }

    returnValue = MemoryManager::getInstance()->onRequireMemory(requiredMemory, errorText);

out:
    if (errorText != "")
        responsePayload.put("errorText", errorText);

    responsePayload.put("returnValue", returnValue);

    LunaLogger::logResponse(request, responsePayload, mm->getServiceName());

    LunaUtil::respond(request, responsePayload);
    return true;
}

bool LunaServiceProvider::getMemoryStatus(LSHandle* /*sh*/, LSMessage* msg, void* ctxt)
{
    LunaServiceProvider *p = static_cast<LunaServiceProvider*>(ctxt);
    MemoryManager* mm = MemoryManager::getInstance();

    Message request(msg);
    JValue requestPayload = LunaUtil::parsePayload(request);
    JValue responsePayload = pbnjson::Object();
    LunaLogger::logRequest(request, requestPayload, mm->getServiceName());

    /* Request handling */
    bool subscribed = false;
    bool ret = true;

    if (request.isSubscription())
        subscribed = p->m_memoryStatus.subscribe(request);

    MemoryManager::getInstance()->print(responsePayload);

    responsePayload.put("subscribed", subscribed);
    responsePayload.put("returnValue", ret);

    LunaLogger::logResponse(request, responsePayload, mm->getServiceName());
    LunaUtil::respond(request, responsePayload);
    return true;
}

bool LunaServiceProvider::getManagerEvent(LSHandle* /*sh*/, LSMessage* msg, void* ctxt)
{
    LunaServiceProvider *p = static_cast<LunaServiceProvider*>(ctxt);
    MemoryManager* mm = MemoryManager::getInstance();

    Message request(msg);
    JValue requestPayload = LunaUtil::parsePayload(request);
    JValue responsePayload = pbnjson::Object();
    LunaLogger::logRequest(request, requestPayload, mm->getServiceName());

    /* Request handling */
    string type = "";
    string errorText = "";
    bool subscribed = false;
    bool returnValue = true;
    bool required = true;
    int errCode = 0;

#ifdef SUPPORT_LEGACY_API /* Handle getCloseAppId */
    if (requestPayload.hasKey("appType"))
        requestPayload.put("type", "killing");
#endif

    required &= JValueUtil::getValue(requestPayload, "type", type);
    required &= JValueUtil::getValue(requestPayload, "subscribe", subscribed);

    if (!required) {
        errCode = 3;
        errorText = errorCode[errCode];
        goto out;
    }

    if (!subscribed) {
        errCode = 4;
        errorText = errorCode[errCode];
        goto out;
    }

    if (type == "killing")
        subscribed = p->m_managerEventKilling.subscribe(request);
    else {
        errCode = 4;
        errorText = errorCode[errCode];
    }

out:
    if (errorText != "") {
        responsePayload.put("errorCode", errCode);
        responsePayload.put("errorText", errorText);
        returnValue = false;
    }

    responsePayload.put("subscribed", subscribed);
    responsePayload.put("returnValue", returnValue);

    LunaLogger::logResponse(request, responsePayload, mm->getServiceName());
    LunaUtil::respond(request, responsePayload);
    return true;
}

void LunaServiceProvider::raiseSignalLevelChanged(const string& prev,
                                                  const string& cur)
{
    LunaConnector* connector = LunaConnector::getInstance();
    LS::Handle *handle = connector->getHandle();

    pbnjson::JValue sig = pbnjson::Object();
    const string uri = "luna://" + nameService + "/" + nameSignal + "/" + "levelChanged";

    sig.put("previous", prev);
    sig.put("current", cur);

    try {
        handle->sendSignal(uri.c_str(), sig.stringify().c_str(), false);
    } catch (const LS::Error& e) {
        Logger::error(string("Failed to send levelChanged: ") + e.what(), getClassName());
    }

#ifdef SUPPORT_LEGACY_API
    raiseSignalThresholdChanged(prev, cur);
#endif
}

#ifdef SUPPORT_LEGACY_API
LSMethod LunaServiceProvider::oldMethods[] = {
    {"getCloseAppId", LunaServiceProvider::getCloseAppId, LUNA_METHOD_FLAGS_NONE},
    {"getCurrentMemState", LunaServiceProvider::getCurrentMemState, LUNA_METHOD_FLAGS_NONE},
    {nullptr, nullptr, LUNA_METHOD_FLAGS_NONE}
};

LSSignal LunaServiceProvider::oldSignals[] = {
    {"thresholdChanged", LUNA_SIGNAL_FLAGS_NONE},
    {nullptr, LUNA_SIGNAL_FLAGS_NONE}
};

bool LunaServiceProvider::getCloseAppId(LSHandle* sh, LSMessage* msg, void* ctxt)
{
    return getManagerEvent(sh, msg, ctxt);
}

bool LunaServiceProvider::getCurrentMemState(LSHandle* sh, LSMessage* msg, void* ctxt)
{
    return getMemoryStatus(sh, msg, ctxt);
}

void LunaServiceProvider::raiseSignalThresholdChanged(const string& prev,
                                                      const string& cur)
{
    LunaConnector* connector = LunaConnector::getInstance();
    LS::Handle *handle = connector->getHandle();

    pbnjson::JValue sig = pbnjson::Object();
    const string uri = "luna://" + nameOldService + "/" + nameOldSignal + "/" + "thresholdChanged";

    sig.put("previous", prev);
    sig.put("current", cur);

    MemoryManager* mm = MemoryManager::getInstance();
    auto sessions = mm->getSessionMonitor().getSessions();
    int allAppCount = 0;

    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it)
        allAppCount += it->second->m_runtime->countApp();
    sig.put("remainCount", allAppCount);

    /*
     * TODO : There can be multiple foreground apps due to multiple sessions.
     *        We, however, cannot distinguish whcih foreground app should be
     *        chosen across multiple sessions for now.
     */
    bool found = false;
    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it) {
        string appId = it->second->m_runtime->findFirstForegroundAppId();
        if (!appId.empty()) {
            sig.put("foregroundAppId", appId);
            found = true;
            break;
        }
    }
    if (found == false)
        sig.put("foregroundAppId", "");

    try {
        handle->sendSignal(uri.c_str(), sig.stringify().c_str(), false);
    } catch (const LS::Error& e) {
        Logger::error(string("Failed to send thresholdChanged: ") + e.what(), getClassName());
    }
}
#endif

void LunaServiceProvider::postMemoryStatus()
{
    JValue payload = pbnjson::Object();

    payload.put("returnValue", true);
    payload.put("subscribed", true);

    MemoryManager::getInstance()->print(payload);
    m_memoryStatus.post(payload.stringify().c_str());
}

void LunaServiceProvider::postManagerEventKilling(const string& appId,
                                                  const string& instanceId)
{
    JValue subscriptionResponse = pbnjson::Object();
    subscriptionResponse.put("id", appId);
    subscriptionResponse.put("instanceId", instanceId);
    subscriptionResponse.put("type", "killing");
    subscriptionResponse.put("returnValue", true);
    subscriptionResponse.put("subscribed", true);

    m_managerEventKilling.post(subscriptionResponse.stringify().c_str());
}

#ifdef SUPPORT_LEGACY_API
LS::Handle* LunaConnector::getOldHandle()
{
    return m_oldHandle;
}

bool LunaConnector::oldConnect(const string& oldServiceName,
                            GMainLoop* loop)
{
    try {
        m_oldHandle = new LS::Handle(oldServiceName.c_str());
        m_oldHandle->attachToLoop(loop);
    } catch(const LS::Error& e) {
        Logger::error("Fail to register to luna-bus (legacy)", getClassName());
        return false;
    }

    return true;
}
#endif

LS::Handle* LunaConnector::getHandle()
{
    return m_handle;
}

bool LunaConnector::connect(const string& serviceName,
                            GMainLoop* loop)
{
    try {
        m_handle = new LS::Handle(serviceName.c_str());
        m_handle->attachToLoop(loop);
    } catch(const LS::Error& e) {
        Logger::error(string("Fail to register to luna-bus: ") + e.what(), getClassName());
        return false;
    }

    return true;
}

bool LunaConnector::callSync(const string& uri, JValue& payload, const string& sessionId,
                             int timeoutMs, JValue& reply)
{
    if (!m_handle)
        return false;

    try {
        Call call;
#if defined(ENABLE_SESSION)
        call = m_handle->callOneReply(uri.c_str(), payload.stringify().c_str(),
                                      (const char *)nullptr,
                                      sessionId.empty() ? nullptr : sessionId.c_str());
#else
        (void)sessionId;
        call = m_handle->callOneReply(uri.c_str(), payload.stringify().c_str(),
                                      (const char *)nullptr);
#endif

        Message response = call.get(timeoutMs);
        if (!response) {
            Logger::error("Error: No response from " + uri + " in " + to_string(timeoutMs) + "ms",
                          getClassName());
            return false;
        }

        if (response.isHubError()) {
            Logger::error("Error: " + string(LunaUtil::orEmpty(response.getPayload())), getClassName());
            return false;
        }

        reply = LunaUtil::parsePayload(response);
    } catch (const LS::Error& e) {
        Logger::error("Error: call to " + uri + " failed: " + e.what(), getClassName());
        return false;
    }

    return true;
}

LunaConnector::~LunaConnector()
{
#ifdef SUPPORT_LEGACY_API
    if (m_oldHandle)
        delete m_oldHandle;
#endif
    if (m_handle)
        delete m_handle;
}

LunaServiceProvider::LunaServiceProvider()
{
    setClassName("LunaServiceProvider");

    LSError error;
    LSErrorInit(&error);

    LunaConnector* connector = LunaConnector::getInstance();

#ifdef SUPPORT_LEGACY_API
    LS::Handle* oldHandle = connector->getOldHandle();
    oldHandle->registerCategory("/", oldMethods, oldSignals, nullptr);
    oldHandle->setCategoryData("/", this);
#endif

    LS::Handle* handle = connector->getHandle();
    handle->registerCategory("/", methods, signals, nullptr);
    handle->setCategoryData("/", this);

    /*
     * TODO : MM v1.0 did not support legacy handle subscription, so we do not
     *        call setSeviceHandle for legacy API on v2.0 until it is required.
     */
    m_memoryStatus.setServiceHandle(handle);
    m_managerEventKilling.setServiceHandle(handle);
}

LunaServiceProvider::~LunaServiceProvider()
{

}

JValue LunaUtil::parsePayload(Message& message)
{
    const char *payload = message.getPayload();

    if (!payload)
        return JValue();

    return JDomParser::fromString(payload);
}

void LunaUtil::respond(Message& request, JValue& responsePayload)
{
    try {
        request.respond(responsePayload.stringify().c_str());
    } catch (const LS::Error& e) {
        Logger::error(string("Failed to respond: ") + e.what(), "LunaServiceProvider");
    }
}

void LunaLogger::logRequest(Message& request, JValue& requestPayload,
                               const string& name)
{
    Logger::normal("[Request] API(" + string(LunaUtil::orEmpty(request.getMethod())) +
                   ") Client(" + string(LunaUtil::orEmpty(request.getSenderServiceName()))+ ")\n" +
                   requestPayload.stringify("    ").c_str(), name);
}

void LunaLogger::logResponse(Message& request, JValue& responsePayload,
                                const string& name)
{
    Logger::normal("[Response] API(" + string(LunaUtil::orEmpty(request.getMethod())) +
                   ") Client(" + string(LunaUtil::orEmpty(request.getSenderServiceName()))+ ")\n" +
                   responsePayload.stringify("    ").c_str(), name);
}

void LunaLogger::logSubscription(const string& api, JValue& returnPayload,
                                    const string& name)
{
    Logger::normal("[Subscription] API(" + api + ")\n" +
                   returnPayload.stringify("    ").c_str(), name);
}

LunaLogger::~LunaLogger()
{

}
