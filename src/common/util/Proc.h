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

#ifndef UTIL_PROC_H_
#define UTIL_PROC_H_

#include <iostream>
#include <fstream>
#include <map>

using namespace std;

class Proc {
public:
    Proc() {}
    virtual ~Proc() {}

    /* Replaces what mInfo held, so a map can be refreshed by calling this again. */
    static void getMemInfo(map<string, string>& mInfo);
    static bool getSmapsRollup(const int pid, map<string, string>& smaps_rollup);

    /* "Key:   value unit" lines, as in /proc/meminfo. Lines of another shape are skipped. */
    static void parseKeyValues(istream& in, map<string, string>& out);

    /* The kB value of key in MiB, or fallback if it is absent or not a number. */
    static long getMiB(const map<string, string>& mInfo, const string& key, long fallback = 0);

    /*
     * MemAvailable in MiB. Kernels older than 3.14 do not report it; for those
     * it is estimated as MemFree + Buffers + Cached.
     */
    static long getAvailableMiB(const map<string, string>& mInfo);

    /* The file getMemInfo() reads. Only the unit tests point it elsewhere. */
    static void setMemInfoPath(const string& path);

private:
    static string s_memInfoPath;
};

#endif /* UTIL_PROC_H_ */
