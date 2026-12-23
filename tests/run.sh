#!/bin/sh
# End-to-end test. Requires: sway grim pulseaudio python3 gcc. Usage: tests/run.sh BUILD_DIR OUT_DIR
set -e
T=$(cd "$(dirname "$0")" && pwd); BUILD=$(cd "$1" && pwd); OUT=$2; mkdir -p "$OUT"
export XDG_RUNTIME_DIR=$(mktemp -d) HYPRLAND_INSTANCE_SIGNATURE=test
chmod 700 "$XDG_RUNTIME_DIR"
wayland-scanner client-header "$T/wlr-virtual-pointer-unstable-v1.xml" "$OUT/vp-client.h"
wayland-scanner private-code "$T/wlr-virtual-pointer-unstable-v1.xml" "$OUT/vp.c"
gcc -I"$OUT" "$T/vpointer.c" "$OUT/vp.c" -lwayland-client -o "$OUT/vpointer"
pulseaudio -n --exit-idle-time=-1 -L module-null-sink -L "module-native-protocol-unix" -D
printf 'output HEADLESS-1 resolution 1280x720\noutput * bg #3b4252 solid_color\n' > "$XDG_RUNTIME_DIR/sway.conf"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 sway --unsupported-gpu -c "$XDG_RUNTIME_DIR/sway.conf" >"$OUT/sway.log" 2>&1 &
SWAY=$!; sleep 2
export WAYLAND_DISPLAY=$(cd "$XDG_RUNTIME_DIR" && ls | grep -E '^wayland-[0-9]+$' | head -1)
: > "$OUT/ipc.log"
python3 "$T/fake_hyprland.py" "$XDG_RUNTIME_DIR/hypr/test" "$OUT/ipc.log" & FAKE=$!; sleep 1
"$BUILD/hyprstat" -c /nonexistent >"$OUT/bar.log" 2>&1 & BAR=$!; sleep 2
shot() { grim -g "0,0 1280x60" "$OUT/$1.png"; }
shot 1_start
# Bar: x=12..1268, y=12..44. The 2nd workspace is around x=64 and volume is on the right.
printf 'move 70 28\nclick\nsleep 500\n' | "$OUT/vpointer"; shot 2_click_ws2
printf 'move 70 28\nscroll 15\nsleep 500\n' | "$OUT/vpointer"; shot 3_scroll
python3 - "$XDG_RUNTIME_DIR/hypr/test/.socket.sock" <<'PY'
import socket, sys, time
for e in ("submap>>resize", "urgent>>bbb"):
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.send(("test-event " + e).encode()); s.recv(16); time.sleep(.5)
PY
shot 4_submap_urgent
kill -USR1 $BAR; sleep 1; shot 5_hidden
kill -USR1 $BAR; sleep 1; shot 6_shown
# Special workspace, volume (scroll down twice, then mute), then config + reload.
printf 'move 183 28\nclick\nmove 1190 28\nscroll 15\nscroll 15\nsleep 400\n' | "$OUT/vpointer"; sleep 1; shot 7_special_volume
printf 'move 1180 28\nclick\nsleep 500\nmove 1240 76\nclick\nmove 300 400\nclick\n' | "$OUT/vpointer"; sleep 1; shot 8_mute
echo "sink: $(pactl get-sink-volume @DEFAULT_SINK@ | head -1) / $(pactl get-sink-mute @DEFAULT_SINK@)"
kill $BAR; sleep 0.5
cp "$T/../config/hyprstat.conf" "$OUT/test.conf"
"$BUILD/hyprstat" -c "$OUT/test.conf" >>"$OUT/bar.log" 2>&1 & BAR=$!; sleep 2; shot 9_sample_config
sed -i 's/position = top .*/position = bottom/; s/follow_accent = 1/follow_accent = 0/; s/rgba(33ccffff)/rgba(ffb454ff)/; s/rgba(00ff99ff)/rgba(ffd580ff)/' "$OUT/test.conf"
echo 'bad_key = 1' >> "$OUT/test.conf"
python3 - "$XDG_RUNTIME_DIR/hypr/test/.socket.sock" <<'PY'
import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.send(b"test-event configreloaded>>"); s.recv(16)
PY
sleep 1; grim -g "0,660 1280x60" "$OUT/10_reload_bottom.png"
echo "alive=$(kill -0 $BAR && echo yes)"
ps -o rss=,time= -p $BAR
kill $BAR $FAKE $SWAY; pulseaudio -k || true
