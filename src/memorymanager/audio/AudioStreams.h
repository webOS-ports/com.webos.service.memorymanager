// Copyright (c) 2026 webOS Ports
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

#ifndef AUDIO_AUDIOSTREAMS_H_
#define AUDIO_AUDIOSTREAMS_H_

#include <map>
#include <string>

#include <glib.h>
#include <pulse/pulseaudio.h>
#include <pulse/glib-mainloop.h>

using namespace std;

// Which processes play or record right now, as PulseAudio tells it.
// A paused player is corked, and does not count.
// While PulseAudio restarts the last answer stands, for half a minute at most.
class AudioStreams {
public:
    static AudioStreams* getInstance();

    // Both may be called again: the service is started and ended more than once
    // in one process by its tests.
    void start(GMainLoop* loop);
    void stop();

    // What plays or records, as if PulseAudio had said so. For tests.
    void setActive(const map<int, string>& active);

    // Web apps play through WebAppMgr, so which of them it is cannot be told:
    // while it plays, this is true for all of them.
    bool isActive(const int appPid, const string& appType) const;

private:
    AudioStreams();

    static gboolean onConnect(gpointer data);
    static void onState(pa_context* context, void* data);
    static void onEvent(pa_context* context, pa_subscription_event_type_t type,
                        uint32_t index, void* data);
    static void onSinkInput(pa_context* context, const pa_sink_input_info* info,
                            int eol, void* data);
    static void onSourceOutput(pa_context* context, const pa_source_output_info* info,
                               int eol, void* data);

    void refresh();
    void reconnectLater();
    void add(const pa_proplist* properties);
    void dropContext();
    static bool isSameOrChild(int pid, const int ancestor);

    pa_glib_mainloop* m_mainloop;
    pa_context* m_context;
    guint m_reconnectTimer;
    bool m_ready;               // connected, and the list is PulseAudio's own
    int m_quickRetries;         // how often to still try again soon
    bool m_refreshing;
    bool m_refreshAgain;
    map<int, string> m_found;    // being collected
    map<int, string> m_active;   // pid and binary name
};

#endif /* AUDIO_AUDIOSTREAMS_H_ */
