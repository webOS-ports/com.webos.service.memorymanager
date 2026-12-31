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

#ifndef LUNA_LUNACONNECTOR_H_
#define LUNA_LUNACONNECTOR_H_

#include "interface/IClassName.h"
#include "interface/ISingleton.h"

#include <luna-service2/lunaservice.hpp>
#include <pbnjson.hpp>

#include <string>
#include <vector>

using namespace std;

using namespace LS;
using namespace pbnjson;

class LunaSubscriber {
public:
    explicit LunaSubscriber() : m_portIndex(0) {}
    virtual ~LunaSubscriber();

    LunaSubscriber(const string& serviceName, const string& sessionId);

    bool startSubscribe(const string& uri, LSFilterFunc callback,
                        void *ctxt, const string& sessionId);
    string getSubscribeServiceName();

    virtual void onDisconnected() = 0;
    virtual void onConnected() = 0;

    /* What the registerServerStatus subscription does with each status it is sent. */
    void handleStatusChange(const JValue& payload);

private:
    static bool onStatusChange(LSHandle* sh, LSMessage* msg, void* ctxt);

    /* Drop the subscriptions startSubscribe() made, keeping the server status one. */
    void resetSubscriptions();

    static bool callMultiReply(const string& uri, JValue& payload, LSFilterFunc callback,
                               void *ctxt, const string& sessionId, Call& port);

public:
    static const int PORTMAX = 10;
    /* Slots in use, the server status watch included */
    int getSubscriptionCount() const { return m_portIndex; }

private:
    Call m_subscribePorts[PORTMAX];
    int m_portIndex;
    string m_subscribeServiceName;
};

class LunaServiceProvider : public IClassName {
public:
    explicit LunaServiceProvider();
    virtual ~LunaServiceProvider();

    void raiseSignalLevelChanged(const string& prev, const string& cur);
    void postMemoryStatus();
    void postManagerEventKilling(const string& appId, const string& instanceId);

#ifdef SUPPORT_LEGACY_API
    void raiseSignalThresholdChanged(const string& prev, const string& cur);
#endif

private:
    static LSMethod methods[];
    static LSSignal signals[];
    static const vector<string> errorCode;
    static const string nameService;
    static const string nameSignal;

    static bool requireMemory(LSHandle* sh, LSMessage* msg, void* ctxt);
    static bool getMemoryStatus(LSHandle* sh, LSMessage* msg, void* ctxt);
    static bool getManagerEvent(LSHandle* sh, LSMessage* msg, void* ctxt);

#ifdef SUPPORT_LEGACY_API
    static LSMethod oldMethods[];
    static LSSignal oldSignals[];
    static const string nameOldService;
    static const string nameOldSignal;

    static bool getCloseAppId(LSHandle* sh, LSMessage* msg, void* ctxt);
    static bool getCurrentMemState(LSHandle* sh, LSMessage* msg, void* ctxt);
#endif

    LS::SubscriptionPoint m_memoryStatus;
    LS::SubscriptionPoint m_managerEventKilling;
};

class LunaConnector : public ISingleton<LunaConnector>,
                      public IClassName {
public:
    explicit LunaConnector() : m_handle(nullptr)
    {
#ifdef SUPPORT_LEGACY_API
        m_oldHandle = nullptr;
#endif
        setClassName("LunaConnector");
    }
    virtual ~LunaConnector();

#ifdef SUPPORT_LEGACY_API
    bool oldConnect( const string& serviceName, GMainLoop* loop);
    LS::Handle* getOldHandle();
#endif

    bool connect( const string& serviceName, GMainLoop* loop);
    LS::Handle* getHandle();

    /*
     * One request and its one reply, waited for on the main loop. False if
     * there is no reply in timeoutMs, the hub refused the call or it could not
     * be sent; otherwise reply is the parsed payload.
     */
    bool callSync(const string& uri, JValue& payload, const string& sessionId,
                  int timeoutMs, JValue& reply);

private:
#ifdef SUPPORT_LEGACY_API
    LS::Handle* m_oldHandle;
#endif
    LS::Handle* m_handle;
};

class LunaLogger {
public:
    explicit LunaLogger() = default;
    virtual ~LunaLogger();

    static void logRequest(Message& request, JValue& requestPayload,
                           const string& name);
    static void logResponse(Message& request, JValue& responsePayload,
                            const string& name);
    static void logSubscription(const string& api, JValue& returnPayload,
                                const string& name);
};

/* What every handler does with a message, in the form that cannot throw or meet a null. */
class LunaUtil {
public:
    /* The parsed payload; a message without one, or with broken JSON, gives an invalid JValue. */
    static JValue parsePayload(Message& message);

    /* Reply to a request. A reply that cannot be sent is logged, not thrown. */
    static void respond(Message& request, JValue& responsePayload);

    /* text, or "" for a null: an anonymous client has no service name. */
    static const char* orEmpty(const char* text) { return text ? text : ""; }
};

#endif /* LUNA_LUNACONNECTOR_H_ */
