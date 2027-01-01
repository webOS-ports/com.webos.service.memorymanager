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
#include <functional>

#include <glib.h>
#include <pulse/simple.h>
#include <unistd.h>

#include "MemoryManager.h"
#include "TestSupport.h"
#include "audio/AudioStreams.h"

namespace {

class AudioStreamsTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        m_audio = AudioStreams::getInstance();
        m_audio->setActive({});
    }

    void TearDown() override
    {
        m_audio->setActive({});
    }

    /* Let the main loop run until it is so, five seconds at most */
    static bool waitFor(const std::function<bool()>& done)
    {
        GMainContext* context = g_main_loop_get_context(TestSupport::service()->getMainLoop());
        const auto start = std::chrono::steady_clock::now();

        while (!done()) {
            if (std::chrono::steady_clock::now() - start > std::chrono::seconds(5))
                return false;
            g_main_context_iteration(context, FALSE);
            g_usleep(10 * 1000);
        }
        return true;
    }

    AudioStreams* m_audio;
};

}

TEST_F(AudioStreamsTest, NothingPlaysUntilPulseAudioSaysSo)
{
    EXPECT_FALSE(m_audio->isActive(getpid(), "native"));
    EXPECT_FALSE(m_audio->isActive(getpid(), "web"));
    EXPECT_FALSE(m_audio->isActive(-1, "web"));
}

TEST_F(AudioStreamsTest, AnAppPlaysWhenItsProcessDoes)
{
    const int other = TestSupport::freePid();

    m_audio->setActive({ { getpid(), "memorymanager-tests" } });

    EXPECT_TRUE(m_audio->isActive(getpid(), "native"));
    EXPECT_TRUE(m_audio->isActive(getpid(), "web"));
    EXPECT_FALSE(m_audio->isActive(other, "native"));
    EXPECT_FALSE(m_audio->isActive(other, "web"));

    /* An app without a process of its own is not every process's ancestor */
    EXPECT_FALSE(m_audio->isActive(-1, "native"));
    EXPECT_FALSE(m_audio->isActive(0, "native"));
    EXPECT_FALSE(m_audio->isActive(1, "native"));
}

/* An app may play from a process it started itself */
TEST_F(AudioStreamsTest, AnAppPlaysWhenAProcessItStartedDoes)
{
    TestSupport::ChildProcess player;
    ASSERT_GT(player.pid(), 0);

    m_audio->setActive({ { player.pid(), "sleep" } });

    EXPECT_TRUE(m_audio->isActive(getpid(), "native"));
    EXPECT_TRUE(m_audio->isActive(getppid(), "native"));
    EXPECT_FALSE(m_audio->isActive(TestSupport::freePid(), "native"));

    /* The player ended and PulseAudio has not said so yet: its parent is still known */
    player.end();
    EXPECT_TRUE(m_audio->isActive(getpid(), "native"));
}

/* A stream of a process that is gone, as the list kept while PulseAudio restarts may hold */
TEST_F(AudioStreamsTest, AStreamOfAProcessThatIsGoneBelongsToNoApp)
{
    m_audio->setActive({ { TestSupport::freePid(), "gone" } });

    EXPECT_FALSE(m_audio->isActive(getpid(), "native"));
    EXPECT_FALSE(m_audio->isActive(getpid(), "web"));
}

TEST_F(AudioStreamsTest, EveryWebAppPlaysWhileWebAppMgrDoes)
{
    m_audio->setActive({ { TestSupport::freePid(), "/usr/bin/WebAppMgr" } });

    EXPECT_TRUE(m_audio->isActive(TestSupport::freePid(), "web"));
    EXPECT_TRUE(m_audio->isActive(-1, "web"));
    EXPECT_FALSE(m_audio->isActive(TestSupport::freePid(), "native"));
    EXPECT_FALSE(m_audio->isActive(TestSupport::freePid(), "qml"));
}

/*
 * Started and stopped again and again, with the attempt to connect and the
 * timer for the next one under way: what the service does at its start and its
 * end, and what its lifecycle tests do around every one of them.
 */
TEST_F(AudioStreamsTest, StartsAndStopsWithoutAServer)
{
    if (getenv("MEMORYMANAGER_TESTS_PULSE"))
        GTEST_SKIP() << "running with a server";

    GMainLoop* loop = TestSupport::service()->getMainLoop();
    GMainContext* context = g_main_loop_get_context(loop);

    for (int round = 0; round < 3; ++round) {
        m_audio->stop();
        m_audio->stop();
        m_audio->start(loop);
        m_audio->start(loop);

        /* The connection fails, and the next attempt is put on the loop */
        for (int i = 0; i < 20; ++i) {
            g_main_context_iteration(context, FALSE);
            g_usleep(5 * 1000);
        }
        EXPECT_FALSE(m_audio->isActive(getpid(), "native"));
    }

    /* A list from before the connection was lost does not outlive a stop */
    m_audio->setActive({ { getpid(), "memorymanager-tests" } });
    m_audio->stop();
    EXPECT_FALSE(m_audio->isActive(getpid(), "native"));

    m_audio->start(loop);
}

/*
 * On a main loop of its own, which ends after it: nothing of it may be left
 * on that loop, and the timer for the next attempt must not fire into a
 * client that was stopped.
 */
TEST_F(AudioStreamsTest, LeavesNothingBehindOnTheLoopItRanOn)
{
    m_audio->stop();

    GMainContext* context = g_main_context_new();
    GMainLoop* loop = g_main_loop_new(context, FALSE);

    m_audio->start(loop);
    m_audio->start(loop);
    for (int i = 0; i < 20; ++i) {
        g_main_context_iteration(context, FALSE);
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(5 * 1000);
    }
    m_audio->stop();

    g_main_loop_unref(loop);
    g_main_context_unref(context);

    /* Past the time the next attempt was set for */
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2500)) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(20 * 1000);
    }

    m_audio->start(TestSupport::service()->getMainLoop());
}

/* The second attempt to connect, two seconds after the first */
TEST_F(AudioStreamsTest, TriesAgainWithoutAServer)
{
    if (getenv("MEMORYMANAGER_TESTS_PULSE"))
        GTEST_SKIP() << "running with a server";

    GMainLoop* loop = TestSupport::service()->getMainLoop();
    GMainContext* context = g_main_loop_get_context(loop);

    m_audio->stop();
    m_audio->start(loop);
    m_audio->setActive({ { getpid(), "memorymanager-tests" } });

    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(4500)) {
        g_main_context_iteration(context, FALSE);
        g_usleep(20 * 1000);
    }

    /* What played a moment ago is kept while the server may just be restarting */
    EXPECT_TRUE(m_audio->isActive(getpid(), "native"));
}

/*
 * Against a real server (tests/hardening/run-tests.sh with
 * MEMORYMANAGER_TESTS_PULSE set to its address): this process plays, pauses,
 * records and stops, and the service is told each time.
 */
TEST_F(AudioStreamsTest, FollowsWhatPlaysAndRecordsOnAServer)
{
    const char* server = getenv("MEMORYMANAGER_TESTS_PULSE");
    if (!server || !*server)
        GTEST_SKIP() << "no server: set MEMORYMANAGER_TESTS_PULSE";

    AudioStreams* audio = m_audio;
    audio->stop();
    audio->start(TestSupport::service()->getMainLoop());

    const pa_sample_spec spec = { PA_SAMPLE_S16LE, 44100, 2 };
    const int self = getpid();
    int error = 0;

    pa_simple* player = pa_simple_new(server, "memorymanager-tests", PA_STREAM_PLAYBACK, nullptr,
                                      "silence", &spec, nullptr, nullptr, &error);
    ASSERT_NE(nullptr, player) << "cannot play on " << server;

    const char silence[4410 * 4] = { 0 };
    ASSERT_EQ(0, pa_simple_write(player, silence, sizeof(silence), &error));
    EXPECT_TRUE(waitFor([audio, self] { return audio->isActive(self, "native"); }));
    EXPECT_FALSE(audio->isActive(TestSupport::freePid(), "native"));

    pa_simple_free(player);
    EXPECT_TRUE(waitFor([audio, self] { return !audio->isActive(self, "native"); }));

    pa_simple* recorder = pa_simple_new(server, "memorymanager-tests", PA_STREAM_RECORD, nullptr,
                                        "listening", &spec, nullptr, nullptr, &error);
    if (recorder) {
        EXPECT_TRUE(waitFor([audio, self] { return audio->isActive(self, "native"); }));
        pa_simple_free(recorder);
        EXPECT_TRUE(waitFor([audio, self] { return !audio->isActive(self, "native"); }));
    }

    /* Stopped while connected, and connected again */
    audio->stop();
    audio->start(TestSupport::service()->getMainLoop());
    player = pa_simple_new(server, "memorymanager-tests", PA_STREAM_PLAYBACK, nullptr,
                           "silence", &spec, nullptr, nullptr, &error);
    ASSERT_NE(nullptr, player);
    ASSERT_EQ(0, pa_simple_write(player, silence, sizeof(silence), &error));
    EXPECT_TRUE(waitFor([audio, self] { return audio->isActive(self, "native"); }));
    pa_simple_free(player);
    EXPECT_TRUE(waitFor([audio, self] { return !audio->isActive(self, "native"); }));
}
