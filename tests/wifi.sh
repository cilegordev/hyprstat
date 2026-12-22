#!/bin/sh
# Wi-Fi module test against a fake iwd. Requires: sway grim wtype dbus python3-dbus python3-gi pulseaudio.
# Usage: tests/wifi.sh BUILD_DIR OUT_DIR   (OUT_DIR must contain vpointer; see tests/audio.sh)
T=$(cd "$(dirname "$0")" && pwd); BUILD=$(cd "$1" && pwd); OUT=$2
export XDG_RUNTIME_DIR=$(mktemp -d) XDG_STATE_HOME=$(mktemp -d) HYPRLAND_INSTANCE_SIGNATURE=test; chmod 700 "$XDG_RUNTIME_DIR"
cat > "$XDG_RUNTIME_DIR/sys.conf" <<X
<busconfig><type>system</type><listen>unix:path=$XDG_RUNTIME_DIR/sysbus</listen>
<policy context="default"><allow user="*"/><allow own="*"/><allow send_destination="*"/><allow eavesdrop="true"/></policy></busconfig>
X
SYS=$(dbus-daemon --config-file="$XDG_RUNTIME_DIR/sys.conf" --fork --print-pid=1); export DBUS_SYSTEM_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/sysbus
SB=$(dbus-daemon --session --fork --print-address=1 --print-pid=1)
export DBUS_SESSION_BUS_ADDRESS=$(echo "$SB" | head -1); SESS=$(echo "$SB" | tail -1)
: > "$OUT/iwd.log"; python3 "$T/fake_iwd.py" "$OUT/iwd.log" & IWD=$!
pulseaudio -n --exit-idle-time=-1 -L module-null-sink -L module-native-protocol-unix -D 2>/dev/null
printf 'output HEADLESS-1 resolution 1280x720\noutput * bg #3b4252 solid_color\n' > "$XDG_RUNTIME_DIR/sway.conf"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 sway --unsupported-gpu -c "$XDG_RUNTIME_DIR/sway.conf" >"$OUT/sway.log" 2>&1 & SWAY=$!; sleep 2
export WAYLAND_DISPLAY=$(cd "$XDG_RUNTIME_DIR" && ls | grep -E '^wayland-[0-9]+$' | head -1)
python3 "$T/fake_hyprland.py" "$XDG_RUNTIME_DIR/hypr/test" "$OUT/ipc.log" & FAKE=$!; sleep 1
"$BUILD/hyprstat" -c /nonexistent >"$OUT/bar.log" 2>&1 & BAR=$!; sleep 2.5
run() { printf "$1" | "$OUT/vpointer"; sleep 0.8; }
shot() { grim "$OUT/$1.png"; }
X=${WIFI_X:-1090}
shot w_1_bar
run "move $X 28\nclick\n"; shot w_2_panel
run "move 1200 120\nclick\n"                      # 2nd row = "Cafe" (needs a password)
shot w_3_password
wtype -s 800 wrong; sleep 0.5; shot w_4_too_short
wtype -s 300 -M ctrl u -m ctrl; wtype -s 300 secret123; sleep 0.4; shot w_5_typed
wtype -s 300 -k Return; sleep 1.5; shot w_6_connected
run "move 1220 72\nclick\n"; shot w_7_off
run "move 1220 72\nclick\n"; sleep 1; shot w_8_on
run "move 1244 104\nclick\n"                      # ✕ on a saved network
run "move 1100 264\nclick\n"; shot w_8b_hidden
wtype -s 400 HiddenHome; sleep 0.3; wtype -s 300 -k Return; sleep 1
wtype -s 500 -k Escape; sleep 0.6; shot w_9_closed
ps -o time=,rss= -p $BAR; echo "alive=$(kill -0 $BAR && echo yes)"; echo "--- iwd.log"; cat "$OUT/iwd.log"; echo "--- bar.log"; cat "$OUT/bar.log"
kill $BAR $FAKE $SWAY $IWD $SYS $SESS; pulseaudio -k 2>/dev/null
