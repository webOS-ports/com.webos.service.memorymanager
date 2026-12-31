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
# Run the unit tests under valgrind memcheck. Fails on any memory error and on
# any definite or indirect leak.
#
#   tests/hardening/run-valgrind.sh <build-dir> <recipe-sysroot>

set -eu

HERE="$(dirname "$0")"

exec "$HERE/run-tests.sh" "${1:?build dir}" "${2:?recipe sysroot}" \
    valgrind --error-exitcode=9 --leak-check=full --track-origins=yes \
             --show-leak-kinds=definite,indirect \
             --errors-for-leak-kinds=definite,indirect
