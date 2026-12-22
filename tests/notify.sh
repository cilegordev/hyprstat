#!/bin/sh
# Bar, notification and sound test. Requires: sway grim pulseaudio pulseaudio-utils libnotify-bin dbus.
# Usage: tests/notify.sh BUILD_DIR OUT_DIR   (run tests/run.sh first to build vpointer)
T=$(cd "$(dirname "$0")" && pwd); BUILD=$(cd "$1" && pwd); OUT=$2
export XDG_RUNTIME_DIR=$(mktemp -d) XDG_STATE_HOME=$(mktemp -d) HYPRLAND_INSTANCE_SIGNATURE=test; chmod 700 "$XDG_RUNTIME_DIR"
SB=$(dbus-daemon --session --fork --print-address=1 --print-pid=1)
export DBUS_SESSION_BUS_ADDRESS=$(echo "$SB" | head -1); DPID=$(echo "$SB" | tail -1)
pulseaudio -n --exit-idle-time=-1 -L module-null-sink -L "module-native-protocol-unix" -D
printf 'output HEADLESS-1 resolution 1280x720\noutput * bg #3b4252 solid_color\n' > "$XDG_RUNTIME_DIR/sway.conf"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 sway --unsupported-gpu -c "$XDG_RUNTIME_DIR/sway.conf" >"$OUT/sway.log" 2>&1 & SWAY=$!; sleep 2
export WAYLAND_DISPLAY=$(cd "$XDG_RUNTIME_DIR" && ls | grep -E '^wayland-[0-9]+$' | head -1)
python3 "$T/fake_hyprland.py" "$XDG_RUNTIME_DIR/hypr/test" "$OUT/ipc.log" & FAKE=$!; sleep 1
"$BUILD/hyprstat" -c /nonexistent >"$OUT/bar.log" 2>&1 & BAR=$!; sleep 2
# peak amplitude of the audio output while a notification is sent
record() {
    timeout 2 parec -d null.monitor --format=s16le --channels=1 --raw > "$OUT/rec.raw" & R=$!; sleep 0.4
    notify-send -t 4000 "$1" "$2"; wait $R
    python3 -c "import array,sys; a=array.array('h'); d=open('$OUT/rec.raw','rb').read(); a.frombytes(d[:len(d)//2*2]); print('sound peak:', max(map(abs,a), default=0))"
}
record "Wi-Fi connected" "You are now connected to <b>Home</b>."
grim "$OUT/n_popup.png"
sleep 5; grim "$OUT/n_expired.png"
X=${NOTIF_X:-1248}
printf "move $X 28\nclick\nsleep 500\n" | "$OUT/vpointer"; echo "saved silent state: $(ls $XDG_STATE_HOME/hyprstat 2>/dev/null)"
record "Second message" "Should be silent"
grim "$OUT/n_silent.png"
printf "move 1100 90\nclick\nsleep 500\n" | "$OUT/vpointer"; grim "$OUT/n_clicked.png"
ps -o time=,rss= -p $BAR; echo "alive=$(kill -0 $BAR && echo yes)"
kill $BAR $FAKE $SWAY $DPID; pulseaudio -k
