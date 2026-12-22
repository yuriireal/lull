<p align="center">
  <img src="data/icons/hicolor/scalable/apps/io.github.yuriireal.Lull.svg" alt="App Icon" width="256" height="256">
</p>

<h1 align="center">Lull</h1>

<p align="center"><strong>Sleep, shut down, or restart when network and disk activity drops</strong></p>

<p align="center">
  <a href="https://github.com/yuriireal/lull/actions/workflows/ci.yml"><img src="https://github.com/yuriireal/lull/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/yuriireal/lull/releases"><img src="https://img.shields.io/github/v/release/yuriireal/lull" alt="Release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg" alt="License: GPL-3.0-or-later"></a>
</p>

<p align="center">
  <a href="https://flatpark.org/apps/io.github.yuriireal.Lull/"><img src="https://flatpark.org/badges/get-it-on-flatpark.svg" alt="Get it on FlatPark" width="154" height="56"></a>
</p>

A small GNOME utility that sleeps, shuts down, or restarts your PC once network and disk activity drop below a set threshold. Useful for leaving large Steam downloads or file transfers running overnight.

This exists just so I could run downloads without my PC being on all night.

Written in C++20 with GTK4 and Libadwaita.

## Features

- Easy default settings available.
- Separate thresholds for network and disk, with options to filter by direction.
- Prevents system suspend while monitoring.
- Shows a countdown before acting, followed by a cancellable warning dialog.
- Includes a Test Mode to trial actions without actually suspending or shutting down.

<p align ="center">
    <img src="data/screenshots/ready.png" alt="Lull window" width="440">
</p>

## Installation

Install from [FlatPark](https://flatpark.org/apps/io.github.yuriireal.Lull/):

```bash
flatpak remote-add --if-not-exists --user flatpark https://dl.flatpark.org/flatpark.flatpakrepo
flatpak install --user flatpark io.github.yuriireal.Lull
```

## CLI

Lull supports optional launch flags:

```bash
flatpak run io.github.yuriireal.Lull --action=shutdown --start
```

- `-s`, `--start` — start monitoring immediately on launch
- `-a`, `--action=ACTION` — set power action (`sleep`, `shutdown`, or `restart`)
- `--test-mode` — enable Test Mode on launch
- `-v`, `--version` — print version and exit

## Building

Requires a C++20 compiler, `meson`, `ninja`, `gtk4` (>= 4.10), `libadwaita-1` (>= 1.5), and `gio-2.0`.

```bash
meson setup builddir --buildtype=release -Db_lto=true -Dstrip=true
meson compile -C builddir
./builddir/lull
```

## Flatpak

```bash
flatpak-builder --user --install --force-clean --install-deps-from=flathub flatpak-build flatpak/io.github.yuriireal.Lull.json
flatpak run io.github.yuriireal.Lull
```

## Code of Conduct

Lull follows the [GNOME Code of Conduct](https://conduct.gnome.org/). See [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) for details.
