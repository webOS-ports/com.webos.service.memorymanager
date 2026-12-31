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

#ifndef UTIL_NUMBER_H_
#define UTIL_NUMBER_H_

#include <string>

/*
 * Numbers that reach this service as text come from outside it: /proc, cgroup
 * files and the payloads of other services. std::stoi() and friends throw on
 * anything that is not a number, and an exception that leaves a GLib or
 * luna-service2 callback ends the process, so they are parsed here instead.
 */
class Number {
public:
    /* A whole decimal number and nothing after it. False leaves value alone. */
    static bool parse(const std::string& text, long& value);
    static bool parse(const std::string& text, int& value);
};

#endif /* UTIL_NUMBER_H_ */
