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
#include "util/Logger.h"

int main(int argc, char **argv)
{
    /*
     * MemoryManager's constructor asks for the system D-Bus. Point it at an
     * address that cannot be one, so that every run takes the same path, the
     * one of a device without it, whatever the machine the tests run on has.
     *
     * MEMORYMANAGER_TESTS_BUS names a bus to use in its place: a private
     * dbus-daemon, with which test_dbus.cpp runs what needs one
     * (tests/hardening/run-with-dbus.sh starts it).
     */
    const char *bus = getenv("MEMORYMANAGER_TESTS_BUS");
    setenv("DBUS_SYSTEM_BUS_ADDRESS",
           (bus && *bus) ? bus : "unix:path=/nonexistent/memorymanager-tests", 1);

    /*
     * The same for PulseAudio, which the service asks what plays: no server,
     * unless MEMORYMANAGER_TESTS_PULSE names one for test_audio.cpp.
     */
    const char *pulse = getenv("MEMORYMANAGER_TESTS_PULSE");
    setenv("PULSE_SERVER",
           (pulse && *pulse) ? pulse : "unix:/nonexistent/memorymanager-tests-pulse", 1);

    TestSupport::CloseTiming::setDefault();

    /* Not this machine's luna.conf, if it has one */
    SettingManager::loadKeepAliveApps({});

    /* The service logs each event; the tests would drown their own output in it */
    Logger::getInstance().setLevel(LogLevel_ERROR);

    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
