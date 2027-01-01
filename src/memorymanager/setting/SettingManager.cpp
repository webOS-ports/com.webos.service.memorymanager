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
#include "util/Logger.h"
#include "util/Proc.h"

#include <glib.h>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <pbnjson.h>

#include "Environment.h"

bool SettingManager::m_SingleAppPolicy;
bool SettingManager::m_SessionEnabled;

int SettingManager::m_memoryLevelLowEnter;
int SettingManager::m_memoryLevelLowExit;
int SettingManager::m_memoryLevelCriticalEnter;
int SettingManager::m_memoryLevelCriticalExit;

set<string> SettingManager::m_keepAliveApps;
bool SettingManager::m_keepAliveLoaded = false;

void SettingManager::loadKeepAliveApps(const vector<string>& paths)
{
    // A later file is read last, and a list in it replaces the one before.
    m_keepAliveApps.clear();
    for (const string& path : paths) {
        GKeyFile* file = g_key_file_new();
        if (g_key_file_load_from_file(file, path.c_str(), G_KEY_FILE_NONE, NULL)) {
            gchar** list = g_key_file_get_string_list(file, "KeepAlive", "Applications", NULL, NULL);
            if (list) {
                m_keepAliveApps.clear();
                for (gchar** app = list; *app; ++app)
                    m_keepAliveApps.insert(*app);
                g_strfreev(list);
            }
        }
        g_key_file_free(file);
    }
    m_keepAliveLoaded = true;
}

bool SettingManager::isKeepAliveApp(const string& appId)
{
    // luna-platform.conf is read last, and a list in it replaces luna.conf's.
    if (!m_keepAliveLoaded)
        loadKeepAliveApps({ "/etc/palm/luna.conf", "/etc/palm/luna-platform.conf" });
    return m_keepAliveApps.count(appId) != 0;
}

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

    map<string, string> mInfo;
    Proc::getMemInfo(mInfo);
    scaleLevels(Proc::getMiB(mInfo, "MemTotal"));
}

/*
 * The levels initEnv() sets are absolute and suit a device with 2 GiB or more.
 * On a smaller one they are most of what is ever available: an 824 MiB tablet
 * with its UI up has about 350 MiB available, so it sits in "low" for good, and
 * requireMemory then refuses every launch with "Failed to reclaim required
 * memory". Scale them with the memory the device has.
 */
void SettingManager::scaleLevels(long totalMiB)
{
    const long referenceMiB = 2048;

    if (totalMiB <= 0 || totalMiB >= referenceMiB)
        return;

    m_memoryLevelLowEnter = static_cast<int>(m_memoryLevelLowEnter * totalMiB / referenceMiB);
    m_memoryLevelLowExit = static_cast<int>(m_memoryLevelLowExit * totalMiB / referenceMiB);
    m_memoryLevelCriticalEnter = static_cast<int>(m_memoryLevelCriticalEnter * totalMiB / referenceMiB);
    m_memoryLevelCriticalExit = static_cast<int>(m_memoryLevelCriticalExit * totalMiB / referenceMiB);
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
