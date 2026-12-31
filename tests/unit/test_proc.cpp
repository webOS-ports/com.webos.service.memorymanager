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
#include <sstream>
#include <string>

#include <unistd.h>

#include "TestSupport.h"
#include "util/Proc.h"
#include "util/Time.h"

using std::map;
using std::string;

TEST(Proc, ParsesMemInfoLines)
{
    std::istringstream in("MemTotal:         843776 kB\n"
                          "MemFree:           12345 kB\n"
                          "HugePages_Total:       0\n"
                          "Tabbed:\t77 kB\n");
    map<string, string> info;

    Proc::parseKeyValues(in, info);

    EXPECT_EQ(4u, info.size());
    EXPECT_EQ("843776", info["MemTotal"]);
    EXPECT_EQ("12345", info["MemFree"]);
    EXPECT_EQ("0", info["HugePages_Total"]);
    EXPECT_EQ("77", info["Tabbed"]);
}

/* A line without a colon, or with nothing after it, made substr() throw */
TEST(Proc, SkipsLinesOfAnotherShape)
{
    std::istringstream in("\n"
                          "   \n"
                          "no colon here\n"
                          "Empty:\n"
                          "Blank:    \n"
                          ":value\n"
                          "00400000-0040b000 ---p 00000000 00:00 0  [rollup]\n"
                          "Good: 1 kB\n");
    map<string, string> info;

    EXPECT_NO_THROW(Proc::parseKeyValues(in, info));

    EXPECT_EQ(1u, info.count("Good"));
    EXPECT_EQ(0u, info.count("Empty"));
    EXPECT_EQ(0u, info.count("Blank"));
    EXPECT_EQ(0u, info.count(""));
    EXPECT_EQ(0u, info.count("no colon here"));
}

/*
 * requireMemory reads /proc/meminfo into the same map before and after it
 * closes an app. The map kept the first reading, so it never saw the memory
 * the app gave back.
 */
TEST(Proc, ReadingAgainReplacesTheValues)
{
    TestSupport::MemInfo file;
    map<string, string> info;

    file.set(2048, 100);
    Proc::getMemInfo(info);
    EXPECT_EQ(100, Proc::getAvailableMiB(info));

    file.set(2048, 900);
    Proc::getMemInfo(info);
    EXPECT_EQ(900, Proc::getAvailableMiB(info));

    /* And a key that is gone does not linger */
    file.write("MemTotal: 2097152 kB\n");
    Proc::getMemInfo(info);
    EXPECT_EQ(0u, info.count("MemAvailable"));
}

TEST(Proc, AFileThatIsNotThereGivesAnEmptyMap)
{
    map<string, string> info;
    info["Stale"] = "1";

    Proc::setMemInfoPath("/nonexistent/meminfo");
    Proc::getMemInfo(info);
    Proc::setMemInfoPath("/proc/meminfo");

    EXPECT_TRUE(info.empty());
}

TEST(Proc, TheRealMemInfoHasATotal)
{
    map<string, string> info;

    Proc::getMemInfo(info);

    EXPECT_GT(Proc::getMiB(info, "MemTotal"), 0);
}

TEST(Proc, GetMiBFallsBack)
{
    map<string, string> info;
    info["Good"] = "2048";
    info["Text"] = "lots";
    info["Negative"] = "-2048";
    info["Huge"] = "99999999999999999999999";

    EXPECT_EQ(2, Proc::getMiB(info, "Good"));
    EXPECT_EQ(0, Proc::getMiB(info, "Absent"));
    EXPECT_EQ(-1, Proc::getMiB(info, "Absent", -1));
    EXPECT_EQ(5, Proc::getMiB(info, "Text", 5));
    EXPECT_EQ(5, Proc::getMiB(info, "Negative", 5));
    EXPECT_EQ(5, Proc::getMiB(info, "Huge", 5));
}

TEST(Proc, AvailableIsEstimatedWhereTheKernelDoesNotReportIt)
{
    map<string, string> info;
    info["MemFree"] = "102400";
    info["Buffers"] = "10240";
    info["Cached"] = "204800";

    EXPECT_EQ(100 + 10 + 200, Proc::getAvailableMiB(info));

    info["MemAvailable"] = "51200";
    EXPECT_EQ(50, Proc::getAvailableMiB(info));

    /* Zero is a value the kernel can report, not a missing one */
    info["MemAvailable"] = "0";
    EXPECT_EQ(0, Proc::getAvailableMiB(info));

    map<string, string> nothing;
    EXPECT_EQ(0, Proc::getAvailableMiB(nothing));
}

TEST(Proc, SmapsRollup)
{
    map<string, string> rollup;
    rollup["Stale"] = "1";

    EXPECT_FALSE(Proc::getSmapsRollup(-1, rollup));

    /* Not every kernel has smaps_rollup (4.14 on); where it is there, it has an Rss */
    if (Proc::getSmapsRollup(getpid(), rollup)) {
        EXPECT_EQ(1u, rollup.count("Rss"));
        EXPECT_EQ(0u, rollup.count("Stale"));
    }
}

TEST(Time, SystemTimeIsMonotonicSeconds)
{
    long first = Time::getSystemTime();

    EXPECT_GT(first, 0);
    EXPECT_GE(Time::getSystemTime(), first);

    Time t;
    (void)t;
}
