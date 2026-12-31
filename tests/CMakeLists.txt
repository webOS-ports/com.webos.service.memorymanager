# Copyright (c) 2026 Herman van Hazendonk <github.com@herrie.org>
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http:#www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# SPDX-License-Identifier: Apache-2.0

#
# Unit tests for memorymanager. Everything of the service is compiled in but
# its entry point and the file that talks to luna-service2, LunaConnector.cpp:
# tests/unit/FakeLuna.cpp stands in for that one, so no bus is needed and the
# tests run on the build host against the recipe sysroot as well as on a
# device.
#
# Off by default so ordinary image builds are unaffected:
#   cmake -DBUILD_TESTING=ON ...
#
# -DMEMORYMANAGER_SANITIZE=address,undefined (or thread) and
# -DMEMORYMANAGER_COVERAGE=ON instrument the test binary; see tests/README.md.

include(FindPkgConfig)

pkg_check_modules(GLIB2 REQUIRED glib-2.0)
pkg_check_modules(GIO_UNIX REQUIRED gio-unix-2.0)
pkg_check_modules(LUNASERVICE2 REQUIRED luna-service2)
pkg_check_modules(LUNASERVICE2CPP REQUIRED luna-service2++)
pkg_check_modules(PBNJSON_C REQUIRED pbnjson_c)
pkg_check_modules(PBNJSON_CPP REQUIRED pbnjson_cpp)
pkg_check_modules(PMLOG REQUIRED PmLogLib)
pkg_check_modules(PULSE REQUIRED libpulse libpulse-mainloop-glib libpulse-simple)
pkg_check_modules(GTEST REQUIRED gtest)
find_package(Boost REQUIRED COMPONENTS regex system filesystem)

add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/MMBus.c
    COMMAND gdbus-codegen --pragma-once
                          --generate-c-code MMBus
                          --c-namespace MMBus
                          --interface-prefix com.webos.MemoryManager1.
                          ${PROJECT_SOURCE_DIR}/files/dbus/MemoryManager1.xml
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS ${PROJECT_SOURCE_DIR}/files/dbus/MemoryManager1.xml
    COMMENT "Generate D-Bus 'MemoryManager1.xml' for the tests"
)

file(GLOB TEST_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/unit/*.cpp)
file(GLOB_RECURSE SRC_COMMON ${PROJECT_SOURCE_DIR}/src/common/*.cpp)
file(GLOB_RECURSE SRC_MEMORYMANAGER ${PROJECT_SOURCE_DIR}/src/memorymanager/*.cpp)

# The service's own sources, minus its entry point and the bus.
list(REMOVE_ITEM SRC_MEMORYMANAGER
    ${PROJECT_SOURCE_DIR}/src/memorymanager/Main.cpp
    ${PROJECT_SOURCE_DIR}/src/memorymanager/luna2/LunaConnector.cpp
)

add_executable(memorymanager-tests
    ${TEST_SOURCES}
    ${SRC_COMMON}
    ${SRC_MEMORYMANAGER}
    ${CMAKE_CURRENT_BINARY_DIR}/MMBus.c
)

target_include_directories(memorymanager-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/unit
    ${CMAKE_CURRENT_BINARY_DIR}
    ${PROJECT_BINARY_DIR}/Configured/src
    ${PROJECT_SOURCE_DIR}/src/memorymanager
    ${PROJECT_SOURCE_DIR}/src/common
    ${GLIB2_INCLUDE_DIRS}
    ${GIO_UNIX_INCLUDE_DIRS}
    ${LUNASERVICE2_INCLUDE_DIRS}
    ${LUNASERVICE2CPP_INCLUDE_DIRS}
    ${PBNJSON_C_INCLUDE_DIRS}
    ${PBNJSON_CPP_INCLUDE_DIRS}
    ${PMLOG_INCLUDE_DIRS}
    ${PULSE_INCLUDE_DIRS}
    ${GTEST_INCLUDE_DIRS}
    ${Boost_INCLUDE_DIRS}
)

set(MEMORYMANAGER_SANITIZE "" CACHE STRING "Sanitizers for the test binary, e.g. address,undefined")
option(MEMORYMANAGER_COVERAGE "Build the test binary with --coverage" OFF)

if(MEMORYMANAGER_SANITIZE)
    target_compile_options(memorymanager-tests PRIVATE
        -fsanitize=${MEMORYMANAGER_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=undefined -O1 -g)
    target_link_libraries(memorymanager-tests -fsanitize=${MEMORYMANAGER_SANITIZE})
endif()

if(MEMORYMANAGER_COVERAGE)
    # _FORTIFY_SOURCE, which the distro flags set, wants optimization and says so on every file
    target_compile_options(memorymanager-tests PRIVATE --coverage -O0 -g -U_FORTIFY_SOURCE)
    target_link_libraries(memorymanager-tests --coverage)
endif()

target_link_libraries(memorymanager-tests
    ${GIO_UNIX_LDFLAGS}
    ${GLIB2_LDFLAGS}
    ${LUNASERVICE2_LDFLAGS}
    ${LUNASERVICE2CPP_LDFLAGS}
    ${PMLOG_LDFLAGS}
    ${PULSE_LDFLAGS}
    ${Boost_LIBRARIES}
    ${PBNJSON_C_LDFLAGS}
    ${PBNJSON_CPP_LDFLAGS}
    ${GTEST_LDFLAGS}
    pthread
)

add_test(NAME memorymanager-unit COMMAND memorymanager-tests)
