# nm-connection-screen

Touchscreen-friendly **NetworkManager** connection manager (GTK4).

Manage every connection type NM exposes (Wi-Fi, ethernet, VPN, Bluetooth, …),
organize them into groups, track how often you use them, assign custom icons,
and inspect the air with a NetStumbler-style scanner.

## Features

- **Groups** — type filters, *Frequent*, *History* (out-of-range Wi-Fi), custom groups
- **Recency** — sorted by last use; activations feed frequent / history stats
- **Custom icons** — per-connection image file or theme icon
- **Appearance** — Style dialog with observer-aligned color themes
- **Wi-Fi scanner** — refresh button, AP list, signal-over-time chart, and
  channel occupancy map (2.4 / 5 / 6 GHz)

Local metadata lives under `~/.config/nm-connection-screen/` and never rewrites
NetworkManager connection profiles.

## Usage

```bash
nm-connection-screen [OPTION]...
```

Options:

- `-f`, `--fullscreen` — start fullscreen (kiosk / panel PCs)
- `-c`, `--compact` — start with icon-only menu pane
- `-l`, `--large` — larger UI font and chrome icons
- `-1`, `--once` — connect once, then exit when connected
- `-g`, `--group=GROUP` — open showing only that filter
  (`wireless`/`wifi`, `wired`/`ethernet`, `vpn`, `bluetooth`, `other`,
  `frequent`, `ungrouped`, `all`)
- `-v`, `--verbose` / `-q`, `--quiet`
- `-h`, `--help` / `--version`

The left sidebar holds type filters, smart filters, and custom groups.
The main pane toggles **Icons** (default, desktop-style hover) and **List**
(sortable columns). **Style** opens observer-aligned color themes. **Keys** /
`F1` lists shortcuts (`Ctrl+Q` quits). Wi-Fi Scan switches between fullscreen
signal and channel charts (no AP table).

## Build

```bash
sudo apt install meson ninja-build gcc pkg-config asciidoctor \
  libbas-c-dev libgtk-4-dev libnm-dev libjson-glib-dev
meson setup /build
ninja -C /build
meson test -C /build
```

Runtime needs NetworkManager and a working D-Bus session/system bus.

## License

Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>

Licensed under **AGPL-3.0-or-later**.
See `LICENSE` for the full text and supplemental project terms.
