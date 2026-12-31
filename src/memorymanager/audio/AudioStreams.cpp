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

#include "audio/AudioStreams.h"

#include <fstream>

#include "util/Logger.h"
#include "util/Number.h"

// PulseAudio starts after the memory manager, and it is restarted now and then.
// Try again soon for half a minute, then only every ten seconds.
static const guint QUICK_RECONNECT_SECONDS = 2;
static const int QUICK_RETRIES = 15;
static const guint RECONNECT_SECONDS = 10;

AudioStreams* AudioStreams::getInstance()
{
    static AudioStreams instance;
    return &instance;
}

AudioStreams::AudioStreams()
    : m_mainloop(nullptr),
      m_context(nullptr),
      m_reconnectTimer(0),
      m_ready(false),
      m_quickRetries(QUICK_RETRIES),
      m_refreshing(false),
      m_refreshAgain(false)
{
}

void AudioStreams::start(GMainLoop* loop)
{
    if (m_mainloop)
        return;

    m_mainloop = pa_glib_mainloop_new(g_main_loop_get_context(loop));
    if (!m_mainloop) {
        Logger::error("No PulseAudio main loop: apps that play are not told apart", "AudioStreams");
        return;
    }
    m_quickRetries = QUICK_RETRIES;
    onConnect(this);
}

void AudioStreams::dropContext()
{
    if (!m_context)
        return;

    pa_context_set_state_callback(m_context, nullptr, nullptr);
    pa_context_set_subscribe_callback(m_context, nullptr, nullptr);
    pa_context_disconnect(m_context);
    pa_context_unref(m_context);
    m_context = nullptr;
}

void AudioStreams::stop()
{
    if (m_reconnectTimer != 0) {
        g_source_remove(m_reconnectTimer);
        m_reconnectTimer = 0;
    }
    dropContext();
    if (m_mainloop) {
        pa_glib_mainloop_free(m_mainloop);
        m_mainloop = nullptr;
    }
    m_ready = false;
    m_refreshing = false;
    m_refreshAgain = false;
    m_found.clear();
    m_active.clear();
}

void AudioStreams::setActive(const map<int, string>& active)
{
    m_active = active;
}

void AudioStreams::reconnectLater()
{
    // A failed connect is reported by its result and by onState(): one timer for both.
    if (m_reconnectTimer != 0)
        return;

    if (m_ready) {
        m_ready = false;
        m_quickRetries = QUICK_RETRIES;
    }

    guint seconds = RECONNECT_SECONDS;
    if (m_quickRetries > 0) {
        // What played a moment ago most likely still does: keep the list for now.
        --m_quickRetries;
        seconds = QUICK_RECONNECT_SECONDS;
    } else {
        m_active.clear();
    }
    m_reconnectTimer = g_timeout_add_seconds(seconds, onConnect, this);
}

gboolean AudioStreams::onConnect(gpointer data)
{
    AudioStreams* self = static_cast<AudioStreams*>(data);

    self->m_reconnectTimer = 0;

    self->dropContext();
    self->m_context = pa_context_new(pa_glib_mainloop_get_api(self->m_mainloop), "memorymanager");
    if (!self->m_context) {
        self->reconnectLater();
        return G_SOURCE_REMOVE;
    }
    pa_context_set_state_callback(self->m_context, onState, self);
    if (pa_context_connect(self->m_context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0)
        self->reconnectLater();
    return G_SOURCE_REMOVE;
}

void AudioStreams::onState(pa_context* context, void* data)
{
    AudioStreams* self = static_cast<AudioStreams*>(data);

    switch (pa_context_get_state(context)) {
    case PA_CONTEXT_READY: {
        pa_context_set_subscribe_callback(context, onEvent, self);
        pa_operation* op = pa_context_subscribe(context,
            static_cast<pa_subscription_mask_t>(PA_SUBSCRIPTION_MASK_SINK_INPUT |
                                                PA_SUBSCRIPTION_MASK_SOURCE_OUTPUT),
            nullptr, nullptr);
        if (op)
            pa_operation_unref(op);
        self->m_ready = true;
        self->m_refreshing = false;
        self->refresh();
        break;
    }
    case PA_CONTEXT_FAILED:
    case PA_CONTEXT_TERMINATED:
        self->reconnectLater();
        break;
    default:
        break;
    }
}

void AudioStreams::onEvent(pa_context*, pa_subscription_event_type_t, uint32_t, void* data)
{
    static_cast<AudioStreams*>(data)->refresh();
}

void AudioStreams::refresh()
{
    if (m_refreshing) {
        m_refreshAgain = true;
        return;
    }
    m_refreshAgain = false;
    m_found.clear();
    pa_operation* op = pa_context_get_sink_input_info_list(m_context, onSinkInput, this);
    if (op) {
        m_refreshing = true;
        pa_operation_unref(op);
    }
}

void AudioStreams::onSinkInput(pa_context* context, const pa_sink_input_info* info, int eol, void* data)
{
    AudioStreams* self = static_cast<AudioStreams*>(data);

    if (eol == 0) {
        if (!info->corked)
            self->add(info->proplist);
        return;
    }
    if (eol < 0) {
        // The connection broke: this list is not complete.
        self->m_refreshing = false;
        return;
    }
    pa_operation* op = pa_context_get_source_output_info_list(context, onSourceOutput, self);
    if (op)
        pa_operation_unref(op);
    else
        self->m_refreshing = false;
}

void AudioStreams::onSourceOutput(pa_context*, const pa_source_output_info* info, int eol, void* data)
{
    AudioStreams* self = static_cast<AudioStreams*>(data);

    if (eol == 0) {
        if (!info->corked)
            self->add(info->proplist);
        return;
    }
    self->m_refreshing = false;
    if (eol < 0)
        return;     // the connection broke: this list is not complete
    self->m_active.swap(self->m_found);
    if (self->m_refreshAgain)
        self->refresh();
}

void AudioStreams::add(const pa_proplist* properties)
{
    const char* pid = pa_proplist_gets(properties, PA_PROP_APPLICATION_PROCESS_ID);
    const char* binary = pa_proplist_gets(properties, PA_PROP_APPLICATION_PROCESS_BINARY);
    int number = 0;

    // The client says this about itself: it need not be a number.
    if (pid && Number::parse(pid, number) && number > 0)
        m_found[number] = binary ? binary : "";
}

bool AudioStreams::isSameOrChild(int pid, const int ancestor)
{
    // An app may play from a process it started itself.
    for (int depth = 0; pid > 1 && depth < 16; ++depth) {
        if (pid == ancestor)
            return true;

        ifstream file("/proc/" + to_string(pid) + "/status");
        string line;
        int parent = 0;

        while (getline(file, line)) {
            if (line.compare(0, 5, "PPid:") != 0)
                continue;
            const size_t at = line.find_first_not_of(" \t", 5);
            if (at == string::npos || !Number::parse(line.substr(at), parent))
                parent = 0;
            break;
        }
        pid = parent;
    }
    return false;
}

bool AudioStreams::isActive(const int appPid, const string& appType) const
{
    for (const auto& stream : m_active) {
        if (appType == "web" && stream.second.find("WebAppMgr") != string::npos)
            return true;
        if (appPid > 1 && isSameOrChild(stream.first, appPid))
            return true;
    }
    return false;
}
