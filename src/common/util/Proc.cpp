// Copyright (c) 2018-2020 LG Electronics, Inc.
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

#include "Proc.h"
#include "Logger.h"
#include "Number.h"

#include <iostream>
#include <sstream>
#include <string>

#define LOG_NAME "PROC"

string Proc::s_memInfoPath = "/proc/meminfo";

void Proc::setMemInfoPath(const string& path)
{
    s_memInfoPath = path;
}

void Proc::parseKeyValues(istream& in, map<string, string>& out)
{
    std::string line;
    while (std::getline(in, line))
    {
        std::string::size_type key_pos = line.find_first_not_of(' ');
        std::string::size_type key_end = line.find(':');
        if (key_pos == std::string::npos || key_end == std::string::npos || key_end <= key_pos)
            continue;

        std::string::size_type val_pos = line.find_first_not_of(" \t", key_end + 1);
        if (val_pos == std::string::npos)
            continue;
        std::string::size_type val_end = line.find_first_of(" \t", val_pos);

        /* Assign, do not insert: a caller refreshing its map must see the new value. */
        out[line.substr(key_pos, key_end - key_pos)] = line.substr(val_pos, val_end - val_pos);
    }
}

void Proc::getMemInfo(map<string, string>& mInfo)
{
    mInfo.clear();

    std::ifstream ifs(s_memInfoPath);
    if (!ifs.is_open())
        return;

    parseKeyValues(ifs, mInfo);
}

long Proc::getMiB(const map<string, string>& mInfo, const string& key, long fallback)
{
    auto it = mInfo.find(key);
    long kb = 0;

    if (it == mInfo.end() || !Number::parse(it->second, kb) || kb < 0)
        return fallback;

    return kb / 1024;
}

long Proc::getAvailableMiB(const map<string, string>& mInfo)
{
    long available = getMiB(mInfo, "MemAvailable", -1);

    if (available >= 0)
        return available;

    return getMiB(mInfo, "MemFree") + getMiB(mInfo, "Buffers") + getMiB(mInfo, "Cached");
}

bool Proc::getSmapsRollup(const int pid, map<string, string>& smaps_rollup)
{
    string file = "/proc/" + to_string(pid) + "/smaps_rollup";
    std::ifstream ifs(file);

    if (!ifs.is_open())
        return false;

    /* The first line of smaps_rollup is the address range, not a key and a value */
    std::string line;
    std::getline(ifs, line);

    smaps_rollup.clear();
    parseKeyValues(ifs, smaps_rollup);

    return true;
}
