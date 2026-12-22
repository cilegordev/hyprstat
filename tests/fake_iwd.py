#!/usr/bin/env python3
"""Fake iwd (net.connman.iwd) on the system bus, following the iwd 1.x API. Logs actions to argv[1]."""
import sys, dbus, dbus.service, dbus.mainloop.glib
from gi.repository import GLib

log = open(sys.argv[1], "a", buffering=1)
dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SystemBus()
name = dbus.service.BusName("net.connman.iwd", bus)
ST, NW, KN, DEV = "net.connman.iwd.Station", "net.connman.iwd.Network", "net.connman.iwd.KnownNetwork", "net.connman.iwd.Device"
PROPS = "org.freedesktop.DBus.Properties"
SECRET = "secret123"
state = {"powered": True, "connected": "/net/connman/iwd/0/4/Home_psk", "agent": None, "agent_owner": None}
# name, type, signal (100*dBm), known
nets = [("Home", "psk", -5000, True), ("Cafe", "psk", -6000, False), ("Neighbor", "psk", -7200, False),
        ("Free Airport", "open", -8000, False), ("Office", "8021x", -6500, False)]
paths = {n[0]: "/net/connman/iwd/0/4/%s_%s" % (n[0].replace(" ", "_"), n[1]) for n in nets}

def known_path(n): return "/net/connman/iwd/known_" + n.replace(" ", "_")

class Fake(dbus.service.Object):
    def emit(self, iface, **changed):
        self.PropertiesChanged(iface, changed, [])

    @dbus.service.signal(PROPS, signature="sa{sv}as")
    def PropertiesChanged(self, i, c, inv): pass

    @dbus.service.method("org.freedesktop.DBus.ObjectManager", out_signature="a{oa{sa{sv}}}")
    def GetManagedObjects(self):
        out = {"/net/connman/iwd/0": {"net.connman.iwd.Adapter": {"Powered": True}}}
        dev = {DEV: {"Name": "wlan0", "Powered": state["powered"], "Mode": "station"}}
        if state["powered"]:
            conn = state["connected"]
            dev[ST] = {"State": "connected" if conn else "disconnected", "Scanning": False}
            if conn: dev[ST]["ConnectedNetwork"] = dbus.ObjectPath(conn)
        out["/net/connman/iwd/0/4"] = dev
        for n, t, s, known in nets:
            p = paths[n]
            props = {"Name": n, "Type": t, "Connected": p == state["connected"], "Device": dbus.ObjectPath("/net/connman/iwd/0/4")}
            if known: props["KnownNetwork"] = dbus.ObjectPath(known_path(n))
            out[p] = {NW: props}
            if known: out[known_path(n)] = {KN: {"Name": n, "Type": t}}
        return out

root = Fake(bus, "/")

class Station(dbus.service.Object):
    @dbus.service.method(PROPS, in_signature="ssv")
    def Set(self, iface, prop, value):
        log.write("Set %s %s\n" % (prop, bool(value)))
        state["powered"] = bool(value)
        if not value: state["connected"] = None
        GLib.idle_add(lambda: root.emit(DEV, Powered=bool(value)) and False)

    @dbus.service.method(ST, out_signature="a(on)")
    def GetOrderedNetworks(self):
        return [(dbus.ObjectPath(paths[n]), dbus.Int16(s)) for n, t, s, k in sorted(nets, key=lambda x: -x[2])]
    @dbus.service.method(ST)
    def Scan(self): log.write("Scan\n")
    @dbus.service.method(ST)
    def Disconnect(self):
        log.write("Disconnect\n"); state["connected"] = None; root.emit(ST, State="disconnected")
    @dbus.service.method(ST, in_signature="s")
    def ConnectHiddenNetwork(self, ssid): log.write("Hidden %s\n" % ssid)
Station(bus, "/net/connman/iwd/0/4")

class Network(dbus.service.Object):
    def __init__(self, n, t, known):
        super().__init__(bus, paths[n]); self.n, self.t, self.known = n, t, known
    @dbus.service.method(NW, async_callbacks=("ok", "err"))
    def Connect(self, ok, err):
        log.write("Connect %s\n" % self.n)
        def done(): state["connected"] = paths[self.n]; self.known = True; root.emit(ST, State="connected"); ok()
        if self.t == "open" or self.known: return done()
        if self.t == "8021x" or not state["agent"]: return err(dbus.exceptions.DBusException("no", name="net.connman.iwd.Failed"))
        agent = bus.get_object(state["agent_owner"], state["agent"])
        def got(p):
            log.write("passphrase=%s\n" % p)
            done() if p == SECRET else err(dbus.exceptions.DBusException("wrong", name="net.connman.iwd.Failed"))
        agent.RequestPassphrase(dbus.ObjectPath(paths[self.n]), dbus_interface="net.connman.iwd.Agent",
                                reply_handler=got, error_handler=lambda e: (log.write("agent-error %s\n" % e.get_dbus_name()), err(e)), timeout=60)
for n, t, s, k in nets: Network(n, t, k)

class Known(dbus.service.Object):
    @dbus.service.method(KN)
    def Forget(self): log.write("Forget\n")
for n, t, s, k in nets:
    if k: Known(bus, known_path(n))

class Manager(dbus.service.Object):
    @dbus.service.method("net.connman.iwd.AgentManager", in_signature="o", sender_keyword="sender")
    def RegisterAgent(self, path, sender=None):
        log.write("RegisterAgent %s\n" % path); state["agent"], state["agent_owner"] = str(path), sender
Manager(bus, "/net/connman/iwd")
log.write("ready\n" )
GLib.MainLoop().run()
