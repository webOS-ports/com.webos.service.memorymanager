# memorymanager test and hardening harness

## Unit tests (`tests/unit/`)

A gtest binary, `memorymanager-tests`, built with the component:

    cmake -DBUILD_TESTING=ON ...
    ninja memorymanager-tests

It compiles every source of the service except its entry point (`Main.cpp`)
and the one file that talks to luna-service2 (`luna2/LunaConnector.cpp`).
`FakeLuna.cpp` stands in for that file: it records what the service would have
sent and answers its calls, so no ls-hubd is needed and the handlers can be
fed any payload. PulseAudio is not faked: the tests point the service at a
server address that does not exist, and say themselves what plays. The callbacks the bus calls are thin wrappers around
`handle...()` functions that take the parsed payload; the tests call those.

What they pin, by file:

| File | Covers |
| --- | --- |
| `test_number.cpp` | text that is not a number never throws |
| `test_proc.cpp` | `/proc/meminfo` parsing, lines of another shape, a map read into twice, `MemAvailable` on old kernels |
| `test_cgroup.cpp` | the cgroup walk: missing directories, lines that are not a pid |
| `test_setting.cpp` | the memory levels and their scaling on a device below 2 GiB; the `[KeepAlive]` list of luna.conf |
| `test_runtime.cpp` | which app is closed: in the background for longest, one at a time, waiting until its process is gone (a zombie counts as gone), never one that plays or records; stop/foreground/background events |
| `test_sam.cpp` | SAM's `running`, `getAppLifeEvents` and `getForegroundAppInfo` payloads, hostile ones included; the system UI and keep-alive apps left out; subscribing again when SAM restarts |
| `test_audio.cpp` | which app a stream belongs to; starting and stopping without a server; with `MEMORYMANAGER_TESTS_PULSE`, a real stream that plays, records and stops |
| `test_session.cpp` | the session list, the uid lookup |
| `test_memorymanager.cpp` | level changes and their announcements, the monitor tick, the content of `getMemoryStatus`, `requireMemory`: what it closes, when it stops, and what it answers when nothing is left or the time is up |
| `test_lifecycle.cpp` | the service made, used, ended and made again in one process |
| `test_dbus.cpp` | the `MemoryPressured` D-Bus signal (needs a bus, see below) |
| `test_util.cpp` | `JValueUtil`, `Logger` |

Not covered by them: `LunaConnector.cpp` (the luna-service2 calls, and the
request handlers `requireMemory`, `getMemoryStatus` and `getManagerEvent` that
sit around `MemoryManager`), `Main.cpp`, and the `memstay` tool. Those need a
device or an image with ls-hubd. Losing the connection to PulseAudio and
getting it back needs a server that can be restarted.

Some tests start `/bin/sleep` as the process of an app, and the ones about
`requireMemory` running out of time take the four seconds it has, twice.

## Running them (`tests/hardening/`)

On the build host the corei7-64 build runs against its recipe sysroot:

    tests/hardening/run-tests.sh <build-dir> <recipe-sysroot>
    tests/hardening/run-valgrind.sh <build-dir> <recipe-sysroot>
    tests/hardening/run-with-dbus.sh tests/hardening/run-tests.sh <build-dir> <recipe-sysroot>

`run-with-dbus.sh` starts a private dbus-daemon and points the tests at it;
without it `test_dbus.cpp` is skipped and the service is tested as on a device
that has no system bus.

For the one test that needs an audio server, name one that speaks PulseAudio's
protocol, such as the build host's own. The test plays and records a moment of
silence on it:

    MEMORYMANAGER_TESTS_PULSE=unix:/run/user/$(id -u)/pulse/native \
        tests/hardening/run-tests.sh <build-dir> <recipe-sysroot>

On a device, copy the binary of its architecture over and run it there.

## Sanitizers and coverage

    cmake -DBUILD_TESTING=ON -DMEMORYMANAGER_SANITIZE=address,undefined ...
    cmake -DBUILD_TESTING=ON -DMEMORYMANAGER_SANITIZE=thread ...
    cmake -DBUILD_TESTING=ON -DMEMORYMANAGER_COVERAGE=ON ...

The image toolchain ships no sanitizer runtimes. Build these variants with the
host's GCC or Clang, pointed at the recipe sysroot (`--sysroot`), and run them
with `run-tests.sh` as above. A GCC build links the runtimes dynamically: give
their directory in `SANITIZER_LIBS`. A ThreadSanitizer build is run with
`setarch x86_64 -R` as the wrapper.

Leak detection is on by default with AddressSanitizer, and it means something
here: the test environment ends the service through its destructors.
