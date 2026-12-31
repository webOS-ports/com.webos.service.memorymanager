#!/bin/sh
# Copyright (c) 2026 Herman van Hazendonk <github.com@herrie.org>
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# SPDX-License-Identifier: Apache-2.0
#
# Run the unit tests on the build host, against the x86-64 recipe sysroot of
# an OE workdir, so that the libraries of the image are the ones exercised.
#
#   tests/hardening/run-tests.sh <build-dir> <recipe-sysroot> [wrapper...]
#
# <build-dir> is a corei7-64 cmake build configured with -DBUILD_TESTING=ON,
# <recipe-sysroot> that workdir's recipe-sysroot. Anything after them is put
# in front of the command, e.g. "setarch x86_64 -R" for a ThreadSanitizer
# build, which otherwise re-executes itself without the sysroot's loader.
#
# SANITIZER_LIBS names a directory with the sanitizer runtimes of the compiler
# the tests were built with, for a build that links them dynamically (GCC).
# GTEST_ARGS is handed to the test binary. MEMORYMANAGER_TESTS_PULSE names an
# audio server for the test that needs one; see tests/README.md.

set -eu

BUILD="${1:?build dir}"
SYSROOT="${2:?recipe sysroot}"
shift 2

# shellcheck disable=SC2086
exec "$@" "$SYSROOT/usr/lib/ld-linux-x86-64.so.2" \
    --library-path "${SANITIZER_LIBS:+$SANITIZER_LIBS:}$SYSROOT/usr/lib:$SYSROOT/usr/lib/pulseaudio" \
    "$BUILD/tests/memorymanager-tests" ${GTEST_ARGS:-}
