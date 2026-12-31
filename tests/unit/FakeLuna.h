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

#ifndef TESTS_FAKELUNA_H_
#define TESTS_FAKELUNA_H_

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <pbnjson.hpp>

/*
 * What stands in for the bus in the unit tests. FakeLuna.cpp defines the
 * functions of src/memorymanager/luna2/LunaConnector.cpp; they record what the
 * service would have sent and answer its calls from here.
 */
namespace FakeLuna {

struct Subscription {
    std::string uri;
    std::string payload;
    std::string sessionId;
};

struct SyncCall {
    std::string uri;
    std::string payload;
    std::string sessionId;
};

/* Everything back to "nothing recorded, every call answered returnValue true" */
void reset();

extern std::vector<Subscription> subscriptions;
extern std::vector<SyncCall> syncCalls;
extern std::vector<std::pair<std::string, std::string>> killed;        /* appId, instanceId */
extern std::vector<std::pair<std::string, std::string>> levelChanges;  /* previous, current */
extern int memoryStatusPosts;

/* Makes every subscription fail, as a bus that is not there does */
extern bool failSubscribe;

/* Answers LunaConnector::callSync(). False is "no reply". */
extern std::function<bool(const SyncCall&, pbnjson::JValue&)> onSyncCall;

}

#endif /* TESTS_FAKELUNA_H_ */
