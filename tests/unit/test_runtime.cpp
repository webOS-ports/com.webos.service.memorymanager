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

#include <list>
#include <string>
#include <vector>

#include <unistd.h>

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

/* A session of its own for each test; its changes are announced through the one service */
class RuntimeTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        TestSupport::service();
        FakeLuna::reset();
        m_session = new Session("guest", "account", "5001");
        m_runtime = m_session->m_runtime;
    }

    void TearDown() override
    {
        delete m_session;
        FakeLuna::reset();
    }

    void add(const string& appId, const string& status)
    {
        Application app("i-" + appId, appId, "web", status, 1000);
        m_runtime->addApp(app);
    }

    Session* m_session;
    Runtime* m_runtime;
};

}

TEST_F(RuntimeTest, KeepsBackgroundAppsInFrontOfTheForegroundOne)
{
    add("first", "background");
    EXPECT_EQ((vector<string>{"first"}), appOrder(m_runtime));

    add("fg", "foreground");
    add("second", "background");
    add("third", "launch");

    /* Front is closed first; the foreground app is last */
    EXPECT_EQ((vector<string>{"first", "second", "third", "fg"}), appOrder(m_runtime));
    EXPECT_EQ(4, m_runtime->countApp());
    EXPECT_EQ("fg", m_runtime->findFirstForegroundAppId());

    /* Each addition is announced to the getMemoryStatus subscribers */
    EXPECT_EQ(4, FakeLuna::memoryStatusPosts);
}

TEST_F(RuntimeTest, ASingleForegroundAppGetsTheNextOneInFront)
{
    add("fg", "foreground");
    add("bg", "background");

    EXPECT_EQ((vector<string>{"bg", "fg"}), appOrder(m_runtime));
}

TEST_F(RuntimeTest, AnUnknownAppIsNotUpdated)
{
    add("a", "background");

    EXPECT_FALSE(m_runtime->updateApp("b", "i-b", "foreground"));
    EXPECT_FALSE(m_runtime->updateApp("a", "another-instance", "foreground"));
    EXPECT_EQ((vector<string>{"a"}), appOrder(m_runtime));
}

TEST_F(RuntimeTest, ForegroundMovesAnAppToTheBack)
{
    add("a", "background");
    add("b", "background");
    add("c", "foreground");

    EXPECT_TRUE(m_runtime->updateApp("a", "i-a", "foreground"));

    EXPECT_EQ((vector<string>{"b", "c", "a"}), appOrder(m_runtime));
    EXPECT_EQ("a", m_runtime->findFirstForegroundAppId());
}

TEST_F(RuntimeTest, BackgroundMovesAnAppInFrontOfTheForegroundOne)
{
    add("a", "background");
    add("b", "background");
    add("fg", "foreground");

    EXPECT_TRUE(m_runtime->updateApp("a", "i-a", "pause"));
    EXPECT_EQ((vector<string>{"b", "a", "fg"}), appOrder(m_runtime));

    /* The foreground app going to the background stays where it is: it was used last */
    EXPECT_TRUE(m_runtime->updateApp("fg", "i-fg", "background"));
    EXPECT_EQ((vector<string>{"b", "a", "fg"}), appOrder(m_runtime));
    EXPECT_EQ("", m_runtime->findFirstForegroundAppId());
}

/* With nothing in the foreground this decremented the list's begin() */
TEST_F(RuntimeTest, BackgroundWithNoForegroundAppMovesAnAppToTheBack)
{
    add("a", "background");
    add("b", "background");
    add("c", "background");

    EXPECT_TRUE(m_runtime->updateApp("a", "i-a", "background"));
    EXPECT_EQ((vector<string>{"b", "c", "a"}), appOrder(m_runtime));

    EXPECT_TRUE(m_runtime->updateApp("a", "i-a", "background"));
    EXPECT_EQ((vector<string>{"b", "c", "a"}), appOrder(m_runtime));
}

/* The app was erased and then asked for its ids */
TEST_F(RuntimeTest, StopRemovesAnApp)
{
    add("a", "background");
    add("b", "foreground");
    FakeLuna::reset();

    EXPECT_TRUE(m_runtime->updateApp("a", "i-a", "stop"));
    EXPECT_EQ((vector<string>{"b"}), appOrder(m_runtime));
    EXPECT_EQ(1, FakeLuna::memoryStatusPosts);
    EXPECT_TRUE(FakeLuna::killed.empty());

    EXPECT_TRUE(m_runtime->updateApp("b", "i-b", "stop"));
    EXPECT_EQ(0, m_runtime->countApp());
    EXPECT_FALSE(m_runtime->updateApp("b", "i-b", "stop"));
}

TEST_F(RuntimeTest, ReclaimClosesTheFrontApp)
{
    EXPECT_FALSE(m_runtime->reclaimMemory(true));

    add("old", "background");
    add("fg", "foreground");
    FakeLuna::reset();

    EXPECT_TRUE(m_runtime->reclaimMemory(false));

    ASSERT_EQ(1u, FakeLuna::syncCalls.size());
    EXPECT_EQ("luna://com.webos.service.applicationmanager/close", FakeLuna::syncCalls[0].uri);
    EXPECT_EQ("guest", FakeLuna::syncCalls[0].sessionId);
    pbnjson::JValue sent = json(FakeLuna::syncCalls[0].payload);
    EXPECT_EQ("old", sent["id"].asString());
    EXPECT_EQ("i-old", sent["instanceId"].asString());

    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("old", FakeLuna::killed[0].first);
    EXPECT_EQ("i-old", FakeLuna::killed[0].second);

    /* It stays listed until SAM reports that it stopped */
    EXPECT_EQ(2, m_runtime->countApp());
}

TEST_F(RuntimeTest, ReclaimSparesTheForegroundAppUnlessCritical)
{
    add("fg", "foreground");
    FakeLuna::reset();

    EXPECT_FALSE(m_runtime->reclaimMemory(false));
    EXPECT_TRUE(FakeLuna::syncCalls.empty());

    EXPECT_TRUE(m_runtime->reclaimMemory(true));
    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("fg", FakeLuna::killed[0].first);
}

TEST_F(RuntimeTest, ReclaimReportsWhatSamRefused)
{
    add("old", "background");
    FakeLuna::reset();

    FakeLuna::onSyncCall = [](const FakeLuna::SyncCall&, pbnjson::JValue& reply) {
        reply = json("{\"returnValue\":false,\"errorText\":\"no\"}");
        return true;
    };
    EXPECT_FALSE(m_runtime->reclaimMemory(true));

    /* No reply at all */
    FakeLuna::onSyncCall = [](const FakeLuna::SyncCall&, pbnjson::JValue&) { return false; };
    EXPECT_FALSE(m_runtime->reclaimMemory(true));

    /* A reply that is not what SAM sends */
    FakeLuna::onSyncCall = [](const FakeLuna::SyncCall&, pbnjson::JValue& reply) {
        reply = json("[]");
        return true;
    };
    EXPECT_FALSE(m_runtime->reclaimMemory(true));

    /* A reply that is not JSON */
    FakeLuna::onSyncCall = [](const FakeLuna::SyncCall&, pbnjson::JValue& reply) {
        reply = json("not json");
        return true;
    };
    EXPECT_NO_THROW(EXPECT_FALSE(m_runtime->reclaimMemory(true)));

    EXPECT_TRUE(FakeLuna::killed.empty());
}

/* SAM's stop event for the app arrives while close() waits for SAM's reply */
TEST_F(RuntimeTest, ReclaimSurvivesTheAppStoppingMeanwhile)
{
    add("old", "background");
    FakeLuna::reset();

    Runtime* runtime = m_runtime;
    FakeLuna::onSyncCall = [runtime](const FakeLuna::SyncCall&, pbnjson::JValue& reply) {
        runtime->updateApp("old", "i-old", "stop");
        reply = json("{\"returnValue\":true}");
        return true;
    };

    EXPECT_TRUE(m_runtime->reclaimMemory(true));
    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("old", FakeLuna::killed[0].first);
    EXPECT_EQ("i-old", FakeLuna::killed[0].second);
    EXPECT_EQ(0, m_runtime->countApp());
}

TEST_F(RuntimeTest, DefaultStatusMarksTheForegroundApp)
{
    add("a", "");
    add("b", "");

    m_runtime->setAppDefaultStatus("b");
    EXPECT_EQ("b", m_runtime->findFirstForegroundAppId());

    m_runtime->setAppDefaultStatus("none-of-them");
    EXPECT_EQ("", m_runtime->findFirstForegroundAppId());
}

TEST_F(RuntimeTest, PrintsItsApps)
{
    add("a", "background");

    pbnjson::JValue apps = pbnjson::Array();
    m_runtime->printApp(apps);

    ASSERT_EQ(1, apps.arraySize());
    EXPECT_EQ("a", apps[0]["appId"].asString());
    EXPECT_EQ("i-a", apps[0]["instanceId"].asString());
    EXPECT_EQ("background", apps[0]["status"].asString());
    EXPECT_EQ("web", apps[0]["type"].asString());
    EXPECT_EQ(1000, apps[0]["pid"].asNumber<int>());
    EXPECT_EQ("0", apps[0]["pss"].asString());

    EXPECT_NO_THROW(m_runtime->printApp());
}

TEST_F(RuntimeTest, AnAppEqualsItselfByIds)
{
    Application a("i", "app", "web", "background", 1);
    Application same("i", "app", "native", "foreground", 2);
    Application otherInstance("j", "app", "web", "background", 1);
    Application otherApp("i", "other", "web", "background", 1);

    EXPECT_TRUE(a == same);
    EXPECT_FALSE(a == otherInstance);
    EXPECT_FALSE(a == otherApp);
}

TEST_F(RuntimeTest, ServicesComeFromTheSessionsCgroup)
{
    /* The cgroup of a session that does not exist: nothing found, nothing thrown */
    EXPECT_NO_THROW(m_runtime->createService(m_session));
    EXPECT_EQ(0, m_runtime->countService());

    /* One process that is there and one that cannot be */
    m_runtime->addService(new Service("self.service", std::list<int>{ static_cast<int>(getpid()) }));
    m_runtime->addService(new Service("gone.service", std::list<int>{ 0x7ffffff0 }));
    EXPECT_EQ(2, m_runtime->countService());

    pbnjson::JValue services = pbnjson::Array();
    m_runtime->printService(services);
    ASSERT_EQ(2, services.arraySize());
    EXPECT_EQ("self.service", services[0]["serviceId"].asString());
    EXPECT_EQ(std::to_string(getpid()), services[0]["pid"].asString());
    EXPECT_NO_THROW(m_runtime->printService());

    /* A service all of whose processes are gone is dropped */
    add("a", "background");
    Application self("i-self", "self", "native", "background", static_cast<int>(getpid()));
    m_runtime->addApp(self);
    m_runtime->updateMemStat();
    EXPECT_LE(m_runtime->countService(), 1);

    /* Where the kernel has smaps_rollup the test's own process has a PSS; "a" has no process */
    pbnjson::JValue apps = pbnjson::Array();
    m_runtime->printApp(apps);
    ASSERT_EQ(2, apps.arraySize());
    EXPECT_EQ("0", apps[0]["pss"].asString());
    if (m_runtime->countService() == 1) {
        EXPECT_NE("0", apps[1]["pss"].asString());
    }

    m_runtime->addReservedPid(getpid());
    m_runtime->updateService("self.service", getpid());
    m_runtime->updateService("unknown.service", 1);
    m_runtime->clearReservedPid();

    /* createService() replaces the list, and frees what was in it */
    m_runtime->createService(m_session);
    EXPECT_EQ(0, m_runtime->countService());
}
