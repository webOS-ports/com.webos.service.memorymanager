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

#include <fstream>
#include <list>
#include <map>
#include <string>

#include <boost/filesystem.hpp>
#include <unistd.h>

#include "util/Cgroup.h"

using std::list;
using std::map;
using std::string;

namespace {

class CgroupTree : public ::testing::Test {
protected:
    void SetUp() override
    {
        m_root = ::testing::TempDir() + "memorymanager-cgroup-" + std::to_string(getpid());
        boost::filesystem::remove_all(m_root);
        boost::filesystem::create_directories(m_root + "/sam.service");
        boost::filesystem::create_directories(m_root + "/nested/webapp-mgr.service");
        boost::filesystem::create_directories(m_root + "/empty.service");
    }

    void TearDown() override
    {
        boost::filesystem::remove_all(m_root);
    }

    void procs(const string& dir, const string& content)
    {
        std::ofstream out(m_root + dir + "/cgroup.procs");
        out << content;
    }

    string m_root;
};

}

TEST_F(CgroupTree, CollectsPidsByDirectoryName)
{
    procs("", "1\n");
    procs("/sam.service", "100\n101\n");
    procs("/nested", "");
    procs("/nested/webapp-mgr.service", "200\n");
    /* empty.service has no cgroup.procs: logged, not fatal */

    map<string, list<int>> pids;
    Cgroup::iterateDir(pids, m_root);

    EXPECT_EQ((list<int>{100, 101}), pids["sam.service"]);
    EXPECT_EQ((list<int>{200}), pids["webapp-mgr.service"]);
    EXPECT_EQ(0u, pids.count("empty.service"));
    EXPECT_EQ(0u, pids.count("nested"));
}

/* std::stoi() on such a line ended the service */
TEST_F(CgroupTree, SkipsLinesThatAreNotAPid)
{
    procs("/sam.service", "100\n\nnot-a-pid\n12x\n99999999999999999999\n101\n");

    map<string, list<int>> pids;
    EXPECT_NO_THROW(Cgroup::iterateDir(pids, m_root));

    EXPECT_EQ((list<int>{100, 101}), pids["sam.service"]);
}

/* directory_iterator threw for a cgroup that is not there */
TEST(Cgroup, ADirectoryThatIsNotThereIsNotAnError)
{
    map<string, list<int>> pids;

    EXPECT_NO_THROW(Cgroup::iterateDir(pids, "/nonexistent/memorymanager/cgroup"));
    EXPECT_TRUE(pids.empty());
}

TEST(Cgroup, GeneratesThePathOfASession)
{
    EXPECT_EQ("/sys/fs/cgroup/unified/system.slice", Cgroup::generatePath(true, "0"));
    EXPECT_EQ("/sys/fs/cgroup/unified/user.slice/user-5001.slice/user@5001.service",
              Cgroup::generatePath(false, "5001"));

    Cgroup c;
    (void)c;
}
