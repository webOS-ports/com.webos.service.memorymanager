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

const char* const ALL_CLOSED = "Failed to reclaim required memory. All apps were closed";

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

TEST_F(MemoryManagerTest, LowClosesBackgroundAppsAndSparesTheForegroundOne)
{
    TestSupport::startApp("bg", "i1", "background");
    TestSupport::startApp("fg", "i2", "foreground");
    FakeLuna::reset();

    MemoryLevelLow low;
    string errorText;
    low.action(errorText);

    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("bg", FakeLuna::killed[0].first);
    EXPECT_EQ("", errorText);
    EXPECT_EQ("low", low.toString());
    EXPECT_EQ("MemoryLevelLow", low.getClassName());

    /* SAM reports it stopped; what is left is the foreground app, which low leaves alone */
    TestSupport::hostSam()->handleAppLifeEvent(json("{\"appId\":\"bg\",\"instanceId\":\"i1\",\"event\":\"stop\"}"));
    FakeLuna::reset();
    low.action(errorText);
    EXPECT_TRUE(FakeLuna::killed.empty());
    EXPECT_EQ("", errorText);
}

TEST_F(MemoryManagerTest, CriticalClosesTheForegroundAppToo)
{
    TestSupport::startApp("fg", "i2", "foreground");
    FakeLuna::reset();

    MemoryLevelCritical critical;
    string errorText;
    critical.action(errorText);

    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("fg", FakeLuna::killed[0].first);
    EXPECT_EQ("critical", critical.toString());

    TestSupport::stopAllApps();
    critical.action(errorText);
    EXPECT_EQ(ALL_CLOSED, errorText);

    string lowText;
    MemoryLevelLow low;
    low.action(lowText);
    EXPECT_EQ(ALL_CLOSED, lowText);

    string normalText;
    MemoryLevelNormal normal;
    normal.action(normalText);
    EXPECT_EQ("", normalText);
    EXPECT_EQ("normal", normal.toString());
}

/* The monitor's own timer, once: reads the memory, moves the level, acts on it */
TEST_F(MemoryManagerTest, TheMonitorTickMovesTheLevelAndReclaims)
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
    ASSERT_GE(FakeLuna::killed.size(), 1u);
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
 * Nothing runs, so nothing can be closed: one more look at the memory, not
 * twenty of them, 200 ms apart, with the main loop held up for four seconds.
 */
TEST_F(MemoryManagerTest, RequireMemoryGivesUpAtOnceWithNothingToClose)
{
    string errorText;
    m_meminfo.set(4096, 200 + 120);

    auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(m_mm->onRequireMemory(0, errorText));

    EXPECT_LT(elapsedMs(start), 2000);
    EXPECT_EQ(ALL_CLOSED, errorText);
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

    string errorText;
    EXPECT_TRUE(m_mm->onRequireMemory(150, errorText));

    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("first", FakeLuna::killed[0].first);
    EXPECT_EQ("", errorText);
}

/* The last app is closed and that is enough: success carries no error text */
TEST_F(MemoryManagerTest, RequireMemorySucceedsWithTheLastAppClosed)
{
    TestSupport::startApp("only", "i1", "foreground");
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

/* Apps that SAM will not close: every retry is used, and then it fails */
TEST_F(MemoryManagerTest, RequireMemoryRetriesWhileThereAreAppsToClose)
{
    TestSupport::startApp("stubborn", "i1", "background");
    FakeLuna::reset();
    m_meminfo.set(4096, 250);
    FakeLuna::onSyncCall = [](const FakeLuna::SyncCall&, pbnjson::JValue&) { return false; };

    string errorText;
    auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(m_mm->onRequireMemory(150, errorText));

    EXPECT_EQ(20u, FakeLuna::syncCalls.size());
    EXPECT_GE(elapsedMs(start), 20 * 200 - 100);
    EXPECT_TRUE(FakeLuna::killed.empty());
    EXPECT_EQ("", errorText);
}
