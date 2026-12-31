#include "appicon.hpp"
#include "audio.hpp"
#include "menu.hpp"
#include "notify.hpp"
#include "wayland.hpp"
#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <linux/input-event-codes.h>
#include <map>
#include <poll.h>
#include <sstream>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include "recorder.hpp"
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

// Is the first program of the command available in PATH?
static bool hasCommand(const std::string& command) {
    const std::string name = command.substr(0, command.find(' '));
    if (name.empty())
        return false;
    if (name.find('/') != std::string::npos)
        return access(name.c_str(), X_OK) == 0;
    const char*       env = getenv("PATH");
    std::stringstream ss(env ? env : "/usr/bin");
    for (std::string dir; std::getline(ss, dir, ':');)
        if (access((dir + "/" + name).c_str(), X_OK) == 0)
            return true;
    return false;
}

int main(int argc, char** argv) {
    std::string configPath = Config::defaultPath();
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if ((a == "-c" || a == "--config") && i + 1 < argc)
            configPath = argv[++i];
        else {
            printf("usage: hyprstat [-c FILE]\n");
            return a == "-h" || a == "--help" ? 0 : 1;
        }
    }

    Config  config = Config::load(configPath);
    Hypr    hypr;
    Wayland wl;
    System  sys;
    Audio   audio;
    Tray      tray;
    MenuState menu;
    Notifications               notes;
    Wifi                        wifi;
    std::map<std::string, Icon> iconCache;
    // SVGs have different padding (RAM icons fill the box, cpufreq leaves lots of space). The reference size is
    // computed from ALL variants of one family (volume/battery/cpu levels...), so icons look uniform and do not
    // change size when the level changes.
    using Ink = std::array<double, 4>;
    std::map<std::string, Ink> inkCache;
    auto loadIcon = [&](const std::string& name) -> Icon {
        auto f = iconCache.find(name);
        if (f == iconCache.end())
            f = iconCache.emplace(name, tray.findIcon(name, "")).first;
        return f->second;
    };
    auto variants = [](const std::string& name) {
        static const std::vector<std::pair<std::string, std::vector<std::string>>> V = {
            {"{cpu}", {"", "-25", "-50", "-75", "-100"}},
            {"{volume}", {"low", "medium", "high"}},
            {"{signal}", {"none", "weak", "ok", "good", "excellent"}},
            {"{level}", {"0", "10", "20", "30", "40", "50", "60", "70", "80", "90", "100"}}};
        std::vector<std::string> out{name};
        for (auto& [token, values] : V) {
            std::vector<std::string> next;
            for (auto& n : out) {
                const auto p = n.find(token);
                if (p == std::string::npos)
                    next.push_back(n);
                else
                    for (auto& v : values) {
                        std::string copy = n;
                        copy.replace(p, token.size(), v);
                        next.push_back(copy);
                    }
            }
            out = next;
        }
        return out;
    };
    auto names = [&](const std::string& kind) {
        std::vector<std::string> out;
        if (const auto l = config.icons.find(kind); l != config.icons.end()) {
            std::stringstream ss(l->second);
            for (std::string n; std::getline(ss, n, ',');) {
                n.erase(0, n.find_first_not_of(' '));
                n.erase(n.find_last_not_of(' ') + 1);
                if (!n.empty())
                    out.push_back(n);
            }
        }
        return out;
    };
    auto groupOf = [](const std::string& kind) -> std::string {
        for (const char* g : {"volume", "battery", "notification", "microphone", "wifi", "brightness", "net"})
            if (kind.starts_with(g))
                return g;
        return kind;
    };
    auto inkOf = [&](const std::string& kind) -> Ink {
        const std::string group = groupOf(kind);
        if (const auto f = inkCache.find(group); f != inkCache.end())
            return f->second;
        Ink  box{1e9, 1e9, -1e9, -1e9};
        bool any = false;
        for (auto& [k, list] : config.icons) {
            if (groupOf(k) != group)
                continue;
            for (auto& tmpl : names(k)) { // use the first template present in the theme
                bool found = false;
                for (auto& name : variants(tmpl))
                    if (const Icon i = loadIcon(name)) {
                        double b[4];
                        if (surfaceInk(i.get(), b)) {
                            box   = {std::min(box[0], b[0]), std::min(box[1], b[1]), std::max(box[2], b[2]), std::max(box[3], b[3])};
                            any   = true;
                        }
                        found = true;
                    }
                if (found)
                    break;
            }
        }
        return inkCache[group] = any ? box : Ink{};
    };
    auto themeIcon = [&](const std::string& kind, int level, bool& symbolic, Ink& ink) -> Icon {
        static const char* SIGNAL[] = {"none", "weak", "ok", "good", "excellent"};
        for (std::string name : names(kind)) {
            if (const auto p = name.find("{cpu}"); p != std::string::npos)
                name.replace(p, 5, level >= 100 ? "-100" : level >= 75 ? "-75" : level >= 50 ? "-50" : level >= 25 ? "-25" : "");
            if (const auto p = name.find("{volume}"); p != std::string::npos)
                name.replace(p, 8, level >= 67 ? "high" : level >= 34 ? "medium" : "low");
            if (const auto p = name.find("{signal}"); p != std::string::npos)
                name.replace(p, 8, SIGNAL[std::clamp(level, 0, 4)]);
            if (const auto p = name.find("{level}"); p != std::string::npos)
                name.replace(p, 7, std::to_string((level + 5) / 10 * 10));
            if (const Icon icon = loadIcon(name)) {
                symbolic = name.ends_with("-symbolic");
                ink      = inkOf(kind);
                return icon;
            }
        }
        return {};
    };
    std::map<std::string, Icon> appIcons; // window class to icon
    auto appIcon = [&](const std::string& cls) -> Icon {
        if (const auto f = appIcons.find(cls); f != appIcons.end())
            return f->second;
        Icon icon;
        for (auto& name : appIconNames(cls))
            if ((icon = loadIcon(name)))
                break;
        return appIcons[cls] = icon;
    };
    bool    clockAlt = false;

    std::string glowOutput; // monitor whose bar is glowing
    double      glow = 0;
    wl.draw = [&](cairo_t* cr, int w, int h, const std::string& output) {
        return drawBar(cr, w, h, output, {config, hypr.state, sys.info, audio.volume(), audio.muted(), clockAlt, tray.items, notes.silent(), wifi, themeIcon, appIcon,
                                        output == glowOutput ? glow : 0,
                                        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() * 220});
    };
    wl.drawMenu = [&](cairo_t* cr, int w, int h) {
        const auto&  g   = wl.geometry;
        const double atY = g.atBottom ? h - g.bottom - g.height - 4 : g.top + g.height + 4;
        if (menu.wifi)
            return drawWifiPanel(cr, w, h, config, hypr.state.style, menu, wifi, atY, g.atBottom);
        if (menu.light)
            return drawBrightnessPanel(cr, w, config, hypr.state.style, menu, std::max(sys.info.brightness, 0),
                                       {0, 0, false, false, false, themeIcon}, atY, g.atBottom);
        if (menu.audio)
            return drawAudioPanel(cr, w, h, config, hypr.state.style, menu,
                                  {audio.volume(), audio.mic(), audio.muted(), audio.micMuted(), hasCommand(config.mixer), themeIcon}, atY,
                                  g.atBottom);
        return drawMenu(cr, w, h, config, hypr.state.style, menu, atY, g.atBottom);
    };
    wl.drawPopup = [&](cairo_t* cr, int w, int h) { return drawPopups(cr, w, h, config, hypr.state.style, notes.list); };
    auto syncPopups = [&] {
        std::string focused;
        for (auto& m : hypr.state.monitors)
            if (m.focused)
                focused = m.name;
        const auto [w, h] = popupSize(config, notes.list);
        wl.showPopups(focused, w, notes.list.empty() ? 0 : h);
    };
    wl.menuClosed = [&] {
        wifi.cancelPassword();
        menu = MenuState{};
    };
    auto submit = [&] {
        if (menu.hidden && wifi.asking.empty()) {
            if (menu.input.empty())
                return;
            wifi.connectHidden(menu.input);
            menu.hidden = false;
        } else {
            if (menu.input.size() < 8)
                return;
            wifi.answer(menu.input);
        }
        menu.input.clear();
        wl.redraw();
    };
    auto cancelInput = [&] {
        wifi.cancelPassword();
        menu.hidden = false;
        menu.input.clear();
        wl.redraw();
    };
    wl.key = [&](uint32_t sym, const std::string& utf8, bool ctrl) {
        if (!wl.menu || !menu.wifi)
            return;
        const bool typing = menu.hidden || !wifi.asking.empty();
        if (sym == XKB_KEY_Escape)
            typing ? cancelInput() : wl.closeMenu();
        else if (!typing)
            return;
        else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter)
            submit();
        else {
            if (ctrl && (sym == XKB_KEY_u || sym == XKB_KEY_U))
                menu.input.clear();
            else if (sym == XKB_KEY_BackSpace) {
                while (!menu.input.empty()) { // delete one whole UTF-8 character
                    const unsigned char last = menu.input.back();
                    menu.input.pop_back();
                    if ((last & 0xc0) != 0x80)
                        break;
                }
            } else if (!ctrl && !utf8.empty() && (unsigned char)utf8[0] >= 0x20 && utf8[0] != 0x7f && menu.input.size() < 63)
                menu.input += utf8;
            wl.redraw();
        }
    };
    wl.hover      = [&](const Hit& hit) {
        const bool row = hit.action == Action::MenuEntry || hit.action == Action::MenuSub || hit.action == Action::MenuBack;
        const int  id  = row ? std::stoi(hit.arg) : -1;
        if (id != menu.hover) {
            menu.hover = id;
            wl.render(*wl.menu);
        }
    };
    auto openMenu = [&](const std::string& output, const std::string& key, double x) {
        MenuItem root;
        if (!tray.loadMenu(key, root, true))
            return false;
        wl.openMenu(output);
        menu.key    = key;
        menu.root   = std::move(root);
        menu.anchor = x + wl.geometry.left;
        return true;
    };
    wl.drag = [&](const Hit& hit, double x) { // the hit area extends 8px past each end of the slider
        const int pct = (int)std::lround((x - hit.x - 8) / (hit.w - 16) * 100);
        if (hit.action == Action::BrightnessSlider)
            sys.setBrightness(pct);
        else
            audio.set(pct, hit.arg == "in");
        wl.redraw();
    };
    wl.click = [&](const std::string& output, const Hit& hit, uint32_t button) {
        switch (hit.action) {
            case Action::Notification:
                if (!hit.arg.empty()) { // click on a popup = close it
                    notes.close(std::stoul(hit.arg), 2);
                    syncPopups();
                } else if (button == BTN_LEFT && !wl.menu) {
                    notes.toggleSilent();
                    syncPopups();
                    wl.redraw();
                }
                return;
            case Action::Tray: {
                const auto f = tray.items.find(hit.arg);
                if (f == tray.items.end())
                    return;
                if (button == BTN_MIDDLE)
                    tray.call(hit.arg, "SecondaryActivate");
                else if (menu.key == hit.arg)
                    wl.closeMenu();
                else if (!openMenu(output, hit.arg, hit.x + hit.w / 2))
                    tray.call(hit.arg, button == BTN_RIGHT ? "ContextMenu" : "Activate");
                return;
            }
            case Action::MenuEntry:
                tray.menuClicked(menu.key, std::stoi(hit.arg));
                wl.closeMenu();
                return;
            case Action::MenuSub:
                menu.path.push_back(hit.label);
                menu.scroll = 0;
                wl.redraw();
                return;
            case Action::MenuBack:
                if (!menu.path.empty())
                    menu.path.pop_back();
                menu.scroll = 0;
                wl.redraw();
                return;
            case Action::MenuClose: wl.closeMenu(); return;
            case Action::Wifi:
                if (menu.wifi)
                    wl.closeMenu();
                else {
                    wifi.message.clear();
                    wl.openMenu(output, true);
                    menu.wifi   = true;
                    menu.anchor = hit.x + hit.w / 2 + wl.geometry.left;
                    wifi.scan();
                }
                return;
            case Action::WifiPower: wifi.setPowered(!wifi.powered); return;
            case Action::WifiNetwork:
            case Action::WifiForget: {
                const size_t i = std::stoul(hit.arg);
                if (i >= wifi.networks.size())
                    return;
                const WifiNetwork n = wifi.networks[i];
                if (hit.action == Action::WifiForget)
                    wifi.forget(n);
                else if (n.connected)
                    wifi.disconnect();
                else
                    wifi.connect(n);
                return;
            }
            case Action::WifiHidden:
                menu.hidden = true;
                menu.input.clear();
                wl.redraw();
                return;
            case Action::WifiSubmit: submit(); return;
            case Action::WifiCancel: cancelInput(); return;
            case Action::WifiReveal:
                menu.reveal = !menu.reveal;
                wl.redraw();
                return;
            case Action::AudioMute: audio.toggleMute(hit.arg == "in"); return;
            case Action::AudioMixer:
                hypr.request("dispatch exec " + config.mixer);
                wl.closeMenu();
                return;
            case Action::BatteryPanel:
                if (button != BTN_LEFT)
                    return;
                if (menu.light)
                    wl.closeMenu();
                else {
                    sys.updateBrightness();
                    wl.openMenu(output);
                    menu.light  = true;
                    menu.anchor = hit.x + hit.w / 2 + wl.geometry.left;
                }
                return;
            case Action::Volume:
                if (button != BTN_LEFT) // middle/right click = quick mute
                    audio.toggleMute();
                else if (menu.audio)
                    wl.closeMenu();
                else {
                    wl.openMenu(output);
                    menu.audio  = true;
                    menu.anchor = hit.x + hit.w / 2 + wl.geometry.left;
                }
                return;
            default: break;
        }
        if (wl.menu || button != BTN_LEFT)
            return;
        switch (hit.action) {
            case Action::Workspace: hypr.dispatch("workspace " + hit.arg, output); break;
            case Action::Special: hypr.dispatch("togglespecialworkspace " + hit.arg, output); break;
            case Action::Layout: hypr.request("switchxkblayout " + hypr.state.keyboard + " next"); break;
            case Action::RecPause:
            case Action::RecStop:
                if (const Recorder r = Recorder::read(); r.pid)
                    kill(r.pid, hit.action == Action::RecPause ? SIGUSR1 : SIGTERM);
                break;
            case Action::Clock:
                clockAlt = !clockAlt;
                wl.redraw();
                break;
            default: break;
        }
    };
    wl.scroll = [&](const std::string& output, const Hit& hit, int step) {
        if (wl.menu) {
            if (menu.light) {
                if (hit.action == Action::BrightnessSlider) {
                    sys.changeBrightness(-step * 5);
                    wl.redraw();
                }
            } else if (menu.audio) {
                if (hit.action == Action::AudioSlider) {
                    audio.change(-step * 5, hit.arg == "in");
                    wl.redraw();
                }
            } else if (hit.action != Action::MenuClose) {
                menu.scroll += step;
                wl.redraw();
            }
            return;
        }
        if (hit.action == Action::Volume)
            audio.change(-step * 5);
        else if (hit.action == Action::Brightness) {
            sys.changeBrightness(-step * 5);
            wl.redraw();
        } else
            hypr.dispatch(step > 0 ? "workspace m+1" : "workspace m-1", output);
    };

    // Signals arrive through an fd, so block them before libpulse creates its thread.
    sigset_t mask;
    sigemptyset(&mask);
    for (int s : {SIGINT, SIGTERM, SIGUSR1})
        sigaddset(&mask, s);
    sigprocmask(SIG_BLOCK, &mask, nullptr);
    signal(SIGPIPE, SIG_IGN);
    const int sigFd = signalfd(-1, &mask, SFD_CLOEXEC);

    if (!hypr.connect() || !wl.connect())
        return 1;

    auto applyStyle = [&] {
        hypr.refreshStyle();
        const auto& s = hypr.state.style;
        const int   m = config.margin;
        wl.setGeometry({config.height, config.bottom ? 0 : m >= 0 ? m : s.gapTop, m >= 0 ? m : s.gapRight,
                        config.bottom ? (m >= 0 ? m : s.gapBottom) : 0, m >= 0 ? m : s.gapLeft, config.bottom});
    };
    hypr.refresh();
    sys.update();
    audio.start();
    tray.start(config.iconTheme); // after signals are blocked
    notes.start();
    wifi.start();
    std::string lastWifi;
    bool        wifiSeen = false;
    applyStyle();

    const int        timer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);
    const itimerspec spec{{1, 0}, {1, 0}};
    timerfd_settime(timer, 0, &spec, nullptr);

    // The animation timer runs only while the bar is hovered or the border is fading.
    const int  glowTimer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);
    bool       animating = false;
    auto       hoveredBar = [&]() -> std::string {
        const Output* o = wl.hovered;
        return config.hoverBorder && o && !o->isMenu && !o->isPopup ? o->name : "";
    };
    auto setAnimating = [&](bool on) {
        if (on == animating)
            return;
        animating = on;
        const itimerspec frame = on ? itimerspec{{0, 33000000}, {0, 1}} : itimerspec{};
        timerfd_settime(glowTimer, 0, &frame, nullptr);
    };
    auto renderGlow = [&] {
        for (auto& o : wl.outputs)
            if (o->name == glowOutput)
                wl.render(*o);
    };

    // While the brightness panel is open, follow changes made with the keyboard keys.
    const int lightTimer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);
    bool      watching   = false;

    std::string lastClock;
    uint64_t    ticks = 0;
    bool        running = true;
    while (running) {
        // Process DBus before sleeping (synchronous calls can leave queued messages).
        bool dirty = tray.process();
        if (tray.takeMenuChanged() && wl.menu && !menu.audio && !menu.wifi && !menu.light) { // the tray menu changed while open
            if (tray.loadMenu(menu.key, menu.root, false))
                dirty = true;
            else
                wl.closeMenu();
        }
        if (wifi.process()) {
            dirty = true;
            // Connect/disconnect notification.
            if (wifiSeen && wifi.connected != lastWifi && !menu.wifi) { // an open panel already shows the status
                Notification n;
                n.id      = notes.nextId++;
                n.summary = wifi.connected.empty() ? "Wi-Fi disconnected" : "Wi-Fi connected";
                n.body    = wifi.connected.empty() ? lastWifi : wifi.connected;
                n.expires = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                notes.add(std::move(n), 0, false);
            }
            lastWifi = wifi.connected;
            wifiSeen = wifi.available;
        }
        if (dirty)
            wl.redraw();
        if (notes.process())
            syncPopups();
        if (const bool want = wl.menu && menu.light; want != watching) {
            watching = want;
            const itimerspec every = want ? itimerspec{{0, 100000000}, {0, 100000000}} : itimerspec{};
            timerfd_settime(lightTimer, 0, &every, nullptr);
        }
        if (!hoveredBar().empty())
            setAnimating(true);
        while (wl_display_prepare_read(wl.display) != 0)
            wl_display_dispatch_pending(wl.display);
        for (auto& o : wl.outputs)
            if (o->dirty)
                wl.render(*o);
        if (wl.menu && wl.menu->dirty)
            wl.render(*wl.menu);
        if (wl.popup && wl.popup->dirty)
            wl.render(*wl.popup);
        if (wl_display_flush(wl.display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(wl.display);
            break;
        }
        pollfd fds[] = {{wl_display_get_fd(wl.display), POLLIN, 0},
                        {hypr.eventFd(), POLLIN, 0},
                        {timer, POLLIN, 0},
                        {audio.fd(), POLLIN, 0},
                        {sigFd, POLLIN, 0},
                        {tray.fd(), POLLIN, 0},
                        {notes.fd(), POLLIN, 0},
                        {wifi.fd(), POLLIN, 0},
                        {glowTimer, POLLIN, 0},
                        {lightTimer, POLLIN, 0}};
        if (poll(fds, 10, -1) < 0) {
            wl_display_cancel_read(wl.display);
            if (errno == EINTR)
                continue;
            break;
        }
        if (fds[0].revents & POLLIN)
            wl_display_read_events(wl.display);
        else
            wl_display_cancel_read(wl.display);
        if (fds[0].revents & (POLLERR | POLLHUP) || wl_display_dispatch_pending(wl.display) < 0)
            break;

        dirty = false;
        if (fds[1].revents) {
            bool stateDirty = false, reloaded = false;
            if (!hypr.readEvents(stateDirty, reloaded))
                break;
            if (reloaded) { // after hyprctl reload, load our config and style again
                config = Config::load(configPath);
                iconCache.clear();
                appIcons.clear();
                inkCache.clear();
                tray.setTheme(config.iconTheme);
                applyStyle();
            }
            if (stateDirty) {
                hypr.refresh();
                dirty = true;
            }
        }
        uint64_t n;
        if (fds[9].revents && read(lightTimer, &n, sizeof(n)) == sizeof(n)) {
            const int before = sys.info.brightness;
            sys.updateBrightness();
            if (before != sys.info.brightness)
                wl.redraw();
        }
        if (fds[8].revents && read(glowTimer, &n, sizeof(n)) == sizeof(n)) {
            const std::string target = hoveredBar();
            if (!target.empty() && target != glowOutput) { // moved to another monitor
                glow = 0;
                renderGlow();
                glowOutput = target;
            }
            glow = std::clamp(glow + (target.empty() ? -0.12 : 0.2), 0.0, 1.0);
            renderGlow();
            if (target.empty() && glow <= 0)
                setAnimating(false);
        }
        if (fds[2].revents && read(timer, &n, sizeof(n)) == sizeof(n)) {
            if (menu.wifi && ticks % 10 == 9)
                wifi.scan(); // keep the list fresh while the panel is open
            if (notes.expire())
                syncPopups();
            if (++ticks % config.interval == 0) {
                const SystemInfo before = sys.info;
                sys.update();
                dirty |= !(before == sys.info);
                audio.start(); // reconnect if the audio server went away
            }
            static std::string lastRec;
            const Recorder     r   = Recorder::read();
            const std::string  cur = r.pid ? r.time + (r.paused ? "p" : "") : "";
            dirty |= cur != lastRec;
            lastRec = cur;
            const std::string now = clockText(config, clockAlt);
            dirty |= now != lastClock;
            lastClock = now;
        }
        if (fds[3].revents && read(audio.fd(), &n, sizeof(n)) == sizeof(n))
            dirty = true;
        if (fds[4].revents) {
            signalfd_siginfo si;
            if (read(sigFd, &si, sizeof(si)) == sizeof(si)) {
                if (si.ssi_signo == SIGUSR1)
                    wl.toggleVisible();
                else
                    running = false;
            }
        }
        if (dirty)
            wl.redraw();
    }
    close(timer);
    close(glowTimer);
    close(lightTimer);
    close(sigFd);
    return 0;
}
