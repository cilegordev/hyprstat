# hyprstat

A small status bar for [Hyprland](https://github.com/hyprwm/Hyprland), written in C++20 with plain Wayland (`wlr-layer-shell`), Cairo and Pango. It runs as its own process without GTK or Qt, so a crash in the bar leaves Hyprland running.

## Features

- Liquid glass theme for the bar, menus, panels and notifications
- Application icon next to the window title
- Flowing border in your Hyprland border colors while the pointer is over the bar
- Workspaces (including named, special, persistent and urgent), submap and window title
- Clock with a long format, CPU, memory, battery and brightness
- Brightness slider when you click the battery icon on a laptop
- Volume with a panel for speaker and microphone
- Wi-Fi panel that talks to [iwd](https://iwd.wiki.kernel.org/) directly to scan, connect, forget and join hidden networks
- System tray (StatusNotifierItem) with menus
- Built-in notification daemon with sound and a silent mode
- Uses Hyprland's gaps, rounding and active border colors
- Multiple monitors and fractional scaling
- Icons from your icon theme, with built-in fallbacks

## Requirements

- Hyprland (developed and tested against 0.42.0, see [Limitations](#limitations))
- C++20 compiler, Meson 1.0 or newer, Ninja and pkg-config
- wayland-client, wayland-cursor, wayland-protocols, wayland-scanner and xkbcommon
- pangocairo and gdk-pixbuf
- libpulse and libpulse-simple, with PulseAudio or `pipewire-pulse` at run time
- jsoncpp, libsystemd and hyprlang 0.5.0 or newer
- Optional: `iwd` for Wi-Fi
- Optional: `pavucontrol` for the mixer button
- Optional: `librsvg` for SVG icons

## Install dependencies

These commands cover the build. Install Hyprland and the optional packages separately.

Debian base:

The build has not been tested on this distribution.

```bash
sudo apt install git g++ meson ninja-build pkg-config libwayland-dev wayland-protocols \
  libxkbcommon-dev libpango1.0-dev libcairo2-dev libgdk-pixbuf-2.0-dev libpulse-dev \
  libjsoncpp-dev libsystemd-dev libhyprlang-dev
```

Fedora base:

Depending on your release, Hyprland may need to come from a COPR repository.

```bash
sudo dnf install git gcc-c++ meson ninja-build pkgconf-pkg-config wayland-devel \
  wayland-protocols-devel libxkbcommon-devel pango-devel cairo-devel gdk-pixbuf2-devel \
  pulseaudio-libs-devel jsoncpp-devel systemd-devel hyprlang-devel
```

Arch base:

The build has not been tested on this distribution.

```bash
sudo pacman -S --needed git base-devel meson ninja wayland wayland-protocols \
  libxkbcommon pango cairo gdk-pixbuf2 libpulse jsoncpp systemd-libs hyprlang
```

## Build and install

```bash
git clone https://github.com/cilegordev/hyprstat.git
cd hyprstat
meson setup build
meson compile -C build
sudo meson install -C build
```

It installs to `/usr/local` by default. To start it with Hyprland, add the lines from [`config/hyprland-snippet.conf`](config/hyprland-snippet.conf) to `~/.config/hypr/hyprland.conf`. Stop other bars, tray hosts and notification daemons (waybar, dunst, mako) first, because only one program can own those D-Bus names.

## Test

Try it without installing, from inside a Hyprland session:

```bash
./build/hyprstat
```

The scripts in `tests/` run the bar in a headless Sway session against a fake Hyprland IPC server, a fake iwd and a PulseAudio null sink. Run them in a sandbox or container. Each script lists the tools it needs at the top. Run `run.sh` before the audio, notification and Wi-Fi tests and give them the same output directory.

```bash
tests/loop.sh build
tests/run.sh build /tmp/out
tests/audio.sh build /tmp/out
tests/notify.sh build /tmp/out
tests/wifi.sh build /tmp/out
```

## Uninstall

```bash
sudo ninja -C build uninstall
```

Remove the hyprstat lines from `hyprland.conf`. Your `~/.config/hypr/hyprstat.conf` stays on disk.

## Configuration

The configuration is optional and uses hyprlang syntax. Copy the sample and uncomment only what you want to change:

```bash
cp config/hyprstat.conf ~/.config/hypr/hyprstat.conf
```

Use `hyprstat -c FILE` to load another file. The configuration is reloaded when Hyprland reloads its own.

Available modules: `workspaces`, `submap`, `title`, `clock`, `cpu`, `memory`, `tray`, `wifi`, `battery`, `volume`, `notification`, `layout`, `brightness`.

## Usage

| Action | Result |
| --- | --- |
| Click a workspace or scroll on the bar | Switch workspace |
| Click the clock | Toggle long format |
| Left click volume | Open the audio panel |
| Middle or right click volume | Mute |
| Scroll on volume or brightness | Adjust by 5% |
| Click the battery icon on a laptop | Open the brightness slider |
| Click the Wi-Fi icon | Open the Wi-Fi panel |
| Click the bell | Toggle silent mode (no popups or sound; critical popups still show, without sound) |
| `SUPER + B` (with the snippet) | Show or hide the bar |

The brightness slider can be dragged or scrolled. It also follows your brightness keys while it is open.

## Troubleshooting

**Wi-Fi does not work.** The `iwd` service must be running and your user must be allowed by its D-Bus policy (`iwd-dbus.conf`, usually the `wheel` or `netdev` group).

**An enterprise (802.1x) network does not connect.** It needs a profile in `/var/lib/iwd`.

**The bar is only translucent, without blur.** Enable `decoration:blur:enabled` and add the `layerrule` lines from the snippet.

To collect logs for a bug report:

```bash
hyprstat 2> hyprstat.log
```

<details>
<summary><b>Liquid glass</b></summary>

The glass theme is on by default. Hyprland does the background blur. The bar draws tint and highlights and does not refract what is behind it.

```ini
bar {
    glass = 1                   # 0 = solid background
}
color {
    glass = rgba(10172266)      # last two digits set opacity
}
```

While the pointer is over the bar, the colors of `general:col.active_border` flow around its edge. Set `hover_border = 0` in the `bar` block to turn this off.

The title icon comes from the application's `.desktop` file and your icon theme.

</details>

<details>
<summary><b>Project layout</b></summary>

| Path | Contents |
| --- | --- |
| `src/` | Application source |
| `protocols/` | Wayland protocol definitions (each file carries its own license notice) |
| `config/` | Sample configuration |
| `tests/` | Test scripts and fake services |

</details>

## Limitations

hyprstat was developed and tested against Hyprland 0.42.0. Newer releases changed parts of the interface it relies on:

- With a Lua config (Hyprland 0.55+), `dispatch` commands use a new syntax. Clicking or scrolling workspaces and opening the audio mixer are not expected to work yet.
- The border gradient field was renamed in 0.55+, so the accent color may fall back to the default.
- `config/hyprland-snippet.conf` uses the 0.42 `layerrule` syntax, which changed in later releases.

Contributions that add support for current Hyprland releases are welcome.

## License

GNU General Public License version 3. See `LICENSE`.
