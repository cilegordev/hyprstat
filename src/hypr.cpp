#include "hypr.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <json/json.h>
#include <memory>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int connectUnix(const std::string& path) {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path))
        return -1;
    memcpy(addr.sun_path, path.c_str(), path.size());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd >= 0 && ::connect(fd, (sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static Json::Value parseJson(const std::string& s) {
    Json::Value             v;
    Json::CharReaderBuilder b;
    std::string             err;
    std::unique_ptr<Json::CharReader> r(b.newCharReader());
    if (!r->parse(s.data(), s.data() + s.size(), &v, &err))
        return Json::Value();
    return v;
}

bool Hypr::connect() {
    const char* sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    const char* run = getenv("XDG_RUNTIME_DIR");
    if (!sig || !run) {
        fprintf(stderr, "hyprstat: HYPRLAND_INSTANCE_SIGNATURE/XDG_RUNTIME_DIR not set; run this from inside Hyprland\n");
        return false;
    }
    m_dir     = std::string(run) + "/hypr/" + sig;
    m_eventFd = connectUnix(m_dir + "/.socket2.sock");
    if (m_eventFd < 0)
        fprintf(stderr, "hyprstat: failed to connect to %s/.socket2.sock\n", m_dir.c_str());
    return m_eventFd >= 0;
}

std::string Hypr::request(const std::string& cmd) const {
    const int fd = connectUnix(m_dir + "/.socket.sock");
    if (fd < 0)
        return "";
    timeval tv{1, 0}; // never hang the bar
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    std::string reply;
    if (write(fd, cmd.data(), cmd.size()) == (ssize_t)cmd.size()) {
        char    buf[8192];
        ssize_t n;
        while ((n = read(fd, buf, sizeof(buf))) > 0)
            reply.append(buf, n);
    }
    close(fd);
    return reply;
}

void Hypr::dispatch(const std::string& args, const std::string& monitor) const {
    bool focus = false;
    for (auto& m : state.monitors)
        if (m.name == monitor && !m.focused)
            focus = true;
    if (focus)
        request("dispatch focusmonitor " + monitor);
    request("dispatch " + args);
}

bool Hypr::readEvents(bool& dirty, bool& reloaded) {
    char          buf[4096];
    const ssize_t n = recv(m_eventFd, buf, sizeof(buf), MSG_DONTWAIT);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR))
        return false;
    if (n < 0)
        return true;
    m_buffer.append(buf, n);
    for (size_t nl; (nl = m_buffer.find('\n')) != std::string::npos;) {
        const std::string line = m_buffer.substr(0, nl);
        m_buffer.erase(0, nl + 1);
        if (const auto sep = line.find(">>"); sep != std::string::npos)
            handleEvent(line.substr(0, sep), line.substr(sep + 2), dirty, reloaded);
    }
    return true;
}

void Hypr::handleEvent(const std::string& name, const std::string& data, bool& dirty, bool& reloaded) {
    static const std::set<std::string> REFRESH = {
        "workspace",      "workspacev2",      "focusedmon",     "createworkspace", "destroyworkspace", "moveworkspace",
        "renameworkspace", "activespecial",   "activewindow",   "activewindowv2",  "openwindow",       "closewindow",
        "movewindow",     "windowtitle",      "fullscreen",     "monitoradded",    "monitorremoved",   "activelayout"};
    if (name == "submap") {
        state.submap = data;
        dirty        = true;
    } else if (name == "urgent") {
        m_urgent.insert("0x" + data);
        dirty = true;
    } else if (name == "configreloaded")
        reloaded = dirty = true;
    else if (REFRESH.contains(name))
        dirty = true;
}

void Hypr::refresh() {
    const auto ws = parseJson(request("j/workspaces"));
    if (ws.isArray()) {
        state.workspaces.clear();
        for (auto& w : ws)
            state.workspaces.push_back({w["id"].asInt(), w["windows"].asInt(), w["name"].asString(), w["monitor"].asString(),
                                        w["lastwindowtitle"].asString(), w["hasfullscreen"].asBool(), "", w["lastwindow"].asString()});
        std::sort(state.workspaces.begin(), state.workspaces.end(), [](auto& a, auto& b) { return a.id < b.id; });
    }
    const auto mons = parseJson(request("j/monitors"));
    if (mons.isArray()) {
        state.monitors.clear();
        for (auto& m : mons)
            state.monitors.push_back(
                {m["name"].asString(), m["specialWorkspace"]["name"].asString(), m["activeWorkspace"]["id"].asInt(), m["focused"].asBool()});
    }
    const auto dev = parseJson(request("j/devices"));
    if (dev.isObject())
        for (auto& k : dev["keyboards"]) {
            const bool main = k["main"].asBool();
            if (main || state.keyboard.empty() || state.keyboard == k["name"].asString()) {
                state.keyboard = k["name"].asString();
                state.layout   = k["active_keymap"].asString();
            }
            if (main)
                break;
        }

    // Window classes (for the title icon) and urgency both come from the client list.
    state.urgentWorkspaces.clear();
    const auto clients = parseJson(request("j/clients"));
    if (!clients.isArray())
        return;
    for (auto& c : clients) {
        const auto addr = c["address"].asString();
        for (auto& w : state.workspaces)
            if (w.lastWindow == addr) {
                w.lastClass = c["class"].asString();
                if (w.lastClass.empty())
                    w.lastClass = c["initialClass"].asString();
            }
    }
    // Urgent: map window address to workspace, then remove it once focused or closed.
    if (m_urgent.empty())
        return;
    const auto focused = parseJson(request("j/activewindow"));
    if (focused.isObject())
        m_urgent.erase(focused["address"].asString());
    std::set<std::string> alive;
    for (auto& c : clients)
        if (const auto addr = c["address"].asString(); m_urgent.contains(addr)) {
            alive.insert(addr);
            state.urgentWorkspaces.insert(c["workspace"]["id"].asInt());
        }
    m_urgent = alive;
}

void Hypr::refreshStyle() {
    auto option = [&](const char* n) { return parseJson(request(std::string("j/getoption ") + n)); };
    auto& s     = state.style;
    s           = HyprStyle{};
    if (const auto v = option("decoration:rounding"); v.isObject())
        s.rounding = v["int"].asInt();
    if (const auto v = option("general:gaps_out"); v.isObject())
        sscanf(v["custom"].asString().c_str(), "%d %d %d %d", &s.gapTop, &s.gapRight, &s.gapBottom, &s.gapLeft);
    // Format: "ff33ccff ee00ff99 45deg"
    if (const auto v = option("general:col.active_border"); v.isObject()) {
        const std::string str = v["custom"].asString();
        std::vector<uint32_t> colors;
        for (size_t pos = 0; pos < str.size();) {
            auto end = str.find(' ', pos);
            end      = end == std::string::npos ? str.size() : end;
            const auto tok = str.substr(pos, end - pos);
            if (!tok.empty() && tok.find("deg") == std::string::npos)
                colors.push_back((uint32_t)strtoul(tok.c_str(), nullptr, 16));
            pos = end + 1;
        }
        if (!colors.empty()) {
            s.hasAccent = true;
            s.accent    = colors.front() | 0xff000000;
            s.accent2   = colors.back() | 0xff000000;
            s.borderColors = colors;
        }
    }
}
