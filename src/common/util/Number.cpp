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

#include "Number.h"

#include <cerrno>
#include <climits>
#include <cstdlib>

bool Number::parse(const std::string& text, long& value)
{
    const char *begin = text.c_str();
    char *end = nullptr;

    errno = 0;
    long parsed = strtol(begin, &end, 10);
    if (end == begin || *end != '\0' || errno == ERANGE)
        return false;

    value = parsed;
    return true;
}

bool Number::parse(const std::string& text, int& value)
{
    long parsed = 0;

    if (!parse(text, parsed) || parsed < INT_MIN || parsed > INT_MAX)
        return false;

    value = static_cast<int>(parsed);
    return true;
}
