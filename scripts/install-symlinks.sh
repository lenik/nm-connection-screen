#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Generated/maintained for meson run_target; invoked as:
#   bash scripts/<name>.sh <SOURCE_ROOT> <BUILD_ROOT>
set -euo pipefail
SOURCE_ROOT="${1:-${MESON_SOURCE_ROOT:-.}}"
BUILD_ROOT="${2:-${MESON_BUILD_ROOT:-.}}"
prefix="@0@"
bindir="@1@"
datadir="@2@"
mandir="@3@"
pkgdatadir="@4@"
mkdir -p "$bindir" "$datadir/bash-completion/completions" "$mandir/man1" "$pkgdatadir" "$datadir/applications"
sudo ln -sfn "${BUILD_ROOT}/nm-connection-screen" "$bindir/nm-connection-screen"
sudo ln -sfn "${BUILD_ROOT}/nm-connection-screen" "$bindir/nmcs"
sudo ln -sfn "${BUILD_ROOT}/nm-connection-screen.1" "$mandir/man1/nm-connection-screen.1"
sudo ln -sfn "${SOURCE_ROOT}/nm-connection-screen.bash" "$datadir/bash-completion/completions/nm-connection-screen"
sudo ln -sfn "${SOURCE_ROOT}/data/style.css" "$pkgdatadir/style.css"
sudo ln -sfn "${SOURCE_ROOT}/data/nm-connection-screen.desktop" "$datadir/applications/nm-connection-screen.desktop"
printf "Symlinks installed under %s\n" "$prefix"
