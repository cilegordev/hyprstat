#pragma once
#include <signal.h>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>

// hyprcapture status: $XDG_RUNTIME_DIR/hyprcapture.state holds "pid seconds since" (since = 0: paused)
struct Recorder {
    pid_t       pid    = 0; // 0 = not recording
    bool        paused = false;
    std::string time;

    static Recorder read() {
        Recorder    r;
        const char* dir = getenv("XDG_RUNTIME_DIR");
        std::ifstream f(std::string(dir ? dir : "/tmp") + "/hyprcapture.state");
        long pid = 0, total = 0, since = 0;
        if (!(f >> pid >> total >> since) || pid <= 1)
            return r;
        std::ifstream p("/proc/" + std::to_string(pid) + "/cmdline");
        std::string   part, cmd;
        while (std::getline(p, part, '\0'))
            cmd += part + " ";
        if (cmd.find("hyprcapture") == std::string::npos) // stale state file
            return r;
        r.pid    = pid;
        r.paused = since == 0;
        const long s = total + (since ? ::time(nullptr) - since : 0);
        char       buf[32];
        snprintf(buf, sizeof(buf), "%02ld:%02ld", s / 60, s % 60);
        r.time = buf;
        return r;
    }
};
