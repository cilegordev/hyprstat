#!/usr/bin/env python3
"""Fake IPC server (Hyprland 0.42.0 format). Usage: fake_hyprland.py DIR LOG"""
import json, os, socket, sys, threading

d, log = sys.argv[1], sys.argv[2]
os.makedirs(d, exist_ok=True)
MON = "HEADLESS-1"
ws = {1: (2, "nvim src/bar.cpp"), 2: (1, "Mozilla Firefox"), 4: (1, "foot"), -98: (1, "notes")}
st = {"active": 1, "special": "", "layout": 0, "urgent_done": False}
layouts = ["English (US)", "Arabic"]
clients2 = []

def name(i): return "special:magic" if i == -98 else str(i)

def emit(line):
    for c in clients2[:]:
        try: c.sendall((line + "\n").encode())
        except OSError: clients2.remove(c)

def reply(req):
    if req == "j/workspaces":
        return json.dumps([{"id": i, "name": name(i), "monitor": MON, "windows": n, "hasfullscreen": False,
                            "lastwindowtitle": t, "lastwindow": f"0xw{i}"} for i, (n, t) in ws.items()])
    if req == "j/monitors":
        return json.dumps([{"name": MON, "focused": True, "activeWorkspace": {"id": st["active"]},
                            "specialWorkspace": {"name": st["special"]}}])
    if req == "j/devices":
        return json.dumps({"keyboards": [{"name": "kb-test", "main": True, "active_keymap": layouts[st["layout"]]}]})
    if req == "j/activewindow": return json.dumps({"address": "0xaaa"})
    if req == "j/clients": return json.dumps([{"address": "0xbbb", "workspace": {"id": 4}}] +
        [{"address": f"0xw{i}", "class": {1: "foot", 2: "firefox", 4: "foot"}.get(i, "catatan"), "workspace": {"id": i}} for i in ws])
    if req == "j/getoption decoration:rounding": return '{"option":"decoration:rounding","int":10,"set":true}'
    if req == "j/getoption general:gaps_out": return '{"option":"general:gaps_out","custom":"12 12 12 12","set":true}'
    if req == "j/getoption general:col.active_border":
        return '{"option":"general:col.active_border","custom":"ee33ccff ee00ff99 45deg","set":true}'
    a = req.split()
    if a[:2] == ["dispatch", "workspace"]:
        t = a[2]
        st["active"] = st["active"] % 5 + 1 if t == "m+1" else (st["active"] - 2) % 5 + 1 if t == "m-1" else int(t)
        ws.setdefault(st["active"], (0, ""))
        emit(f"workspace>>{st['active']}")
    elif a[:2] == ["dispatch", "togglespecialworkspace"]:
        st["special"] = "" if st["special"] else "special:" + a[2]
        emit(f"activespecial>>{st['special']},{MON}")
    elif a[0] == "switchxkblayout":
        st["layout"] ^= 1
        emit(f"activelayout>>kb-test,{layouts[st['layout']]}")
    elif a[0] == "test-event":
        emit(req[11:])
    return "ok"

def server(path, handler):
    if os.path.exists(path): os.unlink(path)
    s = socket.socket(socket.AF_UNIX); s.bind(path); s.listen(8)
    while True: handler(s.accept()[0])

def on_request(c):
    req = c.recv(4096).decode()
    with open(log, "a") as f: f.write(req + "\n")
    c.sendall(reply(req).encode()); c.close()

threading.Thread(target=server, args=(d + "/.socket2.sock", clients2.append), daemon=True).start()
server(d + "/.socket.sock", on_request)
