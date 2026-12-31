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
# Run a command with a private dbus-daemon for the tests that need a bus
# (tests/unit/test_dbus.cpp); they are skipped without one.
#
#   tests/hardening/run-with-dbus.sh tests/hardening/run-tests.sh <build-dir> <recipe-sysroot>

set -eu

DIR="$(mktemp -d)"
PID=
trap '[ -n "$PID" ] && kill "$PID" 2>/dev/null; rm -rf "$DIR"' EXIT

{
    echo '<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"'
    echo ' "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">'
    echo '<busconfig>'
    echo '  <type>session</type>'
    echo "  <listen>unix:path=$DIR/bus</listen>"
    echo '  <auth>EXTERNAL</auth>'
    echo '  <policy context="default">'
    echo '    <allow send_destination="*" eavesdrop="true"/>'
    echo '    <allow eavesdrop="true"/>'
    echo '    <allow own="*"/>'
    echo '  </policy>'
    echo '</busconfig>'
} > "$DIR/bus.conf"

dbus-daemon --config-file="$DIR/bus.conf" --nofork --print-address=3 3> "$DIR/address" &
PID=$!

i=0
while [ ! -s "$DIR/address" ] && [ "$i" -lt 50 ]; do
    sleep 0.1
    i=$((i + 1))
done

MEMORYMANAGER_TESTS_BUS="$(head -n 1 "$DIR/address")"
export MEMORYMANAGER_TESTS_BUS

"$@"
