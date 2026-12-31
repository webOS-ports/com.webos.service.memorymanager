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

#ifndef TESTS_TESTSUPPORT_H_
#define TESTS_TESTSUPPORT_H_

#include <string>
#include <vector>

#include <pbnjson.hpp>

class MemoryManager;
class Runtime;
class SAM;

namespace TestSupport {

/* Parsed JSON, as the bus callbacks hand it to the handlers */
pbnjson::JValue json(const std::string& text);

/*
 * A stand-in for /proc/meminfo. Writing it points Proc at it; the destructor
 * points Proc back at the real one.
 */
class MemInfo {
public:
    MemInfo();
    ~MemInfo();

    /* MemTotal and MemAvailable in MiB */
    void set(long totalMiB, long availableMiB);
    void write(const std::string& content);

private:
    std::string m_path;
};

/* The one MemoryManager, set up as run() does it short of entering the main loop */
MemoryManager* service();

/* The runtime and SAM client of the service's host session */
Runtime* hostRuntime();
SAM* hostSam();

/* Put an app with a pid into the host session, the way SAM's events do */
void startApp(const std::string& appId, const std::string& instanceId, const std::string& status);

/* Stop every app the host session knows, running or waiting */
void stopAllApps();

/* The app ids of a runtime, front (first to be closed) to back */
std::vector<std::string> appOrder(Runtime* runtime);

}

#endif /* TESTS_TESTSUPPORT_H_ */
