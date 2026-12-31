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

#include <string>

#include "TestSupport.h"
#include "interface/IClassName.h"
#include "util/JValueUtil.h"
#include "util/Logger.h"

using std::string;
using TestSupport::json;

TEST(JValueUtil, ReadsValuesOfTheRightType)
{
    pbnjson::JValue doc = json("{\"s\":\"text\",\"n\":7,\"b\":true,\"o\":{\"s\":\"inner\",\"n\":8,\"b\":true,"
                               "\"o\":{\"s\":\"deep\",\"n\":9,\"b\":true,\"o\":{}}}}");
    string s;
    int n = 0;
    bool b = false;
    pbnjson::JValue v;

    EXPECT_TRUE(JValueUtil::getValue(doc, "s", s));
    EXPECT_EQ("text", s);
    EXPECT_TRUE(JValueUtil::getValue(doc, "n", n));
    EXPECT_EQ(7, n);
    EXPECT_TRUE(JValueUtil::getValue(doc, "b", b));
    EXPECT_TRUE(b);
    EXPECT_TRUE(JValueUtil::getValue(doc, "o", v));
    EXPECT_TRUE(v.isObject());

    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "s", s));
    EXPECT_EQ("inner", s);
    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "n", n));
    EXPECT_EQ(8, n);
    b = false;
    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "b", b));
    EXPECT_TRUE(b);
    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "o", v));

    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "o", "s", s));
    EXPECT_EQ("deep", s);
    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "o", "n", n));
    EXPECT_EQ(9, n);
    b = false;
    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "o", "b", b));
    EXPECT_TRUE(b);
    EXPECT_TRUE(JValueUtil::getValue(doc, "o", "o", "o", v));
}

TEST(JValueUtil, RefusesTheWrongTypeAndTheMissingKey)
{
    pbnjson::JValue doc = json("{\"s\":\"text\",\"n\":7,\"b\":true,\"o\":{\"x\":1}}");
    string s = "kept";
    int n = 5;
    bool b = true;
    pbnjson::JValue v;

    EXPECT_FALSE(JValueUtil::getValue(doc, "n", s));
    EXPECT_FALSE(JValueUtil::getValue(doc, "s", n));
    EXPECT_FALSE(JValueUtil::getValue(doc, "s", b));
    EXPECT_FALSE(JValueUtil::getValue(doc, "absent", s));
    EXPECT_FALSE(JValueUtil::getValue(doc, "absent", n));
    EXPECT_FALSE(JValueUtil::getValue(doc, "absent", b));
    EXPECT_FALSE(JValueUtil::getValue(doc, "absent", v));

    /* A parent that is absent, or not an object */
    EXPECT_FALSE(JValueUtil::getValue(doc, "absent", "x", s));
    EXPECT_FALSE(JValueUtil::getValue(doc, "s", "x", n));
    EXPECT_FALSE(JValueUtil::getValue(doc, "s", "x", b));
    EXPECT_FALSE(JValueUtil::getValue(doc, "n", "x", v));
    EXPECT_FALSE(JValueUtil::getValue(doc, "absent", "o", "x", s));
    EXPECT_FALSE(JValueUtil::getValue(doc, "s", "o", "x", n));
    EXPECT_FALSE(JValueUtil::getValue(doc, "n", "o", "x", b));
    EXPECT_FALSE(JValueUtil::getValue(doc, "b", "o", "x", v));
    EXPECT_FALSE(JValueUtil::getValue(doc, "o", "x", "y", s));

    /* What was not a JSON document at all */
    pbnjson::JValue broken = json("not json");
    EXPECT_FALSE(JValueUtil::getValue(broken, "s", s));
    EXPECT_FALSE(JValueUtil::getValue(broken, "s", n));
    EXPECT_FALSE(JValueUtil::getValue(broken, "s", b));
    EXPECT_FALSE(JValueUtil::getValue(broken, "s", v));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "s", s));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "s", n));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "s", b));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "s", v));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "o", "s", s));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "o", "s", n));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "o", "s", b));
    EXPECT_FALSE(JValueUtil::getValue(broken, "o", "o", "s", v));

    /* An array is not an object with keys */
    pbnjson::JValue array = json("[1,2]");
    EXPECT_FALSE(JValueUtil::getValue(array, "s", s));
    EXPECT_FALSE(JValueUtil::getValue(array, "0", n));

    EXPECT_EQ("kept", s);
    EXPECT_EQ(5, n);
    EXPECT_TRUE(b);
}

TEST(JValueUtil, HasKey)
{
    pbnjson::JValue doc = json("{\"a\":{\"b\":{\"c\":1}},\"s\":\"text\"}");

    EXPECT_TRUE(JValueUtil::hasKey(doc, "a"));
    EXPECT_TRUE(JValueUtil::hasKey(doc, "a", "b"));
    EXPECT_TRUE(JValueUtil::hasKey(doc, "a", "b", "c"));
    EXPECT_FALSE(JValueUtil::hasKey(doc, "x"));
    EXPECT_FALSE(JValueUtil::hasKey(doc, "a", "x"));
    EXPECT_FALSE(JValueUtil::hasKey(doc, "a", "b", "x"));
    EXPECT_FALSE(JValueUtil::hasKey(doc, "s", "b"));
    EXPECT_FALSE(JValueUtil::hasKey(doc, "a", "b", "c") && JValueUtil::hasKey(doc, "s", "b", "c"));
    EXPECT_FALSE(JValueUtil::hasKey(json("[1]"), "a"));

    JValueUtil util;
    (void)util;
}

TEST(Logger, WritesFromItsLevelUp)
{
    Logger& logger = Logger::getInstance();

    logger.setLevel(LogLevel_VERBOSE);
    ::testing::internal::CaptureStdout();
    ::testing::internal::CaptureStderr();
    Logger::verbose("v", "Unit");
    Logger::debug("d", "Unit");
    Logger::normal("n");
    Logger::warning("w", "Unit");
    Logger::error("e", "Unit");
    string out = ::testing::internal::GetCapturedStdout();
    string err = ::testing::internal::GetCapturedStderr();

    EXPECT_EQ("[VERBOSE][Unit] v\n[DEBUG][Unit] d\n[NORMAL][UNKNOWN] n\n", out);
    EXPECT_EQ("[WARNING][Unit] w\n[ERROR][Unit] e\n", err);

    logger.setLevel(LogLevel_ERROR);
    ::testing::internal::CaptureStdout();
    ::testing::internal::CaptureStderr();
    Logger::normal("n", "Unit");
    Logger::warning("w", "Unit");
    Logger::error("e", "Unit");
    EXPECT_EQ("", ::testing::internal::GetCapturedStdout());
    EXPECT_EQ("[ERROR][Unit] e\n", ::testing::internal::GetCapturedStderr());

    /* A type the logger has no writer for says so, and writes nothing else */
    logger.setType(LogType_PMLOG);
    ::testing::internal::CaptureStderr();
    Logger::error("e", "Unit");
    EXPECT_EQ("Unsupported Log Type\n", ::testing::internal::GetCapturedStderr());
    logger.setType(LogType_CONSOLE);
}

TEST(IClassName, NamesAnObject)
{
    IClassName named;

    EXPECT_EQ("Unknown", named.getClassName());
    named.setClassName("Named");
    EXPECT_EQ("Named", named.getClassName());
}
