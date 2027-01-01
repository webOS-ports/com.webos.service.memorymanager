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

#include <cstdlib>

#include "TestSupport.h"
#include "setting/SettingManager.h"

namespace {

void expectLevels(int lowEnter, int lowExit, int criticalEnter, int criticalExit)
{
    EXPECT_EQ(lowEnter, SettingManager::getMemoryLevelLowEnter());
    EXPECT_EQ(lowExit, SettingManager::getMemoryLevelLowExit());
    EXPECT_EQ(criticalEnter, SettingManager::getMemoryLevelCriticalEnter());
    EXPECT_EQ(criticalExit, SettingManager::getMemoryLevelCriticalExit());
}

}

TEST(SettingManager, KeepsTheLevelsFromTwoGiBUp)
{
    TestSupport::MemInfo file;

    file.set(2048, 1000);
    EXPECT_EQ(0, SettingManager::loadSetting());
    expectLevels(350, 380, 200, 230);

    file.set(8192, 1000);
    SettingManager::loadSetting();
    expectLevels(350, 380, 200, 230);
}

/* The HP TouchPad the scaling was written for: 824 MiB */
TEST(SettingManager, ScalesTheLevelsOfASmallDevice)
{
    TestSupport::MemInfo file;

    file.set(824, 350);
    SettingManager::loadSetting();
    expectLevels(140, 152, 80, 92);

    file.set(1024, 350);
    SettingManager::loadSetting();
    expectLevels(175, 190, 100, 115);
}

TEST(SettingManager, LeavesTheLevelsAloneWithoutATotal)
{
    TestSupport::MemInfo file;

    file.write("MemFree: 1024 kB\n");
    SettingManager::loadSetting();
    expectLevels(350, 380, 200, 230);

    file.write("MemTotal: plenty kB\n");
    SettingManager::loadSetting();
    expectLevels(350, 380, 200, 230);

    SettingManager::scaleLevels(0);
    SettingManager::scaleLevels(-5);
    expectLevels(350, 380, 200, 230);
}

TEST(SettingManager, ReadsTheSessionSwitchFromTheEnvironment)
{
    TestSupport::MemInfo file;

    setenv("LS2_ENABLE_SESSION", "true", 1);
    SettingManager::loadSetting();
    EXPECT_TRUE(SettingManager::getSessionEnabled());

    setenv("LS2_ENABLE_SESSION", "yes", 1);
    SettingManager::loadSetting();
    EXPECT_FALSE(SettingManager::getSessionEnabled());

    unsetenv("LS2_ENABLE_SESSION");
    SettingManager::loadSetting();
    EXPECT_FALSE(SettingManager::getSessionEnabled());
    EXPECT_FALSE(SettingManager::getSingleAppPolicy());
}

/* [KeepAlive] Applications of luna.conf; luna-platform.conf is read after it and replaces it */
TEST(SettingManager, ReadsTheAppsThatAreKeptRunning)
{
    TestSupport::KeepAliveFile base("[General]\nx=1\n\n[KeepAlive]\nApplications=a.phone;a.mail\n");

    EXPECT_TRUE(SettingManager::isKeepAliveApp("a.phone"));
    EXPECT_TRUE(SettingManager::isKeepAliveApp("a.mail"));
    EXPECT_FALSE(SettingManager::isKeepAliveApp("a.pho"));
    EXPECT_FALSE(SettingManager::isKeepAliveApp(""));

    {
        TestSupport::KeepAliveFile platform("[KeepAlive]\nApplications=b.only\n");
        SettingManager::loadKeepAliveApps({ base.path(), platform.path() });
        EXPECT_TRUE(SettingManager::isKeepAliveApp("b.only"));
        EXPECT_FALSE(SettingManager::isKeepAliveApp("a.phone"));
    }

    {
        /* A later file without the list, one that is not a key file, and one that is not there */
        TestSupport::KeepAliveFile other("[General]\ny=2\n");
        TestSupport::KeepAliveFile broken("no key file\n\x01\x02");
        SettingManager::loadKeepAliveApps({ base.path(), other.path(), broken.path(),
                                            "/nonexistent/luna-platform.conf" });
        EXPECT_TRUE(SettingManager::isKeepAliveApp("a.phone"));
        EXPECT_FALSE(SettingManager::isKeepAliveApp("b.only"));
    }

    SettingManager::loadKeepAliveApps({});
    EXPECT_FALSE(SettingManager::isKeepAliveApp("a.phone"));
}
