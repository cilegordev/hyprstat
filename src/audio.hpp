#pragma once
#include <atomic>
#include <pulse/pulseaudio.h>
#include <string>

// Default sink volume via libpulse (works with PulseAudio and pipewire-pulse).
class Audio {
  public:
    ~Audio();
    void start();        // safe to call again to reconnect
    void toggleMute(bool input = false);
    void change(int deltaPercent, bool input = false);
    void set(int percent, bool input = false);
    int  mic() const { return m_micVolume; } // -1 = no microphone
    bool micMuted() const { return m_micMuted; }
    int  fd() const { return m_fd; }
    int  volume() const { return m_volume; } // -1 = not available
    bool muted() const { return m_muted; }

  private:
    void                  notify();
    void                  query();
    pa_threaded_mainloop* m_loop = nullptr;
    pa_context*           m_ctx  = nullptr;
    std::string           m_sink, m_source;
    pa_cvolume            m_cvolume{}, m_micCvolume{};
    std::atomic<int>      m_micVolume{-1};
    std::atomic<bool>     m_micMuted{false};
    std::atomic<int>      m_volume{-1};
    std::atomic<bool>     m_muted{false};
    int                   m_fd = -1;
};
