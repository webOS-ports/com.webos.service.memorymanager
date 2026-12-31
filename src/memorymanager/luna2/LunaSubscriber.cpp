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

#include "luna2/LunaConnector.h"

#include "util/Logger.h"
#include "util/JValueUtil.h"

string LunaSubscriber::getSubscribeServiceName()
{
    return m_subscribeServiceName;
}

bool LunaSubscriber::startSubscribe(const string& uri, LSFilterFunc callback,
                                    void *ctxt, const string& sessionId)
{
    if (m_portIndex >= PORTMAX) {
        Logger::error("Too many methods are subscribed. MAX=" + to_string(PORTMAX), "LunaSubscriber");
        return false;
    }

    JValue req = pbnjson::Object();
    req.put("subscribe", true);

    if (!callMultiReply(uri, req, callback, ctxt, sessionId, m_subscribePorts[m_portIndex]))
        return false;

    m_portIndex++;

    return true;
}

/*
 * A service that comes back is subscribed to again by onConnected(). Without
 * this each of its restarts used up more of the PORTMAX slots, and from the
 * fifth restart of SAM on nothing was subscribed any more.
 */
void LunaSubscriber::resetSubscriptions()
{
    for (int i = 1; i < PORTMAX; ++i) {
        m_subscribePorts[i].cancel();
    }
    m_portIndex = 1;
}

LunaSubscriber::LunaSubscriber(const string& serviceName,
                               const string& sessionId)
    : m_portIndex(0),
      m_subscribeServiceName(serviceName)
{
    JValue req = pbnjson::Object();
    const string uri = "luna://com.webos.service.bus/signal/registerServerStatus";

    req.put("serviceName", serviceName);
    req.put("subscribe", true);

    if (!sessionId.empty())
        req.put("sessionId", sessionId);

    /* The watch itself is not a call into the session: no session id for it */
    callMultiReply(uri, req, onStatusChange, this, "", m_subscribePorts[0]);

    /* Slot 0 is this watch, also when it could not be set up */
    m_portIndex = 1;
}

bool LunaSubscriber::onStatusChange(LSHandle* /*sh*/, LSMessage* msg, void* ctxt)
{
    LunaSubscriber *p = static_cast<LunaSubscriber*>(ctxt);

    Message response(msg);
    JValue payload = LunaUtil::parsePayload(response);

    p->handleStatusChange(payload);
    return true;
}

void LunaSubscriber::handleStatusChange(const JValue& payload)
{
    bool connected = true;

    if (!JValueUtil::getValue(payload, "connected", connected))
        return;

    if (connected) {
        resetSubscriptions();
        onConnected();
    } else {
        onDisconnected();
    }
}

LunaSubscriber::~LunaSubscriber()
{
    int i = 0;
    for (; i < PORTMAX; ++i) {
        m_subscribePorts[i].cancel();
    }
}
