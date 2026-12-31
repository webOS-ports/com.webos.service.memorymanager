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

#include <chrono>
#include <cstdlib>
#include <string>

#include <glib.h>

#include "FakeLuna.h"
#include "MemoryManager.h"
#include "TestSupport.h"
#include "base/Runtime.h"
#include "memorymonitor/MemoryMonitor.h"
#include "sam/SAM.h"
#include "setting/SettingManager.h"

using std::string;
using TestSupport::json;

namespace {

const char* const NOTHING_LEFT = "Failed to reclaim required memory. No app is left that may be closed";
const char* const OUT_OF_TIME = "Failed to reclaim required memory in time";

class MemoryManagerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        m_mm = TestSupport::service();
        TestSupport::stopAllApps();
        levels(4096);
        /* Whatever the last test left the level at */
        m_mm->updateMemoryLevel(3000);
        FakeLuna::reset();
    }

    void TearDown() override
    {
        TestSupport::stopAllApps();
        m_meminfo.set(4096, 3000);
        m_mm->updateMemoryLevel(3000);
        FakeLuna::reset();
    }

    /* The levels of a device with totalMiB of memory: 350/380 and 200/230 from 2048 up */
    void levels(long totalMiB)
    {
        m_meminfo.set(totalMiB, 3000);
        SettingManager::loadSetting();
    }

    static long elapsedMs(std::chrono::steady_clock::time_point since)
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now() - since).count();
    }

    MemoryManager* m_mm;
    TestSupport::MemInfo m_meminfo;
};

}

TEST_F(MemoryManagerTest, HasItsNamesAndLoop)
{
    EXPECT_EQ("com.webos.service.memorymanager", m_mm->getServiceName());
    EXPECT_NE(nullptr, m_mm->getMainLoop());
    EXPECT_EQ("MemoryManager", m_mm->getClassName());
    EXPECT_EQ("normal", m_mm->getMemoryLevelName());
    EXPECT_NO_THROW(m_mm->print());
}

/* Without a system D-Bus the proxy was left uninitialised, and unreferenced at the end */
TEST_F(MemoryManagerTest, DoesWithoutTheSystemBus)
{
    if (getenv("MEMORYMANAGER_TESTS_BUS"))
        GTEST_SKIP() << "running with a bus";

    EXPECT_FALSE(m_mm->registerSignal());
}

TEST_F(MemoryManagerTest, LevelFollowsTheAvailableMemory)
{
    struct Step { long available; const char *level; bool changes; };
    const Step steps[] = {
        { 3000, "normal",   false },
        {  351, "normal",   false },
        {  350, "low",      true  },   /* at lowEnter the device is low */
        {  360, "low",      false },   /* above enter, below exit: stays */
        {  379, "low",      false },
        {  380, "normal",   true  },   /* at lowExit it is out */
        {  201, "low",      true  },
        {  200, "critical", true  },   /* at criticalEnter it is critical */
        {  229, "critical", false },
        {  230, "low",      true  },   /* at criticalExit it is out, to low */
        {    0, "critical", true  },
        { 5000, "normal",   true  },   /* straight from critical to normal */
        {  100, "critical", true  },   /* and from normal to critical */
    };

    string previous = "normal";
    for (const Step& step : steps) {
        FakeLuna::reset();

        EXPECT_EQ(step.changes, m_mm->updateMemoryLevel(step.available)) << step.available;
        EXPECT_EQ(step.level, m_mm->getMemoryLevelName()) << step.available;

        /* A change is announced once, to both kinds of listener; no change is not announced */
        if (step.changes) {
            ASSERT_EQ(1u, FakeLuna::levelChanges.size()) << step.available;
            EXPECT_EQ(previous, FakeLuna::levelChanges[0].first) << step.available;
            EXPECT_EQ(step.level, FakeLuna::levelChanges[0].second) << step.available;
            EXPECT_EQ(1, FakeLuna::memoryStatusPosts) << step.available;
        } else {
            EXPECT_TRUE(FakeLuna::levelChanges.empty()) << step.available;
            EXPECT_EQ(0, FakeLuna::memoryStatusPosts) << step.available;
        }
        previous = step.level;
    }
}

/* Sitting exactly at a level's value announced "normal to normal" every second */
TEST_F(MemoryManagerTest, SittingOnALevelIsAnnouncedOnce)
{
    for (int i = 0; i < 5; ++i)
        m_mm->updateMemoryLevel(350);
    EXPECT_EQ(1u, FakeLuna::levelChanges.size());

    for (int i = 0; i < 5; ++i)
        m_mm->updateMemoryLevel(200);
    EXPECT_EQ(2u, FakeLuna::levelChanges.size());
}

/* A very small device: scaling leaves low at 3/3 and critical at 1/2 */
TEST_F(MemoryManagerTest, EqualEnterAndExitValuesDoNotFlap)
{
    levels(20);
    ASSERT_EQ(SettingManager::getMemoryLevelLowEnter(), SettingManager::getMemoryLevelLowExit());

    for (int i = 0; i < 5; ++i)
        m_mm->updateMemoryLevel(SettingManager::getMemoryLevelLowEnter());

    EXPECT_EQ("low", m_mm->getMemoryLevelName());
    EXPECT_EQ(1u, FakeLuna::levelChanges.size());
}

TEST_F(MemoryManagerTest, TheLevelsOfASmallDeviceLeaveItNormalWithItsUiUp)
{
    /* 824 MiB with about 350 available: "low" for good before the levels were scaled */
    levels(824);

    EXPECT_FALSE(m_mm->updateMemoryLevel(350));
    EXPECT_EQ("normal", m_mm->getMemoryLevelName());
    EXPECT_TRUE(m_mm->updateMemoryLevel(140));
    EXPECT_EQ("low", m_mm->getMemoryLevelName());
}

/* Cards are the user's open work: "low" is announced, and closes none of them */
TEST_F(MemoryManagerTest, LowLeavesTheCardsOpen)
{
    TestSupport::startApp("bg", "i1", "background");
    TestSupport::startApp("fg", "i2", "foreground");
    FakeLuna::reset();

    MemoryLevelLow low;
    string errorText;
    low.action(errorText);

    EXPECT_TRUE(FakeLuna::syncCalls.empty());
    EXPECT_TRUE(FakeLuna::killed.empty());
    EXPECT_EQ("", errorText);
    EXPECT_EQ("low", low.toString());
    EXPECT_EQ("MemoryLevelLow", low.getClassName());
}

TEST_F(MemoryManagerTest, CriticalClosesBackgroundAppsAndNeverTheForegroundOne)
{
    TestSupport::startApp("bg", "i1", "background");
    TestSupport::startApp("fg", "i2", "foreground");
    FakeLuna::reset();

    MemoryLevelCritical critical;
    string errorText;
    critical.action(errorText);

    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("bg", FakeLuna::killed[0].first);
    EXPECT_EQ("", errorText);
    EXPECT_EQ("critical", critical.toString());

    /* SAM reports it stopped; what is left is the app the user looks at */
    TestSupport::hostSam()->handleAppLifeEvent(json("{\"appId\":\"bg\",\"instanceId\":\"i1\",\"event\":\"stop\"}"));
    FakeLuna::reset();
    critical.action(errorText);
    EXPECT_TRUE(FakeLuna::syncCalls.empty());
    EXPECT_EQ(NOTHING_LEFT, errorText);

    TestSupport::stopAllApps();
    errorText = "";
    critical.action(errorText);
    EXPECT_EQ(NOTHING_LEFT, errorText);

    string normalText;
    MemoryLevelNormal normal;
    normal.action(normalText);
    EXPECT_EQ("", normalText);
    EXPECT_EQ("normal", normal.toString());
}

/* The monitor's own timer: reads the memory, moves the level, acts on it */
TEST_F(MemoryManagerTest, TheMonitorTickMovesTheLevelAndReclaimsWhenCritical)
{
    TestSupport::startApp("bg", "i1", "background");
    TestSupport::startApp("fg", "i2", "foreground");
    FakeLuna::reset();
    m_meminfo.set(4096, 300);

    GMainContext* context = g_main_loop_get_context(m_mm->getMainLoop());
    auto start = std::chrono::steady_clock::now();
    while (FakeLuna::levelChanges.empty() && elapsedMs(start) < 10000)
        g_main_context_iteration(context, TRUE);

    ASSERT_EQ(1u, FakeLuna::levelChanges.size());
    EXPECT_EQ("normal", FakeLuna::levelChanges[0].first);
    EXPECT_EQ("low", FakeLuna::levelChanges[0].second);
    EXPECT_EQ("low", m_mm->getMemoryLevelName());
    EXPECT_TRUE(FakeLuna::killed.empty());

    m_meminfo.set(4096, 150);
    start = std::chrono::steady_clock::now();
    while (FakeLuna::killed.empty() && elapsedMs(start) < 10000)
        g_main_context_iteration(context, TRUE);

    EXPECT_EQ("critical", m_mm->getMemoryLevelName());
    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("bg", FakeLuna::killed[0].first);
}

TEST_F(MemoryManagerTest, OtherMonitorEventsAreIgnored)
{
    MonitorEvent other;

    m_meminfo.set(4096, 10);
    m_mm->handleMemoryMonitorEvent(other);
    other.initSource(nullptr);
    other.update();
    other.deinitSource();

    EXPECT_EQ("normal", m_mm->getMemoryLevelName());
    EXPECT_TRUE(FakeLuna::levelChanges.empty());
}

TEST_F(MemoryManagerTest, ReportsItsStatus)
{
    TestSupport::startApp("bg", "i1", "background");
    m_meminfo.set(4096, 1234);

    pbnjson::JValue status = pbnjson::Object();
    m_mm->print(status);

    EXPECT_EQ("normal", status["system"]["level"].asString());
    EXPECT_EQ(4096, status["system"]["total"].asNumber<int>());
    EXPECT_EQ(1234, status["system"]["available"].asNumber<int>());
    EXPECT_EQ(350, status["threshold"]["low"]["enter"].asNumber<int>());
    EXPECT_EQ(380, status["threshold"]["low"]["exit"].asNumber<int>());
    EXPECT_EQ(200, status["threshold"]["critical"]["enter"].asNumber<int>());
    EXPECT_EQ(230, status["threshold"]["critical"]["exit"].asNumber<int>());
    ASSERT_EQ(1, status["applications"].arraySize());
    EXPECT_EQ("bg", status["applications"][0]["appId"].asString());
}

/* A meminfo with text for a number made std::stoi() throw out of the status call */
TEST_F(MemoryManagerTest, ReportsItsStatusFromABrokenMemInfo)
{
    m_meminfo.write("MemTotal: lots kB\nMemAvailable:\n\nnonsense\n");

    pbnjson::JValue status = pbnjson::Object();
    EXPECT_NO_THROW(m_mm->print(status));

    EXPECT_EQ(0, status["system"]["total"].asNumber<int>());
    EXPECT_EQ(0, status["system"]["available"].asNumber<int>());
    EXPECT_EQ(0, status["applications"].arraySize());
}

TEST_F(MemoryManagerTest, RuntimeChangesReachTheSubscribers)
{
    m_mm->handleRuntimeChange("app", "i1", RuntimeChange::APP_CLOSE);
    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("app", FakeLuna::killed[0].first);
    EXPECT_EQ("i1", FakeLuna::killed[0].second);
    EXPECT_EQ(0, FakeLuna::memoryStatusPosts);

    m_mm->handleRuntimeChange("app", "i1", RuntimeChange::APP_ADD);
    m_mm->handleRuntimeChange("app", "i1", RuntimeChange::APP_UPDATE);
    m_mm->handleRuntimeChange("app", "i1", RuntimeChange::APP_REMOVE);
    EXPECT_EQ(3, FakeLuna::memoryStatusPosts);
    EXPECT_EQ(1u, FakeLuna::killed.size());
}

TEST_F(MemoryManagerTest, RequireMemoryIsGrantedWhenThereIsEnough)
{
    TestSupport::startApp("bg", "i1", "background");
    FakeLuna::reset();
    string errorText;

    /* More than criticalEnter (200) must be left after the request */
    m_meminfo.set(4096, 200 + 100 + 1);
    EXPECT_TRUE(m_mm->onRequireMemory(100, errorText));
    EXPECT_EQ("", errorText);
    EXPECT_TRUE(FakeLuna::syncCalls.empty());

    /* No amount asked for means the default of 120 */
    m_meminfo.set(4096, 200 + 120 + 1);
    EXPECT_TRUE(m_mm->onRequireMemory(0, errorText));
    EXPECT_TRUE(m_mm->onRequireMemory(-7, errorText));
    EXPECT_TRUE(FakeLuna::killed.empty());
}

/*
 * Nothing is left to close. The levels keep a reserve, so the app is let
 * through as long as there is room for it itself: refusing it frees nothing.
 */
TEST_F(MemoryManagerTest, RequireMemoryLetsTheAppStartWhenNothingIsLeftToClose)
{
    TestSupport::startApp("fg", "i1", "foreground");
    FakeLuna::reset();
    string errorText;

    m_meminfo.set(4096, 200 + 120);
    auto start = std::chrono::steady_clock::now();
    EXPECT_TRUE(m_mm->onRequireMemory(0, errorText));
    EXPECT_LT(elapsedMs(start), 1000);
    EXPECT_EQ("", errorText);

    m_meminfo.set(4096, 120);
    EXPECT_TRUE(m_mm->onRequireMemory(120, errorText));
    EXPECT_EQ("", errorText);

    /* No room for the app itself */
    m_meminfo.set(4096, 119);
    start = std::chrono::steady_clock::now();
    EXPECT_FALSE(m_mm->onRequireMemory(120, errorText));
    EXPECT_LT(elapsedMs(start), 1000);
    EXPECT_EQ(NOTHING_LEFT, errorText);

    EXPECT_TRUE(FakeLuna::syncCalls.empty());
}

/*
 * The memory an app gives back was never seen: the map that /proc/meminfo is
 * read into kept its first reading, so every app was closed, one after the
 * other, and the request still failed.
 */
TEST_F(MemoryManagerTest, RequireMemoryStopsClosingOnceThereIsEnough)
{
    TestSupport::startApp("first", "i1", "background");
    TestSupport::startApp("second", "i2", "background");
    TestSupport::startApp("fg", "i3", "foreground");
    FakeLuna::reset();
    m_meminfo.set(4096, 250);

    TestSupport::MemInfo* meminfo = &m_meminfo;
    FakeLuna::onSyncCall = [meminfo](const FakeLuna::SyncCall&, pbnjson::JValue& reply) {
        /* Closing the app frees its memory */
        meminfo->set(4096, 900);
        reply = json("{\"returnValue\":true}");
        return true;
    };

    string errorText = "left over";
    EXPECT_TRUE(m_mm->onRequireMemory(150, errorText));

    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("first", FakeLuna::killed[0].first);
    EXPECT_EQ("", errorText);
}

/* One app is not enough: the next one goes once the first is gone, and no more than needed */
TEST_F(MemoryManagerTest, RequireMemoryClosesTheNextAppWhenOneIsNotEnough)
{
    TestSupport::startApp("first", "i1", "background");
    TestSupport::startApp("second", "i2", "background");
    TestSupport::startApp("third", "i3", "background");
    FakeLuna::reset();
    m_meminfo.set(4096, 100);

    TestSupport::MemInfo* meminfo = &m_meminfo;
    FakeLuna::onSyncCall = [meminfo](const FakeLuna::SyncCall& call, pbnjson::JValue& reply) {
        const string id = json(call.payload)["id"].asString();
        meminfo->set(4096, id == "first" ? 200 : 900);
        reply = json("{\"returnValue\":true}");
        return true;
    };

    string errorText;
    EXPECT_TRUE(m_mm->onRequireMemory(150, errorText));

    ASSERT_EQ(2u, FakeLuna::killed.size());
    EXPECT_EQ("first", FakeLuna::killed[0].first);
    EXPECT_EQ("second", FakeLuna::killed[1].first);
    EXPECT_EQ("", errorText);
}

/* The last app that may go is closed and that is enough: success carries no error text */
TEST_F(MemoryManagerTest, RequireMemorySucceedsWithTheLastAppClosed)
{
    TestSupport::startApp("only", "i1", "background");
    FakeLuna::reset();
    m_meminfo.set(4096, 250);

    TestSupport::MemInfo* meminfo = &m_meminfo;
    FakeLuna::onSyncCall = [meminfo](const FakeLuna::SyncCall&, pbnjson::JValue& reply) {
        TestSupport::hostSam()->handleAppLifeEvent(
            json("{\"appId\":\"only\",\"instanceId\":\"i1\",\"event\":\"stop\"}"));
        meminfo->set(4096, 900);
        reply = json("{\"returnValue\":true}");
        return true;
    };

    string errorText;
    EXPECT_TRUE(m_mm->onRequireMemory(150, errorText));
    EXPECT_EQ("", errorText);
    EXPECT_EQ(1u, FakeLuna::killed.size());
}

/*
 * Apps that take their time: each gets two seconds before the next is asked,
 * so the four seconds are up with the second one still there. The app starts
 * if there is room for it itself, and is refused if there is not.
 */
TEST_F(MemoryManagerTest, RequireMemoryDecidesByTheRoomThereIsWhenTheTimeIsUp)
{
    TestSupport::ChildProcess first, second, third;
    ASSERT_GT(first.pid(), 0);
    ASSERT_GT(second.pid(), 0);
    ASSERT_GT(third.pid(), 0);

    TestSupport::startApp("slow1", "i1", "background", first.pid());
    TestSupport::startApp("slow2", "i2", "background", second.pid());
    TestSupport::startApp("slow3", "i3", "background", third.pid());
    FakeLuna::reset();
    m_meminfo.set(4096, 100);

    string errorText;
    auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(m_mm->onRequireMemory(150, errorText));

    EXPECT_GE(elapsedMs(start), 20 * 200 - 100);
    EXPECT_EQ(OUT_OF_TIME, errorText);
    /* One at a time: two in four seconds, not twenty */
    EXPECT_EQ(2u, FakeLuna::syncCalls.size());

    /* The same once more, with room for the app but not for the reserve */
    TestSupport::stopAllApps();
    TestSupport::startApp("slow1", "i4", "background", first.pid());
    TestSupport::startApp("slow2", "i5", "background", second.pid());
    TestSupport::startApp("slow3", "i6", "background", third.pid());
    /* What the first round was still waiting for */
    g_usleep(2100 * 1000);
    FakeLuna::reset();
    m_meminfo.set(4096, 250);

    EXPECT_TRUE(m_mm->onRequireMemory(150, errorText));
    EXPECT_EQ("", errorText);
    EXPECT_EQ(2u, FakeLuna::syncCalls.size());
}
