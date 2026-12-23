# hyprstat

A small status bar for [Hyprland](https://github.com/hyprwm/Hyprland), written in C++20 with plain Wayland (`wlr-layer-shell`), Cairo and Pango. It runs as its own process without GTK or Qt, so a crash in the bar leaves Hyprland running.

## Features

- Liquid glass theme for the bar, menus, panels and notifications
- Application icon next to the window title
- Flowing border in your Hyprland border colors while the pointer is over the bar
- Workspaces (including named, special, persistent and urgent), submap and window title
- Clock (click for the long format), CPU, memory, battery and brightness
- Volume with a panel for speaker and microphone, via PulseAudio or `pipewire-pulse`
- Wi-Fi panel that talks to [iwd](https://iwd.wiki.kernel.org/) directly: scan, connect, forget, hidden networks
- System tray (StatusNotifierItem) with menus
- Built-in notification daemon with sound and a silent mode
- Uses Hyprland's gaps, rounding and active border colors
- Multiple monitors and fractional scaling
- Icons from your icon theme, with built-in fallbacks

## Compatibility

hyprstat was developed and tested against **Hyprland 0.42.0**. Newer releases changed parts of the interface it relies on:

- With a **Lua config** (Hyprland 0.55+), `dispatch` commands use a new syntax. Clicking or scrolling workspaces and opening the audio mixer are not expected to work yet.
- The border gradient field was renamed in 0.55+, so the accent color may fall back to the default.
- `config/hyprland-snippet.conf` uses the 0.42 `layerrule` syntax, which changed in later releases.

Contributions that add support for current Hyprland releases are welcome.

## Requirements

- Hyprland, a C++20 compiler and Meson 1.0 or newer
- wayland-client, wayland-cursor, wayland-protocols, xkbcommon
- pangocairo, gdk-pixbuf, libpulse, libpulse-simple
- jsoncpp, libsystemd, hyprlang 0.5.0 or newer
- Optional: `iwd` (Wi-Fi), `pavucontrol` (mixer button), `librsvg` (SVG icons)

### Fedora

```sh
sudo dnf install meson ninja-build gcc-c++ pkgconf-pkg-config wayland-devel \
  wayland-protocols-devel libxkbcommon-devel pango-devel cairo-devel gdk-pixbuf2-devel \
  pulseaudio-libs-devel jsoncpp-devel systemd-devel hyprlang-devel
```

Depending on your Fedora release, Hyprland itself may need to come from a COPR repository. Package names on other distributions will differ.

## Build and install

```sh
meson setup build
meson compile -C build
./build/hyprstat               # run from inside a Hyprland session
sudo meson install -C build    # installs to /usr/local by default
```

To start it with Hyprland, add the lines from [`config/hyprland-snippet.conf`](config/hyprland-snippet.conf) to `~/.config/hypr/hyprland.conf`. Stop other bars, tray hosts and notification daemons (waybar, dunst, mako) first, because only one program can own those DBus names.

## Configuration

The configuration is optional and uses hyprlang syntax. Copy the sample and uncomment only what you want to change:

```sh
cp config/hyprstat.conf ~/.config/hypr/hyprstat.conf
```

Use `hyprstat -c FILE` to load another file. The configuration is reloaded when Hyprland reloads its own.

Available modules: `workspaces`, `submap`, `title`, `clock`, `cpu`, `memory`, `tray`, `wifi`, `battery`, `volume`, `notification`, `layout`, `brightness`.

## Liquid glass

The glass theme is on by default. Hyprland does the background blur, so enable `decoration:blur:enabled` and add the `layerrule` lines from the snippet. Without blur the bar is only translucent. The bar draws tint and highlights and does not refract what is behind it.

```
bar {
    glass = 1                   # 0 = solid background
}
color {
    glass = rgba(10172266)      # last two digits set opacity
}
```

While the pointer is over the bar, the colors of `general:col.active_border` flow around its edge. Set `hover_border = 0` in the `bar` block to turn this off.

The title icon comes from the application's `.desktop` file and your icon theme.

## Controls

| Action | Result |
|---|---|
| Click a workspace / scroll on the bar | Switch workspace |
| Click the clock | Toggle long format |
| Left click volume | Open the audio panel |
| Middle or right click volume | Mute |
| Scroll on volume or brightness | Adjust by 5% |
| Click the Wi-Fi icon | Open the Wi-Fi panel |
| Click the bell | Toggle silent mode |
| `SUPER + B` (with the snippet) | Show or hide the bar |

## Wi-Fi notes

The `iwd` service must be running, and your user must be allowed by its DBus policy (`iwd-dbus.conf`, usually the `wheel` or `netdev` group). 802.1x (enterprise) networks need a profile in `/var/lib/iwd`.

## Tests

The scripts in `tests/` run the bar in a headless Sway session against a fake Hyprland IPC server, a fake iwd and a PulseAudio null sink. They are meant for a sandbox or container.

```sh
tests/loop.sh build            # redraw-loop regression (needs libwayland-server)
tests/run.sh build /tmp/out    # end-to-end, writes screenshots (run this first)
tests/audio.sh build /tmp/out
tests/notify.sh build /tmp/out
tests/wifi.sh build /tmp/out
```

## Project layout

| Path | Contents |
|---|---|
| `src/` | Application source |
| `protocols/` | Wayland protocol definitions (each file carries its own license notice) |
| `config/` | Sample configuration |
| `tests/` | Test scripts and fake services |
