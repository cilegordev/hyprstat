#!/bin/sh
# Audio panel test. Usage: tests/audio.sh BUILD_DIR OUT_DIR  (requires sway grim pulseaudio pulseaudio-utils)
T=$(cd "$(dirname "$0")" && pwd); BUILD=$(cd "$1" && pwd); OUT=$2; mkdir -p "$OUT"
export XDG_RUNTIME_DIR=$(mktemp -d) XDG_STATE_HOME=$(mktemp -d) HYPRLAND_INSTANCE_SIGNATURE=test; chmod 700 "$XDG_RUNTIME_DIR"
gen() { wayland-scanner "$1" "$T/wlr-virtual-pointer-unstable-v1.xml" "$OUT/$2"; }
gen client-header vp-client.h; gen private-code vp.c
gcc -I"$OUT" "$T/vpointer.c" "$OUT/vp.c" -lwayland-client -o "$OUT/vpointer"
pulseaudio -n --exit-idle-time=-1 -L module-null-sink -L "module-pipe-source source_name=mic file=$XDG_RUNTIME_DIR/mic.pipe" -L module-native-protocol-unix -D
pactl set-default-source mic
printf 'output HEADLESS-1 resolution 1280x720\noutput * bg #3b4252 solid_color\n' > "$XDG_RUNTIME_DIR/sway.conf"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 sway --unsupported-gpu -c "$XDG_RUNTIME_DIR/sway.conf" >"$OUT/sway.log" 2>&1 & SWAY=$!; sleep 2
export WAYLAND_DISPLAY=$(cd "$XDG_RUNTIME_DIR" && ls | grep -E '^wayland-[0-9]+$' | head -1)
: > "$OUT/ipc.log"
python3 "$T/fake_hyprland.py" "$XDG_RUNTIME_DIR/hypr/test" "$OUT/ipc.log" & FAKE=$!; sleep 1
printf 'audio {\n    mixer = sh\n}\n' > "$OUT/audio.conf"
"$BUILD/hyprstat" -c "$OUT/audio.conf" >"$OUT/bar.log" 2>&1 & BAR=$!; sleep 2
state() { echo "$1: spk $(pactl get-sink-volume @DEFAULT_SINK@ | grep -o '[0-9]*%' | head -1) $(pactl get-sink-mute @DEFAULT_SINK@) | mic $(pactl get-source-volume mic | grep -o '[0-9]*%' | head -1) $(pactl get-source-mute mic)"; }
run() { printf "$1" | "$OUT/vpointer"; sleep 0.7; }
X=${VOL_X:-1195}
state start
run "move $X 28\nclick\n"; grim "$OUT/a_panel.png"
run "move 1204 76\ndown\nmove 1150 76\nmove 1078 76\nup\n"; state "drag speaker to 25%"
run "move 1204 116\ndown\nmove 1120 130\nup\n"; state "drag mic to 50%"
run "move 1240 116\nclick\n"; state "mic switch"
run "move 1120 76\nscroll -15\n"; state "scroll up"
run "move 1240 76\nclick\n"; state "speaker switch"
grim "$OUT/a_changed.png"
ps -o time=,rss= -p $BAR
run "move 1060 152\nclick\n"; grep exec "$OUT/ipc.log"; grim "$OUT/a_closed.png"
echo "alive=$(kill -0 $BAR && echo yes)"
kill $BAR $FAKE $SWAY; pulseaudio -k
