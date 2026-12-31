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

#include <map>
#include <string>

#include "FakeLuna.h"
#include "TestSupport.h"
#include "base/Runtime.h"
#include "sam/SAM.h"
#include "session/Session.h"

using std::map;
using std::string;
using TestSupport::json;

namespace {

class SessionMonitorTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        TestSupport::service();
        FakeLuna::reset();
    }

    void TearDown() override
    {
        FakeLuna::reset();
    }
};

}

TEST_F(SessionMonitorTest, StartsWithTheHostSession)
{
    SessionMonitor monitor;
    map<string, Session*> sessions = monitor.getSessions();

    ASSERT_EQ(1u, sessions.size());
    Session* host = sessions["host"];
    ASSERT_NE(nullptr, host);
    EXPECT_EQ("host", host->getSessionId());
    EXPECT_EQ("root", host->getAccountId());
    EXPECT_EQ("0", host->getUid());
    EXPECT_EQ("/sys/fs/cgroup/unified/system.slice", host->getPath());

    pbnjson::JValue printed = pbnjson::Object();
    host->print(printed);
    EXPECT_EQ("host", printed["sessionId"].asString());
    EXPECT_EQ("0", printed["uid"].asString());
    EXPECT_NO_THROW(host->print());
}

TEST_F(SessionMonitorTest, ConnectingSubscribesToTheSessions)
{
    SessionMonitor monitor;
    FakeLuna::reset();

    monitor.handleStatusChange(json("{\"connected\":true}"));

    ASSERT_EQ(1u, FakeLuna::subscriptions.size());
    EXPECT_EQ("luna://com.webos.service.account/getSessions", FakeLuna::subscriptions[0].uri);

    EXPECT_NO_THROW(monitor.handleStatusChange(json("{\"connected\":false}")));
}

/*
 * A session that stays was erased from the old map and then read from the
 * node that erase had just freed.
 */
TEST_F(SessionMonitorTest, FollowsTheSessionList)
{
    SessionMonitor monitor;

    monitor.handleSessions(json("{\"sessions\":[{\"sessionId\":\"alice\",\"accountInfo\":{\"accountId\":\"a1\"}},"
                                "{\"sessionId\":\"bob\"}]}"));
    map<string, Session*> first = monitor.getSessions();
    ASSERT_EQ(3u, first.size());
    EXPECT_EQ("a1", first["alice"]->getAccountId());
    EXPECT_EQ("", first["bob"]->getAccountId());

    /* The same list again: the same sessions, not new ones */
    monitor.handleSessions(json("{\"sessions\":[{\"sessionId\":\"alice\"},{\"sessionId\":\"bob\"}]}"));
    map<string, Session*> second = monitor.getSessions();
    ASSERT_EQ(3u, second.size());
    EXPECT_EQ(first["alice"], second["alice"]);
    EXPECT_EQ(first["bob"], second["bob"]);
    EXPECT_EQ(first["host"], second["host"]);

    /* One leaves, one arrives */
    monitor.handleSessions(json("{\"sessions\":[{\"sessionId\":\"bob\"},{\"sessionId\":\"carol\"}]}"));
    map<string, Session*> third = monitor.getSessions();
    ASSERT_EQ(3u, third.size());
    EXPECT_EQ(0u, third.count("alice"));
    EXPECT_EQ(first["bob"], third["bob"]);
    EXPECT_EQ(1u, third.count("carol"));

    /* All leave; the host session is not one of the listed ones and stays */
    monitor.handleSessions(json("{\"sessions\":[]}"));
    map<string, Session*> last = monitor.getSessions();
    ASSERT_EQ(1u, last.size());
    EXPECT_EQ(first["host"], last["host"]);
}

/* Listed twice, the second Session was made and then lost */
TEST_F(SessionMonitorTest, ASessionListedTwiceIsOneSession)
{
    SessionMonitor monitor;
    Session* host = monitor.getSessions()["host"];

    monitor.handleSessions(json("{\"sessions\":[{\"sessionId\":\"alice\"},{\"sessionId\":\"alice\"},"
                                "{\"sessionId\":\"host\"},{\"accountInfo\":{}},7,null]}"));

    map<string, Session*> sessions = monitor.getSessions();
    EXPECT_EQ(2u, sessions.size());
    EXPECT_EQ(host, sessions["host"]);
}

TEST_F(SessionMonitorTest, AReplyWithoutAListChangesNothing)
{
    SessionMonitor monitor;
    monitor.handleSessions(json("{\"sessions\":[{\"sessionId\":\"alice\"}]}"));

    const char *replies[] = { "{}", "[]", "null", "7", "{\"sessions\":\"none\"}", "{\"sessions\":{}}",
                              "{\"returnValue\":false}", "not json" };
    for (const char *text : replies) {
        EXPECT_NO_THROW(monitor.handleSessions(json(text))) << text;
        EXPECT_EQ(2u, monitor.getSessions().size()) << text;
    }
}

/* The uid came from popen("id -u " + sessionId): a session id was a shell command */
TEST(Session, LooksUpTheUidWithoutAShell)
{
    EXPECT_EQ("0", SessionMonitor::lookupUid("root"));
    EXPECT_EQ("", SessionMonitor::lookupUid(""));
    EXPECT_EQ("", SessionMonitor::lookupUid("no-such-user-memorymanager"));
    EXPECT_EQ("", SessionMonitor::lookupUid("root; echo 0"));
    EXPECT_EQ("", SessionMonitor::lookupUid("$(id -u root)"));
    EXPECT_EQ("", SessionMonitor::lookupUid("root\nroot"));
}

TEST(Session, AUserSessionHasItsOwnCgroup)
{
    FakeLuna::reset();
    Session session("alice", "a1", "5001");

    EXPECT_EQ("/sys/fs/cgroup/unified/user.slice/user-5001.slice/user@5001.service", session.getPath());
    EXPECT_NE(nullptr, session.m_sam);
    EXPECT_NE(nullptr, session.m_runtime);
    FakeLuna::reset();
}
