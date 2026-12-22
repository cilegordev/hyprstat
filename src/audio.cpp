#include "audio.hpp"
#include <algorithm>
#include <sys/eventfd.h>
#include <unistd.h>

static void done(pa_operation* op) {
    if (op)
        pa_operation_unref(op);
}

Audio::~Audio() {
    if (m_loop)
        pa_threaded_mainloop_stop(m_loop);
    if (m_ctx) {
        pa_context_disconnect(m_ctx);
        pa_context_unref(m_ctx);
    }
    if (m_loop)
        pa_threaded_mainloop_free(m_loop);
    if (m_fd >= 0)
        close(m_fd);
}

void Audio::notify() {
    const uint64_t one = 1;
    [[maybe_unused]] auto n = write(m_fd, &one, sizeof(one));
}

void Audio::query() {
    done(pa_context_get_server_info(
        m_ctx,
        [](pa_context* c, const pa_server_info* i, void* d) {
            auto* self = (Audio*)d;
            if (i && i->default_source_name) {
                self->m_source = i->default_source_name;
                done(pa_context_get_source_info_by_name(
                    c, i->default_source_name,
                    [](pa_context*, const pa_source_info* s, int eol, void* d) {
                        auto* self = (Audio*)d;
                        if (eol || !s)
                            return;
                        self->m_micCvolume = s->volume;
                        self->m_micMuted   = s->mute;
                        // a speaker monitor is not a microphone
                        self->m_micVolume = s->monitor_of_sink != PA_INVALID_INDEX
                                                ? -1
                                                : (int)((pa_cvolume_avg(&s->volume) * 100ULL + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM);
                        self->notify();
                    },
                    d));
            }
            if (!i || !i->default_sink_name)
                return;
            self->m_sink = i->default_sink_name;
            done(pa_context_get_sink_info_by_name(
                c, i->default_sink_name,
                [](pa_context*, const pa_sink_info* s, int eol, void* d) {
                    auto* self = (Audio*)d;
                    if (eol || !s)
                        return;
                    self->m_cvolume = s->volume;
                    self->m_muted   = s->mute;
                    self->m_volume  = (int)((pa_cvolume_avg(&s->volume) * 100ULL + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM);
                    self->notify();
                },
                d));
        },
        this));
}

void Audio::start() {
    if (m_fd < 0)
        m_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (!m_loop) {
        m_loop = pa_threaded_mainloop_new();
        pa_threaded_mainloop_start(m_loop);
    }
    pa_threaded_mainloop_lock(m_loop);
    if (m_ctx && PA_CONTEXT_IS_GOOD(pa_context_get_state(m_ctx))) {
        pa_threaded_mainloop_unlock(m_loop);
        return;
    }
    if (m_ctx)
        pa_context_unref(m_ctx);
    m_ctx = pa_context_new(pa_threaded_mainloop_get_api(m_loop), "hyprstat");
    pa_context_set_state_callback(
        m_ctx,
        [](pa_context* c, void* d) {
            auto* self = (Audio*)d;
            if (pa_context_get_state(c) == PA_CONTEXT_READY) {
                pa_context_set_subscribe_callback(
                    c, [](pa_context*, pa_subscription_event_type_t, uint32_t, void* d) { ((Audio*)d)->query(); }, d);
                done(pa_context_subscribe(c, (pa_subscription_mask_t)(PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SOURCE | PA_SUBSCRIPTION_MASK_SERVER), nullptr, nullptr));
                self->query();
            } else if (!PA_CONTEXT_IS_GOOD(pa_context_get_state(c))) {
                self->m_volume = self->m_micVolume = -1;
                self->notify();
            }
        },
        this);
    pa_context_connect(m_ctx, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr);
    pa_threaded_mainloop_unlock(m_loop);
}

void Audio::toggleMute(bool input) {
    if (!m_loop || (input ? m_micVolume : m_volume) < 0)
        return;
    pa_threaded_mainloop_lock(m_loop);
    if (input)
        done(pa_context_set_source_mute_by_name(m_ctx, m_source.c_str(), !m_micMuted, nullptr, nullptr));
    else
        done(pa_context_set_sink_mute_by_name(m_ctx, m_sink.c_str(), !m_muted, nullptr, nullptr));
    pa_threaded_mainloop_unlock(m_loop);
}

void Audio::change(int delta, bool input) {
    set((input ? m_micVolume : m_volume) + delta, input);
}

void Audio::set(int percent, bool input) {
    auto& current = input ? m_micVolume : m_volume;
    if (!m_loop || current < 0)
        return;
    pa_threaded_mainloop_lock(m_loop);
    const int   pct = std::clamp(percent, 0, 100);
    pa_cvolume& v   = input ? m_micCvolume : m_cvolume;
    pa_cvolume_scale(&v, (pa_volume_t)(PA_VOLUME_NORM * (uint64_t)pct / 100)); // keep the balance
    current = pct;
    if (input)
        done(pa_context_set_source_volume_by_name(m_ctx, m_source.c_str(), &v, nullptr, nullptr));
    else
        done(pa_context_set_sink_volume_by_name(m_ctx, m_sink.c_str(), &v, nullptr, nullptr));
    pa_threaded_mainloop_unlock(m_loop);
    notify();
}
