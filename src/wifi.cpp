#include "wifi.hpp"
#include <cstdio>
#include <cstring>

static const char* SERVICE = "net.connman.iwd";
static const char* AGENT   = "/hyprstat/agent";

static int canceled(sd_bus_message* m) {
    return sd_bus_reply_method_errorf(m, "net.connman.iwd.Agent.Error.Canceled", "dibatalkan");
}

static int onRequestPassphrase(sd_bus_message* m, void* data, sd_bus_error*) {
    auto*       self = (Wifi*)data;
    const char* path = nullptr;
    sd_bus_message_read(m, "o", &path);
    if (self->pending) {
        canceled(self->pending);
        sd_bus_message_unref(self->pending);
    }
    self->pending = sd_bus_message_ref(m); // answered after the user types
    const auto f  = self->names.find(path ? path : "");
    self->asking  = f != self->names.end() ? f->second : "this network";
    self->changed = true;
    return 1;
}
static int onCancel(sd_bus_message* m, void* data, sd_bus_error*) {
    auto* self = (Wifi*)data;
    if (self->pending)
        self->pending = sd_bus_message_unref(self->pending);
    self->asking.clear();
    self->changed = true;
    return sd_bus_reply_method_return(m, "");
}
static int onUnsupported(sd_bus_message* m, void* data, sd_bus_error*) {
    auto* self    = (Wifi*)data;
    self->message = "802.1x (enterprise) is not supported; create a profile in /var/lib/iwd";
    self->changed = true;
    return canceled(m);
}
static int onRelease(sd_bus_message* m, void*, sd_bus_error*) {
    return sd_bus_reply_method_return(m, "");
}
static const sd_bus_vtable VTABLE[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Release", "", "", onRelease, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestPassphrase", "o", "s", onRequestPassphrase, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestPrivateKeyPassphrase", "o", "s", onUnsupported, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestUserNameAndPassword", "o", "ss", onUnsupported, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestUserPassword", "os", "s", onUnsupported, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Cancel", "s", "", onCancel, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END};

static int onSignal(sd_bus_message*, void* data, sd_bus_error*) {
    ((Wifi*)data)->stale = true;
    return 0;
}
static int onOwner(sd_bus_message* m, void* data, sd_bus_error*) {
    const char *name, *oldOwner, *newOwner;
    if (sd_bus_message_read(m, "sss", &name, &oldOwner, &newOwner) >= 0 && !strcmp(name, SERVICE)) {
        ((Wifi*)data)->stale = true;
        ((Wifi*)data)->registerAgent = true; // iwd restarted: register again
    }
    return 0;
}
// Async call reply: keep the error message for display.
static int onReply(sd_bus_message* m, void* data, sd_bus_error*) {
    auto* self = (Wifi*)data;
    if (const sd_bus_error* e = sd_bus_message_get_error(m)) {
        const char* dot = e->name ? strrchr(e->name, '.') : nullptr;
        const std::string what = dot ? dot + 1 : "?";
        if (what != "Aborted" && what != "Busy" && what != "InProgress") {
            const bool denied = what == "AccessDenied";
            self->message = denied ? "Denied by DBus: your user must be in a group allowed by iwd"
                                   : "Failed: " + what + (what == "Failed" ? " (wrong password?)" : "");
        }
        self->changed = true;
    }
    self->stale = true;
    return 0;
}

void Wifi::start() {
    if (sd_bus_open_system(&m_bus) < 0) {
        m_bus = nullptr;
        return;
    }
    sd_bus_set_method_call_timeout(m_bus, 1000000);
    sd_bus_add_object_vtable(m_bus, &m_agent, AGENT, "net.connman.iwd.Agent", VTABLE, this);
    sd_bus_add_match(m_bus, nullptr, "type='signal',sender='net.connman.iwd'", onSignal, this);
    sd_bus_add_match(m_bus, nullptr,
                     "type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='net.connman.iwd'", onOwner, this);
}

Wifi::~Wifi() {
    if (pending) {
        canceled(pending);
        sd_bus_message_unref(pending);
    }
    sd_bus_slot_unref(m_agent);
    sd_bus_flush_close_unref(m_bus);
}

struct Object {
    std::map<std::string, std::map<std::string, std::string>> ifaces; // properties (as text) per interface
};

// a{oa{sa{sv}}} from ObjectManager.
static std::map<std::string, Object> readObjects(sd_bus_message* m) {
    std::map<std::string, Object> out;
    sd_bus_message_enter_container(m, 'a', "{oa{sa{sv}}}");
    while (sd_bus_message_enter_container(m, 'e', "oa{sa{sv}}") > 0) {
        const char* path = nullptr;
        sd_bus_message_read(m, "o", &path);
        Object& obj = out[path];
        sd_bus_message_enter_container(m, 'a', "{sa{sv}}");
        while (sd_bus_message_enter_container(m, 'e', "sa{sv}") > 0) {
            const char* iface = nullptr;
            sd_bus_message_read(m, "s", &iface);
            auto& props = obj.ifaces[iface];
            sd_bus_message_enter_container(m, 'a', "{sv}");
            while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
                const char *key = nullptr, *contents = nullptr;
                sd_bus_message_read(m, "s", &key);
                sd_bus_message_peek_type(m, nullptr, &contents);
                sd_bus_message_enter_container(m, 'v', contents);
                if (!strcmp(contents, "s") || !strcmp(contents, "o")) {
                    const char* v = nullptr;
                    sd_bus_message_read_basic(m, contents[0], &v);
                    props[key] = v;
                } else if (!strcmp(contents, "b")) {
                    int v = 0;
                    sd_bus_message_read(m, "b", &v);
                    props[key] = v ? "1" : "0";
                } else
                    sd_bus_message_skip(m, contents);
                sd_bus_message_exit_container(m);
                sd_bus_message_exit_container(m);
            }
            sd_bus_message_exit_container(m);
            sd_bus_message_exit_container(m);
        }
        sd_bus_message_exit_container(m);
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    return out;
}

void Wifi::refresh() {
    stale   = false;
    changed = true;
    available = powered = scanning = false;
    state.clear();
    connected.clear();
    networks.clear();
    names.clear();
    m_device.clear();
    level = 0;

    sd_bus_message* reply = nullptr;
    sd_bus_error    err   = SD_BUS_ERROR_NULL;
    if (sd_bus_call_method(m_bus, SERVICE, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", &err, &reply, "") < 0) {
        if (err.name && strstr(err.name, "AccessDenied")) {
            fprintf(stderr, "hyprstat: iwd denied access; check the iwd-dbus.conf policy (netdev/wheel group)\n");
            message = "Access to iwd denied (check user groups)";
        }
        sd_bus_error_free(&err);
        return;
    }
    auto objects = readObjects(reply);
    sd_bus_message_unref(reply);

    for (auto& [path, obj] : objects)
        if (obj.ifaces.contains("net.connman.iwd.Device")) {
            m_device  = path;
            available = true;
            powered   = obj.ifaces["net.connman.iwd.Device"]["Powered"] == "1";
            break;
        }
    if (!available)
        return;
    if (registerAgent) {
        registerAgent = false;
        sd_bus_call_method_async(m_bus, nullptr, SERVICE, "/net/connman/iwd", "net.connman.iwd.AgentManager", "RegisterAgent", nullptr,
                                 nullptr, "o", AGENT);
    }
    auto& dev = objects[m_device];
    if (!dev.ifaces.contains("net.connman.iwd.Station"))
        return; // radio off or AP mode
    auto& station = dev.ifaces["net.connman.iwd.Station"];
    state         = station["State"];
    scanning      = station["Scanning"] == "1";

    if (sd_bus_call_method(m_bus, SERVICE, m_device.c_str(), "net.connman.iwd.Station", "GetOrderedNetworks", &err, &reply, "") < 0) {
        sd_bus_error_free(&err);
        return;
    }
    sd_bus_message_enter_container(reply, 'a', "(on)");
    const char* path   = nullptr;
    int16_t     signal = 0; // 100 * dBm
    while (sd_bus_message_read(reply, "(on)", &path, &signal) > 0) {
        auto& props = objects[path].ifaces["net.connman.iwd.Network"];
        WifiNetwork n{path, props["Name"], props["Type"], props["KnownNetwork"]};
        n.connected = props["Connected"] == "1";
        n.level     = signal >= -5500 ? 4 : signal >= -6600 ? 3 : signal >= -7700 ? 2 : 1;
        names[path] = n.name;
        if (path == station["ConnectedNetwork"]) {
            connected = n.name;
            level     = n.level;
        }
        networks.push_back(std::move(n));
    }
    sd_bus_message_unref(reply);
}

bool Wifi::process() {
    if (!m_bus)
        return false;
    int r;
    do {
        while ((r = sd_bus_process(m_bus, nullptr)) > 0)
            ;
        if (r < 0) {
            pending = sd_bus_message_unref(pending);
            m_agent = sd_bus_slot_unref(m_agent);
            m_bus   = sd_bus_unref(m_bus);
            available = false;
            return true;
        }
        if (stale)
            refresh(); // synchronous calls can queue new messages
    } while (sd_bus_process(m_bus, nullptr) > 0 || stale);
    sd_bus_flush(m_bus);
    const bool c = changed;
    changed      = false;
    return c;
}

void Wifi::call(const std::string& path, const char* iface, const char* method) {
    if (!m_bus || path.empty())
        return;
    // Long timeout: Connect waits for the user to type the password.
    sd_bus_message* m = nullptr;
    if (sd_bus_message_new_method_call(m_bus, &m, SERVICE, path.c_str(), iface, method) >= 0)
        sd_bus_call_async(m_bus, nullptr, m, onReply, this, 120ULL * 1000000);
    sd_bus_message_unref(m);
    sd_bus_flush(m_bus);
}

void Wifi::scan() {
    if (powered && !scanning)
        call(m_device, "net.connman.iwd.Station", "Scan");
}
void Wifi::connect(const WifiNetwork& n) {
    message.clear();
    call(n.path, "net.connman.iwd.Network", "Connect");
}
void Wifi::disconnect() {
    call(m_device, "net.connman.iwd.Station", "Disconnect");
}
void Wifi::forget(const WifiNetwork& n) {
    call(n.known, "net.connman.iwd.KnownNetwork", "Forget");
}
void Wifi::connectHidden(const std::string& ssid) {
    message.clear();
    if (m_bus && !m_device.empty())
        sd_bus_call_method_async(m_bus, nullptr, SERVICE, m_device.c_str(), "net.connman.iwd.Station", "ConnectHiddenNetwork", onReply,
                                 this, "s", ssid.c_str());
}
void Wifi::setPowered(bool on) {
    if (!m_bus || m_device.empty())
        return;
    message.clear();
    sd_bus_call_method_async(m_bus, nullptr, SERVICE, m_device.c_str(), "org.freedesktop.DBus.Properties", "Set", onReply, this, "ssv",
                             "net.connman.iwd.Device", "Powered", "b", (int)on);
    sd_bus_flush(m_bus);
}
void Wifi::answer(const std::string& passphrase) {
    if (pending) {
        sd_bus_reply_method_return(pending, "s", passphrase.c_str());
        pending = sd_bus_message_unref(pending);
        sd_bus_flush(m_bus);
    }
    asking.clear();
}
void Wifi::cancelPassword() {
    if (pending) {
        canceled(pending);
        pending = sd_bus_message_unref(pending);
        sd_bus_flush(m_bus);
    }
    asking.clear();
}
