// Copyright (c) 2026 Herman van Hazendonk <github.com@herrie.org>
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

#include "FakeLuna.h"

#include "luna2/LunaConnector.h"

namespace FakeLuna {

std::vector<Subscription> subscriptions;
std::vector<SyncCall> syncCalls;
std::vector<std::pair<std::string, std::string>> killed;
std::vector<std::pair<std::string, std::string>> levelChanges;
int memoryStatusPosts = 0;
bool failSubscribe = false;
std::function<bool(const SyncCall&, pbnjson::JValue&)> onSyncCall;

void reset()
{
    subscriptions.clear();
    syncCalls.clear();
    killed.clear();
    levelChanges.clear();
    memoryStatusPosts = 0;
    failSubscribe = false;
    onSyncCall = nullptr;
}

}

/* LunaSubscriber: only its way onto the bus; the rest is the real LunaSubscriber.cpp */
bool LunaSubscriber::callMultiReply(const string& uri, JValue& payload, LSFilterFunc /*callback*/,
                                    void* /*ctxt*/, const string& sessionId, Call& /*port*/)
{
    if (FakeLuna::failSubscribe)
        return false;

    FakeLuna::subscriptions.push_back({uri, payload.stringify(), sessionId});
    return true;
}

/* LunaConnector */
LS::Handle* LunaConnector::getHandle()
{
    return m_handle;
}

bool LunaConnector::connect(const string& /*serviceName*/, GMainLoop* /*loop*/)
{
    return true;
}

bool LunaConnector::callSync(const string& uri, JValue& payload, const string& sessionId,
                             int /*timeoutMs*/, JValue& reply)
{
    FakeLuna::SyncCall call{uri, payload.stringify(), sessionId};
    FakeLuna::syncCalls.push_back(call);

    if (FakeLuna::onSyncCall)
        return FakeLuna::onSyncCall(call, reply);

    reply = pbnjson::Object();
    reply.put("returnValue", true);
    return true;
}

LunaConnector::~LunaConnector()
{
}

/* LunaServiceProvider */
LunaServiceProvider::LunaServiceProvider()
{
    setClassName("LunaServiceProvider");
}

LunaServiceProvider::~LunaServiceProvider()
{
}

void LunaServiceProvider::raiseSignalLevelChanged(const string& prev, const string& cur)
{
    FakeLuna::levelChanges.push_back(std::make_pair(prev, cur));
}

void LunaServiceProvider::postMemoryStatus()
{
    FakeLuna::memoryStatusPosts++;
}

void LunaServiceProvider::postManagerEventKilling(const string& appId, const string& instanceId)
{
    FakeLuna::killed.push_back(std::make_pair(appId, instanceId));
}

/* LunaLogger and LunaUtil: reached from the bus callbacks only, which no test enters */
void LunaLogger::logRequest(Message&, JValue&, const string&)
{
}

void LunaLogger::logResponse(Message&, JValue&, const string&)
{
}

void LunaLogger::logSubscription(const string&, JValue&, const string&)
{
}

LunaLogger::~LunaLogger()
{
}

JValue LunaUtil::parsePayload(Message& message)
{
    const char *payload = message.getPayload();

    return payload ? JDomParser::fromString(payload) : JValue();
}

void LunaUtil::respond(Message&, JValue&)
{
}
