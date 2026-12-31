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

#include "TestSupport.h"

#include <cstdio>
#include <fstream>

#include <gtest/gtest.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <glib.h>

#include "FakeLuna.h"
#include "MemoryManager.h"
#include "base/Runtime.h"
#include "sam/SAM.h"
#include "setting/SettingManager.h"
#include "util/Proc.h"

namespace TestSupport {

pbnjson::JValue json(const std::string& text)
{
    return pbnjson::JDomParser::fromString(text);
}

MemInfo::MemInfo()
{
    static int serial = 0;

    m_path = ::testing::TempDir() + "memorymanager-meminfo-" + std::to_string(getpid())
             + "-" + std::to_string(serial++);
    set(4096, 3000);
}

MemInfo::~MemInfo()
{
    Proc::setMemInfoPath("/proc/meminfo");
    (void)std::remove(m_path.c_str());
}

void MemInfo::set(long totalMiB, long availableMiB)
{
    write("MemTotal:       " + std::to_string(totalMiB * 1024) + " kB\n"
          "MemFree:        " + std::to_string(availableMiB * 512) + " kB\n"
          "MemAvailable:   " + std::to_string(availableMiB * 1024) + " kB\n");
}

void MemInfo::write(const std::string& content)
{
    std::ofstream out(m_path, std::ios::trunc);
    out << content;
    out.close();
    Proc::setMemInfoPath(m_path);
}

KeepAliveFile::KeepAliveFile(const std::string& content)
{
    static int serial = 0;

    m_path = ::testing::TempDir() + "memorymanager-luna-conf-" + std::to_string(getpid())
             + "-" + std::to_string(serial++);
    std::ofstream out(m_path, std::ios::trunc);
    out << content;
    out.close();
    SettingManager::loadKeepAliveApps({ m_path });
}

KeepAliveFile::~KeepAliveFile()
{
    /* Nothing is kept alive in the tests but what one of them says */
    SettingManager::loadKeepAliveApps({});
    (void)std::remove(m_path.c_str());
}

MemoryManager* service()
{
    MemoryManager* mm = MemoryManager::getInstance();

    if (mm->getMemoryLevelName().empty())
        mm->initialize();

    return mm;
}

static Session* hostSession()
{
    auto sessions = service()->getSessionMonitor().getSessions();

    return sessions[SessionMonitor::HOST_SESSION_ID];
}

Runtime* hostRuntime()
{
    return hostSession()->m_runtime;
}

SAM* hostSam()
{
    return hostSession()->m_sam;
}

int freePid()
{
    /* PID_MAX_LIMIT is 4194304 */
    static int pid = 4194304;

    return ++pid;
}

ChildProcess::ChildProcess()
    : m_pid(-1)
{
    char name[] = "sleep";
    char time[] = "600";
    char* const args[] = { name, time, nullptr };
    char* const env[] = { nullptr };
    pid_t pid = -1;

    if (posix_spawn(&pid, "/bin/sleep", nullptr, nullptr, args, env) == 0)
        m_pid = pid;
}

ChildProcess::~ChildProcess()
{
    if (m_pid <= 0)
        return;

    kill(m_pid, SIGKILL);
    waitpid(m_pid, nullptr, 0);
}

void ChildProcess::end()
{
    siginfo_t info;

    if (m_pid <= 0)
        return;

    kill(m_pid, SIGKILL);
    /* Until it has ended, without collecting it */
    waitid(P_PID, static_cast<id_t>(m_pid), &info, WEXITED | WNOWAIT);
}

CloseTiming::CloseTiming(long closeWaitMs, long closeRetryMs, long settleMs)
{
    Runtime::setCloseTiming(closeWaitMs * 1000, closeRetryMs * 1000, settleMs * 1000);
}

CloseTiming::~CloseTiming()
{
    setDefault();
}

void CloseTiming::setDefault()
{
    Runtime::setCloseTiming(2 * G_USEC_PER_SEC, 15 * G_USEC_PER_SEC, 0);
}

void startApp(const std::string& appId, const std::string& instanceId, const std::string& status,
              int pid)
{
    if (pid <= 0)
        pid = freePid();

    pbnjson::JValue event = pbnjson::Object();
    event.put("appId", appId);
    event.put("instanceId", instanceId);
    event.put("event", status);
    hostSam()->handleAppLifeEvent(event);

    pbnjson::JValue item = pbnjson::Object();
    item.put("id", appId);
    item.put("instanceId", instanceId);
    item.put("processid", std::to_string(pid));
    item.put("webprocessid", "");
    item.put("appType", "web");

    pbnjson::JValue list = pbnjson::Array();
    list.append(item);
    pbnjson::JValue running = pbnjson::Object();
    running.put("running", list);
    hostSam()->handleRunning(running);
}

void stopAllApps()
{
    pbnjson::JValue apps = pbnjson::Array();
    hostRuntime()->printApp(apps);

    for (pbnjson::JValue app : apps.items()) {
        pbnjson::JValue event = pbnjson::Object();
        event.put("appId", app["appId"]);
        event.put("instanceId", app["instanceId"]);
        event.put("event", "stop");
        hostSam()->handleAppLifeEvent(event);
    }

    /* And what was still waiting for a pid */
    hostSam()->handleInitialRunning(json("{\"running\":[]}"));
}

std::vector<std::string> appOrder(Runtime* runtime)
{
    std::vector<std::string> order;
    pbnjson::JValue apps = pbnjson::Array();

    runtime->printApp(apps);
    for (pbnjson::JValue app : apps.items())
        order.push_back(app["appId"].asString());

    return order;
}

}

/*
 * Ends the service the way a process exit never does: through its
 * destructors, so that a leak checker sees what they leave behind.
 */
class ServiceEnvironment : public ::testing::Environment {
public:
    void TearDown() override
    {
        MemoryManager::destroyInstance();
        LunaConnector::destroyInstance();
    }
};

static ::testing::Environment* const serviceEnvironment =
    ::testing::AddGlobalTestEnvironment(new ServiceEnvironment);
