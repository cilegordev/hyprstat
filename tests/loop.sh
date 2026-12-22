#!/bin/sh
# Redraw-loop regression test. Usage: tests/loop.sh BUILD_DIR   (requires libwayland-server)
T=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); P=$(pkg-config --variable=pkgdatadir wayland-protocols)
gen() { wayland-scanner server-header "$1" "$W/$2-server.h"; wayland-scanner private-code "$1" "$W/$2.c"; }
gen "$T/../protocols/wlr-layer-shell-unstable-v1.xml" ls
gen "$P/staging/fractional-scale/fractional-scale-v1.xml" fs
gen "$P/stable/viewporter/viewporter.xml" vpt
wayland-scanner private-code "$P/stable/xdg-shell/xdg-shell.xml" "$W/xdg.c"
gcc -I"$W" "$T/loop_compositor.c" "$W"/*.c -lwayland-server -o "$W/comp" || exit 1
export XDG_RUNTIME_DIR="$W" HYPRLAND_INSTANCE_SIGNATURE=test
python3 "$T/fake_hyprland.py" "$W/hypr/test" "$W/ipc.log" & FAKE=$!; sleep 1
"$W/comp" "$1/hyprstat" -c /nonexistent; R=$?
kill $FAKE; rm -rf "$W"
[ $R = 0 ] && echo PASS || echo FAIL
exit $R
