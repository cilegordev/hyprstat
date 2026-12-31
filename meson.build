project('hyprstat', 'c', 'cpp',
  version: '0.10.4',
  meson_version: '>=1.0.0',
  default_options: ['cpp_std=c++20', 'buildtype=release', 'warning_level=2'])

deps = [
  dependency('wayland-client'),
  dependency('wayland-cursor'),
  dependency('pangocairo'),
  dependency('libpulse'),
  dependency('xkbcommon'),
  dependency('libpulse-simple'),
  dependency('jsoncpp'),
  dependency('libsystemd'),
  dependency('gdk-pixbuf-2.0'),
  dependency('hyprlang', version: '>=0.5.0'),
]

wp_dir = dependency('wayland-protocols').get_variable(pkgconfig: 'pkgdatadir')
scanner = find_program('wayland-scanner')

protocols = [
  'protocols/wlr-layer-shell-unstable-v1.xml',
  'protocols/hyprland-global-shortcuts-v1.xml',
  wp_dir / 'stable/xdg-shell/xdg-shell.xml',
  wp_dir / 'stable/viewporter/viewporter.xml',
  wp_dir / 'staging/fractional-scale/fractional-scale-v1.xml',
]

generated = []
foreach xml : protocols
  generated += custom_target(
    input: xml,
    output: '@BASENAME@-client-protocol.h',
    command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  generated += custom_target(
    input: xml,
    output: '@BASENAME@-protocol.c',
    command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach

executable('hyprstat',
  'src/main.cpp', 'src/config.cpp', 'src/hypr.cpp', 'src/system.cpp',
  'src/audio.cpp', 'src/bar.cpp', 'src/tray.cpp', 'src/menu.cpp', 'src/wifi.cpp', 'src/wifipanel.cpp', 'src/audiopanel.cpp', 'src/notify.cpp', 'src/icons.cpp', 'src/appicon.cpp', 'src/wayland.cpp',
  generated,
  dependencies: deps,
  cpp_args: '-Wno-missing-field-initializers',
  install: true)

# Sample configuration files
install_data('config/hyprstat.conf', 'config/hyprland-snippet.conf',
  install_dir: get_option('datadir') / 'hyprstat')
