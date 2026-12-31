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

#include <climits>
#include <string>

#include "util/Number.h"

TEST(Number, ParsesWholeNumbers)
{
    long l = 7;
    int i = 7;

    EXPECT_TRUE(Number::parse("0", l));
    EXPECT_EQ(0, l);
    EXPECT_TRUE(Number::parse("1234567", l));
    EXPECT_EQ(1234567, l);
    EXPECT_TRUE(Number::parse("-1", i));
    EXPECT_EQ(-1, i);
    EXPECT_TRUE(Number::parse(std::to_string(INT_MAX), i));
    EXPECT_EQ(INT_MAX, i);
    EXPECT_TRUE(Number::parse(std::to_string(INT_MIN), i));
    EXPECT_EQ(INT_MIN, i);
}

/* Each of these made std::stoi() throw, or pass for a number it is not */
TEST(Number, RefusesWhatIsNotANumberAndLeavesTheValue)
{
    const char *bad[] = { "", " ", "abc", "12abc", "12 ", "1.5", "0x10", "--1", "+", "-" };

    for (const char *text : bad) {
        long l = 7;
        int i = 7;

        EXPECT_FALSE(Number::parse(text, l)) << "'" << text << "'";
        EXPECT_EQ(7, l) << "'" << text << "'";
        EXPECT_FALSE(Number::parse(text, i)) << "'" << text << "'";
        EXPECT_EQ(7, i) << "'" << text << "'";
    }
}

TEST(Number, RefusesWhatDoesNotFit)
{
    long l = 7;
    int i = 7;

    EXPECT_FALSE(Number::parse("99999999999999999999999999", l));
    EXPECT_FALSE(Number::parse("-99999999999999999999999999", l));
    EXPECT_EQ(7, l);

    /* One past int: a long holds it only where long is wider, as on the 64-bit targets */
    EXPECT_FALSE(Number::parse("2147483648", i));
    EXPECT_FALSE(Number::parse("-2147483649", i));
    EXPECT_EQ(7, i);
    EXPECT_EQ(sizeof(long) > sizeof(int), Number::parse("2147483648", l));
}
