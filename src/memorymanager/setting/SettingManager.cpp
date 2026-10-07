// Copyright (c) 2018-2024 LG Electronics, Inc.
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

#include "SettingManager.h"

#include <cstdio>
#include "util/Logger.h"

#include <glib.h>
#include <strings.h>
#include <unistd.h>
#include <pbnjson.h>

#include "Environment.h"

bool SettingManager::m_SingleAppPolicy;
bool SettingManager::m_SessionEnabled;

int SettingManager::m_memoryLevelLowEnter;
int SettingManager::m_memoryLevelLowExit;
int SettingManager::m_memoryLevelCriticalEnter;
int SettingManager::m_memoryLevelCriticalExit;

void SettingManager::initEnv()
{
    char* ls2EnableSession = getenv("LS2_ENABLE_SESSION");

    if (ls2EnableSession != NULL && strcmp(ls2EnableSession, "true") == 0)
        m_SessionEnabled = true;
    else
        m_SessionEnabled = false;

    m_SingleAppPolicy = false;

    m_memoryLevelLowEnter = 350;
    m_memoryLevelLowExit = 380;
    m_memoryLevelCriticalEnter = 200;
    m_memoryLevelCriticalExit = 230;

    // The levels above are absolute and suit a device with 2 GiB or more. On a smaller one they
    // are most of what is ever available: an 824 MiB tablet with its UI up has about 350 MiB
    // available, so it sits in "low" for good, and requireMemory then refuses every launch with
    // "Failed to reclaim required memory". Scale them with the memory the device has.
    long totalMiB = 0;
    FILE *fp = fopen("/proc/meminfo", "r");
    if (fp) {
        char line[128];
        while (fgets(line, sizeof(line), fp)) {
            long kib;
            if (sscanf(line, "MemTotal: %ld kB", &kib) == 1) {
                totalMiB = kib / 1024;
                break;
            }
        }
        fclose(fp);
    }
    const long referenceMiB = 2048;
    if (totalMiB > 0 && totalMiB < referenceMiB) {
        m_memoryLevelLowEnter = m_memoryLevelLowEnter * totalMiB / referenceMiB;
        m_memoryLevelLowExit = m_memoryLevelLowExit * totalMiB / referenceMiB;
        m_memoryLevelCriticalEnter = m_memoryLevelCriticalEnter * totalMiB / referenceMiB;
        m_memoryLevelCriticalExit = m_memoryLevelCriticalExit * totalMiB / referenceMiB;
    }
}

int SettingManager::getMemoryLevelLowEnter()
{
    return m_memoryLevelLowEnter;
}

int SettingManager::getMemoryLevelLowExit()
{
    return m_memoryLevelLowExit;
}

int SettingManager::getMemoryLevelCriticalEnter()
{
    return m_memoryLevelCriticalEnter;
}

int SettingManager::getMemoryLevelCriticalExit()
{
    return m_memoryLevelCriticalExit;
}

bool SettingManager::getSingleAppPolicy()
{
    return m_SingleAppPolicy;
}

bool SettingManager::getSessionEnabled()
{
    return m_SessionEnabled;
}

int SettingManager::loadSetting()
{
    // From build environment
    initEnv();

    return 0;
}
