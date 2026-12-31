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

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "FakeLuna.h"
#include "TestSupport.h"
#include "base/Runtime.h"
#include "sam/SAM.h"
#include "session/Session.h"

using std::string;
using std::vector;
using TestSupport::appOrder;
using TestSupport::json;

namespace {

class SamTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        TestSupport::service();
        FakeLuna::reset();
        m_session = new Session("guest", "account", "5001");
        m_sam = m_session->m_sam;
        m_runtime = m_session->m_runtime;
    }

    void TearDown() override
    {
        delete m_session;
        FakeLuna::reset();
    }

    void event(const string& appId, const string& instanceId, const string& name)
    {
        m_sam->handleAppLifeEvent(json("{\"appId\":\"" + appId + "\",\"instanceId\":\"" + instanceId
                                       + "\",\"event\":\"" + name + "\"}"));
    }

    static string running(const string& appId, const string& instanceId,
                          const string& pid, const string& webPid = "")
    {
        return "{\"id\":\"" + appId + "\",\"instanceId\":\"" + instanceId + "\",\"processid\":\"" + pid
               + "\",\"webprocessid\":\"" + webPid + "\",\"appType\":\"web\"}";
    }

    size_t waiting() const { return m_sam->getAppsWaitToRun().size(); }

    Session* m_session;
    SAM* m_sam;
    Runtime* m_runtime;
};

/* What a subscription can be handed that is not the payload it expects */
const char* const hostile[] = {
    "[]", "{}", "null", "true", "7", "\"text\"", "[[]]", "[1,2,3]",
    "{\"running\":null}", "{\"running\":\"all\"}", "{\"running\":{}}", "{\"running\":7}",
    "{\"running\":[1,\"a\",null,[],{}]}",
    "{\"running\":[{\"id\":7,\"instanceId\":[],\"processid\":12,\"webprocessid\":{}}]}",
    "{\"appId\":7,\"instanceId\":null,\"event\":[]}",
    "{\"appId\":\"\",\"event\":\"launch\"}",
    "{\"sessions\":\"none\"}", "{\"connected\":\"yes\"}",
    "not json at all", ""
};

}

TEST_F(SamTest, AnAppWaitsUntilItHasAPid)
{
    event("app", "i1", "launch");
    EXPECT_EQ(1u, waiting());
    EXPECT_EQ(0, m_runtime->countApp());

    event("app", "i1", "foreground");
    ASSERT_EQ(1u, waiting());
    EXPECT_EQ("foreground", m_sam->getAppsWaitToRun().front().getStatus());

    /* SAM reports -1 for an app that has no process yet */
    m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", "-1") + "]}"));
    EXPECT_EQ(1u, waiting());

    m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", "4242") + "]}"));
    EXPECT_EQ(0u, waiting());
    ASSERT_EQ(1, m_runtime->countApp());

    pbnjson::JValue apps = pbnjson::Array();
    m_runtime->printApp(apps);
    EXPECT_EQ(4242, apps[0]["pid"].asNumber<int>());
    EXPECT_EQ("foreground", apps[0]["status"].asString());
    EXPECT_EQ("web", apps[0]["type"].asString());

    /* From here on its events go to the runtime */
    event("app", "i1", "background");
    EXPECT_EQ(0u, waiting());
    event("app", "i1", "stop");
    EXPECT_EQ(0, m_runtime->countApp());
}

TEST_F(SamTest, TheWebProcessIdWinsOverTheProcessId)
{
    event("app", "i1", "launch");
    m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", "-1", "777") + "]}"));

    pbnjson::JValue apps = pbnjson::Array();
    m_runtime->printApp(apps);
    ASSERT_EQ(1, apps.arraySize());
    EXPECT_EQ(777, apps[0]["pid"].asNumber<int>());
}

/* std::stoi() on any of these ended the service */
TEST_F(SamTest, APidThatIsNotANumberLeavesTheAppWaiting)
{
    const char *bad[] = { "", "abc", "12abc", "99999999999999999999", "-5", " " };

    event("app", "i1", "launch");
    for (const char *pid : bad) {
        EXPECT_NO_THROW(m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", pid) + "]}")))
            << "'" << pid << "'";
        EXPECT_EQ(1u, waiting()) << "'" << pid << "'";
        EXPECT_EQ(0, m_runtime->countApp()) << "'" << pid << "'";
    }

    EXPECT_NO_THROW(m_sam->handleInitialRunning(json("{\"running\":[" + running("app", "i1", "abc") + ","
                                                     + running("other", "i2", "") + "]}")));
    EXPECT_EQ(2u, waiting());
}

/* An app that stopped without ever running stayed in the list for good */
TEST_F(SamTest, AnAppThatStopsBeforeItRanIsForgotten)
{
    event("app", "i1", "launch");
    event("app", "i1", "stop");
    EXPECT_EQ(0u, waiting());

    /* Nor is a stop for an app nobody heard of the start of an entry */
    event("ghost", "i9", "stop");
    EXPECT_EQ(0u, waiting());

    for (int i = 0; i < 100; ++i) {
        event("app", "i" + std::to_string(i), "splash");
        event("app", "i" + std::to_string(i), "stop");
    }
    EXPECT_EQ(0u, waiting());
}

TEST_F(SamTest, AnEventWithoutAnAppIdIsIgnored)
{
    m_sam->handleAppLifeEvent(json("{\"instanceId\":\"i1\",\"event\":\"launch\"}"));
    m_sam->handleAppLifeEvent(json("{\"appId\":\"\",\"instanceId\":\"i1\",\"event\":\"launch\"}"));

    EXPECT_EQ(0u, waiting());
}

TEST_F(SamTest, RunningOnlyMovesAppsItKnows)
{
    event("app", "i1", "launch");

    m_sam->handleRunning(json("{\"running\":[" + running("stranger", "i7", "100") + ","
                              + running("app", "other-instance", "101") + "]}"));

    EXPECT_EQ(1u, waiting());
    EXPECT_EQ(0, m_runtime->countApp());
}

TEST_F(SamTest, TheFirstRunningListReplacesWhatWasWaiting)
{
    event("stale", "i0", "launch");

    m_sam->handleInitialRunning(json("{\"running\":[" + running("a", "i1", "100") + ","
                                     + running("b", "i2", "-1", "200") + "]}"));
    ASSERT_EQ(2u, waiting());
    EXPECT_EQ("a", m_sam->getAppsWaitToRun().front().getAppId());

    /* SAM coming back a second time does not list them twice */
    m_sam->handleInitialRunning(json("{\"running\":[" + running("a", "i1", "100") + "]}"));
    EXPECT_EQ(1u, waiting());

    /* A reply without a list changes nothing */
    m_sam->handleInitialRunning(json("{\"returnValue\":false}"));
    EXPECT_EQ(1u, waiting());
}

/* Apps found at start-up had no status, so the foreground one could be closed as a background app */
TEST_F(SamTest, TheForegroundAppIsMarkedBeforeItEntersTheRuntime)
{
    m_sam->handleInitialRunning(json("{\"running\":[" + running("fg", "i1", "4200300") + ","
                                     + running("bg", "i2", "4200301") + "]}"));
    event("launching", "i3", "launch");

    m_sam->handleForegroundAppInfo(json("{\"appId\":\"fg\",\"returnValue\":true}"));

    for (const Application& app : m_sam->getAppsWaitToRun()) {
        if (app.getAppId() == "fg")
            EXPECT_EQ("foreground", app.getStatus());
        else if (app.getAppId() == "bg")
            EXPECT_EQ("background", app.getStatus());
        else
            EXPECT_EQ("launch", app.getStatus());
    }

    m_sam->handleRunning(json("{\"running\":[" + running("fg", "i1", "4200300") + ","
                              + running("bg", "i2", "4200301") + "]}"));
    EXPECT_EQ((vector<string>{"bg", "fg"}), appOrder(m_runtime));
    EXPECT_EQ("fg", m_runtime->findFirstForegroundAppId());

    /* The foreground app is not the one to go, and it is not the next one either */
    FakeLuna::reset();
    EXPECT_TRUE(m_runtime->reclaimMemory());
    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("bg", FakeLuna::killed[0].first);
    EXPECT_FALSE(m_runtime->reclaimMemory());
    EXPECT_EQ(1u, FakeLuna::killed.size());
}

/* The renderer of a web app that is still starting is reported as 0 */
TEST_F(SamTest, AnAppWaitsWhileItsRendererStarts)
{
    event("app", "i1", "launch");

    m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", "100", "0") + "]}"));
    EXPECT_EQ(0, m_runtime->countApp());
    EXPECT_EQ(1u, waiting());

    m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", "0") + "]}"));
    EXPECT_EQ(0, m_runtime->countApp());

    m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", "100", "4200100") + "]}"));
    EXPECT_EQ(1, m_runtime->countApp());
    EXPECT_EQ(0u, waiting());

    /* And when it gets another one later on */
    m_sam->handleRunning(json("{\"running\":[" + running("app", "i1", "100", "4200101") + "]}"));
    pbnjson::JValue apps = pbnjson::Array();
    m_runtime->printApp(apps);
    ASSERT_EQ(1, apps.arraySize());
    EXPECT_EQ(4200101, apps[0]["pid"].asNumber<int>());
}

/*
 * The launcher and the system UI never come to the foreground, and the apps
 * LunaAppManager keeps running are started again when they end: none of them
 * is listed, so none of them is closed.
 */
TEST_F(SamTest, TheSystemUiAndKeepAliveAppsAreNotListed)
{
    TestSupport::KeepAliveFile conf("[KeepAlive]\nApplications=org.webosports.app.phone;keep.me\n");

    event("launcher", "i1", "launch");
    event("org.webosports.app.phone", "i2", "background");
    event("keep.me", "i3", "background");
    event("card", "i4", "background");

    const string systemUi = "{\"id\":\"launcher\",\"instanceId\":\"i1\",\"processid\":\"4200200\","
                            "\"webprocessid\":\"\",\"appType\":\"qml\",\"defaultWindowType\":\"system_ui\"}";
    const string card = "{\"id\":\"card\",\"instanceId\":\"i4\",\"processid\":\"4200203\","
                        "\"webprocessid\":\"\",\"appType\":\"web\",\"defaultWindowType\":\"card\"}";

    m_sam->handleRunning(json("{\"running\":[" + systemUi + ","
                              + running("org.webosports.app.phone", "i2", "4200201") + ","
                              + running("keep.me", "i3", "4200202") + "," + card + "]}"));

    EXPECT_EQ((vector<string>{"card"}), appOrder(m_runtime));

    FakeLuna::reset();
    EXPECT_TRUE(m_runtime->reclaimMemory());
    EXPECT_FALSE(m_runtime->reclaimMemory());
    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("card", FakeLuna::killed[0].first);

    /* They wait until they stop, and are forgotten then */
    EXPECT_EQ(3u, waiting());
    event("launcher", "i1", "stop");
    event("org.webosports.app.phone", "i2", "stop");
    event("keep.me", "i3", "stop");
    EXPECT_EQ(0u, waiting());
}

TEST_F(SamTest, HostilePayloadsAreSurvived)
{
    event("app", "i1", "launch");

    for (const char *text : hostile) {
        pbnjson::JValue payload = json(text);

        EXPECT_NO_THROW(m_sam->handleAppLifeEvent(payload)) << text;
        EXPECT_NO_THROW(m_sam->handleRunning(payload)) << text;
        EXPECT_NO_THROW(m_sam->handleInitialRunning(payload)) << text;
        EXPECT_NO_THROW(m_sam->handleForegroundAppInfo(payload)) << text;
        EXPECT_NO_THROW(m_sam->handleStatusChange(payload)) << text;
    }

    EXPECT_EQ(0, m_runtime->countApp());
}

TEST_F(SamTest, ConnectingAsksSamForItsStateAndSubscribes)
{
    /* The server status watch, made by the constructor, without a session id */
    ASSERT_EQ(1u, FakeLuna::subscriptions.size());
    EXPECT_EQ("luna://com.webos.service.bus/signal/registerServerStatus", FakeLuna::subscriptions[0].uri);
    EXPECT_EQ("", FakeLuna::subscriptions[0].sessionId);
    pbnjson::JValue watch = json(FakeLuna::subscriptions[0].payload);
    EXPECT_EQ("com.webos.service.applicationmanager", watch["serviceName"].asString());
    EXPECT_EQ("guest", watch["sessionId"].asString());
    EXPECT_EQ("com.webos.service.applicationmanager", m_sam->getSubscribeServiceName());

    FakeLuna::onSyncCall = [](const FakeLuna::SyncCall& call, pbnjson::JValue& reply) {
        if (call.uri == "luna://com.webos.service.applicationmanager/running")
            reply = json("{\"returnValue\":true,\"running\":[" + running("fg", "i1", "4200300") + "]}");
        else if (call.uri == "luna://com.webos.service.applicationmanager/getForegroundAppInfo")
            reply = json("{\"returnValue\":true,\"appId\":\"fg\"}");
        else
            return false;
        return true;
    };

    m_sam->handleStatusChange(json("{\"connected\":true}"));

    ASSERT_EQ(3u, FakeLuna::subscriptions.size());
    EXPECT_EQ("luna://com.webos.service.applicationmanager/running", FakeLuna::subscriptions[1].uri);
    EXPECT_EQ("luna://com.webos.service.applicationmanager/getAppLifeEvents", FakeLuna::subscriptions[2].uri);
    EXPECT_EQ("guest", FakeLuna::subscriptions[2].sessionId);
    EXPECT_EQ(2u, FakeLuna::syncCalls.size());

    ASSERT_EQ(1u, waiting());
    EXPECT_EQ("foreground", m_sam->getAppsWaitToRun().front().getStatus());

    m_sam->handleStatusChange(json("{\"connected\":false}"));
    EXPECT_EQ(3u, FakeLuna::subscriptions.size());
}

/* SAM that does not answer: nothing is known, and nothing breaks */
TEST_F(SamTest, ConnectingToASilentSamLeavesTheListsEmpty)
{
    FakeLuna::onSyncCall = [](const FakeLuna::SyncCall&, pbnjson::JValue&) { return false; };

    EXPECT_NO_THROW(m_sam->handleStatusChange(json("{\"connected\":true}")));

    EXPECT_EQ(0u, waiting());
    EXPECT_EQ(0, m_runtime->countApp());
}

/*
 * Each time SAM came back two more of the ten slots were taken and none was
 * given back, so after its fifth restart nothing was subscribed any more.
 */
TEST_F(SamTest, SamMayRestartAsOftenAsItLikes)
{
    for (int restart = 0; restart < 25; ++restart) {
        m_sam->handleStatusChange(json("{\"connected\":false}"));
        m_sam->handleStatusChange(json("{\"connected\":true}"));

        EXPECT_EQ(3, m_sam->getSubscriptionCount()) << "restart " << restart;
    }

    /* The watch, and both subscriptions again for every restart */
    EXPECT_EQ(1u + 25u * 2u, FakeLuna::subscriptions.size());
}

TEST_F(SamTest, SubscribingStopsAtTheLastSlot)
{
    EXPECT_EQ(1, m_sam->getSubscriptionCount());

    /* A copy: the comparisons below take a reference, and the constant has no definition to refer to */
    const int slots = LunaSubscriber::PORTMAX;

    for (int i = 1; i < slots; ++i)
        EXPECT_TRUE(m_sam->startSubscribe("luna://x/y", nullptr, nullptr, "")) << i;

    EXPECT_EQ(slots, m_sam->getSubscriptionCount());
    EXPECT_FALSE(m_sam->startSubscribe("luna://x/y", nullptr, nullptr, ""));
    EXPECT_EQ(slots, m_sam->getSubscriptionCount());
}

TEST_F(SamTest, AFailedSubscriptionTakesNoSlot)
{
    FakeLuna::failSubscribe = true;

    EXPECT_FALSE(m_sam->startSubscribe("luna://x/y", nullptr, nullptr, ""));
    EXPECT_EQ(1, m_sam->getSubscriptionCount());

    /* Nor does a bus that is not there keep a subscriber from being made */
    Session offline("offline", "account", "5002");
    EXPECT_EQ(1, offline.m_sam->getSubscriptionCount());
}
