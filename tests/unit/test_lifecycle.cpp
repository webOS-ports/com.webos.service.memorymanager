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

#include <memory>
#include <string>

#include <glib.h>
#include <unistd.h>

#include "FakeLuna.h"
#include "MemoryManager.h"
#include "TestSupport.h"
#include "audio/AudioStreams.h"
#include "base/Runtime.h"
#include "sam/SAM.h"
#include "setting/SettingManager.h"

using TestSupport::json;

/*
 * The service is one object for the life of its process, so its destructors
 * never ran, and they could not have: the host session was erased from the map
 * and then deleted through the null a lookup put back in its place, and the
 * D-Bus proxy was unreferenced whether or not there was one.
 *
 * Make it, use it, end it and make it again, in one process; a leak checker
 * reports what an end leaves behind.
 */
TEST(Lifecycle, EndsAndStartsAgain)
{
    for (int round = 0; round < 3; ++round) {
        FakeLuna::reset();
        MemoryManager* mm = TestSupport::service();
        TestSupport::MemInfo meminfo;
        /* As main() does before anything else: the levels are 0 until then */
        SettingManager::loadSetting();

        EXPECT_EQ("normal", mm->getMemoryLevelName()) << "round " << round;
        EXPECT_EQ(0, TestSupport::hostRuntime()->countApp()) << "round " << round;

        TestSupport::startApp("bg", "i1", "background");
        TestSupport::startApp("fg", "i2", "foreground");
        TestSupport::hostSam()->handleAppLifeEvent(
            json("{\"appId\":\"waiting\",\"instanceId\":\"i3\",\"event\":\"launch\"}"));
        EXPECT_TRUE(mm->updateMemoryLevel(100));

        /* Events are still waiting on the loop when it ends */
        g_main_context_iteration(g_main_loop_get_context(mm->getMainLoop()), FALSE);

        MemoryManager::destroyInstance();
        LunaConnector::destroyInstance();
    }

    /* And once more for the tests that follow */
    EXPECT_EQ("normal", TestSupport::service()->getMemoryLevelName());
}

/* Ended in the middle of an event: SAM is being asked to close an app */
TEST(Lifecycle, EndsWhileAnAppIsBeingClosed)
{
    FakeLuna::reset();
    TestSupport::service();

    TestSupport::startApp("bg", "i1", "background");

    /* Shared, not a reference to a local: the handler outlives this scope if an assertion leaves it early */
    std::shared_ptr<bool> asked = std::make_shared<bool>(false);
    FakeLuna::onSyncCall = [asked](const FakeLuna::SyncCall&, pbnjson::JValue&) {
        *asked = true;
        /* No reply: the service ends before one comes */
        return false;
    };

    EXPECT_TRUE(TestSupport::hostRuntime()->reclaimMemory());

    /* What played does not outlive the service either */
    AudioStreams::getInstance()->setActive({ { getpid(), "memorymanager-tests" } });
    EXPECT_TRUE(AudioStreams::getInstance()->isActive(getpid(), "native"));
    EXPECT_TRUE(*asked);
    EXPECT_EQ(1, TestSupport::hostRuntime()->countApp());

    MemoryManager::destroyInstance();
    LunaConnector::destroyInstance();
    FakeLuna::reset();
    EXPECT_FALSE(AudioStreams::getInstance()->isActive(getpid(), "native"));

    MemoryManager* mm = TestSupport::service();
    EXPECT_EQ(0, TestSupport::hostRuntime()->countApp());
    EXPECT_EQ("normal", mm->getMemoryLevelName());
}

TEST(Lifecycle, DestroyingTwiceIsHarmless)
{
    TestSupport::service();

    MemoryManager::destroyInstance();
    MemoryManager::destroyInstance();
    LunaConnector::destroyInstance();
    LunaConnector::destroyInstance();

    EXPECT_NE(nullptr, TestSupport::service());
}
