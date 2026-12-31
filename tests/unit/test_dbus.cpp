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

#include <gio/gio.h>

#include "FakeLuna.h"
#include "MemoryManager.h"
#include "TestSupport.h"
#include "base/Runtime.h"

namespace {

bool haveBus()
{
    const char *bus = getenv("MEMORYMANAGER_TESTS_BUS");

    return bus && *bus;
}

void onNameAcquired(GDBusConnection*, const gchar*, gpointer acquired)
{
    *static_cast<bool*>(acquired) = true;
}

/* Run the service's main loop until done() or the time is over */
template <typename Done>
bool iterateUntil(Done done, int timeoutMs = 5000)
{
    GMainContext* context = g_main_loop_get_context(TestSupport::service()->getMainLoop());
    auto start = std::chrono::steady_clock::now();

    while (!done()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::milliseconds(timeoutMs))
            return false;
        g_main_context_iteration(context, FALSE);
        g_usleep(1000);
    }
    return true;
}

}

/*
 * The MemoryPressured signal of com.webos.MemoryManager1, from a bus to the
 * app that gets closed. Needs a D-Bus daemon; without one the service's
 * side of it is covered by MemoryManagerTest.DoesWithoutTheSystemBus.
 */
TEST(DBus, APsiPressureSignalClosesAnApp)
{
    if (!haveBus())
        GTEST_SKIP() << "MEMORYMANAGER_TESTS_BUS is not set";

    /* A service made before this test may have been made without the bus; this one is not */
    MemoryManager::destroyInstance();
    LunaConnector::destroyInstance();
    MemoryManager* mm = TestSupport::service();
    FakeLuna::reset();

    /* The constructor registered already; asking again is not a second proxy */
    EXPECT_TRUE(mm->registerSignal());

    GError *error = NULL;
    GDBusConnection *sender = g_dbus_connection_new_for_address_sync(
        getenv("MEMORYMANAGER_TESTS_BUS"),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT
                                          | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        NULL, NULL, &error);
    ASSERT_NE(nullptr, sender) << (error ? error->message : "");

    bool acquired = false;
    guint owner = g_bus_own_name_on_connection(sender, "com.webos.MemoryManager1",
                                               G_BUS_NAME_OWNER_FLAGS_NONE,
                                               onNameAcquired, NULL, &acquired, NULL);
    ASSERT_TRUE(iterateUntil([&acquired] { return acquired; }));

    TestSupport::startApp("bg", "i1", "background");
    TestSupport::startApp("fg", "i2", "foreground");
    FakeLuna::reset();

    /* Swap pressure (0) is only logged */
    ASSERT_TRUE(g_dbus_connection_emit_signal(sender, NULL, "/com/webos/MemoryManager1",
                                              "com.webos.MemoryManager1", "MemoryPressured",
                                              g_variant_new("(u)", 0u), &error));
    /* PSI pressure (1) closes the app at the front, as a critical level does */
    ASSERT_TRUE(g_dbus_connection_emit_signal(sender, NULL, "/com/webos/MemoryManager1",
                                              "com.webos.MemoryManager1", "MemoryPressured",
                                              g_variant_new("(u)", 1u), &error));
    g_dbus_connection_flush_sync(sender, NULL, NULL);

    ASSERT_TRUE(iterateUntil([] { return !FakeLuna::killed.empty(); }));
    ASSERT_EQ(1u, FakeLuna::killed.size());
    EXPECT_EQ("bg", FakeLuna::killed[0].first);

    /* With nothing left to close it says so and carries on */
    TestSupport::stopAllApps();
    FakeLuna::reset();
    ASSERT_TRUE(g_dbus_connection_emit_signal(sender, NULL, "/com/webos/MemoryManager1",
                                              "com.webos.MemoryManager1", "MemoryPressured",
                                              g_variant_new("(u)", 1u), &error));
    g_dbus_connection_flush_sync(sender, NULL, NULL);
    iterateUntil([] { return false; }, 500);
    EXPECT_TRUE(FakeLuna::killed.empty());

    g_bus_unown_name(owner);
    g_dbus_connection_close_sync(sender, NULL, NULL);
    g_object_unref(sender);

    /* End it with the proxy in place, and leave a fresh one for the tests that follow */
    MemoryManager::destroyInstance();
    LunaConnector::destroyInstance();
    FakeLuna::reset();
}
